# Clashes

Every **Detail rebar** run checks the bars against each other, against cast-ins, against elements in linked models (ducts, pipes, steel, precast) and against cover.

## Seeing clashes

After the run:

- the clashing bars are **selected**, and
- the 3D view **`RCD Clashes`** shows them in red (new) and orange (still open from the last run).

The run also reports **Lap does not fit between joints** when a lift or bay is shorter than the lap the bars need. Move the joint in [Pours](pours.md), or approve the finding if you will use couplers.

![RCD Clashes 3D view with a duct through a beam](../images/rcd-clashes-3d.png)

The [Standard](standard.md) can fix common clashes automatically, for example by nudging links or cranking bars.

## Approve clashes

When a finding is acceptable, approve it so later runs stop warning about it.

1. Select the rebar (after a run, the clashing bars are already selected).
2. Click **Approve clashes**.

Approved findings are stored with the pour recipe, and later runs list them as *approved*.

![Approve clashes dialog](../images/approve-dialog.png)

**Try it:** link an MEP model with a duct through the beam from the [beam test](../getting-started/first-run.md#then-one-beam), run **Detail rebar**, then **Approve clashes**.

To mark elements in a linked model as MEP, steel or precast, see [Other trades](../model-setup.md#other-trades-clash-checking).
