using System;
using System.Text.Json.Nodes;
using Autodesk.Revit.Attributes;
using Autodesk.Revit.DB;
using Autodesk.Revit.UI;
using RcDetailer.Revit.Exchange;
using RcDetailer.Revit.RevitIO;
using RcDetailer.Revit.UI;

namespace RcDetailer.Revit.Commands
{
    /// <summary>Edits the company-standard switches stored with the pour recipe.</summary>
    [Transaction(TransactionMode.Manual)]
    public sealed class StandardCommand : RcdCommand
    {
        protected override string Name => "Standard";

        private protected override Result Run(CommandContext ctx)
        {
            var doc = ctx.Doc;
            var stored = ProjectStore.LoadModelJson(doc);
            var model = (stored == null ? null : Json.ReadModel(stored)) ?? new ModelDto();
            model.Standard ??= new JsonObject();

            using var form = new StandardForm(model.Standard);
            if (form.ShowDialog() != System.Windows.Forms.DialogResult.OK) return Result.Cancelled;
            var problems = form.ApplyTo(model.Standard);

            using var tx = new Transaction(doc, "RC Detailer: standard");
            tx.Start();
            ProjectStore.SaveModelJson(doc, Json.Write(model));
            tx.Commit();
            if (problems.Count > 0) ctx.ShowResult(string.Join("\n", problems));
            return Result.Succeeded;
        }
    }
}
