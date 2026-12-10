using System;
using System.Reflection;
using Autodesk.Revit.DB;
using Autodesk.Revit.UI;
using RcDetailer.Revit.Diagnostics;
using RcDetailer.Revit.Native;
using RcDetailer.Revit.UI;
using RcDetailer.Revit.UI.Help;

namespace RcDetailer.Revit.Commands
{
    /// <summary>What a command works with: the Revit session, its run log and the engine.</summary>
    internal sealed class CommandContext
    {
        public CommandContext(string command, UIApplication app, RunLog log)
        {
            Command = command;
            App = app;
            Log = log;
            Engine = new Engine(log);
        }

        public string Command { get; }
        public UIApplication App { get; }
        public RunLog Log { get; }
        public Engine Engine { get; }

        public UIDocument UiDoc =>
            App.ActiveUIDocument ?? throw new InvalidOperationException("Open a Revit project first.");

        public Document Doc => UiDoc.Document;

        /// <summary>Revit, add-in and engine versions and the model: the first line of every run.</summary>
        public string Describe()
        {
            var app = App.Application;
            var addIn = Assembly.GetExecutingAssembly().GetName().Version?.ToString() ?? "?";
            string engine;
            try
            {
                engine = RcdNative.Version();
            }
            catch (Exception ex) when (ex is DllNotFoundException or EntryPointNotFoundException or BadImageFormatException)
            {
                engine = $"not loaded ({ex.GetType().Name})";
            }
            var model = App.ActiveUIDocument?.Document.Title ?? "(no model open)";
            return $"Revit {app.VersionNumber} ({app.VersionBuild}), add-in {addIn}, engine {engine}, " +
                   $"{System.Environment.OSVersion}, model '{model}'";
        }

        /// <summary>Shows a command's result (logged too), with a way to report a problem.</summary>
        public void ShowResult(string text) => ReportDialog.ShowResult(this, text);
    }

    /// <summary>
    /// Base of every ribbon command: gives each run a <see cref="RunLog"/> (a log file under
    /// %LOCALAPPDATA%\RcDetailer\logs) and turns any failure into a dialog that logs it and offers
    /// to report it as a GitHub issue. Commands only implement <see cref="Run"/>.
    /// </summary>
    public abstract class RcdCommand : IExternalCommand
    {
        /// <summary>The command's ribbon name, used in the log and in reports.</summary>
        protected abstract string Name { get; }

        private protected abstract Result Run(CommandContext ctx);

        public Result Execute(ExternalCommandData data, ref string message, ElementSet elements)
        {
            using var log = new RunLog(Name);
            var ctx = new CommandContext(Name, data.Application, log);
            try
            {
                log.Info($"Start: {ctx.Describe()}");
                FollowHelp(data.Application, log);
                var result = Run(ctx);
                log.Info($"End: {result}");
                return result;
            }
            catch (Autodesk.Revit.Exceptions.OperationCanceledException)
            {
                log.Info("Cancelled by the user");
                return Result.Cancelled;
            }
            catch (Exception ex)
            {
                log.Error(ex);
                try
                {
                    ReportDialog.ShowFailure(ctx, ex);
                    // Our dialog has shown the error: Failed would make Revit show it again.
                    // Either way Revit rolls back any transaction the command left open.
                    return Result.Cancelled;
                }
                catch (Exception dialogError)
                {
                    log.Error(dialogError);
                    message = $"{ex.Message}\n(Logged to {log.FilePath})";
                    return Result.Failed;
                }
            }
        }

        /// <summary>An open help panel turns to this command's page. Help never stops a command.</summary>
        private void FollowHelp(UIApplication app, RunLog log)
        {
            try
            {
                HelpPanel.Current?.Follow(app, Name);
            }
            catch (Exception ex)
            {
                log.Warning($"Help panel: {ex.Message}");
            }
        }
    }
}
