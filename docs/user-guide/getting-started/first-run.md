# Your first test

Use a **new, empty project** (Structural template). The add-in exports *every* wall, floor, structural column, framing member and foundation in the model, so a busy model makes the first run hard to read.

## One column

1. **Check rebar bar types.** Manage → Rebar → *Rebar Bar Types*. Each bar size the engine uses needs a type named `H<dia>` (for example `H20`, `H8`) or one with that diameter. The defaults use H8, H10, H12, H16 and H20.
2. **Model** one concrete structural column, 400×400 from Level 1 to Level 2 (3 m), on a 1500×1500×500 pad foundation. Set the column's **Mark** to `C1`. Members are named by Mark, and bar marks follow it (`C1/01`, ...).
3. **Design parameters** are optional. Without them the column gets 4H20 with H8 links, and the run says so. See [Set up your model](../model-setup.md).
4. Click **RC Detailer → Detail rebar**.
5. Expect a summary like this: 18 Rebar (4 starters in the pad, 4 main bars and 10 links in the column). Pours are named after the element's Revit UniqueId until you set pours in [Pours](../features/pours.md) (press **Propose** for a first recipe).

    ![Detail rebar summary after the first run: 18 bars created](../images/detail-summary.png)

6. Check in a 3D view (set the rebar to *View unobscured* if it is hidden): starters in the pad lap with the column bars, and links are closer together over the lap. Each Rebar's *Mark* is set and its *Comments* reads `Pour: <id>`.

    ![Column rebar in 3D: starters in the pad lapping with the column bars](../images/detail-column-3d.png)

7. Click **Detail rebar** again. Nothing changed, so every Rebar is kept.

    ![Detail rebar summary after the second run: every bar kept](../images/detail-summary-rerun.png)

## Then one beam

1. New project: two columns and one concrete beam between them (Structural Framing).
2. Set the Marks to `C1`, `C2` and `B1`.
3. Run **Detail rebar**: 71 Rebar. The beam end bars (`B1/01`, `B1/03`) are cast with the columns (the earlier pours) and lap with the span bars. Beam links stop at the column faces.

![Beam rebar in 3D between two columns](../images/detail-beam-3d.png)

Next: [set up your model](../model-setup.md) with your own bar sizes.
