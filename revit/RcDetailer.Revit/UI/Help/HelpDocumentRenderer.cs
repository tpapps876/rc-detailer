using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Documents;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using RcDetailer.Revit.Help;
using MdAlerts = Markdig.Extensions.Alerts;
using MdInlines = Markdig.Syntax.Inlines;
using MdSyntax = Markdig.Syntax;
using MdTables = Markdig.Extensions.Tables;

namespace RcDetailer.Revit.UI.Help
{
    /// <summary>
    /// Turns a help page (Markdown, parsed by <see cref="HelpMarkdown"/>) into a WPF FlowDocument.
    /// Uses Windows' message font and system colours, so the page follows the user's text size
    /// and high-contrast theme. Links call back to the pane; pictures carry their alt text for
    /// screen readers.
    /// </summary>
    internal sealed class HelpDocumentRenderer
    {
        private readonly HelpGuide _guide;
        private readonly Action<HelpLink> _onLink;

        public HelpDocumentRenderer(HelpGuide guide, Action<HelpLink> onLink)
        {
            _guide = guide;
            _onLink = onLink;
        }

        /// <summary>The rendered page and its headings by id (to scroll to "#anchor").</summary>
        public sealed record Rendered(FlowDocument Document, IReadOnlyDictionary<string, Block> Anchors);

        public Rendered Render(string page)
        {
            var document = new FlowDocument
            {
                FontFamily = SystemFonts.MessageFontFamily,
                FontSize = SystemFonts.MessageFontSize * 1.15,
                Foreground = SystemColors.WindowTextBrush,
                Background = SystemColors.WindowBrush,
                PagePadding = new Thickness(14, 8, 14, 24),
                TextAlignment = TextAlignment.Left,
                LineHeight = double.NaN,
            };
            var anchors = new Dictionary<string, Block>();
            var markdown = _guide.Markdown(page);
            if (markdown == null)
            {
                document.Blocks.Add(new Paragraph(new Run($"This help page is missing: {page}")));
                return new Rendered(document, anchors);
            }
            var context = new PageContext(page, anchors);
            foreach (var block in HelpMarkdown.Parse(markdown))
                AddBlock(document.Blocks, block, context);
            return new Rendered(document, anchors);
        }

        private sealed record PageContext(string Page, Dictionary<string, Block> Anchors);

        // ------------------------------------------------------------------ blocks

        private void AddBlock(BlockCollection into, MdSyntax.Block block, PageContext page)
        {
            switch (block)
            {
                case MdSyntax.HeadingBlock heading:
                    into.Add(Heading(heading, page));
                    break;
                case MdSyntax.ParagraphBlock paragraph when IsPictureOnly(paragraph):
                    foreach (var image in paragraph.Inline!.OfType<MdInlines.LinkInline>())
                        if (Picture(image, page) is { } picture) into.Add(new BlockUIContainer(picture) { Margin = new Thickness(0, 6, 0, 10) });
                    break;
                case MdSyntax.ParagraphBlock paragraph:
                    into.Add(InlinesOf(new Paragraph { Margin = new Thickness(0, 0, 0, 10) }, paragraph.Inline, page));
                    break;
                case MdSyntax.ListBlock list:
                    into.Add(ListOf(list, page));
                    break;
                case MdAlerts.AlertBlock alert:
                    into.Add(Callout(alert, AlertLabel(alert.Kind.ToString()), page));
                    break;
                case MdSyntax.QuoteBlock quote:
                    into.Add(Callout(quote, null, page));
                    break;
                case MdSyntax.CodeBlock code:
                    into.Add(CodeOf(code));
                    break;
                case MdTables.Table table:
                    into.Add(TableOf(table, page));
                    break;
                case MdSyntax.ThematicBreakBlock:
                    into.Add(new Paragraph { BorderBrush = SystemColors.ControlDarkBrush, BorderThickness = new Thickness(0, 0, 0, 1) });
                    break;
                case MdSyntax.ContainerBlock container:
                    foreach (var child in container) AddBlock(into, child, page);
                    break;
                // HTML blocks and link reference definitions are not shown.
            }
        }

        private Paragraph Heading(MdSyntax.HeadingBlock heading, PageContext page)
        {
            var scale = heading.Level switch { 1 => 1.6, 2 => 1.3, 3 => 1.12, _ => 1.0 };
            var paragraph = InlinesOf(new Paragraph
            {
                FontSize = SystemFonts.MessageFontSize * 1.15 * scale,
                FontWeight = FontWeights.SemiBold,
                Margin = new Thickness(0, heading.Level == 1 ? 4 : 14, 0, 6),
                KeepWithNext = true,
            }, heading.Inline, page);
            // Screen readers announce it as a heading of that level.
            AutomationProperties.SetHeadingLevel(paragraph, (AutomationHeadingLevel)Math.Min(heading.Level, 9));
            if (Markdig.Renderers.Html.HtmlAttributesExtensions.TryGetAttributes(heading)?.Id is { } id)
                page.Anchors[id] = paragraph;
            return paragraph;
        }

        private List ListOf(MdSyntax.ListBlock list, PageContext page)
        {
            var result = new List
            {
                MarkerStyle = list.IsOrdered ? TextMarkerStyle.Decimal : TextMarkerStyle.Disc,
                Margin = new Thickness(0, 0, 0, 10),
                Padding = new Thickness(22, 0, 0, 0),
            };
            if (list.IsOrdered && int.TryParse(list.OrderedStart, NumberStyles.Integer, CultureInfo.InvariantCulture, out var start))
                result.StartIndex = start;
            foreach (var item in list.OfType<MdSyntax.ListItemBlock>())
            {
                var listItem = new ListItem();
                foreach (var child in item) AddBlock(listItem.Blocks, child, page);
                foreach (var p in listItem.Blocks.OfType<Paragraph>()) p.Margin = new Thickness(0, 0, 0, 4);
                result.ListItems.Add(listItem);
            }
            return result;
        }

        private Section Callout(MdSyntax.ContainerBlock quote, string? label, PageContext page)
        {
            var section = new Section
            {
                BorderBrush = SystemColors.HotTrackBrush,
                BorderThickness = new Thickness(4, 0, 0, 0),
                Background = SystemColors.ControlBrush,
                Foreground = SystemColors.ControlTextBrush,
                Padding = new Thickness(10, 6, 8, 2),
                Margin = new Thickness(0, 4, 0, 12),
            };
            // The kind is written out, not shown by colour alone.
            if (label != null) section.Blocks.Add(new Paragraph(new Bold(new Run(label))) { Margin = new Thickness(0, 0, 0, 4) });
            foreach (var child in quote) AddBlock(section.Blocks, child, page);
            return section;
        }

        private static string AlertLabel(string kind) => kind.ToUpperInvariant() switch
        {
            "TIP" => "Tip",
            "IMPORTANT" => "Important",
            "WARNING" => "Warning",
            "CAUTION" => "Caution",
            _ => "Note",
        };

        private static Paragraph CodeOf(MdSyntax.CodeBlock code)
        {
            var text = code.Lines.ToString().TrimEnd('\r', '\n');
            return new Paragraph(new Run(text))
            {
                FontFamily = new FontFamily("Consolas, Courier New"),
                Background = SystemColors.ControlBrush,
                Foreground = SystemColors.ControlTextBrush,
                Padding = new Thickness(8, 6, 8, 6),
                Margin = new Thickness(0, 0, 0, 10),
            };
        }

        private Table TableOf(MdTables.Table table, PageContext page)
        {
            var result = new Table { CellSpacing = 0, Margin = new Thickness(0, 0, 0, 12) };
            var columns = table.ColumnDefinitions.Count;
            for (var i = 0; i < columns; i++) result.Columns.Add(new TableColumn());
            var group = new TableRowGroup();
            foreach (var row in table.OfType<MdTables.TableRow>())
            {
                var tableRow = new TableRow();
                if (row.IsHeader)
                {
                    tableRow.FontWeight = FontWeights.SemiBold;
                    tableRow.Background = SystemColors.ControlBrush;
                }
                foreach (var cell in row.OfType<MdTables.TableCell>())
                {
                    var tableCell = new TableCell
                    {
                        BorderBrush = SystemColors.ControlDarkBrush,
                        BorderThickness = new Thickness(0, 0, 0, 1),
                        Padding = new Thickness(4, 3, 8, 3),
                    };
                    foreach (var child in cell) AddBlock(tableCell.Blocks, child, page);
                    foreach (var p in tableCell.Blocks.OfType<Paragraph>()) p.Margin = new Thickness(0);
                    tableRow.Cells.Add(tableCell);
                }
                group.Rows.Add(tableRow);
            }
            result.RowGroups.Add(group);
            return result;
        }

        // ------------------------------------------------------------------ inlines

        private T InlinesOf<T>(T target, MdInlines.ContainerInline? inlines, PageContext page) where T : Paragraph
        {
            if (inlines != null)
                foreach (var inline in inlines) AddInline(target.Inlines, inline, page);
            return target;
        }

        private void AddInline(InlineCollection into, MdInlines.Inline inline, PageContext page)
        {
            switch (inline)
            {
                case MdInlines.LiteralInline literal:
                    into.Add(new Run(literal.Content.ToString()));
                    break;
                case MdInlines.CodeInline code:
                    into.Add(new Run(code.Content)
                    {
                        FontFamily = new FontFamily("Consolas, Courier New"),
                        Background = SystemColors.ControlBrush,
                    });
                    break;
                case MdInlines.EmphasisInline emphasis:
                    Span span = emphasis.DelimiterCount >= 2 ? new Bold() : new Italic();
                    foreach (var child in emphasis) AddInline(span.Inlines, child, page);
                    into.Add(span);
                    break;
                case MdInlines.LinkInline { IsImage: true } image:
                    if (Picture(image, page) is { } picture) into.Add(new InlineUIContainer(picture));
                    break;
                case MdInlines.LinkInline link:
                    into.Add(Link(_guide.Resolve(page.Page, link.Url ?? ""), link, page));
                    break;
                case MdInlines.AutolinkInline autolink:
                    into.Add(Link(_guide.Resolve(page.Page, autolink.IsEmail ? "mailto:" + autolink.Url : autolink.Url),
                        new Run(autolink.Url)));
                    break;
                case MdInlines.LineBreakInline lineBreak:
                    into.Add(lineBreak.IsHard ? new LineBreak() : new Run(" "));
                    break;
                case MdInlines.HtmlEntityInline entity:
                    into.Add(new Run(entity.Transcoded.ToString()));
                    break;
                case MdInlines.ContainerInline container:
                    foreach (var child in container) AddInline(into, child, page);
                    break;
                // Raw HTML is not shown.
            }
        }

        private Inline Link(HelpLink target, MdInlines.ContainerInline content, PageContext page)
        {
            var span = new Span();
            foreach (var child in content) AddInline(span.Inlines, child, page);
            return Link(target, span);
        }

        private Inline Link(HelpLink target, Inline content)
        {
            if (target is HelpLink.Broken) return content;
            var hyperlink = new Hyperlink(content) { Foreground = SystemColors.HotTrackBrush };
            if (target is HelpLink.External external)
                hyperlink.ToolTip = $"Opens in your browser: {external.Uri}";
            hyperlink.Click += (_, _) => _onLink(target);
            return hyperlink;
        }

        // ------------------------------------------------------------------ pictures

        private static bool IsPictureOnly(MdSyntax.ParagraphBlock paragraph) =>
            paragraph.Inline != null &&
            paragraph.Inline.Any(i => i is MdInlines.LinkInline { IsImage: true }) &&
            paragraph.Inline.All(i => i is MdInlines.LinkInline { IsImage: true } or MdInlines.LineBreakInline ||
                                      i is MdInlines.LiteralInline l && l.Content.IsEmptyOrWhitespace());

        private Image? Picture(MdInlines.LinkInline image, PageContext page)
        {
            if (_guide.Resolve(page.Page, image.Url ?? "") is not HelpLink.Page { Location: var location } ||
                _guide.File(location.Page) is not { } bytes)
                return null;
            var bitmap = new BitmapImage();
            using (var stream = new MemoryStream(bytes))
            {
                bitmap.BeginInit();
                bitmap.CacheOption = BitmapCacheOption.OnLoad;  // read now: the stream closes below
                bitmap.StreamSource = stream;
                bitmap.EndInit();
            }
            bitmap.Freeze();
            var alt = AltText(image);
            var picture = new Image
            {
                Source = bitmap,
                Stretch = Stretch.Uniform,
                StretchDirection = StretchDirection.DownOnly,  // shrink to the pane, never blow up
                HorizontalAlignment = HorizontalAlignment.Left,
                MaxWidth = bitmap.PixelWidth / 2.0,  // illustrations are drawn at 2x
                ToolTip = alt,
            };
            AutomationProperties.SetName(picture, alt);
            return picture;
        }

        private static string AltText(MdInlines.ContainerInline container)
        {
            var text = new StringBuilder();
            foreach (var inline in container.FindDescendants<MdInlines.LiteralInline>()) text.Append(inline.Content.ToString());
            return text.ToString();
        }
    }
}
