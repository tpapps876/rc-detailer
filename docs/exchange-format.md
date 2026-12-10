# Exchange format

The engine talks to Revit (and any other host) only through two JSON documents, plus the engine's log of each run and, on request, a proposed pour recipe.
Units are millimetres. Schemas are versioned; breaking changes bump the number.

```
Revit add-in ──rcd.model/1──► rcd_capi.dll (rcd_run) ──rcd.result/1──► Revit add-in
```

## `rcd.model/1` (host → engine)

| Field | Meaning |
|---|---|
| `elements[]` | Concrete elements: `id`, `kind` (`Foundation`, `Pad`, `Column`, `Wall`, `Beam`, `Slab`), `box` {`min`,`max`} (bounds), `externalId` (Revit UniqueId / IFC GlobalId), optional `pieces[]` (real shape as convex pieces, see Geometry; absent = the box), or optional `brep` (the real solid as Open CASCADE .brep text) with `brepScale` (factor to mm, default 1): front ends built with Open CASCADE turn it into pieces (curved solids stay boxes, with a warning). From Revit, `id` = UniqueId. For construction systems, optional `typeName` (Revit `Family: Type`, IFC type / ObjectType name), `predefinedType` (IFC PredefinedType, e.g. `PILE_CAP`, `FOOTING_BEAM`; `PILE` for an IfcPile) and `systemTag` (the user's tag: a role below, or `None` to opt out). |
| `pourRecipe[]` | The user's hosts, as replayable operations (below). Stored in the Revit project, replayed on every run so pours survive model edits. |
| `columns[]` | Column members: `id`, `elementId`, `x`, `y`, `b`, `h`, `zBase`, `zTop`, optional `diameter` (round column: bars on a circle, shape 75 hoops), `design` {`barDia`, `barsAlongB`, `barsAlongH`, `barCount` (round columns, default 6, EC2 9.5.2(4) min 4), `linkDia`, `cover`, `fck`, `fyk`}. |
| `beams[]` | Beam members: `id`, `elementId` (geometry comes from that element; span along its longer plan side), `design` {`bottom` {`count`,`dia`}, `top` {`count`,`dia`}, `linkDia`, `linkSpacing`, `cover`, `fck`, `fyk`}. |
| `slabs[]` | Slab members: `id`, `elementId`, `design` {`b1`,`b2`,`t1`,`t2`: {`dia`,`spacing`} (spacing 0 = no layer; B1/T1 along X), `coverBottom`, `coverTop`, `freeEdgeUBars` (default true: U-bars on unsupported edges, EC2 9.3.1.4), `fck`, `fyk`}. |
| `walls[]` | Wall members: `id`, `elementId`, `design` {`vertical`,`horizontal`: {`dia`,`spacing`} per face, `cover`, `fck`, `fyk`}. |
| `pileCaps[]` | Pile cap members: `id`, `elementId`, `design` {`bottom` (U-bars both ways), `top`, `sides` (horizontal U-bars): {`dia`,`spacing`}, `cover` (default 75), `fck`, `fyk`}. Usually left out: the engine adds one for each recognised pile cap. |
| `piles[]` | Pile members (projection bars into the cap): `id`, `elementId`, optional `body` (box; a pile nested in a cap's family), `design` {`barCount` (default 6), `barDia` (16), `cover` (75), `projection` (mm above the pile head; 0 = lb,rqd), `fck`, `fyk`}. Usually left out, as pile caps. |
| `designDefault` | On `beams[]`, `slabs[]`, `walls[]`, `pileCaps[]`, `piles[]`: true when the host had no design for the member (it sent defaults). A recognised construction system's design then replaces it; false (default) keeps the host's design. |
| `systemMappings[]` | The company's type-name table: `pattern` (case-insensitive, `*` any text) and `target` (a role, or a system: `PiledFoundation`, `LiftPit`). Checked before the shipped table; first match wins. |
| `detailGroups[]` | `id` (mark prefix), `name`, `members[]`. Members detailed as one: shared marks, "No. of mbrs" on the BBS. Independent of pours. A member is in at most one group. |
| `castIns[]` | Cast-in items: `id`, `type` (`BasePlate`, `HoldingDownBolt`, `Anchor`, `Sleeve`, `Duct`, `Other`), `box`, `description`, `externalId`, optional `pour` (user override; otherwise the engine places it). |
| `zones[]` | User detailing zones on slab layers: `id`, `name`, `member` (slab id; empty = every slab the region overlaps), `layer` (`B1`, `B2`, `T1`, `T2`), `mode` (`replace`: across the region's band square to the layer's bars, the layer uses `bar` for the bars' full length, i.e. strips; `add`: extra bars midway between the layer's bars over the region, every n-th gap where n = `bar.spacing` / the layer's spacing), `bar` {`dia`, `spacing`}, `region` (box), `priority` (overlapping zones of one layer: higher wins, equal: first listed; an overlapped `add` zone is dropped with a warning), `externalId`. A layer is as thick as its largest bar, zone bars included. |
| `obstructions[]` | Other disciplines' elements bars must keep clear of (from linked models; never detailed or hosted): `id`, `discipline` (`MEP`, `Steel`, `Precast`, `Other`), `box`, `description`, `externalId`, `source` (linked model / file), optional real shape as `pieces` or `brep` + `brepScale` (as elements, see Geometry). Bars are moved clear where they can be (`standard.maxCastInShift`); the rest are reported. |
| `drawings` | Optional sheets of views: `sheets[]` {`id`, `title`, `views[]` {`id`, `kind` (`PourView`, `ColumnElevation`, `BeamElevation`, `WallElevation`, `Section`, `SlabPlan`), `target` (pour id / member id / slab id), `at` (Section, optional: mm along a beam/wall from its start, or level z for a column; default mid), `mat` (SlabPlan: `Bottom`/`Top`), `face` (WallElevation: `Near` default / `Far`)}}. Sheet and view ids are what `presentation.sheets` / `views` refer to. Absent: one sheet per pour, COLUMNS, BEAMS and WALLS elevation sheets, SECTIONS (each beam mid-span, each column mid-height) and SLABS (bottom and top mat plans). Sheets may add `size` (`A0`..`A4`: a paper sheet, landscape, its views placed at one standard scale with a title block) and `revision`; `titleBlock` {`company`, `project`, `drawnBy`, `checkedBy`, `date`, `revision`, `status`} is shared by every sheet. |
| `presentation` | Optional drawing styles: `project`, and maps `sheets`, `views`, `members` (id → style). Styles: `AllBars`, `SingleLine`, `Typical`, `BarRange` (schematic: each set's range line and "n x mark" only), `SectionOnly` (bars only where a section cuts them). Resolution member > view > sheet > project. Does not change the result. |
| `junctions[]` | User overrides at beam/beam and wall/wall junctions: `members` [a, b], `primary` (the primary beam, or the through wall). Replaces the automatic choice (deeper beam; at an L corner the longer wall). Stored with the pour recipe. |
| `barOverrides[]` | The engineer's edits to generated bars, replayed every run (straight after detailing): `bar` (bar id), `edit` (`remove` / `move` / `diameter`), `offset` [x, y, z] mm (move: the whole bar), `dia` (diameter: a BS 8666 size; required), `note`. Moved and resized bars are not moved by the clash resolver. An override whose bar is no longer generated is reported (WARNING, stale). Revit reads them back from edited rebar. |
| `openings[]` | Holes through walls/slabs: `id`, `element` (the wall or slab element), `box`, `externalId`. Bars stop at cover from the opening; trimmers replace the cut bars (half each side, opening + 2 lbd long). |
| `clashRules` | Optional: `barTolerance` (mm overlap counted as touching, default 0.5), `castInClearance` (mm, default 0), `obstructionClearance` (mm from bar surface to obstructions, default 0), `approved[]` {`key`, `note`}: findings accepted by the engineer, reported as INFO "Approved: ..."; approvals matching nothing are reported; `previousKeys[]`: the last run's `openFindingKeys`, written back by the host so findings are marked new / active / resolved. Kept with the pour recipe. |
| `standard` | Optional company standard overrides (`lapRounding`, `lengthRounding`, `starterFootMin`, `openingDiagonals`, `wallOpeningUBars` (default true), `wallCornerUBars` (default false), `autoResolveClashes` (default true), `maxLinkShift` (mm, default 50), `crankClashes` (default true), `crankSlope` (default 6), `kickerHeight` (mm, default 75; 0 = none) and `maxWallLift` (mm, default 3500) for proposed pours, `liftPitCornerUBars` (default true), `liftPitMaxPlan` (mm, default 5000: walls closing a larger box are not a lift pit), `liftPitMaxDepth` (mm, default 2500: walls rising higher above the base are a core, not a pit), ...). Missing/null = defaults. |

### Pour operations
Every element starts as its own pour (pour id = element id). Then, in order:

| `op` | Fields | Example use |
|---|---|---|
| `split` | `pour`, `plane` {`axis`: `X`/`Y`/`Z`, `value`} or a tilted plane {`normal`, `offset`} / {`normal`, `point`}, `low` (-ve side), `high` | Construction joint at slab soffit (`Z`), slab bay break line (`X`/`Y`), raking joint (tilted) |
| `combine` | `pours[]`, `id`, optional `kind` | Slab + the column heads cast with it |
| `rename` | `pour`, `name` | |
| `sequence` | `pour`, `value` | Casting order (lower = earlier) |
| `kind` | `pour`, `value` (`Foundation`/`Vertical`/`Horizontal`) | |

### Construction systems
The engine recognises standard construction systems before detailing and adds their members with the system's default design (rules: ARCHITECTURE.md, "Construction systems").

| System | Roles (`systemTag` / mapping target) | Members added |
|---|---|---|
| `PiledFoundation` | `PileCap`, `Pile`, `GroundBeam` | `pileCaps[]`, `piles[]` (one per pile element, and per pile nested in a cap family), `beams[]` |
| `LiftPit` | `LiftPitWall`, `LiftPitBase` | `walls[]`, `slabs[]` |

Recognised in order, first wins: `systemTag`, then `systemMappings` and the shipped type-name table, then `predefinedType`, then geometry. A role that does not suit the element's kind (a wall tagged `PileCap`) is reported as a WARNING and ignored.

### Geometry
- A **plane** is {`normal` [x, y, z], `offset`}: the points with normal · p = offset (normal unit length; any length is normalised on input). Its -ve side is "below". On input {`normal`, `point`} is also accepted.
- The engine details what it can see: a wall element made of several straight box pieces (an L or T in one element) is detailed as one wall member per leg (`<id>/1`, `<id>/2`, ...); a round column's element without pieces is its cylinder (an inscribed 32-gon). Bars and findings name the leg members.
- A **piece** is a convex volume: {`box` {`min`, `max`}, `cuts[]` (planes; optional)}: the box less everything above any cut. A piece with no cuts is its box. Sloped soffits, raking joints and polygonal or round sections (as polygons) are pieces; a non-convex shape is several pieces.

## `rcd.result/1` (engine → host)

| Field | Meaning |
|---|---|
| `pours[]` | `id`, `name`, `sequence`, `kind`, `sourceElements[]`, `boxes[]` (bounds of each piece), `pieces[]` (only when a piece has a sloped face), `interactions[]` {`pour`, `touches`, `barsOut`, `barsIn`}: the pours to show faded in this pour's views |
| `castIns[]` | As in the model, with `pour` = the pour it is cast in (earliest pour it sits in or touches) |
| `bars[]` | `id` (stable), `mark`, `member`, `role` (`main`/`starter`/`link`), `dia`, `count`, `shape` {`code`, `A`..`E`}, `length`, `path[]` (centreline points), `hostPour`, `pours[]`, `projections[]` {`pour`, `length`}, `exportHost` {`elementId`, `externalId`}, `typical` (the representative bar of its member/mark/pour set, drawn in Typical views), `range` (on a representative whose set has 2+ bars: `count` and the range line `from` / `to`, bar midpoints, drawn in BarRange views), `edited` (true only on a bar a `barOverrides` move or diameter applied to), `signature` (16 hex digits; changes only when dia, role, host pour, export host or path (0.1 mm) change: hosts keep rebar whose signature is unchanged) |
| `partCuts[]` | Elements the pours cut: `element`, `externalId`, `box`, `cuts[]` {`axis`, `at`, `extent` (bounds of the cut face; flat on an axis plane)} or, for a raking joint, {`axis`: `tilted`, `plane`, `extent`}, `signature` (hash of the cuts; changes when they do): where to divide the element into per-pour pieces (Revit parts) |
| `issues[]` | `severity` (`INFO`/`WARNING`/`ERROR`), `member`, `message`; clash and cover findings add `bars[]` (bar ids involved; a clash: both), `at` (worst location, mm) and `key` (stable id to approve it: `bar:<mark>\|<mark>`, `castin:<item>\|<mark>`, `obstruction:<id>\|<mark>`, `cover:<mark>`, `outside:<mark>`, `lapfit:<a>\|<b>\|<c>` (lap does not fit between joints), `lapinside:<inner>\|<outer>`), `status` (`new` / `active` against `clashRules.previousKeys`; `resolved` on the INFO entry for a finding that has gone) |
| `openFindingKeys[]` | Keys of the open (unapproved) clash / cover findings: store as `clashRules.previousKeys` for the next run |
| `schedule[]` | BS 8666 rows grouped by pour |
| `systems[]` | Elements recognised as part of a construction system: `element`, `externalId`, `system` (`PiledFoundation` / `LiftPit`), `role`, `recognisedBy` (`Tag` / `Mapping` / `HostData` / `Geometry`), `why` (the tag, pattern, predefined type or geometry rule), `instance` (one lift pit's elements share it: `LP1`, ...) |
| `members` | Per member: `lapLength`, `spliceLevels` (piles: `lapLength` = projection into the cap) |
| `drawings` | The model's drawing set (or the default) resolved for hosts: `sheets[]` {`id`, `title`, `style`, `views[]` {`id`, `kind`, `target`, `style` (resolved view/sheet/project), `lookAlong` (`X`/`Y`: view direction; `Z`: looking down, a plan), `fromHigh` (viewer on the high-coordinate side: far-face wall elevations), `box` {`min`, `max`}: the model region the view frames; for sections and plans its extent along `lookAlong` is the projected slice, the cut plane at its near face (its top for `Z`)}}. Views with unknown targets are left out. Paper sheets add `size`, `paper` [width, height] mm, `scale` (1:N for every view), `revision`, and on each view `place` {`x`, `y`, `width`, `height`} (mm from the sheet's top left). `titleBlock` as in the model. |
| `memberStyles` | Member id → style overrides from `presentation.members` |

### Export host
Revit needs one host element per bar. The engine picks it (`exportHost`):
the source elements of the bar's **host pour**, the one holding most of the bar, with the bar's own member element winning ties.
So a starter cast in the base is hosted on the foundation, and a column link inside slab concrete stays on the column.

## `rcd.recipe/1` (engine → host, proposed pours)

The engine's proposed pour recipe for a model's elements (`rcd_propose_pours`), for the host to show, edit and store as the model's `pourRecipe`. The model's own recipe is ignored.

| Field | Meaning |
|---|---|
| `schema` | `rcd.recipe/1` |
| `pourRecipe[]` | Pour operations, exactly as in `rcd.model/1`: splits of columns and walls (at floor / base soffits, kicker tops and equal wall lifts), combines (each floor with the nodes and kickers cast with it; each base with its kickers), renames (`C1 lift 1 (+275 to +2750)`, `Floor 2 (+3000)`, `Base F1`), then a `sequence` for every pour, by level. Rules: ARCHITECTURE.md, "Proposed pours". |

## `rcd.log/1` (engine → host, diagnostics)

The engine's log of one run, for the host's own log file and issue reports. Not part of the result: detailing problems stay `issues[]`.

| Field | Meaning |
|---|---|
| `records[]` | In order: `level` (`DEBUG`/`INFO`/`WARNING`/`ERROR`), `stage` (`capi`, `read model`, `run`, `normalise`, `pours`, `detail <kind> <member>`, `detail`, `overrides`, `hosting`, `marks`, `checks`, `resolve clashes`, `write result`), `message`, optional `ms` (on a stage's `done` / `failed` record: elapsed time, 0.1 ms). A stage left by an exception logs `failed` at `ERROR` (so the member being detailed is named); a failed run ends with an `ERROR` record from `capi` holding the error message. |

## C API (`capi/include/rcd_capi.h`)
- `int rcd_run(const char* model_json, char** result_json)`: returns `RCD_OK` or an error code; `result_json` is the result or `{"error": "..."}`.
- `int rcd_run_with_log(const char* model_json, char** result_json, char** log_json)`: as `rcd_run`; when `log_json` is not null it is set to an `rcd.log/1` document, on success and on failure. The Revit add-in uses this.
- `int rcd_propose_pours(const char* model_json, char** recipe_json, char** log_json)`: `recipe_json` is an `rcd.recipe/1` document or `{"error": "..."}`; `log_json` (may be null) as for `rcd_run_with_log`. The pour editor's **Propose** button uses this.
- `char* rcd_example_model(void)`, `const char* rcd_version(void)`, `void rcd_free(char*)`.
- Strings are UTF-8; always free returned strings with `rcd_free`.
