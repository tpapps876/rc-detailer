using System;
using System.Collections.Generic;
using System.Linq;
using Autodesk.Revit.DB;
using Autodesk.Revit.DB.Structure;
using RcDetailer.Revit.Exchange;

namespace RcDetailer.Revit.RevitIO
{
    /// <summary>
    /// Engine → Revit: creates native Rebar from engine bars.
    /// Host = the bar's export host (chosen by the engine: follows the pour, member wins ties).
    /// The engine stays master: a re-run deletes and recreates the rebar it made before.
    /// Phase 0 spike: host to Revit Parts per pour instead (see ARCHITECTURE.md).
    /// </summary>
    internal sealed class RebarWriter
    {
        private readonly Document _doc;
        private readonly Dictionary<int, RebarBarType?> _barTypes = new();

        public int Created { get; private set; }
        public int Deleted { get; private set; }
        public List<string> Failures { get; } = new();

        public RebarWriter(Document doc) => _doc = doc;

        /// <summary>Call inside a transaction.</summary>
        public void Write(ResultDto result)
        {
            DeletePrevious();
            foreach (var bar in result.Bars)
            {
                try
                {
                    Create(bar);
                }
                catch (Exception ex)
                {
                    Failures.Add($"{bar.Id}: {ex.Message}");
                }
            }
        }

        private void DeletePrevious()
        {
            var ours = new FilteredElementCollector(_doc).OfClass(typeof(Rebar))
                .Where(ProjectStore.IsOurs).Select(e => e.Id).ToList();
            if (ours.Count > 0) _doc.Delete(ours);
            Deleted = ours.Count;
        }

        private void Create(BarDto bar)
        {
            var host = _doc.GetElement(bar.ExportHost.ExternalId);
            if (host == null) throw new InvalidOperationException($"host {bar.ExportHost.ExternalId} not found");
            if (!RebarHostData.IsValidHost(host)) throw new InvalidOperationException($"{host.Name} cannot host rebar");

            var barType = BarType(bar.Dia) ?? throw new InvalidOperationException($"no rebar bar type for {bar.Dia} mm");
            var points = bar.Path.Select(Units.ToXyz).ToList();
            var curves = new List<Curve>();
            for (var i = 1; i < points.Count; i++) curves.Add(Line.CreateBound(points[i - 1], points[i]));

            var style = bar.Role == "link" ? RebarStyle.StirrupTie : RebarStyle.Standard;
            var rebar = Rebar.CreateFromCurves(_doc, style, barType, null, null, host, Normal(points), curves,
                RebarHookOrientation.Left, RebarHookOrientation.Left, true, true);

            rebar.get_Parameter(BuiltInParameter.ALL_MODEL_MARK)?.Set(bar.Mark);
            rebar.get_Parameter(BuiltInParameter.ALL_MODEL_INSTANCE_COMMENTS)?.Set($"Pour: {bar.HostPour}");
            ProjectStore.Tag(rebar, bar.Id, bar.HostPour, bar.Mark);
            Created++;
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
