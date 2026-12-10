using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.Json;
using System.Text.Json.Serialization;

namespace RcDetailer.Revit.Help
{
    /// <summary>
    /// The help content: pages, contents, search and the page each command opens. Reads
    /// guide.json and the Markdown pages from an <see cref="IHelpSource"/>. Knows nothing of Revit
    /// or WPF, so it is tested on any OS; the help panel (UI/Help) only displays what it returns.
    /// </summary>
    public sealed class HelpGuide
    {
        public const string ManifestPath = "guide.json";

        private readonly IHelpSource _source;
        private readonly Dictionary<string, string> _titles;
        private readonly Dictionary<string, HelpLocation> _commands;
        private readonly Dictionary<string, string> _plainText = new();

        private HelpGuide(IHelpSource source, Manifest manifest)
        {
            _source = source;
            Home = manifest.Home;
            Contents = manifest.Contents.Select(ToTopic).ToList();
            _titles = Flatten(Contents).Where(t => t.Page != null).ToDictionary(t => t.Page!, t => t.Title);
            _commands = manifest.Commands.ToDictionary(c => c.Key, c => HelpLocation.Parse(c.Value));
        }

        /// <summary>Reads guide.json. Throws <see cref="InvalidDataException"/> if it is missing or invalid.</summary>
        public static HelpGuide Load(IHelpSource source)
        {
            var bytes = source.Read(ManifestPath) ?? throw new InvalidDataException($"Help: {ManifestPath} is missing");
            var manifest = JsonSerializer.Deserialize<Manifest>(bytes, JsonOptions)
                           ?? throw new InvalidDataException($"Help: {ManifestPath} is empty");
            return new HelpGuide(source, manifest);
        }

        public string Home { get; }

        public IReadOnlyList<HelpTopic> Contents { get; }

        /// <summary>Every page in contents order.</summary>
        public IEnumerable<string> Pages => Flatten(Contents).Select(t => t.Page).OfType<string>();

        /// <summary>Command name (as on the ribbon) → its help location.</summary>
        public IReadOnlyDictionary<string, HelpLocation> Commands => _commands;

        /// <summary>The page a command opens; the home page for a command without one.</summary>
        public HelpLocation ForCommand(string command) =>
            _commands.TryGetValue(command, out var location) ? location : new HelpLocation(Home);

        /// <summary>The page's title in the contents, else its file name.</summary>
        public string Title(string page) =>
            _titles.TryGetValue(page, out var title) ? title : Path.GetFileNameWithoutExtension(page);

        /// <summary>The page's Markdown, or null if there is no such page.</summary>
        public string? Markdown(string page) =>
            page.EndsWith(".md", StringComparison.OrdinalIgnoreCase) && _source.Read(page) is { } bytes
                ? Encoding.UTF8.GetString(bytes)
                : null;

        /// <summary>A file the page refers to (a picture), by its guide path.</summary>
        public byte[]? File(string path) => _source.Read(path);

        /// <summary>
        /// What a link or picture source on <paramref name="fromPage"/> points to. Relative paths
        /// are resolved against the page's folder; "#anchor" alone stays on the page.
        /// </summary>
        public HelpLink Resolve(string fromPage, string href)
        {
            if (Uri.TryCreate(href, UriKind.Absolute, out var absolute) &&
                (absolute.Scheme == Uri.UriSchemeHttps || absolute.Scheme == Uri.UriSchemeHttp || absolute.Scheme == Uri.UriSchemeMailto))
                return new HelpLink.External(absolute);

            var target = HelpLocation.Parse(href);
            var page = target.Page.Length == 0 ? fromPage : Combine(fromPage, target.Page);
            if (page == null) return new HelpLink.Broken(href);
            return new HelpLink.Page(new HelpLocation(page, target.Anchor));
        }

        /// <summary>
        /// Pages containing every word of the query (case-insensitive), with the text round the
        /// first match. Ranked: title matches first, then most matches, then contents order.
        /// </summary>
        public IReadOnlyList<HelpSearchHit> Search(string query)
        {
            var words = query.Split((char[]?)null, StringSplitOptions.RemoveEmptyEntries);
            if (words.Length == 0) return Array.Empty<HelpSearchHit>();
            var hits = new List<(HelpSearchHit Hit, bool InTitle, int Matches, int Order)>();
            var order = 0;
            foreach (var page in Pages.Distinct())
            {
                var title = Title(page);
                var text = PlainText(page);
                if (!words.All(w => Contains(text, w) || Contains(title, w))) continue;
                var inTitle = words.Any(w => Contains(title, w));
                var matches = words.Sum(w => Count(text, w));
                hits.Add((new HelpSearchHit(page, title, Snippet(text, words[0])), inTitle, matches, order++));
            }
            return hits.OrderByDescending(h => h.InTitle).ThenByDescending(h => h.Matches).ThenBy(h => h.Order)
                .Select(h => h.Hit).ToList();
        }

        private string PlainText(string page)
        {
            if (!_plainText.TryGetValue(page, out var text))
            {
                var markdown = Markdown(page) ?? "";
                text = string.Join(' ', HelpMarkdown.ToPlainText(markdown)
                    .Split((char[]?)null, StringSplitOptions.RemoveEmptyEntries));
                _plainText[page] = text;
            }
            return text;
        }

        private static bool Contains(string text, string word) => text.Contains(word, StringComparison.OrdinalIgnoreCase);

        private static int Count(string text, string word)
        {
            var count = 0;
            for (var at = text.IndexOf(word, StringComparison.OrdinalIgnoreCase); at >= 0;
                 at = text.IndexOf(word, at + word.Length, StringComparison.OrdinalIgnoreCase))
                count++;
            return count;
        }

        /// <summary>About 60 characters either side of the first match, cut at word boundaries.</summary>
        internal static string Snippet(string text, string word, int radius = 60)
        {
            var at = text.IndexOf(word, StringComparison.OrdinalIgnoreCase);
            if (at < 0) return text.Length <= 2 * radius ? text : text[..(2 * radius)].TrimEnd() + "…";
            var start = Math.Max(0, at - radius);
            var end = Math.Min(text.Length, at + word.Length + radius);
            if (start > 0 && text[start - 1] != ' ')
            {
                var space = text.IndexOf(' ', start);
                if (space >= 0 && space < at) start = space + 1;
            }
            if (end < text.Length)
            {
                var space = text.LastIndexOf(' ', end);
                if (space > at + word.Length) end = space;
            }
            return (start > 0 ? "…" : "") + text[start..end] + (end < text.Length ? "…" : "");
        }

        /// <summary>Joins a relative path to the folder of <paramref name="fromPage"/>; null if it leaves the guide.</summary>
        internal static string? Combine(string fromPage, string relative)
        {
            var parts = new List<string>(fromPage.Split('/')[..^1]);
            foreach (var part in relative.Split('/'))
            {
                if (part == "..")
                {
                    if (parts.Count == 0) return null;
                    parts.RemoveAt(parts.Count - 1);
                }
                else if (part != "." && part.Length > 0)
                {
                    parts.Add(part);
                }
            }
            return string.Join('/', parts);
        }

        private static IEnumerable<HelpTopic> Flatten(IEnumerable<HelpTopic> topics) =>
            topics.SelectMany(t => new[] { t }.Concat(Flatten(t.Children)));

        private static HelpTopic ToTopic(ManifestTopic t) =>
            new(t.Title, t.Page, (t.Pages ?? new List<ManifestTopic>()).Select(ToTopic).ToList());

        private static readonly JsonSerializerOptions JsonOptions = new() { PropertyNameCaseInsensitive = true };

        private sealed class Manifest
        {
            [JsonPropertyName("home")] public string Home { get; set; } = "index.md";
            [JsonPropertyName("contents")] public List<ManifestTopic> Contents { get; set; } = new();
            [JsonPropertyName("commands")] public Dictionary<string, string> Commands { get; set; } = new();
        }

        private sealed class ManifestTopic
        {
            [JsonPropertyName("title")] public string Title { get; set; } = "";
            [JsonPropertyName("page")] public string? Page { get; set; }
            [JsonPropertyName("pages")] public List<ManifestTopic>? Pages { get; set; }
        }
    }
}
