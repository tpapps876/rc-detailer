# Set up your model

The add-in reads ordinary Revit elements. Design values come from optional **RCD** instance parameters. Without them each member gets a default and the run lists a warning.

## What is detailed

Every element in these categories, whatever its material: **Structural Foundations**, **Structural Columns**, **Walls**, **Structural Framing** (beams) and **Floors** (slabs).

- Members are named by their **Mark**, for example `C1`. Without a Mark they are named `C<element id>`. Bar marks follow the member: `C1/01`, `C1/02`, ...
- Round columns are detected from their shape.

## Rebar bar types

Each bar size needs a Rebar Bar Type named `H<dia>` (for example `H12`) or one with that nominal diameter. Add them under Manage → Rebar → *Rebar Bar Types*. A missing size gives `[FAILED] ... no rebar bar type for N mm` in the run summary.

## Design parameters

Add these as **instance** project parameters on the category shown.

> [!WARNING]
> **Use Integer parameters**
>
> Make them type **Integer** (values in mm and MPa). A *Number* parameter is read as a length in feet and converted, which gives wrong values. *Length* is fine for diameters, spacings and cover.

| Category | Parameters | Default |
|---|---|---|
| Structural Columns | `RCD Bar Dia`, `RCD Bars Along B`, `RCD Bars Along H`, `RCD Bar Count` (round columns), `RCD Link Dia`, `RCD Cover`, `RCD fck` | 4H20, H8 links |
| Structural Framing | `RCD Bottom Count`, `RCD Bottom Dia`, `RCD Top Count`, `RCD Top Dia`, `RCD Link Dia`, `RCD Link Spacing`, `RCD Cover`, `RCD fck` | 3H20 bottom, 2H16 top, H8 at 200 |
| Floors | `RCD B1 Dia`, `RCD B1 Spacing` (and the same for `B2`, `T1`, `T2`), `RCD Cover`, `RCD fck` | H12 at 200 top and bottom |
| Walls | `RCD Vertical Dia`, `RCD Vertical Spacing`, `RCD Horizontal Dia`, `RCD Horizontal Spacing`, `RCD Cover`, `RCD fck` | H12 at 200 vertical, H10 at 200 horizontal |

`B1` is the outer bottom layer, `B2` the inner bottom layer, `T1` the outer top layer and `T2` the inner top layer.

Pile caps, piles, ground beams and lift pits need no design parameters: they get their system's design. See [Construction systems](features/systems.md).

## Construction system tag

To say which construction system an element belongs to, add the **text** parameter `RCD System` to the element or its type: `PileCap`, `Pile`, `GroundBeam`, `LiftPitWall` or `LiftPitBase`, or `None` to keep it out of every system. Without it, the type name and the geometry decide. See [Construction systems](features/systems.md#how-an-element-is-recognised).

## Detailing zones

To change a slab mat over an area (for example extra bottom bars over a span), place a **Generic Model** box over the area with these parameters:

- `RCD Zone Layer` (text): `B1`, `B2`, `T1` or `T2`.
- `RCD Zone Mode` (text): `replace` (default) or `add`.
- `RCD Zone Dia` and `RCD Zone Spacing`. Default H12 at 200.
- `RCD Zone Priority` (optional): the higher number wins where zones overlap.

## Cast-ins

Base plates and holding-down bolts (Structural Connections) are exported as cast-ins, and the bars are kept clear of them. To mark a **Generic Model** or **Specialty Equipment** element as a cast-in, give it the text parameter `RCD Cast In` with one of: `BasePlate`, `HoldingDownBolt`, `Anchor`, `Sleeve`, `Duct` or `Other`.

## Other trades (clash checking)

Elements in **linked models** are checked for clashes with the rebar: ducts, pipes, cable trays, conduit and mechanical equipment (as MEP), and steel or precast framing and columns. To set or override the discipline, give an element the text parameter `RCD Discipline` with `MEP`, `Steel`, `Precast` or `Other`. Use `None` to leave it out. See [Clashes](features/clashes.md).
