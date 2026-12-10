using System;
using System.Collections.Generic;
using Autodesk.Revit.Attributes;
using Autodesk.Revit.UI;
using RcDetailer.Revit.Diagnostics;
using RcDetailer.Revit.UI;

namespace RcDetailer.Revit.Commands
{
    /// <summary>
    /// Reports a problem that did not raise an error (wrong bars, a missing view): asks for one
    /// line, runs the engine on the current model so the report carries the model and the engine's
    /// log, then opens a prefilled GitHub issue and the folder with the report file.
    /// </summary>
    [Transaction(TransactionMode.ReadOnly)]
    public sealed class ReportIssueCommand : RcdCommand
    {
        protected override string Name => "Report issue";

        private protected override Result Run(CommandContext ctx)
        {
            var answer = Prompt.Show("Report a problem", ("What went wrong?", ""));
            if (answer == null) return Result.Cancelled;
            var summary = answer[0].Length > 0 ? answer[0] : "Problem report";
            ctx.Log.Info($"Reported: {summary}");

            if (ctx.App.ActiveUIDocument != null)
            {
                try
                {
                    var warnings = new List<string>();
                    var model = ModelBuilder.Build(ctx.Doc, warnings);
                    foreach (var w in warnings) ctx.Log.Warning(w);
                    var result = ctx.Engine.Run(model);
                    ctx.Log.Info($"Engine run for the report: {result.Bars.Count} bars, {result.Issues.Count} issues");
                }
                catch (Exception ex)
                {
                    ctx.Log.Error(ex);  // the report is about this, so keep going
                }
            }
            ReportDialog.Report(ctx, new ReportContext(Name, summary, null, ctx.Describe()));
            return Result.Succeeded;
        }
    }

    /// <summary>Opens %LOCALAPPDATA%\RcDetailer\logs.</summary>
    [Transaction(TransactionMode.ReadOnly)]
    public sealed class OpenLogsCommand : RcdCommand
    {
        protected override string Name => "Open logs";

        private protected override Result Run(CommandContext ctx)
        {
            ReportDialog.OpenLogFolder();
            return Result.Succeeded;
        }
    }
}
