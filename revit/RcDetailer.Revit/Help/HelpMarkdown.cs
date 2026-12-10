using Markdig;
using Markdig.Extensions.AutoIdentifiers;
using Markdig.Renderers.Html;
using Markdig.Syntax;
using System.Collections.Generic;
using System.Linq;

namespace RcDetailer.Revit.Help
{
    /// <summary>
    /// The Markdown dialect of the help: CommonMark plus pipe tables, GitHub heading ids (so
    /// "#make-parts" links work as on GitHub) and GitHub alerts ("&gt; [!NOTE]").
    /// </summary>
    public static class HelpMarkdown
    {
        public static MarkdownPipeline Pipeline { get; } = new MarkdownPipelineBuilder()
            .UsePipeTables()
            .UseAutoIdentifiers(AutoIdentifierOptions.GitHub)
            .UseAlertBlocks()
            .Build();

        public static MarkdownDocument Parse(string markdown) => Markdown.Parse(markdown, Pipeline);

        public static string ToPlainText(string markdown) => Markdown.ToPlainText(markdown, Pipeline);

        /// <summary>The ids of every heading in the page (the targets of "#anchor" links).</summary>
        public static IReadOnlyCollection<string> HeadingIds(MarkdownDocument document) =>
            document.Descendants<HeadingBlock>()
                .Select(h => h.GetAttributes().Id)
                .OfType<string>()
                .ToHashSet();
    }
}
