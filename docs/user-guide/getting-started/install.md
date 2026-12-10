# Install the add-in

## What you need

- Windows 10 or 11, 64-bit.
- **Revit 2025**. Revit 2026 also works with a 2026 build (see [Build it yourself](#build-it-yourself)).

## Download the latest build

Every change to the add-in is built automatically on GitHub.

1. Sign in to GitHub and open the [CI runs on main](https://github.com/tpapps876/rc-detailer/actions/workflows/ci.yml?query=branch%3Amain).
2. Open the newest run with a green tick.
3. Scroll to **Artifacts** and download **RcDetailer.Revit**. It is a zip file.
4. Unzip it. It holds `RcDetailer.addin`, `RcDetailer.Revit.dll`, `rcd_capi.dll` and some other files.

## Copy the files into Revit's add-ins folder

1. Close Revit.
2. Copy **every file** from the unzipped folder to:
   ```
   %APPDATA%\Autodesk\Revit\Addins\2025\
   ```
   Paste that path into the File Explorer address bar to open it. Use `...\Addins\2026\` for Revit 2026.
   `RcDetailer.addin`, `RcDetailer.Revit.dll` and `rcd_capi.dll` must sit side by side in that folder.
3. Start Revit. It asks whether to load the unsigned add-in: choose **Always Load**.
4. An **RC Detailer** tab appears on the ribbon, with the **Detailing** panel (ten buttons) and the **Support** panel (three):

![RC Detailer ribbon tab](../images/ribbon.png)

Icons as they appear on the ribbon (32 px) and in small form (16 px):

![Ribbon icons for every button](../images/icons.png)

## Update or uninstall

- **Update:** close Revit, download the new build and copy the files over the old ones.
- **Uninstall:** close Revit and delete the copied files from the add-ins folder.

## Build it yourself

Only needed if you want to build from source or target Revit 2026.

You need **Visual Studio 2022** (or Build Tools) with *Desktop development with C++*, the **.NET 8 SDK** and **Git**. In a *Developer PowerShell for VS 2022*:

```bat
git clone https://github.com/tpapps876/rc-detailer.git
cd rc-detailer

:: 1. Engine DLL: build\Release\rcd_capi.dll
cmake -S . -B build -DRCD_WITH_PROJECT=OFF
cmake --build build --config Release --target rcd_capi

:: 2. Add-in: revit\RcDetailer.Revit\bin\Release\net8.0-windows\
dotnet build revit\RcDetailer.Revit\RcDetailer.Revit.csproj -c Release
```

- Build the engine **first**: the add-in build copies `rcd_capi.dll` into its output only if it exists.
- Revit 2026: add `-p:RevitVersion=2026` to the `dotnet build` line.
- Engine built elsewhere: add `-p:RcdNativeDir=C:\path\to\folder\` (with the trailing backslash).
- Then copy everything in `revit\RcDetailer.Revit\bin\Release\net8.0-windows\` as above.

Next: [run your first test](first-run.md).
