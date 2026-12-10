# RC Detailer help

RC Detailer details reinforced concrete in Revit. It reads the concrete in your model, splits it into **pours** (the pieces you cast in one go), and places the rebar for each pour to EC2 (UK NA) and BS 8666: laps, starters, links, cranks and bar marks. It then draws the sheets.

This help covers every button on the **RC Detailer** ribbon tab. It is updated with every change to the add-in, so it always matches the latest build. See [What's new](whats-new.md) for recent changes.

![The RC Detailer ribbon tab: Detailing panel with ten buttons, Support panel with three](images/ribbon.png)

## Start here

1. [Install the add-in](getting-started/install.md)
2. [Run your first test](getting-started/first-run.md): one column, then one beam
3. [Set up your model](model-setup.md): parameters, bar types, cast-ins and zones

## The usual workflow

1. **Set up pours.** Open [Pours](features/pours.md), press **Propose** for a first recipe, then split or combine pours to match how the job will be cast. Save.
2. **Make parts** (walls and floors only) so rebar is hosted per pour. See [Make parts](features/pours.md#make-parts).
3. **Detail rebar.** See [Detail rebar](features/detail-rebar.md). Run it again whenever the model changes. Your own edits to the bars are kept.
4. **Check clashes.** Look at the `RCD Clashes` 3D view and [approve](features/clashes.md) what is acceptable.
5. **Make sheets.** See [Make sheets](features/sheets.md).

## Every button

| Button | What it does |
|---|---|
| [Detail rebar](features/detail-rebar.md) | Exports the concrete, runs the engine and creates or updates Rebar |
| [Make sheets](features/sheets.md) | Creates or updates `RCD-` sheets and views |
| [Make parts](features/pours.md#make-parts) | Divides walls and floors into parts at pour joints |
| [Pours](features/pours.md) | Pour editor: split, combine, sequence and rename pours |
| [Load pours](features/pours.md#load-pours) | Stores a pour recipe from a JSON file |
| [Set junction](features/junctions.md) | Picks which beam or wall runs through at a junction |
| [Reset bars](features/edits.md) | Undoes your kept edits to rebar |
| [Approve clashes](features/clashes.md#approve-clashes) | Approves clash and cover findings |
| [Standard](features/standard.md) | Company-standard switches stored with the project |
| [Export model](features/export.md) | Saves the model as JSON for a bug report or a run outside Revit |
| [Report issue](help/support.md#report-issue) | Sends a problem report with the log and model |
| [Open logs](help/support.md#open-logs) | Opens the log folder |
| [Help](help/support.md#help) | Opens this help panel |

> [!TIP]
> **Help while you work**
>
> Keep this panel open: when you click an RC Detailer button, the panel turns to that button's page.

> [!NOTE]
> **About the pictures**
>
> The add-in has not yet been run in Revit, so there are no screenshots yet. Every picture is an **illustration**: dialogs are mock-ups that use the add-in's own text, and 3D views and sheets are drawn from real engine runs of the same small test models. Revit will look different (fonts, colours, view style), but the content should match.
