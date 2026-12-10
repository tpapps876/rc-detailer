# Detail rebar

**Exports the concrete, runs the detailing engine and creates or updates Rebar.**

## How to use it

1. Set up [pours](pours.md) and, for walls and floors, [make parts](pours.md#make-parts). Both are optional for a first run.
2. Click **Detail rebar**.
3. Read the summary. It lists bars created, updated, kept and removed, the [construction systems](systems.md) it recognised, warnings, and any failed bars (the first 20, marked `[FAILED]`).

![Detail rebar summary after the first run](../images/detail-summary.png)

## Running it again

Run it whenever the model changes. Bars that did not change are kept as they are.

![Detail rebar summary after a re-run: every bar kept](../images/detail-summary-rerun.png)

**Your edits are kept.** If you move a bar, change its size or delete it, the next run reads that back and keeps it. To undo your edits, use [Reset bars](edits.md).

## What it writes

- Revit **Rebar**, with *Mark* set to the bar mark and *Comments* set to `Pour: <id>`.
- Clash and cover findings: the clashing bars are selected after the run and shown in the 3D view `RCD Clashes`. See [Clashes](clashes.md).

![Detail rebar summary listing a clash](../images/detail-summary-clash.png)

## If something goes wrong

- A bar fails with `no rebar bar type for N mm`: add the bar type (see [Set up your model](../model-setup.md#rebar-bar-types)).
- Wrong bar sizes or counts: check the RCD parameters are *Integer*.
- Anything else: click **Report this problem** in the dialog. See [Support](../help/support.md).
