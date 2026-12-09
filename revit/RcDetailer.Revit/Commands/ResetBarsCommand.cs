using System;
using System.Linq;
using Autodesk.Revit.Attributes;
using Autodesk.Revit.DB;
using Autodesk.Revit.UI;
using RcDetailer.Revit.Exchange;
using RcDetailer.Revit.RevitIO;

namespace RcDetailer.Revit.Commands
{
    /// <summary>
    /// Undoes the engineer's kept edits (bar overrides): of the selected rebar, or, with nothing
    /// selected, every one (removed bars come back). The next Detail run details them afresh.
    /// </summary>
    [Transaction(TransactionMode.Manual)]
    public sealed class ResetBarsCommand : IExternalCommand
    {
        public Result Execute(ExternalCommandData data, ref string message, ElementSet elements)
        {
            var uidoc = data.Application.ActiveUIDocument;
            var doc = uidoc.Document;
            try
            {
                var stored = ProjectStore.LoadModelJson(doc);
                var model = (stored == null ? null : Json.ReadModel(stored)) ?? new ModelDto();
                if (model.BarOverrides.Count == 0)
                {
                    TaskDialog.Show("RC Detailer", "No bar edits are kept in this project.");
                    return Result.Cancelled;
                }

                var ids = uidoc.Selection.GetElementIds().Select(id => doc.GetElement(id))
                    .Select(e => e == null ? null : ProjectStore.BarIdOf(e)).OfType<string>().ToHashSet();
                if (ids.Count == 0)
                {
                    var all = TaskDialog.Show("RC Detailer",
                        $"No RC Detailer rebar selected. Reset all {model.BarOverrides.Count} kept bar edits?",
                        TaskDialogCommonButtons.Yes | TaskDialogCommonButtons.No);
                    if (all != TaskDialogResult.Yes) return Result.Cancelled;
                    ids = model.BarOverrides.Select(o => o.Bar).ToHashSet();
                }

                var cleared = BarOverrides.Clear(model.BarOverrides, ids);
                using (var tx = new Transaction(doc, "RC Detailer: reset bars"))
                {
                    tx.Start();
                    ProjectStore.SaveModelJson(doc, Json.Write(model));
                    tx.Commit();
                }
                TaskDialog.Show("RC Detailer", $"{cleared} bar edit(s) reset. Run Detail to redetail those bars.");
                return Result.Succeeded;
            }
            catch (Exception ex)
            {
                message = ex.Message;
                return Result.Failed;
            }
        }
    }
}
