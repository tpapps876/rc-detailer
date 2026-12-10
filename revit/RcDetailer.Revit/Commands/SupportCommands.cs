using System;
using System.Collections.Generic;
using Autodesk.Revit.Attributes;
using Autodesk.Revit.UI;
using RcDetailer.Revit.Diagnostics;
using RcDetailer.Revit.UI;
using RcDetailer.Revit.UI.Help;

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

    /// <summary>Opens the help panel at its home page.</summary>
    [Transaction(TransactionMode.ReadOnly)]
    public sealed class HelpCommand : RcdCommand
    {
        protected override string Name => "Help";

        private protected override Result Run(CommandContext ctx)
        {
            var panel = HelpPanel.Current
                        ?? throw new InvalidOperationException("The help panel did not load when Revit started. See the Startup entry in the log.");
            panel.Show(ctx.App, Name);
            return Result.Succeeded;
        }
    }
}
