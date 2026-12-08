using System;
using System.Collections.Generic;
using System.IO;
using Autodesk.Revit.Attributes;
using Autodesk.Revit.DB;
using Autodesk.Revit.UI;
using RcDetailer.Revit.Exchange;
using RcDetailer.Revit.RevitIO;

namespace RcDetailer.Revit.Commands
{
    /// <summary>
    /// Writes the current model (Revit geometry + stored recipe) as rcd.model/1 JSON,
    /// so it can be run or edited outside Revit (e.g. with the rcd CLI).
    /// </summary>
    [Transaction(TransactionMode.ReadOnly)]
    public sealed class ExportModelCommand : IExternalCommand
    {
        public Result Execute(ExternalCommandData data, ref string message, ElementSet elements)
        {
            var doc = data.Application.ActiveUIDocument.Document;
            var dialog = new FileSaveDialog("RC Detailer model (*.json)|*.json") { InitialFileName = "rcd-model.json" };
            if (dialog.Show() != ItemSelectionDialogResult.Confirmed) return Result.Cancelled;

            var path = ModelPathUtils.ConvertModelPathToUserVisiblePath(dialog.GetSelectedModelPath());
            var warnings = new List<string>();
            File.WriteAllText(path, Json.Write(ModelBuilder.Build(doc, warnings)));
            TaskDialog.Show("RC Detailer", $"Wrote {path}\n{string.Join("\n", warnings)}");
            return Result.Succeeded;
        }
    }

    /// <summary>
    /// Loads the pour recipe + standard from an rcd.model/1 JSON file and stores it in the project.
    /// Stop-gap until the pour editor UI exists.
    /// </summary>
    [Transaction(TransactionMode.Manual)]
    public sealed class LoadPoursCommand : IExternalCommand
    {
        public Result Execute(ExternalCommandData data, ref string message, ElementSet elements)
        {
            var doc = data.Application.ActiveUIDocument.Document;
            var dialog = new FileOpenDialog("RC Detailer model (*.json)|*.json");
            if (dialog.Show() != ItemSelectionDialogResult.Confirmed) return Result.Cancelled;
            try
            {
                var path = ModelPathUtils.ConvertModelPathToUserVisiblePath(dialog.GetSelectedModelPath());
                var model = Json.ReadModel(File.ReadAllText(path))
                            ?? throw new InvalidDataException("Empty model file");
                if (model.Schema != "rcd.model/1") throw new InvalidDataException($"Unexpected schema {model.Schema}");
                model.Elements.Clear();  // geometry always comes live from Revit
                model.Columns.Clear();
                model.Beams.Clear();
                model.Slabs.Clear();
                model.Walls.Clear();
                model.CastIns.Clear();

                using var tx = new Transaction(doc, "RC Detailer: store pours");
                tx.Start();
                ProjectStore.SaveModelJson(doc, Json.Write(model));
                tx.Commit();
                TaskDialog.Show("RC Detailer", $"Stored {model.PourRecipe.Count} pour operations.");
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
