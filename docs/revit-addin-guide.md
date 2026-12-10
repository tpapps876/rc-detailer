# Revit add-in: build, install and first test

Step-by-step guide for building the add-in from `main`, loading it into Revit and running it on a small model for the first time.

> **About the pictures.** Nobody has run the add-in in Revit yet, so there are no screenshots. Every picture here is an **illustration**: dialogs are mock-ups that copy the text the add-in builds, and 3D views and sheets are drawn from real engine runs of the same small test models. Each picture says which it is. Revit will look different (fonts, colours, view style); the content should match. Regenerate them with `tools/guide-images` (see the end).

## 1. What you need

- Windows 10/11, x64.
- **Revit 2025** (the default target). Revit 2026 also works: build with `-p:RevitVersion=2026` (both are .NET 8).
- **Visual Studio 2022** (or Build Tools) with the *Desktop development with C++* workload (MSVC and CMake).
- **.NET 8 SDK** (`dotnet --version` shows `8.x`).
- **Git** and internet access (CMake downloads nlohmann/json; `dotnet` downloads the Revit API reference packages).
- SQLite is **not** needed for the add-in.

## 2. Build

Run in a *Developer PowerShell for VS 2022* (or any shell where `cmake` and `dotnet` are on the path):

```bat
git clone https://github.com/tpapps876/rc-detailer.git
cd rc-detailer
git checkout main && git pull

:: 1. Engine DLL: build\Release\rcd_capi.dll
cmake -S . -B build -DRCD_WITH_PROJECT=OFF
cmake --build build --config Release --target rcd_capi

:: 2. Add-in: revit\RcDetailer.Revit\bin\Release\net8.0-windows\
dotnet build revit\RcDetailer.Revit\RcDetailer.Revit.csproj -c Release
```

- Build the engine **first**: the add-in build copies `build\Release\rcd_capi.dll` into its output only if it exists.
- Check the output folder has `RcDetailer.Revit.dll`, `rcd_capi.dll` and `RcDetailer.addin`. If `rcd_capi.dll` is missing, re-run step 1 and then step 2.
- Revit 2026: `dotnet build ... -c Release -p:RevitVersion=2026`.
- Engine built somewhere else: `-p:RcdNativeDir=C:\path\to\folder\` (trailing backslash).
- No build tools? Every push to GitHub builds the add-in in CI: open the run under **Actions**, download the `RcDetailer.Revit` artifact and unzip it. It holds the same files.

## 3. Install

1. Close Revit.
2. Copy **everything** in `revit\RcDetailer.Revit\bin\Release\net8.0-windows\` to:
   ```
   %APPDATA%\Autodesk\Revit\Addins\2025\
   ```
   (use `...\Addins\2026\` for Revit 2026). The manifest names the assembly without a path, so `RcDetailer.addin`, `RcDetailer.Revit.dll` and `rcd_capi.dll` must sit side by side in that folder.
3. Start Revit. It asks whether to load the unsigned add-in: choose **Always Load**.
4. An **RC Detailer** ribbon tab appears with the Detailing panel (ten buttons) and the Support panel (two):

![RC Detailer ribbon tab](images/revit-guide/ribbon.png)

To update later: close Revit, rebuild, copy the files over again. To uninstall: delete those three files (plus the other copied `.dll`/`.pdb`/`.json` files).

## 4. First test: one column

Use a **new, empty project** (Structural template). The add-in exports *every* wall, floor, structural column, framing member and foundation in the model, whatever its material, so a busy model makes the first run hard to read.

1. **Check rebar bar types.** Manage → (Structure) Rebar → *Rebar Bar Types* (or the Project Browser under Families → Structural Rebar). Each bar size the engine uses needs a type named `H<dia>` (e.g. `H20`, `H8`) or one with that nominal diameter. Defaults use H8, H10, H12, H16 and H20.
2. **Model:** one concrete structural column, e.g. 400×400 from Level 1 to Level 2 (3 m), on a 1500×1500×500 pad foundation. Set the column's **Mark** to `C1`: members are named by Mark (otherwise `C<element id>`), and bar marks follow (`C1/01`, ...).
3. **Design parameters (optional).** Without them the column gets the default 4H20 with H8 links and the run says so. To set your own, add **instance** project parameters to Structural Columns:
   - `RCD Bar Dia`, `RCD Bars Along B`, `RCD Bars Along H`, `RCD Link Dia`, `RCD Cover`, `RCD fck`.
   - Make them type **Integer** (values in mm and MPa). A *Number* parameter is read as a length in feet and converted, which gives wrong values; *Length* is fine for diameters and cover.
4. Click **RC Detailer → Detail rebar**.
5. Expect a summary dialog like this (18 Rebar: 4 starters in the pad, 4 main bars and 10 links in the column). Pours are named after the element's Revit UniqueId until you set pours in **Pours** (press **Propose** for a first recipe):

   ![Detail rebar summary, first run](images/revit-guide/detail-summary.png)
6. Check in a 3D view (set the rebar to *View unobscured* if hidden): starters in the pad lapping with the column bars, links closer together over the lap. Each Rebar's *Mark* is set and *Comments* reads `Pour: <id>`.

   ![Column rebar in 3D](images/revit-guide/detail-column-3d.png)
7. Click **Detail rebar** again: nothing changed, so every Rebar is kept.

   ![Detail rebar summary, second run](images/revit-guide/detail-summary-rerun.png)

### Then one beam

- New project: two columns and one concrete beam between them (Structural Framing).
- Beam parameters (instance, Structural Framing): `RCD Bottom Count`, `RCD Bottom Dia`, `RCD Top Count`, `RCD Top Dia`, `RCD Link Dia`, `RCD Link Spacing`, `RCD Cover`, `RCD fck`. Defaults: 3H20 bottom, 2H16 top, H8 at 200.
- Set the Marks to `C1`, `C2`, `B1`. Run **Detail rebar**: 71 Rebar. Beam end bars (`B1/01`, `B1/03`) are cast with the columns (the earlier pours) and lap with the span bars; beam links stop at the column faces.

  ![Beam rebar in 3D](images/revit-guide/detail-beam-3d.png)

## 5. Every button, and what you should see

Icons as they appear on the ribbon (32 px) and in small form (16 px):

![Ribbon icons](images/revit-guide/icons.png)

### Detail rebar
- **Does:** exports the concrete, runs the engine and creates or updates Rebar. Reads back your edits to our rebar (moves, size changes, deletions) and keeps them.
- **Try:** the column and beam tests above. Then add a linked MEP model with a duct through the beam (or a generic model with `RCD Discipline` = `MEP`) and run again.
- **Expect:** the summary dialog; clashing rebar selected and shown in the 3D view `RCD Clashes`.

![Detail rebar summary with a clash](images/revit-guide/detail-summary-clash.png)
![RCD Clashes 3D view](images/revit-guide/rcd-clashes-3d.png)

### Make sheets
- **Does:** creates or updates `RCD-<id>` sheets and `RCD <view>` section and plan views from the engine's drawing set. Run **Detail rebar** first.
- **Expect:** a count of sheets and views, then new sheets in the Project Browser. The engine's own drawing of the beam sheet, for comparison:

![Make sheets dialog](images/revit-guide/make-sheets-dialog.png)
![Engine drawing of the BEAMS sheet](images/revit-guide/make-sheets-beams.png)

### Make parts
- **Does:** divides walls and floors into parts where pours meet, so rebar is hosted per pour. Columns and beams are not divided. Run it before **Detail rebar**.
- **Try:** a floor split into two bays with **Pours** → Split (axis X).
- **Expect:** with no splits, nothing to divide:

![Make parts dialog](images/revit-guide/make-parts-dialog.png)

### Pours
- **Does:** the pour editor. Left: the recipe steps. Right: the pours they make, re-run by the engine after every change. **Save** stores the recipe in the project.
- **Propose** replaces the steps with the engine's proposal: one pour per floor (slabs and beams), each base its own pour, columns and walls split at the slab soffit with the node and a 75 mm kicker cast with the floor or base, wall lifts of 3.5 m or less, cast in level order. Kicker height and wall lift are in **Standard**. Edit any step afterwards; nothing is stored until **Save**.
- **Try (Propose):** on the column test, press **Propose**: the pad and the column's kicker become `Base F1`, the column above it `C1 lift 1 (+75 to +3000)`. Save, then **Detail rebar**: the starters now lap above the kicker.

![Pour editor after Propose](images/revit-guide/pours-propose.png)

- **Try (by hand):** on the column test, select the column pour, **Split...**, axis `Z`, at `1500`, ids `C1-lift1` / `C1-lift2`. Save, then **Detail rebar**: the column bars now lap at 1500.

![Pour editor](images/revit-guide/pours-editor.png)

### Load pours
- **Does:** stores a pour recipe from an `rcd.model/1` JSON file (for example one saved by **Export model** and edited). Pour ids are Revit UniqueIds.
- **Expect:**

![Load pours dialog](images/revit-guide/load-pours-dialog.png)

### Set junction
- **Does:** where two beams (or two walls) meet, pick the primary one (its bars run through), then the other one. Or clear the choice.
- **Try:** two beams meeting at a column, Marks `B1` and `B2`.

![Set junction dialog](images/revit-guide/junction-dialog.png)

### Reset bars
- **Does:** undoes your kept edits to the selected rebar. With nothing selected it offers to reset them all, bringing deleted bars back. The next **Detail rebar** redetails them.
- **Try:** move a column bar 50 mm, delete a link, run **Detail rebar** (the summary lists 2 kept edits), then **Reset bars** with nothing selected.

![Reset bars dialog](images/revit-guide/reset-dialog.png)

### Approve clashes
- **Does:** approves the clash and cover findings of the selected rebar. Later runs report them as approved, not as warnings.
- **Try:** after the duct test, the clashing link is already selected; click **Approve clashes**.

![Approve clashes dialog](images/revit-guide/approve-dialog.png)

### Standard
- **Does:** company-standard switches stored with the project, including the kicker height and longest wall lift that **Pours → Propose** uses. A box in its middle state, or a blank number, keeps the engine default.

![Standard dialog](images/revit-guide/standard-form.png)

### Export model
- **Does:** saves the model the add-in sends to the engine as JSON, so a run can be repeated outside Revit with `rcd --model <file>` (best attachment for a bug report).

![Export model dialog](images/revit-guide/export-dialog.png)

### Report issue (Support panel)
- **Does:** for a problem without an error message (wrong bars, a missing view). Asks for one line, runs the engine on the current model, writes a report zip and opens a prefilled GitHub issue plus the folder holding the zip.
- **You:** drag the zip into the issue, add what you expected, submit.

### Open logs (Support panel)
- **Does:** opens `%LOCALAPPDATA%\RcDetailer\logs`.

## 6. Where output and errors go

The add-in writes **into the Revit project**, plus its own log and report files.

| What | Where |
|---|---|
| Rebar | Revit Rebar elements, Mark = bar mark, Comments = `Pour: <id>` |
| Run summary, warnings, failed bars | The *RC Detailer* dialog after **Detail rebar** (first 20 failed bars listed as `[FAILED]`) |
| Clash, cover and lap-fit findings | Rebar selected after the run, and shown red/orange in the 3D view `RCD Clashes`. *Lap does not fit between joints* means a lift or bay is shorter than the lap: move the joint in **Pours** (or approve it if you will use couplers) |
| Sheets and views | `RCD-<id>` sheets, `RCD <view>` views (**Make sheets**) |
| Pour recipe, standard, overrides, run state | Extensible storage inside the `.rvt` (saved with the project) |
| Model JSON | The file you choose in **Export model** |
| Engine errors (bad model, crash in the engine) | The add-in's *<command> failed* dialog: `Detailing engine error (<status>): <message>`, with **Report this problem** |
| Log of every run | `%LOCALAPPDATA%\RcDetailer\logs\rcd-<date>.log` (kept 30 days): versions, warnings, engine stages and timings, errors with stack traces |
| Problem reports | `%LOCALAPPDATA%\RcDetailer\reports\rcd-report-*.zip` (report, logs, model JSON), attached to a GitHub issue labelled `revit-report` |
| Revit-side record of everything | Revit journal files: `%LOCALAPPDATA%\Autodesk\Revit\Autodesk Revit 2025\Journals\` (newest `journal.*.txt`) |

## 7. Troubleshooting

- **No RC Detailer tab:** the `.addin` file is not in the version folder Revit reads, or Revit was open while copying. Check `%APPDATA%\Autodesk\Revit\Addins\2025\RcDetailer.addin` exists; restart Revit.
- **"Could not load file or assembly RcDetailer.Revit"** at startup: the DLL is not next to the `.addin` file, or it was built for another Revit version.
- **`DllNotFoundException: rcd_capi`:** `rcd_capi.dll` is missing from the add-ins folder. Rebuild step 1 and copy it over.
- **`[FAILED] ... no rebar bar type for N mm`:** add a Rebar Bar Type named `H<N>` (see 4.1).
- **Wrong bar sizes or counts:** check the RCD parameters are *Integer* (see 4.3).
- **Anything else:** click **Report this problem** in the error dialog (or **Report issue** on the Support panel) and drag the report zip into the GitHub issue it opens.

## 8. Regenerating the icons and pictures

The ribbon icons are SVG files in `revit/RcDetailer.Revit/Resources/Icons/`; the add-in embeds PNGs made from them. To change an icon or refresh the pictures after an engine change:

```bash
cmake --build build --target rcd
RCD_BIN=build/rcd node tools/guide-images/make-images.mjs   # needs Node and Playwright (Chromium)
```

It rewrites the `-16.png` / `-32.png` icons and `docs/images/revit-guide/*.png`. The test models are in `tools/guide-images/models/`.
