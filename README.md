# rc-detailer

Host-independent reinforced concrete detailing engine (C++20). UK: EC2 + UK NA, BS 8666.

**The idea:** bars are hosted by the **pour they are cast in**, not by Revit-style elements. Users make their own hosts by combining elements or drawing break lines/planes. Pour sequence then drives starters, laps, BBS batches and pour cards.

## Status: first vertical slice
- Users build pours: one per element, then **combine** and **split** with break planes (levels and plan lines).
- Columns: starter bars in the base, one lift of bars per slab pour, EC2 laps, links at EC2 9.5.3 spacings (reduced in lap and slab zones).
- Every bar hosted in its pour; projections into later pours recorded; sequencing checks.
- Outputs: BS 8666 schedule CSV grouped by pour, pour cards, SVG elevation coloured by host pour.

See [ARCHITECTURE.md](ARCHITECTURE.md).

## Build

Needs CMake 3.20+ and a C++20 compiler (MSVC 2022, GCC 11+, Clang 14+). No other dependencies yet.

```bash
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

## Run the example

```bash
./build/rcd out          # Windows: build\Release\rcd.exe out
```

Writes `out/schedule.csv`, `out/pour_cards.txt` and `out/C1_elevation.svg`.

The example is a 400×400 column (8H20, H8 links, C32/40) on a pad base, through a level 1 slab (cast in two bays split by a break line) to a roof slab.
