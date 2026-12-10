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
    public sealed class ExportModelCommand : RcdCommand
    {
        protected override string Name => "Export model";

        private protected override Result Run(CommandContext ctx)
        {
            var doc = ctx.Doc;
            var dialog = new FileSaveDialog("RC Detailer model (*.json)|*.json") { InitialFileName = "rcd-model.json" };
            if (dialog.Show() != ItemSelectionDialogResult.Confirmed) return Result.Cancelled;

            var path = ModelPathUtils.ConvertModelPathToUserVisiblePath(dialog.GetSelectedModelPath());
            var warnings = new List<string>();
            File.WriteAllText(path, Json.Write(ModelBuilder.Build(doc, warnings)));
            ctx.ShowResult($"Wrote {path}\n{string.Join("\n", warnings)}");
            return Result.Succeeded;
        }
    }

    /// <summary>
    /// Loads the pour recipe + standard from an rcd.model/1 JSON file and stores it in the project.
    /// For recipes written outside Revit; the Pours button edits them in place.
    /// </summary>
    [Transaction(TransactionMode.Manual)]
    public sealed class LoadPoursCommand : RcdCommand
    {
        protected override string Name => "Load pours";

        private protected override Result Run(CommandContext ctx)
        {
            var doc = ctx.Doc;
            var dialog = new FileOpenDialog("RC Detailer model (*.json)|*.json");
            if (dialog.Show() != ItemSelectionDialogResult.Confirmed) return Result.Cancelled;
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
            ctx.ShowResult($"Stored {model.PourRecipe.Count} pour operations.");
            return Result.Succeeded;
        }
    }

    /// <summary>
    /// Creates or updates sheets and section views from the engine's drawing set (stored with the
    /// pour recipe, or the default: a sheet per pour plus elevations), styled per sheet/view.
    /// Run 'Detail rebar' first: views show the rebar it made.
    /// </summary>
    [Transaction(TransactionMode.Manual)]
    public sealed class MakeSheetsCommand : RcdCommand
    {
        protected override string Name => "Make sheets";

        private protected override Result Run(CommandContext ctx)
        {
            var doc = ctx.Doc;
            var warnings = new List<string>();
            var model = ModelBuilder.Build(doc, warnings);
            var result = ctx.Engine.Run(model);
            var writer = new SheetWriter(doc);
            using (var tx = new Transaction(doc, "RC Detailer: sheets"))
            {
                tx.Start();
                writer.Write(result);
                tx.Commit();
            }
            warnings.AddRange(writer.Warnings);
            ctx.Log.Warning(warnings);
            ctx.ShowResult(
                $"Sheets: {result.Drawings.Sheets.Count} ({writer.SheetsCreated} new), views created: {writer.ViewsCreated}\n" +
                string.Join("\n", warnings));
            return Result.Succeeded;
        }
    }
}

namespace RcDetailer.Revit.Commands
{
    /// <summary>
    /// Divides walls and floors into parts along the pour joints, so rebar can be hosted per
    /// pour. Run before Detail rebar (dividing deletes rebar in the divided parts).
    /// </summary>
    [Transaction(TransactionMode.Manual)]
    public sealed class MakePartsCommand : RcdCommand
    {
        protected override string Name => "Make parts";

        private protected override Result Run(CommandContext ctx)
        {
            var doc = ctx.Doc;
            var warnings = new List<string>();
            var result = ctx.Engine.Run(ModelBuilder.Build(doc, warnings));
            var writer = new PartsWriter(doc);
            using (var tx = new Transaction(doc, "RC Detailer: make parts"))
            {
                tx.Start();
                writer.Write(result);
                tx.Commit();
            }
            var lines = new List<string>
            {
                $"Divided into parts per pour: {writer.Divided}; up to date: {writer.UpToDate}; parts removed: {writer.Removed}",
            };
            lines.AddRange(writer.Notes);
            lines.AddRange(warnings);
            ctx.Log.Warning(warnings);
            ctx.ShowResult(string.Join("\n", lines));
            return Result.Succeeded;
        }
    }
}
