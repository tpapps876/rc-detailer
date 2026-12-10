# Your edits and Reset bars

## Your edits are kept

You can edit RC Detailer's rebar like any other Revit rebar. On the next **Detail rebar** the add-in reads back:

- **moves**,
- **size changes**,
- **deletions**,

and keeps them. The run summary says how many edits were kept.

## Reset bars

**Reset bars** undoes your kept edits so the engine details those bars again.

- **With rebar selected:** resets those bars.
- **With nothing selected:** offers to reset every bar, which also brings back deleted bars.

The next **Detail rebar** redetails them.

![Reset bars dialog](../images/reset-dialog.png)

**Try it:** move a column bar 50 mm and delete a link. Run **Detail rebar**: the summary lists 2 kept edits. Then click **Reset bars** with nothing selected, and run **Detail rebar** again.
