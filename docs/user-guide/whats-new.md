# What's new

Newest first. Each entry links to the pull request that made the change.

## December 2026

- **Construction systems** ([PR 6](https://github.com/tpapps876/rc-detailer/pull/6)): pile caps, piles, ground beams and lift pits are recognised from your tag (`RCD System`), the type name or the geometry, and detailed with their own rules and default designs. Pile caps get U-bar mats and side U-bars, piles get projection bars, ground beams anchor into the caps, lift pit starters turn into the base and **Propose** casts a pit's walls together. The Detail rebar summary lists what was found. See [Construction systems](features/systems.md).
- **Help panel** ([PR 5](https://github.com/tpapps876/rc-detailer/pull/5), this panel): a dockable panel in Revit with a page per feature and search. Open it with **Help** on the Support panel. While it is open, it turns to the page of each RC Detailer button you click.
- **Propose pours** ([PR 4](https://github.com/tpapps876/rc-detailer/pull/4)): **Propose** in the pour editor suggests a first pour recipe (one pour per floor, columns and walls split at the soffit with a kicker, casting order by level). Kicker height and longest wall lift are in **Standard**. New finding: *Lap does not fit between joints*. See [Pours](features/pours.md#propose-pours).
- **Logging and problem reports** ([PR 3](https://github.com/tpapps876/rc-detailer/pull/3)): every run is logged; **Report issue** and **Open logs** buttons; **Report this problem** on every error dialog. See [Support](help/support.md).
- **Ribbon icons and illustrated install guide** ([PR 2](https://github.com/tpapps876/rc-detailer/pull/2)).
- **First release** ([PR 1](https://github.com/tpapps876/rc-detailer/pull/1)): pour-based detailing engine, Revit add-in with ten Detailing buttons, IFC importer.
