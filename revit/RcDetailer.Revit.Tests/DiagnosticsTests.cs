using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Linq;
using RcDetailer.Revit.Diagnostics;
using RcDetailer.Revit.Exchange;
using Xunit;

namespace RcDetailer.Revit.Tests
{
    public sealed class DiagnosticsTests : IDisposable
    {
        private readonly string _dir = Path.Combine(Path.GetTempPath(), "rcd-tests-" + Guid.NewGuid().ToString("N"));

        public void Dispose()
        {
            if (Directory.Exists(_dir)) Directory.Delete(_dir, true);
        }

        private static ReportContext Report(string summary = "Engine error") =>
            new("Detail rebar", summary, "System.Exception: boom\n   at X.Y()", "Revit 2025 (25.0.2), engine 0.3.0");

        [Fact]
        public void RunLog_writes_each_line_to_the_days_file_with_its_run_id()
        {
            using (var log = new RunLog("Detail rebar", _dir))
            {
                log.Info("Start");
                log.Warning("Wall W1: no RCD design parameters");
                Assert.Equal(2, log.Lines.Count);
                Assert.Contains($"[{log.RunId}] INFO    Detail rebar: Start", log.Lines[0]);
                Assert.Equal(1, log.Warnings);
                Assert.Equal(0, log.Errors);
            }
            var file = Directory.GetFiles(_dir, "rcd-*.log").Single();
            Assert.Equal($"rcd-{DateTime.Now:yyyy-MM-dd}.log", Path.GetFileName(file));
            Assert.Equal(2, File.ReadAllLines(file).Length);
        }

        [Fact]
        public void RunLog_copies_the_engine_log_and_counts_its_problems()
        {
            using var log = new RunLog("Make parts", _dir);
            log.Engine(new LogDto
            {
                Schema = "rcd.log/1",
                Records = new List<LogRecordDto>
                {
                    new() { Level = "INFO", Stage = "pours", Message = "done", Ms = 12.345 },
                    new() { Level = "ERROR", Stage = "detail column C1", Message = "failed", Ms = 0.25 },
                    new() { Level = "ERROR", Stage = "capi", Message = "bad recipe" },
                },
            });
            Assert.Equal(2, log.Errors);
            Assert.EndsWith("engine pours: done (12.3 ms)", log.Lines[0]);
            Assert.Contains("ERROR   Make parts: engine detail column C1: failed (0.3 ms)", log.Lines[1]);
            Assert.EndsWith("engine capi: bad recipe", log.Lines[2]);
        }

        [Fact]
        public void Older_log_files_are_pruned()
        {
            Directory.CreateDirectory(_dir);
            var old = Path.Combine(_dir, "rcd-2020-01-01.log");
            File.WriteAllText(old, "old");
            File.SetLastWriteTime(old, DateTime.Now.AddDays(-(RunLog.KeepDays + 1)));
            using var log = new RunLog("Detail rebar", _dir);
            Assert.False(File.Exists(old));
        }

        [Fact]
        public void Issue_link_is_prefilled_and_fits_GitHubs_URL_limit()
        {
            var lines = Enumerable.Range(0, 500).Select(i => $"line {i} " + new string('x', 200)).ToList();
            var uri = IssueReport.NewIssueUri(Report(), lines, "rcd-report-1.zip").OriginalString;
            Assert.StartsWith($"https://github.com/{IssueReport.Repository}/issues/new?labels={IssueReport.Label}&title=", uri);
            Assert.True(uri.Length <= IssueReport.MaxUrlLength, $"{uri.Length} chars");
            Assert.Contains(Uri.EscapeDataString("[Detail rebar] Engine error"), uri);
            Assert.Contains(Uri.EscapeDataString("line 499 "), uri);  // keeps the latest lines
            Assert.DoesNotContain(Uri.EscapeDataString("line 0 "), uri);
        }

        [Fact]
        public void Issue_body_names_the_report_file_and_keeps_one_line_of_summary()
        {
            var body = IssueReport.IssueBody(Report("Bad thing\nsecond line"), new[] { "a", "b" }, "rcd-report-1.zip");
            Assert.Contains("**What happened:** Bad thing\n", body.Replace("\r\n", "\n"));
            Assert.DoesNotContain("second line", body);
            Assert.Contains("`rcd-report-1.zip`", body);
            Assert.Contains("Revit 2025 (25.0.2), engine 0.3.0", body);
            Assert.Contains("last 2 lines", body);
        }

        [Fact]
        public void Report_bundle_holds_the_report_logs_and_model()
        {
            using var log = new RunLog("Detail rebar", Path.Combine(_dir, "logs"));
            log.Info("Start");
            log.LastModelJson = "{\"schema\":\"rcd.model/1\"}";
            var path = IssueReport.WriteBundle(Report(), log, Path.Combine(_dir, "reports"));
            using var zip = ZipFile.OpenRead(path);
            Assert.Equal(new[] { "model.json", "report.txt", "run.log", "today.log" },
                zip.Entries.Select(e => e.Name).OrderBy(n => n).ToArray());
            using var reader = new StreamReader(zip.GetEntry("report.txt")!.Open());
            var text = reader.ReadToEnd();
            Assert.Contains($"Run id:      {log.RunId}", text);
            Assert.Contains("System.Exception: boom", text);
        }
    }
}
