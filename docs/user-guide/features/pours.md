# Pours

A **pour** is a piece of concrete cast in one go. RC Detailer hosts rebar per pour: bars stop at pour joints and lap with the bars of the next pour, and starters are cast with the earlier pour.

By default each element is its own pour, named after its Revit UniqueId, and **Detail rebar** warns: *No pour recipe stored ... Use Pours > Propose (or Load pours) to set one.* Use the pour editor to match how the job will really be cast. [Propose](#propose-pours) gives a good first recipe.

## Pour editor

Click **Pours**.

- **Left:** the recipe, a list of steps (split, combine, sequence, rename).
- **Right:** the pours those steps make. The engine re-runs after every change, so you see the result straight away.
- **Save** stores the recipe in the Revit project. Nothing is stored until you save.

![Pour editor: recipe steps on the left, resulting pours on the right](../images/pours-editor.png)

### Example: split a column into two lifts

1. On the [column test](../getting-started/first-run.md), select the column's pour.
2. Click **Split...**, axis `Z`, at `1500`, ids `C1-lift1` and `C1-lift2`.
3. **Save**, then run **Detail rebar**. The column bars now lap at 1500.

### Example: split a floor into two bays

Select the floor's pour, **Split...**, axis `X`, at the bay joint. Then run [Make parts](#make-parts) before **Detail rebar**.

## Propose pours

Click **Propose** in the pour editor for a first recipe worked out from the model:

- One pour per floor (slabs and the beams under them).
- Each foundation is its own pour.
- Columns and walls are split at the slab soffit. The node and a 75 mm kicker are cast with the floor or base below.
- Tall walls are split into equal lifts of at most 3.5 m.
- A lift pit's four walls are cast together, one pour per lift (`LP1 lift 1`). See [Construction systems](systems.md#lift-pits).
- Pours are cast in level order: verticals before the floor above.
- Pours get short names: `C1`, `W1`, `F1`, `L1`, ...

It asks before replacing your steps. Every proposed step stays editable, and nothing is stored until you **Save**. The kicker height and the longest wall lift are set in [Standard](standard.md).

![Pour editor after Propose: the pad and kicker as one base pour, the column above it as a lift](../images/pours-propose.png)

**Try it:** on the [column test](../getting-started/first-run.md), press **Propose**. The pad and the column's kicker become `Base F1`, and the column above it becomes `C1 lift 1 (+75 to +3000)`. Save, then run **Detail rebar**: the starters now lap above the kicker.

## Make parts

Click **Make parts** after saving pours and **before** Detail rebar.

- Divides **walls and floors** into Revit parts where pours meet, so each pour's rebar has its own host.
- Columns and beams are not divided.
- With no splits there is nothing to divide:

![Make parts dialog: nothing to divide](../images/make-parts-dialog.png)

## Load pours

Stores a pour recipe from an `rcd.model/1` JSON file, for example one saved by [Export model](export.md) and edited. Pour ids are Revit UniqueIds.

![Load pours dialog](../images/load-pours-dialog.png)
