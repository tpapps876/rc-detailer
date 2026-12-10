using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Text.Json.Nodes;
using Autodesk.Revit.Attributes;
using Autodesk.Revit.DB;
using Autodesk.Revit.UI;
using RcDetailer.Revit.Exchange;
using RcDetailer.Revit.RevitIO;

namespace RcDetailer.Revit.Commands
{
    /// <summary>Revit → engine → Revit: export concrete, run detailing, read back the engineer's edits to
    /// our rebar as bar overrides (and run again with them), then create / update rebar.</summary>
    [Transaction(TransactionMode.Manual)]
    public sealed class DetailCommand : RcdCommand
    {
        protected override string Name => "Detail rebar";

        private protected override Result Run(CommandContext ctx)
        {
            var uidoc = ctx.UiDoc;
            var doc = uidoc.Document;
            var warnings = new List<string>();
            var model = ModelBuilder.Build(doc, warnings);
            var result = ctx.Engine.Run(model);

            // Edits made in Revit since the last run: keep them (the engine replays them every run).
            var edits = new EditReader(doc);
            var found = edits.Read(result);
            warnings.AddRange(edits.Warnings);
            if (found.Count > 0)
            {
                BarOverrides.Merge(model.BarOverrides, found);
                result = ctx.Engine.Run(model);
            }

            var writer = new RebarWriter(doc);
            var clashes = new ClashHighlighter(doc);
            using (var tx = new Transaction(doc, "RC Detailer: create rebar"))
            {
                tx.Start();
                writer.Write(result);
                clashes.Write(result);
                SaveRunState(doc, result, model.BarOverrides);
                tx.Commit();
            }
            if (clashes.Flagged.Count > 0) uidoc.Selection.SetElementIds(clashes.Flagged);
            ctx.Log.Info($"Rebar: {writer.Created} new, {writer.Replaced} changed, {writer.Kept} kept, {writer.Deleted} removed");
            ctx.Log.Warning(warnings);
            ctx.Log.Warning(writer.Failures.Select(f => $"Rebar not created: {f}"));

            var summary = Summary(result, writer, warnings);
            if (found.Count > 0)
                summary += $"Kept {found.Count} edit(s) made in Revit as bar overrides " +
                           $"({string.Join(", ", found.Select(f => $"{f.Bar} {f.Edit}"))}). 'Reset bars' undoes them.\n";
            if (clashes.Flagged.Count > 0)
                summary += $"{clashes.Flagged.Count} rebar in clash/cover findings: selected, and shown in the 'RCD Clashes' 3D view (red new, orange still open).\n";
            summary += $"Findings: {Count(result, "new")} new, {Count(result, "active")} still open, {Count(result, "resolved")} resolved since the last run.";
            ctx.ShowResult(summary);
            return Result.Succeeded;
        }

        private static int Count(ResultDto result, string status) => result.Issues.Count(i => i.Status == status);

        /// <summary>Stores with the recipe what the next run compares against: this run's open finding keys
        /// (to mark new / resolved), the bar overrides, and the bar ids written as rebar.</summary>
        private static void SaveRunState(Document doc, ResultDto result, List<BarOverrideDto> overrides)
        {
            ProjectStore.SaveWrittenBarIds(doc, result.Bars.Select(b => b.Id));
            var stored = ProjectStore.LoadModelJson(doc);
            if (stored == null && result.OpenFindingKeys.Count == 0 && overrides.Count == 0) return;  // nothing to remember
            var model = (stored == null ? null : Json.ReadModel(stored)) ?? new ModelDto();
            model.BarOverrides = overrides;
            model.ClashRules ??= new JsonObject();
            var keys = new JsonArray();
            foreach (var k in result.OpenFindingKeys) keys.Add(k);
            model.ClashRules["previousKeys"] = keys;
            ProjectStore.SaveModelJson(doc, Json.Write(model));
        }

        private static string Summary(ResultDto result, RebarWriter writer, List<string> warnings)
        {
            var sb = new StringBuilder();
            sb.AppendLine($"Rebar: {writer.Created} new, {writer.Replaced} changed, {writer.Kept} unchanged (kept), " +
                          $"{writer.Deleted} removed; {writer.OnParts} hosted on parts");
            foreach (var p in result.Pours)
                sb.AppendLine($"  {p.Sequence}. {p.Name}: {result.Bars.Count(b => b.HostPour == p.Id)} bars, " +
                              $"{result.CastIns.Count(c => c.Pour == p.Id)} cast-ins");
            var systems = Systems.Describe(result.Systems);
            if (systems.Count > 0) sb.AppendLine("Construction systems:");
            foreach (var line in systems) sb.AppendLine($"  {line}");
            foreach (var i in result.Issues.Where(i => i.Severity != "INFO"))
                sb.AppendLine($"[{i.Severity}] {i.Member}: {i.Message}");
            foreach (var w in warnings) sb.AppendLine($"[WARNING] {w}");
            foreach (var f in writer.Failures.Take(20)) sb.AppendLine($"[FAILED] {f}");
            return sb.ToString();
        }
    }

    /// <summary>Combines live Revit geometry with the stored pour recipe and standard.</summary>
    internal static class ModelBuilder
    {
        public static ModelDto Build(Document doc, List<string> warnings)
        {
            var model = ConcreteExporter.Export(doc, warnings);
            var stored = ProjectStore.LoadModelJson(doc);
            if (stored == null)
            {
                warnings.Add("No pour recipe stored: every element is its own pour. Use Pours > Propose (or Load pours) to set one.");
                return model;
            }
            var saved = Json.ReadModel(stored);
            if (saved != null)
            {
                model.PourRecipe = saved.PourRecipe;
                model.Standard = saved.Standard;
                model.DetailGroups = saved.DetailGroups;
                // User decisions that are not in the Revit geometry: junction and bar overrides, drawing styles.
                model.Junctions = saved.Junctions;
                model.BarOverrides = saved.BarOverrides;
                model.Presentation = saved.Presentation;
                model.ClashRules = saved.ClashRules;
                model.Drawings = saved.Drawings;
            }
            return model;
        }
    }
}
