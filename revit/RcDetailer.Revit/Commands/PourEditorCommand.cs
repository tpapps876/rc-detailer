using System;
using System.Collections.Generic;
using System.Linq;
using System.Text.Json.Nodes;
using Autodesk.Revit.Attributes;
using Autodesk.Revit.DB;
using Autodesk.Revit.UI;
using Autodesk.Revit.UI.Selection;
using RcDetailer.Revit.Exchange;
using RcDetailer.Revit.RevitIO;
using RcDetailer.Revit.UI;

namespace RcDetailer.Revit.Commands
{
    /// <summary>
    /// Edits the stored pour recipe in the pour editor. Every change is previewed by running the
    /// engine on the live model; Propose asks the engine for a whole recipe (with the stored
    /// standard's kicker height and wall lift); "Combine picked" closes the form, lets the user pick elements in
    /// Revit and reopens it. Save stores the recipe; nothing else in the model changes.
    /// </summary>
    [Transaction(TransactionMode.Manual)]
    public sealed class PourEditorCommand : RcdCommand
    {
        protected override string Name => "Pours";

        private protected override Result Run(CommandContext ctx)
        {
            var uidoc = ctx.UiDoc;
            var doc = uidoc.Document;
            var stored = ProjectStore.LoadModelJson(doc);
            var saved = (stored == null ? null : Json.ReadModel(stored)) ?? new ModelDto();
            var recipe = (JsonArray)saved.PourRecipe.DeepClone();
            var live = ModelBuilder.Build(doc, new List<string>());

            (List<PourDto>, string?) Preview(JsonArray steps)
            {
                try
                {
                    live.PourRecipe = (JsonArray)steps.DeepClone();
                    return (ctx.Engine.Run(live).Pours, null);
                }
                catch (Exception ex)
                {
                    ctx.Log.Warning($"Pour preview failed: {ex.Message}");
                    return (new List<PourDto>(), ex.Message);
                }
            }

            (JsonArray?, string?) Propose()
            {
                try
                {
                    return (ctx.Engine.ProposePours(live), null);
                }
                catch (Exception ex)
                {
                    ctx.Log.Warning($"Pour proposal failed: {ex.Message}");
                    return (null, ex.Message);
                }
            }

            while (true)
            {
                using var form = new PourEditorForm(recipe, Preview, Propose);
                var answer = form.ShowDialog();
                if (answer == System.Windows.Forms.DialogResult.OK) break;
                if (answer != System.Windows.Forms.DialogResult.Retry) return Result.Cancelled;
                CombinePicked(uidoc, form);
            }

            saved.PourRecipe = recipe;
            using var tx = new Transaction(doc, "RC Detailer: pours");
            tx.Start();
            ProjectStore.SaveModelJson(doc, Json.Write(saved));
            tx.Commit();
            return Result.Succeeded;
        }

        /// <summary>Adds a combine step for the pours holding the picked elements (cancel adds nothing).</summary>
        private static void CombinePicked(UIDocument uidoc, PourEditorForm form)
        {
            IList<Reference> picked;
            picked = uidoc.Selection.PickObjects(ObjectType.Element, "Pick the elements to cast together, then Finish");
            var ids = picked.Select(r => uidoc.Document.GetElement(r)?.UniqueId).OfType<string>();
            var pours = form.PoursOf(ids);
            if (pours.Count < 2)
            {
                TaskDialog.Show("RC Detailer", "The picked elements are in fewer than two pours: nothing to combine.");
                return;
            }
            var v = Prompt.Show("Combine picked pours", ("New pour id", string.Join("+", pours)));
            if (v == null || v[0].Length == 0) return;
            form.Recipe.Add(PourRecipe.Combine(pours, v[0]));
        }
    }
}
