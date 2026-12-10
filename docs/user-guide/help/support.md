# Support

The **Support** panel on the ribbon has three buttons.

## Help

Opens this help as a panel in Revit. Dock it wherever you like, for example next to the Project Browser. Revit remembers where you put it.

- **Contents** lists every page. **Search** finds a word on any page.
- **Back** and **Home** move between pages. Links between pages work as in a browser.
- While the panel is open, clicking an RC Detailer button turns it to that button's page.
- Keyboard: **Ctrl+F** search, **Alt+Left** back, **Alt+Home** home, **Esc** back to the page. Text follows Windows' text size setting.

The help is packaged with the add-in, so it works offline and always matches the version you have installed.

## Report issue

For a problem without an error message, such as wrong bars or a missing view.

1. Click **Report issue** and describe the problem in one line.
2. The add-in runs the engine on the current model, writes a report zip file and opens:
    - a prefilled GitHub issue in your browser, and
    - the folder holding the zip.
3. Drag the zip into the issue, add what you expected to happen, and submit.

When a command fails, its error dialog has a **Report this problem** button that does the same.

## Open logs

Opens the log folder, `%LOCALAPPDATA%\RcDetailer\logs`. Every run is logged there: versions, warnings, engine stages and timings, and errors. Logs are kept for 30 days.

See also: [Where output goes](output.md) and [Troubleshooting](troubleshooting.md).
