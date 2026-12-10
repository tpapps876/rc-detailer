using System;

namespace RcDetailer.Revit.Help
{
    /// <summary>A place in the help: a page (guide path such as "features/pours.md") and an optional heading id.</summary>
    public sealed record HelpLocation(string Page, string? Anchor = null)
    {
        /// <summary>Parses "page.md#anchor" (anchor optional).</summary>
        public static HelpLocation Parse(string target)
        {
            var hash = target.IndexOf('#');
            return hash < 0
                ? new HelpLocation(target)
                : new HelpLocation(target[..hash], hash + 1 < target.Length ? target[(hash + 1)..] : null);
        }

        public override string ToString() => Anchor == null ? Page : $"{Page}#{Anchor}";
    }

    /// <summary>What a link in a help page points to: another help page, or an outside web address.</summary>
    public abstract record HelpLink
    {
        private HelpLink() { }

        public sealed record Page(HelpLocation Location) : HelpLink;

        public sealed record External(Uri Uri) : HelpLink;

        /// <summary>A link that goes nowhere (a missing page), so it can be shown as plain text.</summary>
        public sealed record Broken(string Href) : HelpLink;
    }

    /// <summary>One entry of the contents: a page, or a heading with pages under it.</summary>
    public sealed record HelpTopic(string Title, string? Page, System.Collections.Generic.IReadOnlyList<HelpTopic> Children);

    /// <summary>A search result: the page, its title and the text round the first match.</summary>
    public sealed record HelpSearchHit(string Page, string Title, string Snippet);
}
