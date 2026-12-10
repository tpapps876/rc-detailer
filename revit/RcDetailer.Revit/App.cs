using System;
using System.Reflection;
using System.Windows.Media.Imaging;
using Autodesk.Revit.UI;
using RcDetailer.Revit.Commands;
using RcDetailer.Revit.Diagnostics;
using RcDetailer.Revit.Help;
using RcDetailer.Revit.UI.Help;

namespace RcDetailer.Revit
{
    /// <summary>Ribbon tab with the commands. No logic lives here.</summary>
    public sealed class App : IExternalApplication
    {
        public Result OnStartup(UIControlledApplication app)
        {
            try
            {
                CreateRibbon(app);
                RegisterHelp(app);
                return Result.Succeeded;
            }
            catch (Exception ex)
            {
                using var log = new RunLog("Startup");
                log.Error(ex);
                return Result.Failed;
            }
        }

        private static void CreateRibbon(UIControlledApplication app)
        {
            const string tab = "RC Detailer";
            app.CreateRibbonTab(tab);
            var panel = app.CreateRibbonPanel(tab, "Detailing");
            Add(panel, "rcd_detail", "Detail\nrebar", typeof(DetailCommand), "detail",
                "Export concrete, run the pour-based detailing engine and create rebar.");
            Add(panel, "rcd_sheets", "Make\nsheets", typeof(MakeSheetsCommand), "sheets",
                "Create or update sheets and section views from the drawing set, styled per sheet/view.");
            Add(panel, "rcd_parts", "Make\nparts", typeof(MakePartsCommand), "parts",
                "Divide walls and floors into parts at the pour joints, so rebar is hosted per pour. Run before Detail rebar.");
            Add(panel, "rcd_pours", "Pours", typeof(PourEditorCommand), "pours",
                "Pour editor: combine, split, sequence and rename pours, previewed as you go.");
            Add(panel, "rcd_load_pours", "Load\npours", typeof(LoadPoursCommand), "load-pours",
                "Store a pour recipe (rcd.model/1 JSON) in this project.");
            Add(panel, "rcd_junction", "Set\njunction", typeof(SetJunctionCommand), "junction",
                "Pick the primary beam (or through wall), then the other member at the junction.");
            Add(panel, "rcd_reset", "Reset\nbars", typeof(ResetBarsCommand), "reset",
                "Undo the kept edits (moves, sizes, deletions) of the selected rebar, or of every bar.");
            Add(panel, "rcd_approve", "Approve\nclashes", typeof(ApproveClashesCommand), "approve",
                "Approve the clash / cover findings of the selected rebar (kept with the recipe).");
            Add(panel, "rcd_standard", "Standard", typeof(StandardCommand), "standard",
                "Company-standard switches: opening U-bars and diagonals, corner U-bars, clash fixing.");
            Add(panel, "rcd_export", "Export\nmodel", typeof(ExportModelCommand), "export",
                "Write the model as rcd.model/1 JSON for the rcd CLI.");

            var support = app.CreateRibbonPanel(tab, "Support");
            Add(support, "rcd_report", "Report\nissue", typeof(ReportIssueCommand), "report",
                "Report a problem: opens a prefilled GitHub issue and a report file (log + model) to attach.");
            Add(support, "rcd_logs", "Open\nlogs", typeof(OpenLogsCommand), "logs",
                "Open the log folder (%LOCALAPPDATA%\\RcDetailer\\logs). Every run is logged there.");
            Add(support, "rcd_help", "Help", typeof(HelpCommand), "help",
                "Open the RC Detailer help panel. While it is open, it turns to the page of each button you click.");
        }

        /// <summary>The help panel, from the guide embedded in this assembly. The ribbon works without it.</summary>
        private static void RegisterHelp(UIControlledApplication app)
        {
            try
            {
                HelpPanel.Register(app, HelpGuide.Load(new EmbeddedHelpSource(Assembly.GetExecutingAssembly())));
            }
            catch (Exception ex)
            {
                using var log = new RunLog("Startup");
                log.Error(ex);
            }
        }

        public Result OnShutdown(UIControlledApplication app) => Result.Succeeded;

        private static void Add(RibbonPanel panel, string id, string label, Type command, string icon, string toolTip)
        {
            var asm = Assembly.GetExecutingAssembly();
            panel.AddItem(new PushButtonData(id, label, asm.Location, command.FullName)
            {
                ToolTip = toolTip,
                LargeImage = Icon(asm, icon, 32),
                Image = Icon(asm, icon, 16),
            });
        }

        /// <summary>Embedded PNG from Resources/Icons (made by tools/guide-images), or null if missing.</summary>
        private static BitmapImage? Icon(Assembly asm, string name, int size)
        {
            using var stream = asm.GetManifestResourceStream($"RcDetailer.Revit.Icons.{name}-{size}.png");
            if (stream == null) return null;
            var image = new BitmapImage();
            image.BeginInit();
            image.CacheOption = BitmapCacheOption.OnLoad;  // read now: the stream is closed after this
            image.StreamSource = stream;
            image.EndInit();
            image.Freeze();
            return image;
        }
    }
}
