# Architecture

Host-independent RC detailing engine. A bar's host is the **pour it is cast in**, not a Revit/IFC element.

## Principles

- **Core has no I/O, UI or host-app code.** The engine is a library; CLI, desktop UI and the Revit add-in are thin front ends.
- **Dependencies point one way:** `app → project → exchange → io → core`, `capi → exchange`, `examples → core`, `app → occt → core`. Core never includes from any other module.
- **Every host app (Revit, IFC, UI) talks to the engine through one contract:** versioned JSON over a tiny C ABI ([docs/exchange-format.md](docs/exchange-format.md)). No host-app types cross into the engine.
- **Third-party libraries stay at the edges.** Core has no dependencies; `exchange` uses nlohmann/json; `project` uses SQLite (optional, `RCD_WITH_PROJECT`); `occt` uses Open CASCADE (optional, `RCD_WITH_OCCT`).
- **Rules are pure functions** (`codes/`): EC2 UK NA and BS 8666 values in, numbers out. Easy to test against hand calcs.
- **Generation and hosting are separate steps.** Detailers create bars from members + pours; hosting then decides which pour owns each bar. Neither knows about the other's internals.
- **Modern C++20, RAII, value types.** No raw `new`/`delete`, no globals, no singletons. Errors in user input throw `std::invalid_argument`; detailing problems are returned as `Issue`s, not thrown.
- **Every rule has a unit test** with a hand-checked value (see `tests/`).

## Layout

```
core/                    rcd_core: the engine (no I/O)
  include/rcd/
    geometry.hpp         Vec3, Box3, Plane, Piece (convex: box clipped by planes), Solid (union of pieces), BreakPlane, span maths
    model.hpp            ConcreteElement, Pour, Column, Bar, Issue, Model
    engine.hpp           runDetailing(): the single entry point for front ends
    log.hpp              Logger / LogSink / LogStage: the engine's run log, written to a sink the front end supplies
    codes/ec2.hpp        EC2 + UK NA: bond, laps, column link rules
    codes/bs8666.hpp     shape codes, radii, scheduling lengths
    systems/recognition.hpp    construction systems: which system and role each element plays (tag, mapping, host data, geometry)
    systems/library.hpp        what each system brings: member templates, default designs, its own standard settings
    hosting/pour_builder.hpp   users make hosts: combine elements, split with break planes
    hosting/pour_proposal.hpp  a first pour recipe from the elements (floors, lifts, kickers, casting order)
    hosting/pour_hosting.hpp   assign each bar to its pour; sequencing checks
    hosting/export_host.hpp    pick one source element per bar for Revit/IFC export
    hosting/pour_relations.hpp cast-in items placed in pours; how pours interact (joints, shared bars)
    detailing/overrides.hpp        the engineer's bar edits (remove, move, resize), applied after detailing
    detailing/zones.hpp            user detailing zones: slab strips and added bars, by priority
    detailing/column_detailer.hpp  column bars: starters, lifts, laps, links, cross-ties (EC2 9.5.3(6))
    detailing/beam_detailer.hpp    beam bars: top/bottom with end bobs, laps at joints, links stopping at columns
    detailing/slab_detailer.hpp    slab mats B1/B2/T1/T2, lapped at bay joints
    detailing/wall_detailer.hpp    wall verticals (starters, lifts) and horizontals outside them
    detailing/pile_cap_detailer.hpp  piled foundations: pile cap U-bar mats and side U-bars, pile projection bars
    detailing/bar_runs.hpp         split a straight run of bars at joints by pour sequence (beams, slabs, walls)
    detailing/vertical_runs.hpp    splice levels and starter pour for vertical bars (columns, walls)
    checks/bar_checks.hpp          checks on every bar (stock length)
    checks/clash.hpp           clashes: bars vs keep-outs (cast-ins, obstructions), bar vs bar (segment distance < sum of radii)
    checks/lap_checks.hpp      joint checks: laps that do not fit between joints (three bars at a section, a bar inside its lap)
    checks/cover.hpp           bar vs concrete: bars outside the cast concrete (pours less openings), cover below EC2 c_nom - 10 mm
    detailing/junctions.hpp    where members meet: slab top mat over beams/columns, slab free edges
    detailing/openings.hpp     openings in walls/slabs: bars cut at cover, trimmers, corner diagonals, wall U-bars
    detailing/clash_resolver.hpp  automatic clash fixes after marking: nudge links, step lower-priority bars
    detailing/marking.hpp      bar marks, shared across detail groups
io/                      rcd_io: outputs (BBS CSV, pour cards, column elevation, pour views with faded context)
  sheet_layout.hpp       paper sizes (A0..A4), frame and title block strip, views placed at one standard scale
  pdf_writer.hpp         PDF from the writers' SVG subset (no third-party library)
  presentation.hpp       detailing styles (AllBars, SingleLine, Typical, BarRange, SectionOnly) and style resolution
  drawing_set.hpp        sheets of views (pour views, column/beam/wall elevations), one SVG per sheet
  src/bar_painter        internal: draws bars in the resolved style, shared by every drawing writer
exchange/                rcd_exchange: rcd.model/1 and rcd.result/1 JSON (nlohmann/json)
capi/                    rcd_capi: shared library with a C ABI (rcd_run, rcd_propose_pours) for P/Invoke
revit/RcDetailer.Revit/  C# Revit 2025+ add-in (.NET 8): thin host over rcd_capi
  Native/                P/Invoke wrapper
  Exchange/              DTOs mirroring the JSON schemas
  RevitIO/               Revit → model (ConcreteExporter; linked models → obstructions, ObstructionExporter), result → Rebar updated in place (RebarWriter), pour cuts → parts (PartsWriter), findings → `RCD Clashes` 3D view (ClashHighlighter), drawing set → sheets/section views (SheetWriter), edited rebar → bar overrides (EditReader), extensible storage (ProjectStore)
  Native/Engine          the one way commands run the engine: DTOs in/out, engine log into the run log
  Commands/              RcdCommand (base: run log, failure dialog), Detail rebar, Make parts, Make sheets, Pours, Load pours, Set junction, Reset bars, Approve clashes, Standard, Export model, Report issue, Open logs, Help
  Diagnostics/           Revit-free: RunLog (per-run log file), IssueReport (report bundle zip, prefilled GitHub issue link)
  Help/                  Revit-free help content: HelpGuide (guide.json contents, command → page, link resolution, search), HelpMarkdown (Markdig dialect, heading ids), IHelpSource (embedded resources / folder)
  Resources/Icons/       ribbon icons: SVG sources, embedded 16/32 px PNGs made by tools/guide-images
  UI/Help/               help panel: HelpPanel (Revit dockable pane provider), HelpPane (WPF: toolbar, contents/search list, page), HelpDocumentRenderer (Markdown → FlowDocument)
  UI/                    WinForms dialogs (StandardForm: standard switches, middle state = engine default; PourEditorForm: recipe steps + engine preview; Prompt), ReportDialog (result / failure dialogs with "Report this problem")
revit/RcDetailer.Revit.Tests/  xunit tests of the add-in's Revit-free code (net8.0, no Revit or Windows needed)
tools/ifc2rcd/           IFC → rcd.model/1 importer (Python, IfcOpenShell), fixture builder and tests
tools/guide-images/      ribbon icon PNGs and the help's illustrations, from real engine runs of small test models (Node, Playwright)
docs/exchange-format.md  the engine ↔ host contract
docs/user-guide/         the user help (Markdown + guide.json + images): install, first test, every button; embedded in the add-in and shown in its help panel
examples/                rcd_examples: sample models (stand-ins for IFC import)
project/                 rcd_project: SQLite project file (rcd.project/1): the model document plus the history of runs
                         (open finding keys, bar id/mark/pour/signature per run); compareRuns lists bars added /
                         changed / removed and the marks to revise. The engine stays stateless: the last run's keys
                         go back in as ClashRules::previousKeys.
occt/                    rcd_occt: Open CASCADE solids behind the Solid queries; any-angle splits; real solids to engine boxes
app/                     rcd CLI (main: run a model; project_command: `rcd project ...`; cli_common: shared outputs)
tests/                   unit tests (tiny built-in harness, no deps)
```

## Revit round trip

```
Revit elements ──ConcreteExporter──► rcd.model/1 (+ pour recipe from ProjectStore)
      ▲                                     │ rcd_run (rcd_capi.dll)
      │                                     ▼
   Rebar ◄──RebarWriter── rcd.result/1 (bars, host pour, export host, marks)
```
- **Pours live in the engine, stored in Revit.** The pour recipe (combine/split/sequence operations) is saved in the Revit project (extensible storage) and replayed against live Revit geometry on every run.
- **Engine is master for rebar, updated in place.** Each Rebar is tagged with its engine bar id, pour, mark and the engine's bar `signature` (hash of dia, role, host pour, export host and path to 0.1 mm). A re-run keeps rebar whose signature and host are unchanged (refreshing its mark), replaces changed ones and deletes rebar whose bar has gone, so tags, dimensions and views on unchanged rebar survive. Rebar hosts come from `exportHost` (host follows the pour, member wins ties).
- **Parts per pour.** The result lists `partCuts`: for each element, where different pours meet inside it (`hosting::elementCuts`, with each cut's extent, so a stepped joint cuts only part of it). Make parts divides walls and floors (the Revit part kinds that can host rebar) along them in one sketch through the element's middle; Detail rebar then hosts each bar on the part of its export host holding most of the bar. Run Make parts before Detail rebar (dividing deletes rebar in the divided parts). Each element's cuts carry a `signature`, stored on the element: Make parts skips elements whose signature still matches, re-divides those whose pours changed, removes our parts from elements no longer cut, and leaves parts made by hand alone.
- **Pour editor.** The Pours button edits the stored recipe: **Propose** (the engine's recipe for the live model, replacing the steps), combine (selected pours, or pours of elements picked in Revit), split, sequence, rename, remove and reorder steps. Every change re-runs the engine on the live model to preview the pours (`PourRecipe` builds the ops; the form is Revit-free). Save stores only the recipe.
- **Sheets follow the engine's drawing set.** `rcd.result/1` carries each view's region (`box`, `lookAlong`) and resolved style, so Revit makes the same views without re-deriving geometry. `SheetWriter` finds or creates sheet `RCD-<id>` and view `RCD <view id>`: a section for X/Y (section box = region, viewer on the low-coordinate side) or a structural plan for Z (level at or below the cut, view range = the slice), places views on the sheet, and maps styles: SingleLine → Coarse detail level, AllBars/Typical → Fine; Typical hides non-typical rebar; member styles override per member (detail level is per view, so a SingleLine member in a Fine view is reported); bars not hosted by a pour view's pour are halftone.
- **Planned:** pull Revit-side edits back as overrides.

## Logging and issue reports

```
core LogStage / Logger ──► LogSink (front end's) ──► rcd_capi: rcd.log/1 JSON ──► RunLog ──► %LOCALAPPDATA%\RcDetailer\logs\rcd-<date>.log
                                                     CLI: <out>/run.log                 │ failure or "Report issue"
                                                                                        ▼
                                          report zip (report, run log, today's log, model.json) + prefilled GitHub issue
```
- **Core logs through an interface, never to a file.** `runDetailing(model, log)` takes a `Logger` (a non-owning handle to a `LogSink`); a default `Logger` drops everything, so nothing changes for callers that do not log. No globals: the sink is passed in.
- **Stages are RAII.** `LogStage` writes `done` with the elapsed time when a stage ends, or `failed` at ERROR when it is left by an exception, without catching it. Each member is its own stage (`detail column C1`), so a crash names the member.
- **The log is not the result.** Detailing problems stay `Issue`s in `rcd.result/1`; the log says what the run did. It crosses the C API as `rcd.log/1` (`rcd_run_with_log`), returned on failure too.
- **Revit:** every command derives from `RcdCommand`, which opens a `RunLog` (one line per event, tagged with a run id, in a daily file kept 30 days) and logs Revit / add-in / engine versions, warnings, the engine log and any exception with its stack. Failures and result dialogs offer **Report this problem**; the ribbon's Support panel has **Report issue** (for wrong results without an error) and **Open logs**.

## User help

- **One source, shipped with the build.** The help is Markdown in `docs/user-guide/` (readable on GitHub), with `guide.json` for the contents order and each command's page. The add-in embeds it (`RcDetailer.Revit.Guide/<path>` resources), so every build carries the help for its own version and it works offline. No website.
- **Content and display are separate.** `Help/` (Revit- and WPF-free, tested) loads pages, resolves links, searches and maps commands to pages. `UI/Help/` only displays: `HelpPanel` registers a Revit dockable pane at startup; `HelpPane` is plain WPF; `HelpDocumentRenderer` turns Markdig's syntax tree into a FlowDocument.
- **Help follows the user.** `RcdCommand` turns an open help panel to the running command's page (`guide.json` `commands`). Revit's F1 contextual help can only open a URL or CHM file, so it is not used. `HelpPanel.Current` is the one object kept from startup, because Revit creates commands itself.
- **Accessible.** System font, size and colours (follows text scaling and high contrast), keyboard shortcuts, heading levels and picture alt text exposed to screen readers, zoom with Ctrl+wheel. Tests fail if a command has no page, or a link, anchor, picture or alt text is missing, or heading levels skip.
- **Kept current.** Every user-facing PR updates the matching page and `whats-new.md` (rule in CLAUDE.md).
- **Reports need no credentials in the add-in.** `IssueReport` writes a zip (report, this run's log, today's log, the last model sent to the engine) to `%LOCALAPPDATA%\RcDetailer\reports`, opens its folder, and opens a GitHub new-issue page with title, environment and the last log lines filled in (label `revit-report`, URL kept under 7 KB). The user drags the zip in and submits. Trade-off: one click and a drag per report, instead of a silent upload, which would need a token in the add-in or a relay service to hold it.

## Data flow (engine)

```
Model ──► systems::recognise ──► systems::withTemplates (members + default designs) ──► normalised model

ConcreteElements (IFC/Revit)  ──►  PourBuilder replays pourRecipe (combine / split / sequence)  ──►  Pours
                                                                                   │
Members + design (Column, ColumnDesign) ──► detailing::detailColumn ──► Bars ◄─────┘
                                                                         │
                                         hosting::assignHosts ◄──────────┘
                                                 │
          hosting::checkSequencing, hosting::sourceElementHost, detailing::assignMarks
                                                 │
                                          DetailingRun ──► io:: BBS per pour, pour cards, SVG
```

## Key concepts

### Pours are the hosts
- The model stores the user's **pour recipe** (a list of operations), not the pours themselves, so pours are rebuilt on every re-import.
- `PourBuilder` starts with one pour per element (Revit-like), then replays the user's operations:
  - **combines** elements/pours into one host (e.g. slab + the column heads cast with it);
  - **splits** a host with a **break plane** (levels = horizontal construction joints; plan break lines = vertical joints, e.g. slab bays).
- Pours carry a **sequence** (casting order) and a **kind** (Foundation / Vertical / Horizontal).
- Where pours overlap (junction concrete from overlapping imported elements), the **earliest pour owns the overlap**.

### Proposed pours (a starting recipe)
- `hosting::proposePours(elements, PourRules)` (facade `rcd::proposePours(model)`) writes a first recipe from the elements alone; the user edits it like any other. It is only ever a proposal: the engine never applies it on its own, so a run without a recipe is unchanged (one pour per element).
- Rules: slabs and beams whose level bands overlap are one **floor** pour (`L1`, `L2` ... bottom up); each base / pile cap its own pour; a column or wall that touches a floor or base in plan is split at the **soffit** (the deepest touching member), the **node** up to its top and a **kicker** (`standard.kickerHeight`, 75 mm) above its top are cast with that floor / base; wall lifts over `standard.maxWallLift` (3.5 m) are split into equal lifts. Node beats kicker beats lift where they overlap; neighbouring bands of the same pour are not split.
- Casting order by level (a lift's top joint, a floor's or base's top): verticals come before the floor above; ties go foundation, lift, floor.
- Ids: short element ids are kept (`C1-lift1`); long ones (Revit UniqueIds, IFC GlobalIds) become `C1`, `W1`, `F1` ... by kind and position, so the pour editor and Rebar comments stay readable. Every split cuts strictly inside its pour, so replaying the proposal never throws.
- Not yet: slab bays by maximum pour area along gridlines, and joints placed by shear (spec "Joint checks"); split floors by hand in the pour editor.
- Hosts: `rcd_propose_pours` returns `rcd.recipe/1`; Revit's pour editor **Propose** button replaces the steps with it (nothing stored until Save); CLI `rcd --propose-pours out.json` writes the model with the proposed recipe.

### Construction systems
- A construction system (Phase 0: `PiledFoundation`, `LiftPit`) is a known way of building part of a structure, with its own members, default designs and rules. `systems::recognise(model)` gives each element a `SystemRole` (`PileCap`, `Pile`, `GroundBeam`, `LiftPitWall`, `LiftPitBase`), saying how it was found (`RecognisedBy`) and why; it is pure and runs first in `normalised`.
- Recognition order, first wins: (1) the user's tag (`ConcreteElement::systemTag`, Revit `RCD System`, IFC `RCD_System.Tag`; `None` opts out); (2) the company's type-name table (`Model::systemMappings`, `pattern` with `*`, case-insensitive) then the shipped one (`systems::shippedMappings`: pile cap, pile, ground / foundation / tie beam, lift pit); (3) host data (IFC PredefinedType `PILE_CAP`, `FOOTING_BEAM`, IfcPile = `PILE`); (4) geometry: a slender foundation (height at least 3 x its plan size) hanging under a foundation is a pile and that foundation its cap; a foundation family with slender pieces below its body is a cap with nested piles; a beam meeting a pile cap is a ground beam; walls standing on a base and covering at least half of each side of a box no larger than `standard.liftPitMaxPlan` (5 m), no taller than `standard.liftPitMaxDepth` (2.5 m) above the base, are a lift pit (instances `LP1`, ...). A role must suit the element's kind (a wall cannot be a pile cap); a tag or mapping that does not is a warning and is ignored.
- `systems::withTemplates` adds a member for each recognised element that has none (named by the element id when short, else `PC1`, `P1`, `GB1`, `LPW1`, `LPB1`), with the system's default design (`systems/library`). A member the host sent with `designDefault` (no design parameters) gets the system's design; a designed member is kept as it is. Idempotent.
- Each system reads its own standard settings (`systems::standardFor`): lift pit walls use `liftPitCornerUBars` (on) for their corners.
- Piled foundations (`detailing/pile_cap_detailer`): caps get bottom U-bar mats both ways (legs up the faces, under the top mat), a straight top mat and horizontal side U-bars in pairs (a closed ring of two Us), cover 75; piles get `barCount` projection bars on a circle at cover, lapped with the pile cage below the head and anchored lb,rqd (EC2 8.4.3, good bond) into the cap, stopping under the top mat (a shorter fit is a warning). Ground beams are beams: an end reaching into a cap anchors inside the cap's bottom mat and side U-bars (`beamContext`), a beam running through laps through it, and links stop at the cap faces. Clash priority: cap bars give way to everything (rank 0), pile bars never move (rank 5).
- Lift pits: walls and base are ordinary walls and slabs with the system's designs (walls H16 / H12 at 200, cover 50; base H16 at 200 both mats, cover 75 under, 50 over). Walls at a base's edge turn their outer-face starter feet into the base (`detailWall`; the other face's feet sit one bar higher, and walls along Y two bars above walls along X, so feet cross clear at the corners). Proposed pours cast a pit's walls together, lift by lift (`PourRules::castTogether`), so the corner U-bars are cast in one go.
- Result: `DetailingRun::systems` (JSON `systems[]`); Revit lists them in the Detail rebar summary.
- Not yet: the colour-coded confirmation screen before detailing, BS 8102 crack-width checks for water-retaining walls, heave voids and pile cages below the head.

### Hosting rule
- A bar is hosted by the **earliest-sequenced pour it passes through** (where it is first fixed and cast).
- Length in later pours is recorded as **projections** (starters / lap lengths), per pour.
- `checkSequencing` flags any bar whose host is later than a pour it passes through (only possible via manual override).

### Pours vs detail groups (two separate descriptors)
- **Pour** = physical: what is cast together, when. Drives hosting, starters, laps, BBS batches. Can hold several separate elements (e.g. pads cast in one go).
- **Detail group** = logical: members detailed as one (shared marks, "No. of mbrs" on the BBS), whether or not they are cast together. A member that differs from its group is flagged and keeps its own marks.
- An element is in exactly one pour and at most one detail group.

### Cast-in items
- Base plates, HD bolts, anchors, sleeves, ducts. Placed in the earliest pour they sit in or touch (overridable), listed on pour cards, checked for clashes with bars.

### Detailing zones
- `Model::zones` (`DetailingZone`): a region where one slab layer (B1, B2, T1, T2) is detailed differently. `replace` gives strips (the layer's bars inside the region's band use the zone's size and spacing, full length); `add` lays extra bars midway between the layer's bars over the region (top steel over supports), stopping short of free-edge U-bar legs.
- `detailing/zones.hpp` is the pure layout: `layerBands` (priority, then order), `bandPositions` (each band at most its spacing, half a spacing in from a shared edge), `addedPositions`, `resolveAdds`. No zones = the old layout exactly.
- A layer is as thick as its largest bar, zones included (`zonedDesign`): inner mats, U-bars, column link keep-outs and the top-mat depth other members bob under all use it.
- Hosts: Revit generic models with `RCD Zone Layer` (+ Mode, Dia, Spacing, Priority); IFC products with an `RCD_Zone` property set.

### Bar overrides (the engineer's edits)
- `Model::barOverrides` (`BarOverride`: bar id, `remove` / `move` offset / `diameter`): applied by `detailing::applyOverrides` right after the detailers, so hosting, marks, schedules and checks see the edited bars. A resize keeps the centreline and redoes the shape where it can (00/11/21 from the path, 51 grown by the change); a size must be a BS 8666 size (`bs8666::standardSize`).
- Moved and resized bars are `Bar::userEdited`: `resolveClashes` moves the other bar, or neither when both are edited (the clash stays for the checks).
- Overrides whose bar has gone are reported as stale, never silently dropped.
- Revit (`EditReader`): compares each rebar whose stored signature equals the bar's signature this run (so the difference is the engineer's) with the bar: a uniform centreline shift > 1 mm is a move, another bar type size a diameter; a bar written last run (`ProjectStore` written ids) whose rebar is gone a removal. Detail merges them into the stored overrides (moves add up), runs again and writes. Reshaped rebar is reported and redetailed. **Reset bars** clears them.

### Obstructions (other disciplines)
- `Model::obstructions`: MEP, steel and precast elements from linked models (Revit links, IFC). Box plus optional real shape (pieces or brep, like elements). Never detailed or hosted.
- Cast-ins and obstructions both become `checks::KeepOut` zones (key, label, solid, clearance): one clash check (`keepOutClashes`, key `castin:<id>|<mark>` / `obstruction:<id>|<mark>`) and one resolver path (`resolveClashes` moves bars clear, up to `maxCastInShift`). Clearances: `clashRules.castInClearance`, `clashRules.obstructionClearance`.
- A bar hits a zone when its centreline enters the zone grown by bar radius + clearance (`grown`: each piece's box and cuts pushed out).

### Pour interactions and views
- `hosting::interactions` finds the pours a pour meets (joints) or shares bars with.
- Pour views draw the focus pour solid and those pours, their bars and cast-ins faded (e.g. pad with the column lift and ground slab above).

### Paper sheets and PDF
- A sheet with a `size` (A0..A4, landscape) is laid out by `io::layoutSheet`: 20 mm binding margin, 10 mm elsewhere, a 40 mm title block strip along the bottom; views left to right in rows at the largest standard scale (1:1 .. 1:2500) at which they all fit. Each view's extent comes from its SVG size and `data-scale` (px per model mm), so the paper scale is exact.
- The title block (`DrawingSet::titleBlock`: company, project, drawn, checked, date, revision, status; per-sheet revision) is drawn with the sheet title, drawing number (sheet id), scale and size.
- `io::pdfFromSvg` turns the sheets' SVG into one PDF (a page per sheet). It reads only the subset the writers emit (listed in its header) and reports anything else, so drawings stay one code path; opacity is blended over white, text is Helvetica.
- The result carries each paper sheet's size, scale and view places; Revit picks a title block type whose name has the size in it, sets the view scale, places viewports at the engine's centres and fills drawn / checked / issue date.

### Detailing presentation styles
- Styles: `AllBars` (every bar at true width), `SingleLine` (every bar as a thin line), `Typical` (one representative bar per mark per pour, with a range line and "n x mark" label), `BarRange` (schematic: the range line and label only), `SectionOnly` (bars left out of every view but sections, where they show as cut dots).
- Revit: BarRange hides the bars and draws each set's range (result `bars[].range`) as a detail line and text note, tagged so a rerun replaces them; SectionOnly shows bars in Section views only.
- Set at project, sheet or view level and overridable per member. Resolution: member > view > sheet > project (`io::resolveStyle`).
- Presentation only: the engine, the BBS and the Revit rebar are unchanged by style. Lives in `io/`, never `core/`.
- Every drawing writer paints bars through `bar_painter`, so a new style is added in one place.
- Stored in the model JSON as `presentation` (see exchange format); CLI `--style` sets the project default.
- Sheets and views (`io/drawing_set`): a drawing set is sheets, each holding views (`PourView` of a pour, `ColumnElevation` / `BeamElevation` / `WallElevation` of a member, wall elevations showing the near face or (`face: Far`) the far face seen from its own side; `Section` across a beam/wall or through a column; `SlabPlan` of a slab's bottom or top mat). Sheet and view ids are the keys styles are set on. Stored as `drawings` in the model JSON; without one the default is a sheet per pour, COLUMNS / BEAMS / WALLS elevation sheets, SECTIONS and SLABS. Each sheet is one SVG with its views placed side by side under a title block; unknown targets are reported and skipped.
- Sections and plans (`io/section_svg`): one `SectionCut` (axis-aligned plane, slice depth beyond it, window). Bars crossing the plane are dots; bars wholly in the slice are projected in the view's style (sections: the nearest bar per member/mark, i.e. one link; slab plans: every bar of the slab, so Typical gives one bar plus range line per set). `io::sectionCut` derives the cut from a view; `viewRegion` reuses it, so the SVG and the Revit view frame the same slice.

### Junction hierarchy (so far)
- Column > beam: column bars and links run through the beam-column node; beam links stop at column faces; beam longitudinal bars run through.
- Slab > beam top bars: where a designed slab is flush with a beam top, the slab top mat passes over and the beam top bars and links drop below it (top cover = slab cover + T1 + T2).
- Column head into slab: under a flush designed slab, the top lift stops below the slab top mat and bobs inwards (shape 11). Leg from EC2 8.4.4 (alpha1 = 0.7 x lb,rqd at fyd, less the embedment), at least r + 6 dia.
- Slab free edges (EC2 9.3.1.4): an edge with no element touching it over half its length gets U-bars, legs 2h, between the perpendicular bars; edge-parallel bars move inside the U. Switch off per slab with `freeEdgeUBars`.
- Wall head into slab: both faces stop under the slab top mat and bob towards the side the slab extends; the face away from the slab bobs over the other (one bar higher). Same EC2 8.4.4 leg rule as columns. Horizontals stop below the bobs.
- Primary > secondary beam: of two perpendicular beams that meet, the deeper is primary (then longer span, then id). The secondary's bottom bars sit on the primary's, its top bars under the primary's, its links shrink to wrap them, and an end framing into the primary anchors inside the primary's bars (cover + link + bar from its far face). Built by `beamContext`.
- Column > beam: beam bars end inside the column's links (column cover + link from its far face); top bar bobs sit inside the bottom bar bobs.
- Column links clear the bars of beams and slab mats through the column (`ColumnContext::keepOut`): a link in a band moves down below it.
- Starter feet and head bobs point out of the bar's own face (no foot crosses another bar); head bobs go outwards into the slab where it extends far enough, else inwards. A wall at the edge of its base turns that face's feet into the base, under the other face's feet (one bar higher; walls along Y two bars above walls along X so corner feet cross clear).
- Slab bars parallel to a beam inside the slab step off the beam's bar lines (`SlabContext`), clearing its end bobs.
- Wall T-junctions and L corners: the stem's horizontals run through the through wall and turn along its far face, just inside its far verticals, with a lap-length leg (non-contact lap with the far-face bars). Legs turn away from the stem's centre, or back across at an L corner, where the crossed face turns one bar earlier. Stem verticals stop at the through wall's face; stem horizontals sit one bar above the through wall's; the through wall's verticals step off the stem's bar lines. At an L corner the shorter wall is the stem.
- Openings (`Model::openings`, hosted by a wall or slab element): every bar whose main segment passes through the opening (grown by cover) is cut, its bobs kept on the remaining pieces. Trimmers replace the cut bars per layer (direction, level, size): half each side, opening + 2 lbd long (lb,rqd at fyd, EC2 8.4.3), at EC2 8.2 clear spacing, stepping off existing bars; sides at a member edge (a door at the wall base) get none. Corner diagonals (company standard `openingDiagonals`, on by default): one per face per corner at 45 deg, 2 lbd long, clear of the opening grown by cover, just inside each face's innermost layer; none at corners on a member edge. Wall openings also get U-bars (standard `wallOpeningUBars`, on by default): wherever a bar is cut on both faces, a U across the thickness at cover from the opening face, legs a tension lap back along the faces (coaxial with the cut bars, i.e. laps); bars stop, trimmers start and diagonals sit 2 x the largest bar further out so the U fits. Applied last in the slab and wall detailers.
- Wall L corners: horizontals turn along the through wall's far face (L-bars), or with standard `wallCornerUBars` run straight to 2 dia short of that line and one U per level closes the end, legs lapping the faces. T junctions always use L-bars.
- User junction overrides (`Model::junctions`: members a/b, primary) replace the automatic choice of primary beam or through wall; stored with the pour recipe (Revit and IFC `--recipe` carry them); set in Revit with the Set junction command (pick primary, then the other member). At a T the geometry decides which wall can be the stem. Bad overrides are reported.
- Each detailer takes a `*Context` built from the whole model (`columnContext`, `beamContext`, `slabContext`, `wallContext`), so the junction rules sit in one place per member and detailers stay pure.
- `detailing/junctions` answers the geometric questions; the engine passes the answers to each detailer, so detailers never look at other members.
- Bar-to-bar clash check runs on every result; laps are coaxial in the prototype, so coaxial bars of the same member are treated as laps, not clashes. One warning per pair of marks.
- Chains of wall junctions: a wall framing into a stem keeps clear of the stem's levels as moved off its own through wall, and so on along the chain (`resolvedLevels` / `stemKeepOuts`, recursive); a closed ring of walls is cut where it loops (that wall taken at its unmoved levels).
- Not yet: cross junctions (two stems meeting one wall at the same place from opposite sides) only keep clear of the through wall, not of each other.

### Laps follow pours, not elements
- Column splice levels = the column base + the top of every Foundation/Horizontal pour the column passes through, where that pour actually casts the concrete at the column (a ground slab poured later round the column is not a splice).
- Kickers: where the member's foot is cast with a support pour (a kicker cast with the base, a ground slab cast round it first, a base it is modelled into), its bars start at the top of that concrete (`startLevel`, climbing through each support pour that owns the foot): starters lap above the kicker. Same for walls.
- Joint checks (`checks::lapFit`, after marks): a lift or bay shorter than the lap makes three coaxial bars of one member overlap (`lapfit:<a>|<b>|<c>`), and a stretch after a joint shorter than the lap leaves a bar wholly inside the one it laps with (`lapinside:<inner>|<outer>`). Warnings with bars and place, tracked and approvable like clashes. Not checked: lap stagger (every lap is sized as 100% lapped, EC2 8.7.2(4) for one layer) and joints in high-shear zones (needs member actions).
- Horizontal runs (beams; slabs and walls next) are split where ownership changes along the run: the earlier pour's bars project by the lap, the later pour's bars start at the joint (`bar_runs`).
- Lap bond conditions follow EC2 Fig. 8.2 (top bars in deep sections use poor bond).
- Edit the pours and the laps, starters and BBS batches move with them.

## Geometry kernel
- Core stays dependency-free and exact for what concrete is: `Solid` = union of convex `Piece`s, each a box clipped by planes (`Piece::clipped`; the box is always the tight bounds). Plain boxes stay boxes, so box models run exactly as before (same results byte for byte).
- Pieces cover sloped soffits and tops, raking / skewed construction joints (`BreakPlane::tilted`, `Solid::split(Plane)`), and polygonal or round sections (`prismPiece`, `roundPiece`: a 32-gon inscribed in the circle, so cover checks are never optimistic).
- Queries: `clip`/`spans` (Cyrus-Beck against the cuts), `contains`, `topAt`/`bottomAt`, `section` (a convex polygon, drawn by the views), `volume` (Simpson per band between vertex levels: exact), `intersect` (overlap with volume; touching is not overlapping).
- Cover (`checks::Concrete::depth`) also measures along the normals of sloped faces, so cover under a sloped soffit is the true perpendicular cover.
- `elementCuts` works on pieces: a raking joint gives a tilted cut (`partCuts[].cuts[]` with `axis: tilted`); Revit divides parts along its trace when the plane is square to the element's thickness.
- Round columns (`Column::diameter`): bars equally spaced on the circle (`ColumnDesign::barCount`, EC2 9.5.2(4) at least 4), links are BS 8666 shape 75 hoops (A = outside diameter, B = a full tension lap of the link bar, L = pi (A - d) + B); starter feet and bobs point radially. The element's shape is `roundPiece`.
- Sloped slabs: the slab detailer reads the soffit and top planes from the element's pieces; mats follow them (bars stay straight, along X / Y in plan), depths are square to each face (vertical offset = depth x sec slope), laps run along the 3D bar, free-edge U-bar legs follow the faces with a vertical back. Flat slabs are unchanged byte for byte.
- `normalised(model)` (engine.hpp) is the model as detailed: round columns' elements get their cylinder; a wall element of several straight box legs becomes one wall member per leg (`WallInput::leg`), so L / T walls in one element get corner and tee details. `runDetailing`, the CLI and the C API all use it.
- Import edge: the IFC importer sends non-box solids as `brep` (from IfcOpenShell's Open CASCADE kernel) and round columns as a diameter; `rcd` built with `RCD_WITH_OCCT` turns breps into pieces through the `exchange::BrepReader` hook (exchange stays kernel-free). Revit's `ShapeExporter` does the same decomposition with the Revit API (`BooleanOperationsUtils.CutWithHalfSpace` along re-entrant faces) and sends `pieces`; cylinders become round columns.
- Plans of sloped slabs slice parallel to the soffit (`SectionCut::datum`: levels are heights above it), so each mat plan shows its whole mat; pour outlines in sections and elevations are the pieces' true sections.
- Elements carry an optional real shape (`ConcreteElement::shape`, JSON `pieces[]`); empty = the box. Pours built from an element take its shape.
- Edge conversion (`occt/`, `rcd_occt`, optional `RCD_WITH_OCCT`, depends on core only; no OCCT type in its header): `occt::Shape` answers the same queries on Open CASCADE solids (tests prove parity with `Solid`) and `Shape::asPieces` turns any planar solid into engine pieces by splitting along re-entrant face planes until each part is convex (volume-checked). Curved solids return none: importers recognise those members (round columns) instead.

## Planned modules (not built yet)
- Sheets: more view kinds (wall sections through openings); UI to arrange sheets.
- Integral clash detection (`checks/`, built into the workflow, not a separate step):
  - Runs on every detailing run and incrementally as pours, designs or junction overrides are edited, so clashes show while working.
  - Covers bar vs bar, bar vs cast-in, bar vs concrete (built: bars leaving the pours or entering openings are errors; cover below `ec2::minPlacedCover` = max(c_nom - 10, dia, 10) is a warning, one per mark), and bar vs other disciplines' models (built: obstructions from IFC / Revit links, see Obstructions).
  - Built: findings carry their bars and worst location (`Issue::barIds`, `Issue::at`; result `issues[].bars/at`), are ringed red in pour views, elevations and sections where their bars are drawn (`bar_painter::paintIssueMarkers`), and Revit's Detail rebar selects them and shows them red in an `RCD Clashes` 3D view with a section box round them (`ClashHighlighter`).
  - Built: automatic fixes (`detailing::resolveClashes`, standard `autoResolveClashes`, `maxLinkShift`). A link clashing with any bar is nudged along its member (normal to its plane, smallest move first, either way, up to 50 mm); a bar clashing with a bar is stepped over/under (common normal) if its member ranks lower (column > wall > beam > slab). A move is kept only if the bar then clashes with nothing and keeps cover; each fix is an INFO issue with bars and location; what cannot be fixed is still reported by `barClashes`.
  - Built: bar vs cast-in / obstruction fixes: the bar moves sideways clear of the item (a link along its member; other bars across their own mat first, then vertically), up to `maxCastInShift` (100 mm), with the same clear-and-cover acceptance. Keep-outs are resolved before bar clashes.
  - Built: local cranks (standard `crankClashes`, on; `crankSlope` 6): a straight bar steps over/under with a crank, slopes 1 in 6 and a flat of 2 x the two diameters over the crossing, scheduled as shape 99 (developed length, sketch); bars where the crank does not fit move whole.
  - Built: project clash rules (`Model::clashRules`: `barTolerance`, `castInClearance`, `obstructionClearance`, `approved[]`). Each finding has a stable `key` (`bar:<mark>|<mark>`, `castin:<item>|<mark>`, `obstruction:<id>|<mark>`, `cover:<mark>`, `outside:<mark>`); approved keys are reported as INFO "Approved: ..." with the note (`checks::applyApprovals`), approvals that match nothing are reported. Kept with the pour recipe; Revit's Approve clashes command approves the selected rebar's findings.
  - Built: status between runs. The host writes the last run's open finding keys back as `clashRules.previousKeys` (Revit after each Detail rebar; CLI `--previous result.json`); `checks::trackFindings` marks open findings `new` or `active` and adds INFO "Resolved since the last run" for keys that have gone. Revit's clash view shows new in red, still-open in orange. The engine stays stateless: the history is model input.

## Known prototype limitations
- Column top bars only bob into a slab that has a slab design (the mat depth needs its bar sizes); otherwise they stop straight at cover.
- Free-edge detection uses bounding boxes, so a slab continuing beyond the modelled area reads as a free edge: switch U-bars off for that slab.
- Cover depth is measured along the axes, so at re-entrant corners of the concrete it reads high (true distance is diagonal).
- Members with nothing below them stop their bars at cover (no starters); model the foundation for starters.
- Cranks are only made in straight bars; others move whole.
- Laps are modelled coaxially (no cranking or side-by-side offset).
- Cross-ties are straight single legs beside the bar (hooks scheduled in the shape 99 length, not modelled); round columns need none (the hoop restrains every bar).
- Zones apply to slab layers only (not walls or beams); `replace` strips run the bars' full length, so a strip shorter than the slab needs `add` instead.
- Obstructions are not drawn in the views (their clashes are ringed on the bars). Curved ones from IFC (round pipes) are their world box, so skewed round runs are overstated; Revit sends straight runs in their own axes.
- Revit export: curved shapes other than round columns (and solids that cannot be split into convex pieces) fall back to their bounding box, with a warning.
- The Revit add-in is compiled in CI but not yet tested inside Revit.
