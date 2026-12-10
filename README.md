# rc-detailer

Host-independent reinforced concrete detailing engine (C++20). UK: EC2 + UK NA, BS 8666.

**The idea:** bars are hosted by the **pour they are cast in**, not by Revit-style elements. Users make their own hosts by combining elements or drawing break lines/planes. Pour sequence then drives starters, laps, BBS batches and pour cards.

## Status: first vertical slice
- Users build pours: one per element, then **combine** and **split** with break planes (levels and plan lines).
- Beams: bottom/top bars with end bobs, lapped across pour joints (poor-bond laps for top bars where EC2 requires), links at 0.75d max stopping at column faces, As,min and shear-link minimum checks.
- Slabs: B1/B2/T1/T2 mats lapped across bay joints (bond per EC2 Fig. 8.2), EC2 spacing and As,min checks.
- Walls: starters in the foundation, vertical lifts spliced at slab pours, horizontal bars outside the verticals lapped at joints, L-bars or (option) U-bars at corners, EC2 9.6 min/max steel and spacing checks.
- Columns: starter bars in the base, one lift of bars per slab pour, EC2 laps, links at EC2 9.5.3 spacings (reduced in lap and slab zones), cross-ties where a middle bar is more than 150 mm from a restrained bar (EC2 9.5.3(6)).
- Integral checks on every run: bar vs bar, bar vs cast-in, bar vs other disciplines (MEP, steel, precast from linked models), and bar vs concrete (bars outside the concrete or in openings; cover below EC2 4.4.1 c_nom - 10 mm), and laps that do not fit between construction joints (a lift or bay shorter than the lap). Common clashes are fixed automatically (links nudged along the member, lower-priority bars cranked or stepped over/under, bars moved clear of cast-ins and obstructions, keeping cover), each fix reported. Remaining findings are ringed red in the drawings and can be approved (`clashRules` in the model); each run marks findings new, still open or resolved since the last run (Revit remembers the last run; CLI `--previous result.json`).
- **Construction systems:** piled foundations (pile caps with U-bar mats and side U-bars, pile projection bars, ground beams anchored into caps) and lift pits (base mats, starters turned into the base, corner U-bars, walls cast together) are recognised by tag, type name, IFC type or geometry and detailed with their own default designs (`systems/`).
- Every bar hosted in its pour; projections into later pours recorded; sequencing checks.
- Outputs: BS 8666 schedule CSV grouped by pour, pour cards, SVG elevations (both wall faces), sections and slab mat plans coloured by host pour.
- **Pours vs detail groups:** pours can hold several separate elements (pads cast together); detail groups share marks across identical members whether or not they're cast together.
- **Detailing zones** on slab layers: strips that replace a layer's bars, or extra bars over a region (e.g. top steel over a column), with priority where zones overlap.
- **Cast-in items** (base plates, HD bolts, anchors, sleeves, ducts) placed in pours, on pour cards, clash-checked against bars.
- **Pour views:** each pour drawn with the pours it interacts with, and their bars, faded.
- **Revit exchange:** JSON model/result format, a C API DLL (`rcd_capi`), and a Revit 2025+ add-in that exports concrete, runs the engine and creates native Rebar hosted per pour. See [docs/exchange-format.md](docs/exchange-format.md).

See [ARCHITECTURE.md](ARCHITECTURE.md).

## Build

Needs CMake 3.20+ and a C++20 compiler (MSVC 2022, GCC 11+, Clang 14+). nlohmann/json is downloaded by CMake. SQLite 3 is needed for project files (Linux: `libsqlite3-dev`; Windows: `vcpkg install sqlite3:x64-windows-static-md` and the vcpkg toolchain), or configure with `-DRCD_WITH_PROJECT=OFF`. Open CASCADE geometry is optional: `-DRCD_WITH_OCCT=ON` (Ubuntu: `libocct-modeling-algorithms-dev libocct-visualization-dev libtbb-dev`).

```bash
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

## Run the example

```bash
./build/rcd --out out                          # built-in column example
./build/rcd --example beam --out out           # beam spanning two columns, cast in two bays
./build/rcd --example wall --out out           # wall on a strip footing under a slab cast in two bays
./build/rcd --write-example model.json         # example as rcd.model/1 JSON
./build/rcd --model model.json --out out       # run any model file
./build/rcd --style Typical --out out          # drawing style: AllBars | SingleLine | Typical | BarRange | SectionOnly
./build/rcd --model m.json --previous out/result.json --out out2   # mark clash findings new / active / resolved
./build/rcd --model m.json --propose-pours m2.json   # m.json with the engine's proposed pours (floors, lifts, kickers)
```

Writes `result.json`, `schedule.csv`, `pour_cards.txt`, `<column>_elevation.svg`, `pour_views/<seq>_<pour>.svg` `sheets/<sheet>.svg` and `sheets.pdf` (every sheet, a page each). Sheets come from the model's `drawings` section (default: one per pour, column, beam and wall elevation sheets, SECTIONS and SLABS mat plans); drawing styles can be set per sheet, view or member in its `presentation` section. Give a sheet a `size` (`A0`..`A4`) for a paper sheet: views placed at one standard scale (1:20, 1:25, 1:50 ...) above a title block filled from `drawings.titleBlock` (company, project, drawn, checked, date, revision, status).

### Project files
A project file (SQLite) keeps the model (pours, overrides, standard, drawings) and every run, so findings are tracked as new / active / resolved automatically and BBS changes are listed between runs.

```
./build/rcd project new job.rcdp --model model.json   # or --example wall
./build/rcd project run job.rcdp --out out --note "issue A"
./build/rcd project export job.rcdp model.json        # edit, then:
./build/rcd project model job.rcdp model.json
./build/rcd project run job.rcdp --out out2
./build/rcd project history job.rcdp
./build/rcd project changes job.rcdp                  # bars added / changed / removed, marks to revise
```

## IFC import

```bash
pip install ifcopenshell
python tools/ifc2rcd/ifc2rcd.py model.ifc -o model.json --recipe my-pours.json
./build/rcd --model model.json --out out
```

- Footings, piles, columns, walls, beams and slabs (concrete or no material) become elements, with their type name, IFC PredefinedType and `RCD_System.Tag` for recognising construction systems; columns become members (design from the `RCD_ColumnDesign` property set).
- Anchor bolts, anchor plates, base plates and anything with `RCD_CastIn.Type` become cast-ins.
- Services (ducts, pipes, trays), steel members and precast units become obstructions the bars are kept clear of (`RCD_Obstruction.Discipline` overrides). `--links services.ifc steel.ifc` adds other disciplines' files (their holding-down bolts become cast-ins).
- Openings (`IfcOpeningElement` voiding a wall or slab) become openings: bars stop at them and trimmers, corner diagonals and (walls) U-bars are added.
- Real shapes: sloped slabs, raking faces and L-shaped walls are sent as solids and detailed on their true geometry when `rcd` is built with `-DRCD_WITH_OCCT=ON` (otherwise they fall back to their bounding box, with a warning). Round columns are recognised and detailed with bars on a circle and shape 75 hoops (`BarCount` in `RCD_ColumnDesign`).
- `--recipe` re-applies your saved pours, detail groups and standard to the fresh geometry. `--ids name` uses element names as ids (readable recipes); the default is GlobalIds.

## Revit add-in (Revit 2025+)

```bat
cmake -S . -B build -DRCD_WITH_PROJECT=OFF && cmake --build build --config Release --target rcd_capi
dotnet build revit\RcDetailer.Revit\RcDetailer.Revit.csproj -c Release
```

Copy `RcDetailer.addin` and the contents of `revit\RcDetailer.Revit\bin\Release\net8.0-windows\` (including `rcd_capi.dll`) to `%APPDATA%\Autodesk\Revit\Addins\2025\`. CI also publishes the built add-in as an artifact. Install, first test and every button: the [user help](docs/user-guide/index.md), also shown inside Revit by the **Help** button.

Ribbon tab **RC Detailer**:
- **Detail rebar:** exports concrete, runs the engine, creates Rebar and updates it in place on re-runs (unchanged rebar is kept, changed replaced, removed deleted); hosts on parts where Make parts has divided the element. Rebar in clash or cover findings is selected and shown red in the `RCD Clashes` 3D view. Edits made to our rebar in Revit are kept: a moved bar (whole-bar move), a changed bar size and a deleted bar become bar overrides, stored with the recipe and replayed by the engine on every run.
- **Pours:** pour editor. Propose a first recipe (floors, lifts, kickers, casting order), then combine, split, sequence and rename pours; the pours are previewed after every step. Save stores the recipe.
- **Load pours:** stores a pour recipe from an `rcd.model/1` file (pour ids = Revit UniqueIds).
- **Set junction:** pick the primary beam (or the wall that runs through), then the other member; or clear the choice. Stored with the recipe.
- **Make parts:** divides walls and floors into parts at the pour joints so rebar is hosted per pour. Re-running re-divides only elements whose pours changed. Run before Detail rebar.
- **Make sheets:** creates or updates `RCD-<id>` sheets and `RCD <view>` views (sections; plans for slab mats and column sections) from the drawing set, with detailing styles applied to the rebar (run Detail rebar first). Paper sheets use a title block type with the size in its name (e.g. "A1"), the engine's view scale and placing, and fill drawn by, checked by and issue date.
- **Reset bars:** undoes the kept edits of the selected rebar (or, with nothing selected, all of them, bringing deleted bars back); the next Detail redetails them.
- **Approve clashes:** approves the clash/cover findings of the selected rebar; later runs report them as approved. Stored with the recipe.
- **Standard:** company-standard switches (opening diagonals and U-bars, corner U-bars, clash fixing and cranks, shift limits); stored with the recipe; middle state / blank keeps the engine default.
- **Export model:** writes the model as JSON for the CLI.

Panel **Support**:
- **Report issue:** for a problem without an error message (wrong bars, a missing view). Asks for one line, runs the engine on the current model, writes a report file and opens a prefilled GitHub issue; drag the report file (its folder opens) into the issue and submit.
- **Help:** opens the help panel (docked in Revit, offline, searchable). While it is open it turns to the page of each button you click.
- **Open logs:** opens `%LOCALAPPDATA%\RcDetailer\logs`. Every command run is logged there (one file per day, kept 30 days): Revit, add-in and engine versions, warnings, the engine's stages and timings, and any error with its stack trace.

When a command fails, its dialog shows the error and offers **Report this problem** (same as Report issue, with the error and stack trace filled in); result dialogs offer it too. The CLI writes the engine log to `run.log` in the output folder.

Cast-ins come from structural connection plates/anchors, and from generic models or specialty equipment with a text parameter `RCD Cast In` (`BasePlate`, `HoldingDownBolt`, `Anchor`, `Sleeve`, `Duct`, `Other`).

Detailing zones are generic models with a text parameter `RCD Zone Layer` (`B1`, `B2`, `T1`, `T2`) plus `RCD Zone Mode` (`replace` / `add`), `RCD Zone Dia`, `RCD Zone Spacing` and `RCD Zone Priority`; the zone is the element's box. In IFC, use an `RCD_Zone` property set with the same fields (`Layer`, `Mode`, `Dia`, `Spacing`, `Priority`).

Obstructions come from loaded Revit links: ducts, pipes, trays, conduit, fittings and mechanical equipment (MEP), and structural framing / columns whose structural material is steel (Steel) or precast concrete (Precast). A text parameter `RCD Discipline` (`MEP`, `Steel`, `Precast`, `Other`, or `None` to skip) overrides this and tags generic models. Straight runs are sent in their own axes, so skewed ducts and braces are not approximated by a large box.

Beam design: `RCD Bottom Count`, `RCD Bottom Dia`, `RCD Top Count`, `RCD Top Dia`, `RCD Link Dia`, `RCD Link Spacing`, `RCD Cover`, `RCD fck`. IFC: property set `RCD_BeamDesign` (`BottomCount`, `BottomDia`, `TopCount`, `TopDia`, `LinkDia`, `LinkSpacing`, `Cover`, `Fck`).

Slab design: `RCD B1 Dia`, `RCD B1 Spacing` (and B2, T1, T2), `RCD Cover`, `RCD fck`; IFC `RCD_SlabDesign` (`B1Dia`, `B1Spacing`, ..., `CoverBottom`, `CoverTop`, `Fck`). Wall design: `RCD Vertical Dia/Spacing`, `RCD Horizontal Dia/Spacing`, `RCD Cover`, `RCD fck`; IFC `RCD_WallDesign` (`VerticalDia`, `VerticalSpacing`, `HorizontalDia`, `HorizontalSpacing`, `Cover`, `Fck`).

Column design comes from optional instance parameters `RCD Bar Dia`, `RCD Bars Along B`, `RCD Bars Along H`, `RCD Bar Count` (round columns), `RCD Link Dia`, `RCD Cover`, `RCD fck`. Elements that are not boxes (sloped floors, raking faces) are sent with their real shape; round columns are recognised from their geometry.

The example is a 400×400 column (8H20, H8 links, C32/40) on a pad base, through a level 1 slab (cast in two bays split by a break line) to a roof slab.
