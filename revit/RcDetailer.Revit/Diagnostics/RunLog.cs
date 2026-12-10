using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using RcDetailer.Revit.Exchange;

namespace RcDetailer.Revit.Diagnostics
{
    /// <summary>
    /// The log of one command run. Each line goes to today's file in <see cref="Folder"/>
    /// (rcd-yyyy-MM-dd.log, kept <see cref="KeepDays"/> days) and is kept in memory for an issue
    /// report. Lines carry a short run id so one run can be picked out of the day's file.
    /// Logging never throws: if the file cannot be written the log stays in memory.
    /// </summary>
    internal sealed class RunLog : IDisposable
    {
        public const int KeepDays = 30;

        public static string Root =>
            Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "RcDetailer");

        public static string Folder => Path.Combine(Root, "logs");

        private readonly List<string> _lines = new();
        private StreamWriter? _file;

        /// <param name="command">The command being run, on every line.</param>
        /// <param name="folder">Where the day's log files are; default <see cref="Folder"/>.</param>
        public RunLog(string command, string? folder = null)
        {
            Command = command;
            RunId = Guid.NewGuid().ToString("N")[..6];
            var dir = folder ?? Folder;
            FilePath = Path.Combine(dir, $"rcd-{DateTime.Now:yyyy-MM-dd}.log");
            try
            {
                Directory.CreateDirectory(dir);
                Prune(dir);
                _file = new StreamWriter(new FileStream(FilePath, FileMode.Append, FileAccess.Write, FileShare.ReadWrite))
                {
                    AutoFlush = true,
                };
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
            {
                _file = null;
                Write("WARNING", $"Log file not written ({ex.Message}); this run is logged in memory only.");
            }
        }

        public string Command { get; }
        public string RunId { get; }
        public string FilePath { get; }

        /// <summary>This run's lines, as written to the file.</summary>
        public IReadOnlyList<string> Lines => _lines;

        public int Warnings { get; private set; }
        public int Errors { get; private set; }

        /// <summary>The last model sent to the engine (rcd.model/1), for an issue report.</summary>
        public string? LastModelJson { get; set; }

        public void Info(string message) => Write("INFO", message);

        public void Warning(string message)
        {
            Warnings++;
            Write("WARNING", message);
        }

        public void Warning(IEnumerable<string> messages)
        {
            foreach (var m in messages) Warning(m);
        }

        public void Error(string message)
        {
            Errors++;
            Write("ERROR", message);
        }

        public void Error(Exception ex)
        {
            Errors++;
            Write("ERROR", ex.ToString());
        }

        /// <summary>Copies the engine's log of a run (rcd.log/1) into this log, debug records included.</summary>
        public void Engine(LogDto log)
        {
            foreach (var r in log.Records)
            {
                var ms = r.Ms is double t ? string.Create(CultureInfo.InvariantCulture, $" ({t:0.0} ms)") : "";
                var text = $"engine {r.Stage}: {r.Message}{ms}";
                if (r.Level == "ERROR") Errors++;
                else if (r.Level == "WARNING") Warnings++;
                Write(r.Level, text);
            }
        }

        /// <summary>The last <paramref name="count"/> lines of today's file (every run, not only this one).</summary>
        public IReadOnlyList<string> RecentFileLines(int count)
        {
            try
            {
                using var stream = new FileStream(FilePath, FileMode.Open, FileAccess.Read, FileShare.ReadWrite);
                using var reader = new StreamReader(stream);
                var all = new List<string>();
                while (reader.ReadLine() is string line) all.Add(line);
                return all.Skip(Math.Max(0, all.Count - count)).ToList();
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
            {
                return _lines;
            }
        }

        public void Dispose()
        {
            _file?.Dispose();
            _file = null;
        }

        private void Write(string level, string message)
        {
            var line = string.Create(CultureInfo.InvariantCulture,
                $"{DateTime.Now:yyyy-MM-dd HH:mm:ss.fff} [{RunId}] {level,-7} {Command}: {message}");
            _lines.Add(line);
            try
            {
                _file?.WriteLine(line);
            }
            catch (Exception ex) when (ex is IOException or ObjectDisposedException)
            {
                _file = null;  // keep going in memory
            }
        }

        private static void Prune(string dir)
        {
            var cutoff = DateTime.Now.AddDays(-KeepDays);
            foreach (var old in Directory.EnumerateFiles(dir, "rcd-*.log"))
            {
                try
                {
                    if (File.GetLastWriteTime(old) < cutoff) File.Delete(old);
                }
                catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
                {
                    // in use or read-only: try again next time
                }
            }
        }
    }
}
