# Troubleshooting

## No RC Detailer tab

The `.addin` file is not in the folder Revit reads, or Revit was open while you copied the files. Check that `%APPDATA%\Autodesk\Revit\Addins\2025\RcDetailer.addin` exists, then restart Revit. See [Install](../getting-started/install.md).

## "Could not load file or assembly RcDetailer.Revit"

The DLL is not next to the `.addin` file, or it was built for another Revit version.

## `DllNotFoundException: rcd_capi`

`rcd_capi.dll` is missing from the add-ins folder. Copy it over from the build.

## `[FAILED] ... no rebar bar type for N mm`

Add a Rebar Bar Type named `H<N>`. See [Rebar bar types](../model-setup.md#rebar-bar-types).

## Wrong bar sizes or counts

Check the RCD parameters are type *Integer*. See [Design parameters](../model-setup.md#design-parameters).

## Anything else

Click **Report this problem** in the error dialog, or **Report issue** on the Support panel. See [Support](support.md).
