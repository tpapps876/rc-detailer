using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.RegularExpressions;
using Markdig.Syntax;
using Markdig.Syntax.Inlines;
using RcDetailer.Revit.Help;
using Xunit;

namespace RcDetailer.Revit.Tests
{
    /// <summary>
    /// The help panel's content (docs/user-guide) and the Revit-free help code. These keep the
    /// help complete: every command has a page, every link, anchor and picture exists.
    /// </summary>
    public sealed class HelpTests
    {
        private static readonly string Repo = FindRepo();
        private static readonly string GuideDir = Path.Combine(Repo, "docs", "user-guide");
        private static readonly FolderHelpSource Source = new(GuideDir);
        private static readonly HelpGuide Guide = HelpGuide.Load(Source);

        private static string FindRepo()
        {
            for (var dir = new DirectoryInfo(AppContext.BaseDirectory); dir != null; dir = dir.Parent)
                if (File.Exists(Path.Combine(dir.FullName, "docs", "user-guide", HelpGuide.ManifestPath)))
                    return dir.FullName;
            throw new DirectoryNotFoundException("docs/user-guide/guide.json not found above the test folder");
        }

        // ------------------------------------------------------------------ the content is complete

        [Fact]
        public void Every_page_in_the_contents_exists_and_every_page_is_in_the_contents()
        {
            var pages = Guide.Pages.ToList();
            Assert.Equal("index.md", Guide.Home);
            Assert.Contains(Guide.Home, pages);
            Assert.All(pages, p => Assert.NotNull(Guide.Markdown(p)));
            var files = Source.Files().Where(f => f.EndsWith(".md", StringComparison.Ordinal));
            Assert.Empty(files.Except(pages));
        }

        [Fact]
        public void Every_command_on_the_ribbon_has_a_help_page_and_its_heading()
        {
            var commandDir = Path.Combine(Repo, "revit", "RcDetailer.Revit", "Commands");
            var names = Directory.GetFiles(commandDir, "*.cs")
                .SelectMany(f => Regex.Matches(File.ReadAllText(f), "override string Name => \"([^\"]+)\"").Select(m => m.Groups[1].Value))
                .ToList();
            Assert.Contains("Detail rebar", names);
            Assert.Contains("Help", names);
            foreach (var name in names)
            {
                Assert.True(Guide.Commands.ContainsKey(name), $"guide.json has no page for the command '{name}'");
                AssertExists(Guide.Commands[name], $"command '{name}'");
            }
            Assert.Empty(Guide.Commands.Keys.Except(names));  // no entries for commands that are gone
        }

        [Fact]
        public void Every_link_and_picture_in_every_page_resolves()
        {
            foreach (var page in Guide.Pages)
            {
                var document = HelpMarkdown.Parse(Guide.Markdown(page)!);
                foreach (var link in document.Descendants<LinkInline>())
                {
                    var where = $"{page}: {link.Url}";
                    switch (Guide.Resolve(page, link.Url ?? ""))
                    {
                        case HelpLink.External:
                            break;
                        case HelpLink.Page { Location: var location } when location.Page.EndsWith(".md", StringComparison.Ordinal):
                            Assert.False(link.IsImage, where);
                            AssertExists(location, where);
                            break;
                        case HelpLink.Page { Location: var file }:
                            Assert.True(Guide.File(file.Page) != null, $"{where}: no such file");
                            break;
                        default:
                            Assert.Fail($"{where}: broken link");
                            break;
                    }
                    if (link.IsImage)
                        Assert.False(string.IsNullOrWhiteSpace(string.Concat(link.Descendants<LiteralInline>().Select(l => l.Content.ToString()))),
                            $"{where}: picture without alt text");
                }
            }
        }

        [Fact]
        public void Every_page_has_one_top_heading_and_no_skipped_levels()
        {
            foreach (var page in Guide.Pages)
            {
                var levels = HelpMarkdown.Parse(Guide.Markdown(page)!).Descendants<HeadingBlock>().Select(h => h.Level).ToList();
                Assert.Equal(1, levels.Count(l => l == 1));
                Assert.Equal(1, levels[0]);
                for (var i = 1; i < levels.Count; i++)
                    Assert.True(levels[i] <= levels[i - 1] + 1, $"{page}: heading level jumps from {levels[i - 1]} to {levels[i]}");
            }
        }

        [Fact]
        public void The_embedded_help_has_the_same_files_as_the_folder()
        {
            var embedded = HelpGuide.Load(new EmbeddedHelpSource(typeof(HelpTests).Assembly));
            Assert.Equal(Guide.Pages, embedded.Pages);
            Assert.Equal(Guide.Markdown("features/pours.md"), embedded.Markdown("features/pours.md"));
            Assert.Equal(Guide.File("images/ribbon.png"), embedded.File("images/ribbon.png"));
        }

        private static void AssertExists(HelpLocation location, string where)
        {
            var markdown = Guide.Markdown(location.Page);
            Assert.True(markdown != null, $"{where}: no page {location.Page}");
            if (location.Anchor != null)
                Assert.True(HelpMarkdown.HeadingIds(HelpMarkdown.Parse(markdown!)).Contains(location.Anchor),
                    $"{where}: no heading #{location.Anchor} in {location.Page}");
        }

        // ------------------------------------------------------------------ behaviour, hand-checked

        [Fact]
        public void Commands_open_their_page_and_unknown_commands_open_home()
        {
            Assert.Equal(new HelpLocation("features/pours.md", "make-parts"), Guide.ForCommand("Make parts"));
            Assert.Equal(new HelpLocation("features/detail-rebar.md"), Guide.ForCommand("Detail rebar"));
            Assert.Equal(new HelpLocation("index.md"), Guide.ForCommand("No such command"));
        }

        [Fact]
        public void Links_resolve_against_the_page_folder()
        {
            Assert.Equal(new HelpLink.Page(new HelpLocation("images/ribbon.png")), Guide.Resolve("features/pours.md", "../images/ribbon.png"));
            Assert.Equal(new HelpLink.Page(new HelpLocation("features/pours.md", "make-parts")), Guide.Resolve("features/pours.md", "#make-parts"));
            Assert.Equal(new HelpLink.Page(new HelpLocation("features/clashes.md", "approve-clashes")), Guide.Resolve("index.md", "features/clashes.md#approve-clashes"));
            Assert.Equal(new HelpLink.Page(new HelpLocation("model-setup.md")), Guide.Resolve("features/edits.md", "./../model-setup.md"));
            Assert.IsType<HelpLink.External>(Guide.Resolve("index.md", "https://github.com/tpapps876/rc-detailer/pull/4"));
            Assert.Equal(new HelpLink.Broken("../../secret.md"), Guide.Resolve("features/pours.md", "../../secret.md"));
        }

        [Fact]
        public void Heading_ids_follow_github()
        {
            var ids = HelpMarkdown.HeadingIds(HelpMarkdown.Parse("# Set up\n## Other trades (clash checking)\n## Then one beam"));
            Assert.Equal(new[] { "set-up", "other-trades-clash-checking", "then-one-beam" }.ToHashSet(), ids.ToHashSet());
        }

        [Fact]
        public void Search_ranks_title_matches_then_most_matches_then_contents_order()
        {
            // "kicker": Pours at least 3 times; Standard and What's new twice each, What's new first in the contents.
            Assert.Equal(new[] { "features/pours.md", "whats-new.md", "features/standard.md" },
                Guide.Search("kicker").Select(h => h.Page));
            // Both words on a page; the Clashes page has "clashes" in its title.
            Assert.Equal("features/clashes.md", Guide.Search("APPROVE clashes")[0].Page);
            Assert.Empty(Guide.Search("   "));
            Assert.Empty(Guide.Search("nosuchwordanywhere"));
        }

        [Fact]
        public void Snippet_keeps_whole_words_round_the_match()
        {
            Assert.Equal("…bbb ccc ddd…", HelpGuide.Snippet("aaa bbb ccc ddd eee", "ccc", radius: 4));
            Assert.Equal("aaa bbb", HelpGuide.Snippet("aaa bbb", "aaa"));
        }

        [Fact]
        public void A_missing_manifest_is_reported()
        {
            var empty = new FolderHelpSource(Path.GetTempPath());
            Assert.Throws<InvalidDataException>(() => HelpGuide.Load(new FolderHelpSource(Path.Combine(Path.GetTempPath(), Guid.NewGuid().ToString("N")))));
            Assert.Null(empty.Read("../../etc/passwd"));
        }
    }
}
