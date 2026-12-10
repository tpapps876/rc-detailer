# For developers

## Editing this help

The help's source is the Markdown in [`docs/user-guide/`](https://github.com/tpapps876/rc-detailer/tree/main/docs/user-guide). It is embedded in the add-in at build time and shown in the Revit help panel, so every build carries the help for that version. The files read well on GitHub too.

- `guide.json` lists the contents (page order and titles) and which page each command opens (`commands`: command name → page, with an optional `#anchor`).
- Every pull request that changes what a user sees updates the matching page and adds a line to [What's new](whats-new.md).
- A new command needs a page (or a section) and a `commands` entry. The add-in tests fail if a command, link, anchor or picture is missing (`dotnet test revit/RcDetailer.Revit.Tests`).
- Write plain Markdown: headings, paragraphs, lists, tables, code, pictures, links and GitHub alerts (`> [!NOTE]`, `> [!TIP]`, `> [!IMPORTANT]`, `> [!WARNING]`).
- Accessibility: give every picture alt text that says what it shows, use one `#` heading per page and do not skip heading levels.

## Regenerating the icons and pictures

The ribbon icons are SVG files in `revit/RcDetailer.Revit/Resources/Icons/`. The add-in embeds PNGs made from them. To change an icon or refresh the pictures after an engine change:

```bash
cmake --build build --target rcd
RCD_BIN=build/rcd node tools/guide-images/make-images.mjs   # needs Node and Playwright (Chromium)
```

It rewrites the `-16.png` / `-32.png` icons and `docs/user-guide/images/*.png`. The test models are in `tools/guide-images/models/`.
