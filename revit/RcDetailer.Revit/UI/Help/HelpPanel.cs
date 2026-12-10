using System;
using Autodesk.Revit.UI;
using RcDetailer.Revit.Help;

namespace RcDetailer.Revit.UI.Help
{
    /// <summary>
    /// The help as a Revit dockable pane (tabbed with the Project Browser at first; Revit then
    /// remembers where the user docks it). Registered once at startup. Commands reach it through
    /// <see cref="Current"/>: Revit creates commands itself, so this is the one place the add-in
    /// keeps a startup-created object for later.
    /// </summary>
    internal sealed class HelpPanel : IDockablePaneProvider
    {
        public static readonly DockablePaneId PaneId = new(new Guid("5b0d7f4e-2c43-4c8e-9a51-7a3e6f1d2b90"));
        public const string Title = "RC Detailer help";

        private readonly HelpGuide _guide;
        private readonly HelpPane _pane;

        private HelpPanel(HelpGuide guide)
        {
            _guide = guide;
            _pane = new HelpPane(guide);
        }

        /// <summary>The registered panel, or null before startup (or if registration failed).</summary>
        public static HelpPanel? Current { get; private set; }

        public static void Register(UIControlledApplication app, HelpGuide guide)
        {
            var panel = new HelpPanel(guide);
            app.RegisterDockablePane(PaneId, Title, panel);
            Current = panel;
        }

        public void SetupDockablePane(DockablePaneProviderData data)
        {
            data.FrameworkElement = _pane;
            data.InitialState = new DockablePaneState
            {
                DockPosition = DockPosition.Tabbed,
                TabBehind = DockablePanes.BuiltInDockablePanes.ProjectBrowser,
            };
        }

        /// <summary>Opens the panel at the command's page.</summary>
        public void Show(UIApplication app, string command)
        {
            _pane.Navigate(_guide.ForCommand(command));
            app.GetDockablePane(PaneId).Show();
        }

        /// <summary>If the panel is open, turns it to the command's page (help follows what you do).</summary>
        public void Follow(UIApplication app, string command)
        {
            if (app.GetDockablePane(PaneId).IsShown()) _pane.Navigate(_guide.ForCommand(command));
        }
    }
}
