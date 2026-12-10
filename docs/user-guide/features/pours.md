# Pours

A **pour** is a piece of concrete cast in one go. RC Detailer hosts rebar per pour: bars stop at pour joints and lap with the bars of the next pour, and starters are cast with the earlier pour.

By default each element is its own pour, named after its Revit UniqueId. Use the pour editor to match how the job will really be cast.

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

> [!IMPORTANT]
> **Coming in PR 4**
>
> This feature is in [PR 4](https://github.com/tpapps876/rc-detailer/pull/4) and is not in the current build yet.

The pour editor gets a **Propose** button that suggests a first recipe from the model:

- One pour per floor (slabs and the beams under them).
- Each foundation is its own pour.
- Columns and walls are split at the soffit, with the node and a 75 mm kicker cast with the floor below.
- Tall walls are split into equal lifts of at most 3500 mm.
- Casting order by level: verticals before the floor above.
- Pours get short names: `C1`, `W1`, `F1`, `L1`, ...

It asks before replacing your steps, and every proposed step stays editable. Nothing is stored until you **Save**. The kicker height and the largest wall lift are set in [Standard](standard.md).

## Make parts

Click **Make parts** after saving pours and **before** Detail rebar.

- Divides **walls and floors** into Revit parts where pours meet, so each pour's rebar has its own host.
- Columns and beams are not divided.
- With no splits there is nothing to divide:

![Make parts dialog: nothing to divide](../images/make-parts-dialog.png)

## Load pours

Stores a pour recipe from an `rcd.model/1` JSON file, for example one saved by [Export model](export.md) and edited. Pour ids are Revit UniqueIds.

![Load pours dialog](../images/load-pours-dialog.png)
