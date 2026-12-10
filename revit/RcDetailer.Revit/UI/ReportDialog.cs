using System;
using System.Diagnostics;
using System.IO;
using Autodesk.Revit.UI;
using RcDetailer.Revit.Commands;
using RcDetailer.Revit.Diagnostics;

namespace RcDetailer.Revit.UI
{
    /// <summary>
    /// The add-in's result and failure dialogs. Each offers "Report this problem": a report
    /// bundle is written, its folder opened, and a prefilled GitHub issue opened in the browser.
    /// </summary>
    internal static class ReportDialog
    {
        public static void ShowFailure(CommandContext ctx, Exception ex)
        {
            var dialog = new TaskDialog("RC Detailer")
            {
                MainInstruction = $"{ctx.Command} failed",
                MainContent = ex.Message,
                ExpandedContent = ex.ToString(),
                FooterText = $"Logged to {ctx.Log.FilePath}",
                CommonButtons = TaskDialogCommonButtons.Close,
            };
            AddLinks(dialog);
            Handle(dialog.Show(), ctx, new ReportContext(ctx.Command, ex.Message, ex.ToString(), ctx.Describe()));
        }

        public static void ShowResult(CommandContext ctx, string text)
        {
            ctx.Log.Info($"Result:{System.Environment.NewLine}{text}");
            var dialog = new TaskDialog("RC Detailer")
            {
                MainContent = text,
                CommonButtons = TaskDialogCommonButtons.Close,
            };
            if (ctx.Log.Warnings + ctx.Log.Errors > 0)
                dialog.FooterText = $"{ctx.Log.Errors} error(s), {ctx.Log.Warnings} warning(s) logged to {ctx.Log.FilePath}";
            AddLinks(dialog);
            var summary = ctx.Log.Errors > 0 ? "Run finished with errors" : "Problem with a run";
            Handle(dialog.Show(), ctx, new ReportContext(ctx.Command, summary, text, ctx.Describe()));
        }

        /// <summary>Writes the bundle, opens its folder and the prefilled new-issue page.</summary>
        public static void Report(CommandContext ctx, ReportContext report)
        {
            var bundle = IssueReport.WriteBundle(report, ctx.Log, IssueReport.Folder);
            ctx.Log.Info($"Report written: {bundle}");
            var uri = IssueReport.NewIssueUri(report, ctx.Log.Lines, Path.GetFileName(bundle));
            Process.Start(new ProcessStartInfo("explorer.exe", $"/select,\"{bundle}\"") { UseShellExecute = true });
            Process.Start(new ProcessStartInfo(uri.OriginalString) { UseShellExecute = true });
        }

        public static void OpenLogFolder()
        {
            Directory.CreateDirectory(RunLog.Folder);
            Process.Start(new ProcessStartInfo(RunLog.Folder) { UseShellExecute = true });
        }

        private static void AddLinks(TaskDialog dialog)
        {
            dialog.AddCommandLink(TaskDialogCommandLinkId.CommandLink1, "Report this problem",
                "Opens a prefilled GitHub issue, and the folder with the report file to drag into it.");
            dialog.AddCommandLink(TaskDialogCommandLinkId.CommandLink2, "Open the log folder");
        }

        private static void Handle(TaskDialogResult choice, CommandContext ctx, ReportContext report)
        {
            if (choice == TaskDialogResult.CommandLink1) Report(ctx, report);
            else if (choice == TaskDialogResult.CommandLink2) OpenLogFolder();
        }
    }
}
