using System;
using System.Collections.Generic;
using System.Linq;
using Autodesk.Revit.DB;
using RcDetailer.Revit.Exchange;

namespace RcDetailer.Revit.RevitIO
{
    /// <summary>
    /// The real shape of a concrete element for the engine (docs/exchange-format.md, "Geometry"):
    /// convex pieces, found by cutting the Revit solid along its re-entrant face planes until each
    /// part is convex (BooleanOperationsUtils.CutWithHalfSpace). Geometry conversion only; no
    /// detailing. Boxes stay boxes (no pieces sent); a vertical cylinder is reported as a diameter
    /// (round columns: the engine builds the cylinder); other curved shapes fall back to the box.
    /// </summary>
    internal static class ShapeExporter
    {
        private const double TolMm = 0.01;
        private const int MaxDepth = 64;

        public sealed class Shape
        {
            public List<PieceDto>? Pieces { get; init; }
            public double? Diameter { get; init; }
        }

        public static Shape Of(Element e, BoxDto box, string label, List<string> warnings)
        {
            var solids = SolidsOf(e);
            if (solids.Count == 0) return new Shape();
            var volume = solids.Sum(s => s.Volume);
            var boxVolume = Enumerable.Range(0, 3).Aggregate(1.0, (v, i) => v * (box.Max[i] - box.Min[i]));
            var mm3 = Units.ToMm(1.0) * Units.ToMm(1.0) * Units.ToMm(1.0);
            if (Math.Abs(volume * mm3 - boxVolume) <= 1e-6 * boxVolume) return new Shape();

            var faces = solids.SelectMany(s => s.Faces.Cast<Face>()).ToList();
            if (faces.Any(f => f is not PlanarFace))
            {
                var cylinder = faces.OfType<CylindricalFace>().FirstOrDefault(c => c.Axis.IsAlmostEqualTo(XYZ.BasisZ) ||
                                                                                   c.Axis.IsAlmostEqualTo(-XYZ.BasisZ));
                if (cylinder != null && faces.All(f => f is PlanarFace || f is CylindricalFace))
                    return new Shape { Diameter = Math.Round(2 * Units.ToMm(cylinder.get_Radius(0).GetLength()), 1) };
                warnings.Add($"{label}: curved shape, using its bounding box");
                return new Shape();
            }

            var pieces = new List<PieceDto>();
            foreach (var s in solids)
                if (!Decompose(s, pieces, 0))
                {
                    warnings.Add($"{label}: could not split its solid into convex pieces, using its bounding box");
                    return new Shape();
                }
            return new Shape { Pieces = pieces };
        }

        internal static List<Solid> SolidsOf(Element e)
        {
            var result = new List<Solid>();
            void Walk(GeometryElement? g)
            {
                if (g == null) return;
                foreach (var o in g)
                {
                    if (o is Solid s && s.Volume > 1e-9) result.Add(s);
                    else if (o is GeometryInstance gi) Walk(gi.GetInstanceGeometry());
                }
            }
            Walk(e.get_Geometry(new Options { DetailLevel = ViewDetailLevel.Fine }));
            return result;
        }

        /// <summary>Outward face plane in mm: normal (unit) and offset = normal . point.</summary>
        private static (XYZ Normal, double Offset) PlaneOf(PlanarFace f)
        {
            var n = f.FaceNormal.Normalize();
            return (n, n.DotProduct(new XYZ(Units.ToMm(f.Origin.X), Units.ToMm(f.Origin.Y), Units.ToMm(f.Origin.Z))));
        }

        private static List<XYZ> VerticesMm(Solid s)
        {
            var pts = new List<XYZ>();
            foreach (Edge edge in s.Edges)
                foreach (var p in edge.Tessellate())
                    pts.Add(new XYZ(Units.ToMm(p.X), Units.ToMm(p.Y), Units.ToMm(p.Z)));
            return pts;
        }

        private static bool Decompose(Solid solid, List<PieceDto> output, int depth)
        {
            if (depth > MaxDepth) return false;
            var planes = solid.Faces.Cast<Face>().OfType<PlanarFace>().Select(PlaneOf).ToList();
            var verts = VerticesMm(solid);
            if (verts.Count == 0) return true;
            var reentrant = -1;
            for (var i = 0; i < planes.Count && reentrant < 0; i++)
                if (verts.Any(v => planes[i].Normal.DotProduct(v) - planes[i].Offset > TolMm)) reentrant = i;
            if (reentrant < 0)
            {
                output.Add(new PieceDto
                {
                    Box = new BoxDto
                    {
                        Min = new[] { verts.Min(v => v.X), verts.Min(v => v.Y), verts.Min(v => v.Z) },
                        Max = new[] { verts.Max(v => v.X), verts.Max(v => v.Y), verts.Max(v => v.Z) },
                    },
                    Cuts = planes.Select(p => new PlaneDto { Normal = new[] { p.Normal.X, p.Normal.Y, p.Normal.Z }, Offset = p.Offset })
                                 .ToList(),
                });
                return true;
            }
            var (n, d) = planes[reentrant];
            var origin = n.Multiply(Units.ToFeet(d));
            foreach (var side in new[] { n, n.Negate() })
            {
                var part = BooleanOperationsUtils.CutWithHalfSpace(solid, Plane.CreateByNormalAndOrigin(side, origin));
                if (part == null || part.Volume <= 1e-9) continue;
                foreach (var piece in SolidUtils.SplitVolumes(part))
                    if (!Decompose(piece, output, depth + 1)) return false;
            }
            return true;
        }
    }
}
