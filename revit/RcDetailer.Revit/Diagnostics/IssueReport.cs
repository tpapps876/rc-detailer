using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Text;

namespace RcDetailer.Revit.Diagnostics
{
    /// <summary>What a report is about: the command, what went wrong, and where it ran.</summary>
    /// <param name="Summary">One line: the error message, or the user's description.</param>
    /// <param name="Details">The exception with its stack trace, if any.</param>
    /// <param name="Environment">Revit version and build, add-in and engine versions, model title.</param>
    internal sealed record ReportContext(string Command, string Summary, string? Details, string Environment);

    /// <summary>
    /// Turns a problem into a GitHub issue with as little effort as possible, without any
    /// credentials in the add-in: writes a report bundle (zip: report, this run's log, today's log,
    /// the model sent to the engine) and builds a prefilled new-issue link. The user reviews the
    /// issue in the browser, drags the zip in and submits. Revit-free, so it stays testable.
    /// </summary>
    internal static class IssueReport
    {
        public const string Repository = "tpapps876/rc-detailer";
        public const string Label = "revit-report";

        /// <summary>GitHub rejects longer new-issue URLs; keep well under its 8 KB limit.</summary>
        public const int MaxUrlLength = 7000;

        public static string Folder => Path.Combine(RunLog.Root, "reports");

        /// <summary>Writes the report bundle into <paramref name="folder"/> (normally <see cref="Folder"/>)
        /// and returns its path.</summary>
        public static string WriteBundle(ReportContext report, RunLog log, string folder)
        {
            Directory.CreateDirectory(folder);
            var path = Path.Combine(folder, $"rcd-report-{DateTime.Now:yyyyMMdd-HHmmss}-{log.RunId}.zip");
            using var zip = ZipFile.Open(path, ZipArchiveMode.Create);
            Add(zip, "report.txt", ReportText(report, log));
            Add(zip, "run.log", string.Join(Environment.NewLine, log.Lines));
            Add(zip, "today.log", string.Join(Environment.NewLine, log.RecentFileLines(5000)));
            if (log.LastModelJson != null) Add(zip, "model.json", log.LastModelJson);
            return path;
        }

        /// <summary>The new-issue page, title and body filled in, the body cut to fit the URL limit.</summary>
        public static Uri NewIssueUri(ReportContext report, IReadOnlyList<string> logLines, string bundleName)
        {
            var title = $"[{report.Command}] {FirstLine(report.Summary, 120)}";
            string Url(int keep)
            {
                var body = IssueBody(report, logLines.Skip(logLines.Count - keep).ToList(), bundleName);
                return $"https://github.com/{Repository}/issues/new?labels={Label}" +
                       $"&title={Uri.EscapeDataString(title)}&body={Uri.EscapeDataString(body)}";
            }

            var lines = Math.Min(logLines.Count, 60);
            var url = Url(lines);
            while (url.Length > MaxUrlLength && lines > 0)
            {
                lines = Math.Max(0, lines - 10);
                url = Url(lines);
            }
            return new Uri(url);  // with no log lines it fits: the summary is cut to one short line
        }

        public static string IssueBody(ReportContext report, IReadOnlyList<string> logLines, string bundleName)
        {
            var sb = new StringBuilder();
            sb.AppendLine($"**What happened:** {FirstLine(report.Summary, 500)}");
            sb.AppendLine();
            sb.AppendLine($"**Command:** {report.Command}  ");
            sb.AppendLine($"**Environment:** {report.Environment}");
            sb.AppendLine();
            sb.AppendLine($"**Report file:** drag `{bundleName}` (in the folder that just opened) into this box. " +
                          "It has the full log and the model sent to the engine.");
            sb.AppendLine();
            sb.AppendLine("**What I was doing / what I expected:**");
            sb.AppendLine();
            sb.AppendLine();
            if (logLines.Count > 0)
            {
                sb.AppendLine($"<details><summary>Log (last {logLines.Count} lines of this run)</summary>");
                sb.AppendLine();
                sb.AppendLine("```text");
                foreach (var l in logLines) sb.AppendLine(FirstLine(l, 300));
                sb.AppendLine("```");
                sb.AppendLine("</details>");
            }
            return sb.ToString();
        }

        private static string ReportText(ReportContext report, RunLog log)
        {
            var sb = new StringBuilder();
            sb.AppendLine($"Command:     {report.Command}");
            sb.AppendLine($"Run id:      {log.RunId}");
            sb.AppendLine($"Time:        {DateTime.Now:yyyy-MM-dd HH:mm:ss}");
            sb.AppendLine($"Environment: {report.Environment}");
            sb.AppendLine($"Summary:     {report.Summary}");
            sb.AppendLine($"Log:         {log.Errors} error(s), {log.Warnings} warning(s); file {log.FilePath}");
            if (report.Details != null)
            {
                sb.AppendLine();
                sb.AppendLine(report.Details);
            }
            return sb.ToString();
        }

        private static string FirstLine(string text, int max)
        {
            var line = text.Split('\n')[0].TrimEnd('\r');
            return line.Length <= max ? line : line[..(max - 3)] + "...";
        }

        private static void Add(ZipArchive zip, string name, string text)
        {
            var entry = zip.CreateEntry(name, CompressionLevel.Optimal);
            using var writer = new StreamWriter(entry.Open(), new UTF8Encoding(false));
            writer.Write(text);
        }
    }
}
