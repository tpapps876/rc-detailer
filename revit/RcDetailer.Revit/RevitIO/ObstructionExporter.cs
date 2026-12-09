using System;
using System.Collections.Generic;
using System.Linq;
using Autodesk.Revit.DB;
using Autodesk.Revit.DB.Structure;
using RcDetailer.Revit.Exchange;

namespace RcDetailer.Revit.RevitIO
{
    /// <summary>
    /// Other disciplines' elements in loaded Revit links (services, steelwork, precast) as
    /// `obstructions` (docs/exchange-format.md): the engine keeps bars clear of them. Geometry
    /// conversion only; no detailing. A straight element (duct, pipe, tray, beam, brace) is sent
    /// as one piece: the box round its solid in its own axes (so a skewed run is not a huge world
    /// box); anything else as its world box.
    /// </summary>
    internal static class ObstructionExporter
    {
        // Text parameter that overrides the discipline: MEP, Steel, Precast, Other; "None" skips it.
        public const string ParamDiscipline = "RCD Discipline";

        private static readonly (BuiltInCategory Category, string Discipline)[] Categories =
        {
            (BuiltInCategory.OST_DuctCurves, "MEP"),
            (BuiltInCategory.OST_DuctFitting, "MEP"),
            (BuiltInCategory.OST_PipeCurves, "MEP"),
            (BuiltInCategory.OST_PipeFitting, "MEP"),
            (BuiltInCategory.OST_CableTray, "MEP"),
            (BuiltInCategory.OST_CableTrayFitting, "MEP"),
            (BuiltInCategory.OST_Conduit, "MEP"),
            (BuiltInCategory.OST_MechanicalEquipment, "MEP"),
            (BuiltInCategory.OST_StructuralFraming, ""),  // by structural material
            (BuiltInCategory.OST_StructuralColumns, ""),
            (BuiltInCategory.OST_GenericModel, ""),       // only when tagged
        };

        private static readonly HashSet<string> Disciplines = new() { "MEP", "Steel", "Precast", "Other" };

        public static void Export(Document doc, ModelDto model, List<string> warnings)
        {
            var links = new FilteredElementCollector(doc).OfClass(typeof(RevitLinkInstance)).Cast<RevitLinkInstance>();
            foreach (var link in links)
            {
                var linked = link.GetLinkDocument();
                if (linked == null)
                {
                    warnings.Add($"Link {link.Name} is not loaded: its obstructions are not checked");
                    continue;
                }
                var toHost = link.GetTotalTransform();
                foreach (var (category, fallback) in Categories)
                {
                    var collector = new FilteredElementCollector(linked).OfCategory(category).WhereElementIsNotElementType();
                    foreach (var e in collector)
                    {
                        var discipline = DisciplineOf(e, fallback);
                        if (discipline == null) continue;
                        var dto = Of(e, toHost, discipline, linked.Title, link.UniqueId);
                        if (dto != null) model.Obstructions.Add(dto);
                    }
                }
            }
        }

        private static string? DisciplineOf(Element e, string fallback)
        {
            var tagged = e.LookupParameter(ParamDiscipline)?.AsString();
            if (!string.IsNullOrWhiteSpace(tagged))
                return tagged == "None" ? null : Disciplines.Contains(tagged!) ? tagged : "Other";
            if (fallback.Length > 0) return fallback;
            if (e is FamilyInstance fi)
                return fi.StructuralMaterialType switch
                {
                    StructuralMaterialType.Steel => "Steel",
                    StructuralMaterialType.PrecastConcrete => "Precast",
                    _ => null,  // in-situ concrete, timber, ...: not an obstruction
                };
            return null;
        }

        private static ObstructionDto? Of(Element e, Transform toHost, string discipline, string source, string linkId)
        {
            var points = ShapeExporter.SolidsOf(e)
                .SelectMany(s => s.Edges.Cast<Edge>().SelectMany(edge => edge.Tessellate()))
                .Select(p => Mm(toHost.OfPoint(p)))
                .ToList();
            if (points.Count == 0)
            {
                var bb = e.get_BoundingBox(null);
                if (bb == null) return null;
                points = Corners(bb.Min, bb.Max).Select(p => Mm(toHost.OfPoint(p))).ToList();
            }
            var dto = new ObstructionDto
            {
                Id = $"{linkId}/{e.UniqueId}",
                Discipline = discipline,
                Description = e.Name,
                ExternalId = e.UniqueId,
                Source = source,
                Box = Bounds(points),
            };
            if (e.Location is LocationCurve { Curve: Line line })
            {
                var piece = AlongLine(toHost.OfVector(line.Direction).Normalize(), points);
                if (piece != null)
                {
                    dto.Box = piece.Box;
                    dto.Pieces = new List<PieceDto> { piece };
                }
            }
            return dto;
        }

        /// <summary>The box round the points in axes (u along the run, v horizontal, w = u x v),
        /// as a piece: its world bounds cut by its six faces. Null when u is along a world axis
        /// (the world box is then exact).</summary>
        private static PieceDto? AlongLine(XYZ u, List<XYZ> points)
        {
            if (new[] { u.X, u.Y, u.Z }.Any(c => Math.Abs(Math.Abs(c) - 1) < 1e-9)) return null;
            var v = Math.Abs(u.Z) > 1 - 1e-9 ? XYZ.BasisX : XYZ.BasisZ.CrossProduct(u).Normalize();
            var w = u.CrossProduct(v).Normalize();
            var axes = new[] { u, v, w };
            var lo = axes.Select(a => points.Min(p => a.DotProduct(p))).ToArray();
            var hi = axes.Select(a => points.Max(p => a.DotProduct(p))).ToArray();
            var corners = new List<XYZ>();
            foreach (var a in new[] { lo[0], hi[0] })
                foreach (var b in new[] { lo[1], hi[1] })
                    foreach (var c in new[] { lo[2], hi[2] })
                        corners.Add(u * a + v * b + w * c);
            var cuts = new List<PlaneDto>();
            for (var i = 0; i < 3; ++i)
            {
                cuts.Add(new PlaneDto { Normal = Arr(axes[i]), Offset = hi[i] });
                cuts.Add(new PlaneDto { Normal = Arr(axes[i].Negate()), Offset = -lo[i] });
            }
            return new PieceDto { Box = Bounds(corners), Cuts = cuts };
        }

        private static IEnumerable<XYZ> Corners(XYZ min, XYZ max)
        {
            foreach (var x in new[] { min.X, max.X })
                foreach (var y in new[] { min.Y, max.Y })
                    foreach (var z in new[] { min.Z, max.Z })
                        yield return new XYZ(x, y, z);
        }

        private static XYZ Mm(XYZ feet) => new(Units.ToMm(feet.X), Units.ToMm(feet.Y), Units.ToMm(feet.Z));

        private static double[] Arr(XYZ p) => new[] { p.X, p.Y, p.Z };

        private static BoxDto Bounds(IReadOnlyCollection<XYZ> pts) => new()
        {
            Min = new[] { pts.Min(p => p.X), pts.Min(p => p.Y), pts.Min(p => p.Z) },
            Max = new[] { pts.Max(p => p.X), pts.Max(p => p.Y), pts.Max(p => p.Z) },
        };
    }
}
