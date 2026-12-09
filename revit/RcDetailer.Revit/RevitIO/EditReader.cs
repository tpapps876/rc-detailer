using System;
using System.Collections.Generic;
using System.Linq;
using Autodesk.Revit.DB;
using Autodesk.Revit.DB.Structure;
using RcDetailer.Revit.Exchange;

namespace RcDetailer.Revit.RevitIO
{
    /// <summary>
    /// Revit → engine: the engineer's edits to our rebar, as bar overrides (docs/exchange-format.md).
    /// Only rebar whose stored signature equals the bar's signature in this run is compared, so a
    /// difference is the engineer's, not the engine's:
    ///  * centreline uniformly shifted by more than 1 mm → move (the shift);
    ///  * bar type of another nominal size → diameter;
    ///  * a bar written last run whose rebar is gone → remove.
    /// A reshaped rebar (points moved unequally) cannot be replayed: it is reported and the engine's
    /// bar replaces it. No detailing logic here: the engine applies the overrides.
    /// </summary>
    internal sealed class EditReader
    {
        private const double MoveTolerance = 1.0;  // mm

        private readonly Document _doc;

        public List<string> Warnings { get; } = new();

        public EditReader(Document doc) => _doc = doc;

        public List<BarOverrideDto> Read(ResultDto result)
        {
            var found = new List<BarOverrideDto>();
            var rebarOf = new Dictionary<string, Rebar>();
            foreach (var r in new FilteredElementCollector(_doc).OfClass(typeof(Rebar)).Cast<Rebar>())
                if (ProjectStore.BarIdOf(r) is { } id) rebarOf[id] = r;

            var written = ProjectStore.LoadWrittenBarIds(_doc);
            var note = $"Revit edit {DateTime.Now:yyyy-MM-dd}";
            foreach (var bar in result.Bars)
            {
                if (!rebarOf.TryGetValue(bar.Id, out var rebar))
                {
                    if (written.Contains(bar.Id)) found.Add(new BarOverrideDto { Bar = bar.Id, Edit = "remove", Note = note });
                    continue;
                }
                if (ProjectStore.SignatureOf(rebar) != bar.Signature) continue;  // the engine changed it: not an edit

                var dia = DiameterOf(rebar);
                if (dia.HasValue && dia.Value != bar.Dia)
                    found.Add(new BarOverrideDto { Bar = bar.Id, Edit = "diameter", Dia = dia.Value, Note = note });

                var shift = Shift(rebar, bar);
                if (shift == null)
                    Warnings.Add($"Rebar {bar.Mark} ({bar.Id}) was reshaped in Revit: only moves and sizes are kept; it will be redetailed.");
                else if (Length(shift) > MoveTolerance)
                    found.Add(new BarOverrideDto { Bar = bar.Id, Edit = "move", Offset = shift, Note = note });
            }
            return found;
        }

        private int? DiameterOf(Rebar rebar) =>
            _doc.GetElement(rebar.GetTypeId()) is RebarBarType t ? (int)Math.Round(Units.ToMm(t.BarNominalDiameter)) : null;

        /// <summary>The uniform shift of the rebar's centreline from the bar's path (mm); null if the
        /// corner points do not all move by the same amount (or their number differs).</summary>
        private static double[]? Shift(Rebar rebar, BarDto bar)
        {
            var curves = rebar.GetCenterlineCurves(false, true, true, MultiplanarOption.IncludeOnlyPlanarCurves, 0);
            var points = new List<double[]>();
            foreach (var c in curves)
            {
                if (points.Count == 0) points.Add(Units.ToMm(c.GetEndPoint(0)));
                points.Add(Units.ToMm(c.GetEndPoint(1)));
            }
            if (points.Count != bar.Path.Count || points.Count == 0) return null;
            var d = Minus(points[0], bar.Path[0]);
            for (var i = 1; i < points.Count; i++)
                if (Length(Minus(Minus(points[i], bar.Path[i]), d)) > MoveTolerance) return null;
            return d.Select(v => Math.Round(v, 1)).ToArray();
        }

        private static double[] Minus(double[] a, double[] b) => new[] { a[0] - b[0], a[1] - b[1], a[2] - b[2] };

        private static double Length(double[] v) => Math.Sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    }
}
