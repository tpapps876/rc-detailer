using System.Collections.Generic;
using System.Linq;
using Autodesk.Revit.DB;
using Autodesk.Revit.DB.Structure;
using RcDetailer.Revit.Exchange;

namespace RcDetailer.Revit.RevitIO
{
    /// <summary>
    /// Shows the engine's located findings (bar clashes, cover, bars outside concrete) in a 3D
    /// view "RCD Clashes": the bars involved drawn unobscured (red: new since the last run,
    /// orange: still open), the rest halftone, and a
    /// section box round the findings. The engine decides what is a finding; this only displays it.
    /// </summary>
    internal sealed class ClashHighlighter
    {
        private const string ViewName = "RCD Clashes";
        private static readonly Color Red = new(214, 39, 40);
        private static readonly Color Orange = new(255, 127, 14);
        private readonly Document _doc;

        public ClashHighlighter(Document doc) => _doc = doc;

        /// <summary>Rebar involved in a finding, after Write.</summary>
        public List<ElementId> Flagged { get; } = new();

        /// <summary>Call inside a transaction, after the rebar has been written.</summary>
        public void Write(ResultDto result)
        {
            var findings = result.Issues.Where(i => i.Severity != "INFO" && i.Bars.Count > 0).ToList();
            var flaggedBars = new HashSet<string>(findings.SelectMany(i => i.Bars));
            var newBars = new HashSet<string>(findings.Where(i => i.Status != "active").SelectMany(i => i.Bars));
            var rebar = new FilteredElementCollector(_doc).OfClass(typeof(Rebar)).Cast<Rebar>()
                .Select(r => (Rebar: r, BarId: ProjectStore.BarIdOf(r)))
                .Where(x => x.BarId != null)
                .ToList();

            var view = FindView() ?? CreateView();
            if (view == null) return;

            var red = new OverrideGraphicSettings().SetProjectionLineColor(Red).SetProjectionLineWeight(8);
            var orange = new OverrideGraphicSettings().SetProjectionLineColor(Orange).SetProjectionLineWeight(8);
            var halftone = new OverrideGraphicSettings().SetHalftone(true);
            foreach (var (r, barId) in rebar)
            {
                var flagged = flaggedBars.Contains(barId!);
                view.SetElementOverrides(r.Id, !flagged ? halftone : newBars.Contains(barId!) ? red : orange);
                r.SetUnobscuredInView(view, flagged);
                if (flagged) Flagged.Add(r.Id);
            }

            var points = findings.Where(i => i.At is { Length: 3 }).Select(i => Units.ToXyz(i.At!)).ToList();
            view.IsSectionBoxActive = points.Count > 0;
            if (points.Count > 0) view.SetSectionBox(BoxAround(points, Units.ToFeet(1000)));
        }

        private View3D? FindView() =>
            new FilteredElementCollector(_doc).OfClass(typeof(View3D)).Cast<View3D>()
                .FirstOrDefault(v => !v.IsTemplate && v.Name == ViewName);

        private View3D? CreateView()
        {
            var type = new FilteredElementCollector(_doc).OfClass(typeof(ViewFamilyType)).Cast<ViewFamilyType>()
                .FirstOrDefault(t => t.ViewFamily == ViewFamily.ThreeDimensional);
            if (type == null) return null;
            var view = View3D.CreateIsometric(_doc, type.Id);
            view.Name = ViewName;
            view.DetailLevel = ViewDetailLevel.Fine;
            return view;
        }

        private static BoundingBoxXYZ BoxAround(List<XYZ> points, double margin) => new()
        {
            Min = new XYZ(points.Min(p => p.X) - margin, points.Min(p => p.Y) - margin, points.Min(p => p.Z) - margin),
            Max = new XYZ(points.Max(p => p.X) + margin, points.Max(p => p.Y) + margin, points.Max(p => p.Z) + margin),
        };
    }
}
