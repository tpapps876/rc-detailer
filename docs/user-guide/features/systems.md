# Construction systems

RC Detailer recognises standard ways of building parts of a structure and details them with their own rules. You do not have to model reinforcement design for them: each system brings a default design that you can override.

| System | Parts | Detailed as |
|---|---|---|
| Piled foundation | Pile caps, piles, ground beams | Caps: U-bar mats, top mat, side U-bars. Piles: projection bars into the cap. Ground beams: anchored into the caps |
| Lift pit | Base, four walls | Base mats, wall starters turned into the base, corner U-bars |

![A pile cap on a pile with a ground beam, and a lift pit](../images/systems-3d.png)

## How an element is recognised

**Detail rebar** checks each element in this order and uses the first answer it finds:

1. **Your tag.** The text parameter `RCD System` on the element or its type. Use `PileCap`, `Pile`, `GroundBeam`, `LiftPitWall` or `LiftPitBase`. Use `None` to keep an element out of every system.
2. **The type name.** Family and type names containing *pile cap*, *pile*, *ground beam*, *foundation beam*, *tie beam* or *lift pit* (any case).
3. **IFC data.** From the IFC importer: pile caps, footing beams and piles by their IFC type.
4. **The geometry.**
   - A tall, slender foundation under another foundation is a pile, and the foundation above is its cap. Piles nested in a pile cap family are found too.
   - A beam that meets a pile cap is a ground beam.
   - Four walls standing on a base and closing a box no larger than 5 m, and no taller than 2.5 m above the base, are a lift pit. Walls that rise further are a core: tag them if they form a pit. Both limits are in [Standard](standard.md).

The run summary lists what was found and how:

![Detail rebar summary listing the construction systems](../images/systems-summary.png)

A tag that does not suit the element is ignored with a warning, for example `PileCap` on a wall.

## Designs

A member with its own RCD design parameters keeps them. A member without them gets the system's design, and the run gives no *using defaults* warning for it.

| Part | Default design |
|---|---|
| Pile cap | H20 at 150 bottom U-bars both ways, H16 at 200 top, H12 at 200 side U-bars, cover 75 |
| Pile | 6 H16 projection bars, cover 75, anchorage length into the cap (550 for H16 in C32/40) |
| Ground beam | 3 H20 bottom, 3 H16 top, H10 links at 200, cover 50 |
| Lift pit wall | H16 at 200 vertical, H12 at 200 horizontal, cover 50 |
| Lift pit base | H16 at 200 both mats, cover 75 under, 50 over |

## Piled foundations

- **Pile caps:** bottom U-bars in both directions with legs up the faces, a straight top mat, and horizontal U-bars round the sides in pairs.
- **Piles:** projection bars lapped with the pile cage below the pile head and anchored into the cap. If the cap is too shallow for the full anchorage, the bars stop under the top mat and the run warns you.
- **Ground beams:** an end that reaches a cap anchors inside the cap's bars. A beam running through a cap laps through it. Links stop at the cap faces.
- Where cap bars clash with ground beam or pile bars, the cap bars move.

## Lift pits

- Starters at the outer faces turn into the base, because the base stops at the wall face. Feet at the corners are set at different levels so they cross clear.
- The wall corners get U-bars. Switch this off in [Standard](standard.md) with **Lift pits: U-bars at the wall corners**.
- [Propose pours](pours.md#propose-pours) casts the four walls together, one pour per lift (`LP1 lift 1`), so the corner bars are cast in one go.

> [!TIP]
> **Use Propose for lift pits**
>
> If each wall is its own pour, the corner bars cross the joints and the run warns *Lap does not fit between joints*. Press **Propose** in the pour editor, or combine the pit's walls by hand.

**Try it:** model a 3 m square base 400 thick with four 250 mm walls 1 m high standing on its edges. Run **Pours > Propose**, save, then **Detail rebar**. The summary lists `LiftPit x1: 1 LiftPitBase, 4 LiftPitWall`.

## Not yet

- A screen to confirm or change what was recognised before detailing.
- Crack-width checks for water-resisting walls (BS 8102).
- Heave voids under ground beams, and pile cages below the pile head.
