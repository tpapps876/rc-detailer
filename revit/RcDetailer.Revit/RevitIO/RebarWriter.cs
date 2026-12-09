using System;
using System.Collections.Generic;
using System.Linq;
using Autodesk.Revit.DB;
using Autodesk.Revit.DB.Structure;
using RcDetailer.Revit.Exchange;

namespace RcDetailer.Revit.RevitIO
{
    /// <summary>
    /// Engine → Revit: native Rebar from engine bars, updated in place.
    ///  * Matching is by engine bar id. A rebar whose stored signature and host still match is
    ///    kept (its mark is refreshed), so tags, dimensions and views that reference it survive.
    ///  * A changed bar is replaced; rebar whose bar is gone is deleted.
    /// Host = the bar's export host (chosen by the engine: follows the pour, member wins ties),
    /// or, when that element has been divided into parts (Make parts), the part holding most of
    /// the bar, so rebar follows the pour's own piece of concrete.
    /// </summary>
    internal sealed class RebarWriter
    {
        private readonly Document _doc;
        private readonly Dictionary<int, RebarBarType?> _barTypes = new();
        private readonly Dictionary<ElementId, List<Part>> _partsOf = new();

        public int Created { get; private set; }
        public int Replaced { get; private set; }
        public int Kept { get; private set; }
        public int Deleted { get; private set; }
        public int OnParts { get; private set; }
        public List<string> Failures { get; } = new();

        public RebarWriter(Document doc) => _doc = doc;

        /// <summary>Call inside a transaction.</summary>
        public void Write(ResultDto result)
        {
            var existing = new Dictionary<string, Rebar>();
            var duplicates = new List<ElementId>();
            foreach (var r in new FilteredElementCollector(_doc).OfClass(typeof(Rebar)).Cast<Rebar>())
            {
                var id = ProjectStore.BarIdOf(r);
                if (id == null) continue;
                if (existing.ContainsKey(id)) duplicates.Add(r.Id);
                else existing[id] = r;
            }

            var wanted = new HashSet<string>(result.Bars.Select(b => b.Id));
            var gone = existing.Where(kv => !wanted.Contains(kv.Key)).Select(kv => kv.Value.Id).Concat(duplicates).ToList();
            if (gone.Count > 0) _doc.Delete(gone);
            Deleted = gone.Count;

            foreach (var bar in result.Bars)
            {
                try
                {
                    var host = HostFor(bar);
                    if (existing.TryGetValue(bar.Id, out var rebar))
                    {
                        if (ProjectStore.SignatureOf(rebar) == bar.Signature && rebar.GetHostId() == host.Id)
                        {
                            rebar.get_Parameter(BuiltInParameter.ALL_MODEL_MARK)?.Set(bar.Mark);
                            ProjectStore.Tag(rebar, bar.Id, bar.HostPour, bar.Mark, bar.Signature);
                            Kept++;
                            continue;
                        }
                        _doc.Delete(rebar.Id);
                        Create(bar, host);
                        Replaced++;
                        continue;
                    }
                    Create(bar, host);
                    Created++;
                }
                catch (Exception ex)
                {
                    Failures.Add($"{bar.Id}: {ex.Message}");
                }
            }
        }

        /// <summary>The export host element, or its part holding most of the bar.</summary>
        private Element HostFor(BarDto bar)
        {
            var element = _doc.GetElement(bar.ExportHost.ExternalId)
                          ?? throw new InvalidOperationException($"host {bar.ExportHost.ExternalId} not found");
            var points = bar.Path.Select(Units.ToXyz).ToList();
            var best = Parts(element.Id)
                .Select(p => (Part: p, Inside: points.Count(pt => Contains(p.get_BoundingBox(null), pt))))
                .Where(x => x.Inside > 0 && RebarHostData.IsValidHost(x.Part))
                .OrderByDescending(x => x.Inside)
                .Select(x => (Element?)x.Part)
                .FirstOrDefault();
            if (best != null) return best;
            if (!RebarHostData.IsValidHost(element)) throw new InvalidOperationException($"{element.Name} cannot host rebar");
            return element;
        }

        /// <summary>Leaf parts made from an element (none if it is not divided).</summary>
        private List<Part> Parts(ElementId elementId)
        {
            if (_partsOf.TryGetValue(elementId, out var cached)) return cached;
            var parts = PartUtils.HasAssociatedParts(_doc, elementId)
                ? PartUtils.GetAssociatedParts(_doc, elementId, false, true)
                    .Select(id => _doc.GetElement(id)).OfType<Part>()
                    .Where(p => !PartUtils.HasAssociatedParts(_doc, p.Id))
                    .ToList()
                : new List<Part>();
            _partsOf[elementId] = parts;
            return parts;
        }

        private static bool Contains(BoundingBoxXYZ? box, XYZ p)
        {
            const double tol = 1e-3;  // ft
            return box != null && p.X >= box.Min.X - tol && p.X <= box.Max.X + tol && p.Y >= box.Min.Y - tol &&
                   p.Y <= box.Max.Y + tol && p.Z >= box.Min.Z - tol && p.Z <= box.Max.Z + tol;
        }

        private void Create(BarDto bar, Element host)
        {
            var barType = BarType(bar.Dia) ?? throw new InvalidOperationException($"no rebar bar type for {bar.Dia} mm");
            var points = bar.Path.Select(Units.ToXyz).ToList();
            var curves = new List<Curve>();
            for (var i = 1; i < points.Count; i++) curves.Add(Line.CreateBound(points[i - 1], points[i]));

            var style = bar.Role == "link" ? RebarStyle.StirrupTie : RebarStyle.Standard;
            var rebar = Rebar.CreateFromCurves(_doc, style, barType, null, null, host, Normal(points), curves,
                RebarHookOrientation.Left, RebarHookOrientation.Left, true, true);

            rebar.get_Parameter(BuiltInParameter.ALL_MODEL_MARK)?.Set(bar.Mark);
            rebar.get_Parameter(BuiltInParameter.ALL_MODEL_INSTANCE_COMMENTS)?.Set($"Pour: {bar.HostPour}");
            ProjectStore.Tag(rebar, bar.Id, bar.HostPour, bar.Mark, bar.Signature);
            if (host is Part) OnParts++;
        }

        private RebarBarType? BarType(int dia)
        {
            if (_barTypes.TryGetValue(dia, out var cached)) return cached;
            var types = new FilteredElementCollector(_doc).OfClass(typeof(RebarBarType)).Cast<RebarBarType>().ToList();
            var match = types.FirstOrDefault(t => t.Name == $"H{dia}")
                        ?? types.FirstOrDefault(t => Math.Abs(Units.ToMm(t.BarNominalDiameter) - dia) < 0.5);
            _barTypes[dia] = match;
            return match;
        }

        /// <summary>Normal of the plane holding the bar's centreline.</summary>
        private static XYZ Normal(IReadOnlyList<XYZ> pts)
        {
            for (var i = 2; i < pts.Count; i++)
            {
                var n = (pts[1] - pts[0]).CrossProduct(pts[i] - pts[1]);
                if (n.GetLength() > 1e-9) return n.Normalize();
            }
            var d = (pts[^1] - pts[0]).Normalize();
            return Math.Abs(d.Z) > 0.9 ? XYZ.BasisX : XYZ.BasisZ;  // straight bar: any perpendicular
        }
    }
}
