# Architecture

Host-independent RC detailing engine. A bar's host is the **pour it is cast in**, not a Revit/IFC element.

## Principles

- **Core has no I/O, UI or host-app code.** The engine is a library; CLI, desktop UI and the Revit add-in are thin front ends.
- **Dependencies point one way:** `app → io → core`, `examples → core`. Core never includes from `io`, `app` or `examples`.
- **Rules are pure functions** (`codes/`): EC2 UK NA and BS 8666 values in, numbers out. Easy to test against hand calcs.
- **Generation and hosting are separate steps.** Detailers create bars from members + pours; hosting then decides which pour owns each bar. Neither knows about the other's internals.
- **Modern C++20, RAII, value types.** No raw `new`/`delete`, no globals, no singletons. Errors in user input throw `std::invalid_argument`; detailing problems are returned as `Issue`s, not thrown.
- **Every rule has a unit test** with a hand-checked value (see `tests/`).

## Layout

```
core/                    rcd_core: the engine (no I/O)
  include/rcd/
    geometry.hpp         Vec3, Box3, Solid (union of boxes), BreakPlane, span maths
    model.hpp            ConcreteElement, Pour, Column, Bar, Issue, Model
    engine.hpp           runDetailing(): the single entry point for front ends
    codes/ec2.hpp        EC2 + UK NA: bond, laps, column link rules
    codes/bs8666.hpp     shape codes, radii, scheduling lengths
    hosting/pour_builder.hpp   users make hosts: combine elements, split with break planes
    hosting/pour_hosting.hpp   assign each bar to its pour; sequencing checks
    detailing/column_detailer.hpp  column bars: starters, lifts, laps, links
    detailing/marking.hpp      bar marks
io/                      rcd_io: outputs (BBS CSV, pour cards, SVG elevation)
examples/                rcd_examples: sample models (stand-ins for IFC import)
app/                     rcd CLI
tests/                   unit tests (tiny built-in harness, no deps)
```

## Data flow

```
ConcreteElements (IFC/Revit)  ──►  PourBuilder (combine / split / sequence)  ──►  Pours
                                                                                   │
Members + design (Column, ColumnDesign) ──► detailing::detailColumn ──► Bars ◄─────┘
                                                                         │
                                         hosting::assignHosts ◄──────────┘
                                                 │
                         hosting::checkSequencing, detailing::assignMarks
                                                 │
                                          DetailingRun ──► io:: BBS per pour, pour cards, SVG
```

## Key concepts

### Pours are the hosts
- `PourBuilder` starts with one pour per element (Revit-like), then the user:
  - **combines** elements/pours into one host (e.g. slab + the column heads cast with it);
  - **splits** a host with a **break plane** (levels = horizontal construction joints; plan break lines = vertical joints, e.g. slab bays).
- Pours carry a **sequence** (casting order) and a **kind** (Foundation / Vertical / Horizontal).
- Where pours overlap (junction concrete from overlapping imported elements), the **earliest pour owns the overlap**.

### Hosting rule
- A bar is hosted by the **earliest-sequenced pour it passes through** (where it is first fixed and cast).
- Length in later pours is recorded as **projections** (starters / lap lengths), per pour.
- `checkSequencing` flags any bar whose host is later than a pour it passes through (only possible via manual override).

### Laps follow pours, not elements
- Column splice levels = the column base + the top of every Foundation/Horizontal pour the column passes through.
- Edit the pours and the laps, starters and BBS batches move with them.

## Geometry kernel
- Prototype uses axis-aligned boxes (`Solid` = union of boxes) so the logic can be built and tested with no dependencies.
- Phase 0 spike replaces `Solid` internals with Open CASCADE (arbitrary solids, sloped/curved break planes) behind the same queries: `spans`, `topAt`, `bottomAt`, `split`.

## Planned modules (not built yet)
- `import/` IFC import via IfcOpenShell → `ConcreteElement`s.
- `detailing/` beams, slabs, walls; junction objects and rules.
- `zones/` user detailing zones with rule priority.
- `project/` SQLite project file (pours, overrides, history).
- `revit/` C# add-in calling the core; maps pours to Revit Parts or proxy hosts.

## Known prototype limitations
- Top bars stop straight under the roof slab top cover (no cranks/bobs into the slab yet).
- Laps are modelled coaxially (no cranking or side-by-side offset).
- Extra ties for middle bars > 150 mm from a restrained bar are flagged, not generated.
- Input is the built-in example; JSON/IFC input comes next.
