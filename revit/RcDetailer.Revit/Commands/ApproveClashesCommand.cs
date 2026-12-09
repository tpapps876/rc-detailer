using System;
using System.Collections.Generic;
using System.Linq;
using System.Text.Json.Nodes;
using Autodesk.Revit.Attributes;
using Autodesk.Revit.DB;
using Autodesk.Revit.UI;
using RcDetailer.Revit.Exchange;
using RcDetailer.Revit.Native;
using RcDetailer.Revit.RevitIO;

namespace RcDetailer.Revit.Commands
{
    /// <summary>
    /// Approves the clash / cover findings of the selected rebar (e.g. after Detail rebar selects
    /// them): their keys are added to clashRules.approved, stored with the pour recipe, so the
    /// engine reports them as approved instead of warning on later runs.
    /// </summary>
    [Transaction(TransactionMode.Manual)]
    public sealed class ApproveClashesCommand : IExternalCommand
    {
        public Result Execute(ExternalCommandData data, ref string message, ElementSet elements)
        {
            var uidoc = data.Application.ActiveUIDocument;
            var doc = uidoc.Document;
            try
            {
                var selected = new HashSet<string>(uidoc.Selection.GetElementIds()
                    .Select(id => ProjectStore.BarIdOf(doc.GetElement(id)))
                    .Where(id => id != null)
                    .Select(id => id!));
                if (selected.Count == 0)
                    throw new InvalidOperationException("Select RC Detailer rebar first (Detail rebar selects the clashing ones).");

                var warnings = new List<string>();
                var result = Json.ReadResult(RcdNative.Run(Json.Write(ModelBuilder.Build(doc, warnings))));
                var findings = result.Issues
                    .Where(i => i.Severity != "INFO" && i.Key != null && i.Bars.Any(selected.Contains))
                    .ToList();
                if (findings.Count == 0)
                {
                    TaskDialog.Show("RC Detailer", "The selected rebar has no open clash or cover findings.");
                    return Result.Succeeded;
                }

                var dialog = new TaskDialog("RC Detailer")
                {
                    MainInstruction = $"Approve {findings.Count} finding(s)?",
                    MainContent = string.Join("\n", findings.Select(f => $"{f.Member}: {f.Message}")),
                    CommonButtons = TaskDialogCommonButtons.Ok | TaskDialogCommonButtons.Cancel,
                };
                if (dialog.Show() != TaskDialogResult.Ok) return Result.Cancelled;

                var stored = ProjectStore.LoadModelJson(doc);
                var model = (stored == null ? null : Json.ReadModel(stored)) ?? new ModelDto();
                model.ClashRules ??= new JsonObject();
                if (model.ClashRules["approved"] is not JsonArray approved)
                {
                    approved = new JsonArray();
                    model.ClashRules["approved"] = approved;
                }
                var note = $"Approved in Revit by {data.Application.Application.Username}, {DateTime.Now:yyyy-MM-dd}";
                foreach (var key in findings.Select(f => f.Key!).Distinct())
                    approved.Add(new JsonObject { ["key"] = key, ["note"] = note });

                using var tx = new Transaction(doc, "RC Detailer: approve clashes");
                tx.Start();
                ProjectStore.SaveModelJson(doc, Json.Write(model));
                tx.Commit();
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
