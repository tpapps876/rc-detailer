# rc-detailer

Host-independent reinforced concrete detailing engine (C++20). UK: EC2 + UK NA, BS 8666.

**The idea:** bars are hosted by the **pour they are cast in**, not by Revit-style elements. Users make their own hosts by combining elements or drawing break lines/planes. Pour sequence then drives starters, laps, BBS batches and pour cards.

## Status: first vertical slice
- Users build pours: one per element, then **combine** and **split** with break planes (levels and plan lines).
- Columns: starter bars in the base, one lift of bars per slab pour, EC2 laps, links at EC2 9.5.3 spacings (reduced in lap and slab zones).
- Every bar hosted in its pour; projections into later pours recorded; sequencing checks.
- Outputs: BS 8666 schedule CSV grouped by pour, pour cards, SVG elevation coloured by host pour.
- **Revit exchange:** JSON model/result format, a C API DLL (`rcd_capi`), and a Revit 2025+ add-in that exports concrete, runs the engine and creates native Rebar hosted per pour. See [docs/exchange-format.md](docs/exchange-format.md).

See [ARCHITECTURE.md](ARCHITECTURE.md).

## Build

Needs CMake 3.20+ and a C++20 compiler (MSVC 2022, GCC 11+, Clang 14+). nlohmann/json is downloaded by CMake.

```bash
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

## Run the example

```bash
./build/rcd --out out                          # built-in example
./build/rcd --write-example model.json         # example as rcd.model/1 JSON
./build/rcd --model model.json --out out       # run any model file
```

Writes `result.json`, `schedule.csv`, `pour_cards.txt` and `<column>_elevation.svg`.

## Revit add-in (Revit 2025+)

```bat
cmake -S . -B build && cmake --build build --config Release --target rcd_capi
dotnet build revit\RcDetailer.Revit\RcDetailer.Revit.csproj -c Release
```

Copy `RcDetailer.addin` and the contents of `revit\RcDetailer.Revit\bin\Release\net8.0-windows\` (including `rcd_capi.dll`) to `%APPDATA%\Autodesk\Revit\Addins\2025\`. CI also publishes the built add-in as an artifact.

Ribbon tab **RC Detailer**:
- **Detail rebar:** exports concrete, runs the engine, creates Rebar (replaces rebar it made before).
- **Load pours:** stores a pour recipe from an `rcd.model/1` file (pour ids = Revit UniqueIds).
- **Export model:** writes the model as JSON for the CLI.

Column design comes from optional instance parameters `RCD Bar Dia`, `RCD Bars Along B`, `RCD Bars Along H`, `RCD Link Dia`, `RCD Cover`, `RCD fck`.

The example is a 400×400 column (8H20, H8 links, C32/40) on a pad base, through a level 1 slab (cast in two bays split by a break line) to a roof slab.
