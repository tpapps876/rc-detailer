# Revit add-in: build, install and first test

Step-by-step guide for building the add-in from `main`, loading it into Revit and running it on a small model for the first time.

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
4. An **RC Detailer** ribbon tab appears with the Detailing panel.

To update later: close Revit, rebuild, copy the files over again. To uninstall: delete those three files (plus the other copied `.dll`/`.pdb`/`.json` files).

## 4. First test: one column

Use a **new, empty project** (Structural template). The add-in exports *every* wall, floor, structural column, framing member and foundation in the model, whatever its material, so a busy model makes the first run hard to read.

1. **Check rebar bar types.** Manage → (Structure) Rebar → *Rebar Bar Types* (or the Project Browser under Families → Structural Rebar). Each bar size the engine uses needs a type named `H<dia>` (e.g. `H20`, `H8`) or one with that nominal diameter. Defaults use H8, H10, H12, H16 and H20.
2. **Model:** one concrete structural column, e.g. 400×400 from Level 1 to Level 2. Optionally a pad foundation under it.
3. **Design parameters (optional).** Without them the column gets the default 4H20 with H8 links and the run says so. To set your own, add **instance** project parameters to Structural Columns:
   - `RCD Bar Dia`, `RCD Bars Along B`, `RCD Bars Along H`, `RCD Link Dia`, `RCD Cover`, `RCD fck`.
   - Make them type **Integer** (values in mm and MPa). A *Number* parameter is read as a length in feet and converted, which gives wrong values; *Length* is fine for diameters and cover.
4. Click **RC Detailer → Detail rebar**.
5. Expect a summary dialog: rebar created, pours with bar counts, warnings (e.g. "No pour recipe stored: every element is its own pour", "using defaults") and findings.
6. Check in a 3D view: the column has vertical bars and links; each Rebar's *Mark* is set and *Comments* reads `Pour: <id>`.
7. Click **Detail rebar** again: the summary should say the rebar is *unchanged (kept)*, with 0 new.

### Then one beam

- New project: two columns and one concrete beam between them (Structural Framing).
- Beam parameters (instance, Structural Framing): `RCD Bottom Count`, `RCD Bottom Dia`, `RCD Top Count`, `RCD Top Dia`, `RCD Link Dia`, `RCD Link Spacing`, `RCD Cover`, `RCD fck`. Defaults: 3H20 bottom, 2H16 top, H8 at 200.
- Run **Detail rebar**; links should stop at the columns.

### Optional next steps

- **Make sheets** (after Detail rebar): creates `RCD-<id>` sheets and `RCD <view>` views.
- **Pours**: combine/split pours, then run Make parts and Detail rebar again.
- **Export model**: saves the model as JSON so the same run can be reproduced with the `rcd` command line tool (handy when reporting a bug).

## 5. Where output and errors go

The add-in writes **into the Revit project**; it writes no files or log files of its own.

| What | Where |
|---|---|
| Rebar | Revit Rebar elements, Mark = bar mark, Comments = `Pour: <id>` |
| Run summary, warnings, failed bars | The *RC Detailer* dialog after **Detail rebar** (first 20 failed bars listed as `[FAILED]`) |
| Clash and cover findings | Rebar selected after the run, and shown red/orange in the 3D view `RCD Clashes` |
| Sheets and views | `RCD-<id>` sheets, `RCD <view>` views (**Make sheets**) |
| Pour recipe, standard, overrides, run state | Extensible storage inside the `.rvt` (saved with the project) |
| Model JSON | The file you choose in **Export model** |
| Engine errors (bad model, crash in the engine) | Revit's *External Command failed* dialog: `Detailing engine error (<status>): <message>` |
| Revit-side record of everything | Revit journal files: `%LOCALAPPDATA%\Autodesk\Revit\Autodesk Revit 2025\Journals\` (newest `journal.*.txt`) |

## 6. Troubleshooting

- **No RC Detailer tab:** the `.addin` file is not in the version folder Revit reads, or Revit was open while copying. Check `%APPDATA%\Autodesk\Revit\Addins\2025\RcDetailer.addin` exists; restart Revit.
- **"Could not load file or assembly RcDetailer.Revit"** at startup: the DLL is not next to the `.addin` file, or it was built for another Revit version.
- **`DllNotFoundException: rcd_capi`:** `rcd_capi.dll` is missing from the add-ins folder. Rebuild step 1 and copy it over.
- **`[FAILED] ... no rebar bar type for N mm`:** add a Rebar Bar Type named `H<N>` (see 4.1).
- **Wrong bar sizes or counts:** check the RCD parameters are *Integer* (see 4.3).
- **Anything else:** send the dialog text (or a screenshot), the newest journal file and the JSON from **Export model**.
