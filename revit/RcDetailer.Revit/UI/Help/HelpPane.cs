using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Documents;
using System.Windows.Input;
using System.Windows.Threading;
using RcDetailer.Revit.Help;

namespace RcDetailer.Revit.UI.Help
{
    /// <summary>
    /// The help panel's content: a toolbar (Back, Home, Contents, Search) over either a list
    /// (contents or search results) or the current page. Plain WPF, no Revit: the dockable pane
    /// (<see cref="HelpPanel"/>) hosts it. Keyboard: Ctrl+F search, Alt+Left back, Alt+Home home,
    /// Esc back to the page.
    /// </summary>
    internal sealed class HelpPane : UserControl
    {
        private readonly HelpGuide _guide;
        private readonly HelpDocumentRenderer _renderer;
        private readonly Stack<HelpLocation> _history = new();
        private readonly Button _back;
        private readonly TextBox _search;
        private readonly TextBlock _listHeading;
        private readonly ListBox _list;
        private readonly DockPanel _listPanel;
        private readonly FlowDocumentScrollViewer _viewer;
        private HelpLocation? _current;
        private IReadOnlyDictionary<string, Block> _anchors = new Dictionary<string, Block>();

        public HelpPane(HelpGuide guide)
        {
            _guide = guide;
            _renderer = new HelpDocumentRenderer(guide, OnLink);
            Background = SystemColors.WindowBrush;
            Foreground = SystemColors.WindowTextBrush;
            FontFamily = SystemFonts.MessageFontFamily;
            FontSize = SystemFonts.MessageFontSize;
            AutomationProperties.SetName(this, "RC Detailer help");

            _back = ToolButton("Back", "Back to the previous page (Alt+Left)", (_, _) => GoBack());
            var home = ToolButton("Home", "Help home page (Alt+Home)", (_, _) => Navigate(new HelpLocation(_guide.Home)));
            var contents = ToolButton("Contents", "List every help page", (_, _) => ShowContents());
            _search = new TextBox { MinWidth = 90, Margin = new Thickness(2), VerticalContentAlignment = VerticalAlignment.Center };
            AutomationProperties.SetName(_search, "Search help");
            _search.ToolTip = "Search help (Ctrl+F), then Enter";
            _search.KeyDown += (_, e) =>
            {
                if (e.Key != Key.Enter) return;
                ShowSearch(_search.Text);
                e.Handled = true;
            };
            var go = ToolButton("Search", "Search help", (_, _) => ShowSearch(_search.Text));

            var searchRow = new DockPanel { LastChildFill = true };
            DockPanel.SetDock(go, Dock.Right);
            searchRow.Children.Add(go);
            searchRow.Children.Add(_search);
            var toolbar = new StackPanel { Margin = new Thickness(4) };
            var buttons = new WrapPanel();
            buttons.Children.Add(_back);
            buttons.Children.Add(home);
            buttons.Children.Add(contents);
            toolbar.Children.Add(buttons);
            toolbar.Children.Add(searchRow);

            _listHeading = new TextBlock { FontWeight = FontWeights.SemiBold, Margin = new Thickness(8, 4, 8, 4), FontSize = SystemFonts.MessageFontSize * 1.2 };
            AutomationProperties.SetHeadingLevel(_listHeading, AutomationHeadingLevel.Level1);
            _list = new ListBox { BorderThickness = new Thickness(0), HorizontalContentAlignment = HorizontalAlignment.Stretch };
            ScrollViewer.SetHorizontalScrollBarVisibility(_list, ScrollBarVisibility.Disabled);
            _list.KeyDown += (_, e) =>
            {
                if (e.Key != Key.Enter) return;
                OpenSelected();
                e.Handled = true;
            };
            _list.MouseLeftButtonUp += (_, _) => OpenSelected();
            _listPanel = new DockPanel { Visibility = Visibility.Collapsed };
            DockPanel.SetDock(_listHeading, Dock.Top);
            _listPanel.Children.Add(_listHeading);
            _listPanel.Children.Add(_list);

            _viewer = new FlowDocumentScrollViewer
            {
                IsToolBarVisible = false,
                HorizontalScrollBarVisibility = ScrollBarVisibility.Disabled,
                VerticalScrollBarVisibility = ScrollBarVisibility.Auto,
                MinZoom = 70,
                MaxZoom = 250,  // Ctrl+mouse wheel
            };
            AutomationProperties.SetName(_viewer, "Help page");

            var body = new Grid();
            body.Children.Add(_viewer);
            body.Children.Add(_listPanel);
            var root = new DockPanel();
            DockPanel.SetDock(toolbar, Dock.Top);
            root.Children.Add(toolbar);
            root.Children.Add(body);
            Content = root;

            PreviewKeyDown += OnKey;
            Navigate(new HelpLocation(_guide.Home), remember: false);
        }

        /// <summary>Shows a page and scrolls to its anchor.</summary>
        public void Navigate(HelpLocation location, bool remember = true)
        {
            if (remember && _current != null && _current != location) _history.Push(_current);
            if (_current?.Page != location.Page || _viewer.Document == null)
            {
                var rendered = _renderer.Render(location.Page);
                _viewer.Document = rendered.Document;
                _anchors = rendered.Anchors;
            }
            _current = location;
            ShowPage();
            ScrollTo(location.Anchor);
        }

        private void ScrollTo(string? anchor)
        {
            var anchors = _anchors;
            // After layout, or BringIntoView has nothing to measure.
            Dispatcher.BeginInvoke(DispatcherPriority.Loaded, new Action(() =>
            {
                if (anchor != null && anchors.TryGetValue(anchor, out var block))
                    block.BringIntoView();
                else if (_viewer.Template?.FindName("PART_ContentHost", _viewer) is ScrollViewer scroll)
                    scroll.ScrollToHome();
            }));
        }

        private void GoBack()
        {
            if (_listPanel.Visibility == Visibility.Visible && _current != null)
            {
                ShowPage();
                return;
            }
            if (_history.Count > 0) Navigate(_history.Pop(), remember: false);
        }

        private void ShowPage()
        {
            _listPanel.Visibility = Visibility.Collapsed;
            _viewer.Visibility = Visibility.Visible;
            _back.IsEnabled = _history.Count > 0;
            _viewer.Focus();
        }

        private void ShowList(string heading, IEnumerable<ListBoxItem> items)
        {
            _listHeading.Text = heading;
            _list.Items.Clear();
            foreach (var item in items) _list.Items.Add(item);
            _viewer.Visibility = Visibility.Collapsed;
            _listPanel.Visibility = Visibility.Visible;
            _back.IsEnabled = _current != null;
            _list.SelectedIndex = -1;
            foreach (ListBoxItem item in _list.Items)
            {
                if (!item.Focusable) continue;
                _list.SelectedItem = item;
                item.Focus();
                break;
            }
        }

        private void ShowContents()
        {
            var items = new List<ListBoxItem>();
            void Add(IEnumerable<HelpTopic> topics, int depth)
            {
                foreach (var topic in topics)
                {
                    var item = new ListBoxItem { Content = topic.Title, Padding = new Thickness(8 + 16 * depth, 4, 8, 4) };
                    if (topic.Page != null) item.Tag = new HelpLocation(topic.Page);
                    else
                    {
                        // A heading, not a link: skipped by the keyboard, read as a heading.
                        item.Focusable = false;
                        item.IsHitTestVisible = false;
                        item.FontWeight = FontWeights.SemiBold;
                        item.Margin = new Thickness(0, 6, 0, 0);
                        AutomationProperties.SetHeadingLevel(item, AutomationHeadingLevel.Level2);
                    }
                    items.Add(item);
                    Add(topic.Children, depth + 1);
                }
            }
            Add(_guide.Contents, 0);
            ShowList("Contents", items);
        }

        private void ShowSearch(string query)
        {
            var hits = _guide.Search(query);
            var items = new List<ListBoxItem>();
            foreach (var hit in hits)
            {
                var text = new StackPanel { Margin = new Thickness(4) };
                text.Children.Add(new TextBlock { Text = hit.Title, FontWeight = FontWeights.SemiBold, TextWrapping = TextWrapping.Wrap });
                text.Children.Add(new TextBlock { Text = hit.Snippet, TextWrapping = TextWrapping.Wrap });
                var item = new ListBoxItem { Content = text, Tag = new HelpLocation(hit.Page) };
                AutomationProperties.SetName(item, $"{hit.Title}: {hit.Snippet}");
                items.Add(item);
            }
            var heading = query.Trim().Length == 0
                ? "Type a word to search for"
                : hits.Count == 0 ? $"No pages mention \"{query.Trim()}\"" : $"{hits.Count} page(s) mention \"{query.Trim()}\"";
            ShowList(heading, items);
        }

        private void OpenSelected()
        {
            if (_list.SelectedItem is ListBoxItem { Tag: HelpLocation location }) Navigate(location);
        }

        private void OnLink(HelpLink link)
        {
            switch (link)
            {
                case HelpLink.Page page:
                    Navigate(page.Location);
                    break;
                case HelpLink.External external:
                    Process.Start(new ProcessStartInfo(external.Uri.AbsoluteUri) { UseShellExecute = true });
                    break;
            }
        }

        private void OnKey(object sender, KeyEventArgs e)
        {
            var key = e.Key == Key.System ? e.SystemKey : e.Key;
            if (key == Key.F && Keyboard.Modifiers == ModifierKeys.Control)
            {
                _search.Focus();
                _search.SelectAll();
            }
            else if (key == Key.Left && Keyboard.Modifiers == ModifierKeys.Alt) GoBack();
            else if (key == Key.Home && Keyboard.Modifiers == ModifierKeys.Alt) Navigate(new HelpLocation(_guide.Home));
            else if (key == Key.Escape && _listPanel.Visibility == Visibility.Visible && _current != null) ShowPage();
            else return;
            e.Handled = true;
        }

        private static Button ToolButton(string text, string help, RoutedEventHandler click)
        {
            var button = new Button { Content = text, Padding = new Thickness(8, 2, 8, 2), Margin = new Thickness(2), ToolTip = help };
            AutomationProperties.SetHelpText(button, help);
            button.Click += click;
            return button;
        }
    }
}
