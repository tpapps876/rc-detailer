using System;
using System.Reflection;
using Autodesk.Revit.UI;
using RcDetailer.Revit.Commands;
using RcDetailer.Revit.Diagnostics;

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
                return Result.Succeeded;
            }
            catch (Exception ex)
            {
                using var log = new RunLog("Startup");
                log.Error(ex);
                return Result.Failed;
            }
        }

        public Result OnShutdown(UIControlledApplication app) => Result.Succeeded;

        private static void CreateRibbon(UIControlledApplication app)
        {
            const string tab = "RC Detailer";
            app.CreateRibbonTab(tab);
            var panel = app.CreateRibbonPanel(tab, "Detailing");
            var asm = Assembly.GetExecutingAssembly().Location;

            panel.AddItem(new PushButtonData("rcd_detail", "Detail\nrebar", asm, typeof(DetailCommand).FullName)
            {
                ToolTip = "Export concrete, run the pour-based detailing engine and create rebar.",
            });
            panel.AddItem(new PushButtonData("rcd_sheets", "Make\nsheets", asm, typeof(MakeSheetsCommand).FullName)
            {
                ToolTip = "Create or update sheets and section views from the drawing set, styled per sheet/view.",
            });
            panel.AddItem(new PushButtonData("rcd_parts", "Make\nparts", asm, typeof(MakePartsCommand).FullName)
            {
                ToolTip = "Divide walls and floors into parts at the pour joints, so rebar is hosted per pour. Run before Detail rebar.",
            });
            panel.AddItem(new PushButtonData("rcd_pours", "Pours", asm, typeof(PourEditorCommand).FullName)
            {
                ToolTip = "Pour editor: combine, split, sequence and rename pours, previewed as you go.",
            });
            panel.AddItem(new PushButtonData("rcd_load_pours", "Load\npours", asm, typeof(LoadPoursCommand).FullName)
            {
                ToolTip = "Store a pour recipe (rcd.model/1 JSON) in this project.",
            });
            panel.AddItem(new PushButtonData("rcd_junction", "Set\njunction", asm, typeof(SetJunctionCommand).FullName)
            {
                ToolTip = "Pick the primary beam (or through wall), then the other member at the junction.",
            });
            panel.AddItem(new PushButtonData("rcd_reset", "Reset\nbars", asm, typeof(ResetBarsCommand).FullName)
            {
                ToolTip = "Undo the kept edits (moves, sizes, deletions) of the selected rebar, or of every bar.",
            });
            panel.AddItem(new PushButtonData("rcd_approve", "Approve\nclashes", asm, typeof(ApproveClashesCommand).FullName)
            {
                ToolTip = "Approve the clash / cover findings of the selected rebar (kept with the recipe).",
            });
            panel.AddItem(new PushButtonData("rcd_standard", "Standard", asm, typeof(StandardCommand).FullName)
            {
                ToolTip = "Company-standard switches: opening U-bars and diagonals, corner U-bars, clash fixing.",
            });
            panel.AddItem(new PushButtonData("rcd_export", "Export\nmodel", asm, typeof(ExportModelCommand).FullName)
            {
                ToolTip = "Write the model as rcd.model/1 JSON for the rcd CLI.",
            });

            var support = app.CreateRibbonPanel(tab, "Support");
            support.AddItem(new PushButtonData("rcd_report", "Report\nissue", asm, typeof(ReportIssueCommand).FullName)
            {
                ToolTip = "Report a problem: opens a prefilled GitHub issue and a report file (log + model) to attach.",
            });
            support.AddItem(new PushButtonData("rcd_logs", "Open\nlogs", asm, typeof(OpenLogsCommand).FullName)
            {
                ToolTip = "Open the log folder (%LOCALAPPDATA%\\RcDetailer\\logs). Every run is logged there.",
            });
        }
    }
}
