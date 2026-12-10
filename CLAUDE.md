# Rules for working in this repo

Standing rule from Tom: code must always be well architected and structured.

- Read `ARCHITECTURE.md` first. Keep it up to date in the same PR as any structural change.
- Keep the core engine (`core/`) free of I/O, UI and Revit code. Front ends call `rcd::runDetailing`.
- Respect the dependency direction: `app → project → exchange → io → core`, `capi → exchange`, `examples → core`, `app → occt → core`.
- Host apps (Revit add-in, IFC, UI) only talk to the engine via `docs/exchange-format.md` (JSON over `rcd_capi`). Change the schema doc, C++ exchange, C# DTOs and tests together.
- Revit add-in (`revit/`): thin host, no detailing logic, C# with nullable enabled and warnings as errors.
- Modern C++20: RAII, value types, `std::optional`, no raw `new`/`delete`, no globals.
- Code rules (EC2 UK NA, BS 8666) live in `core/*/codes/` as pure functions with clause references in comments.
- Every new rule or behaviour gets a unit test in `tests/` with a hand-checked value.
- Build must stay warning-free (`-Werror` / `/WX` on by default).
- Build and test: `cmake -S . -B build && cmake --build build && ctest --test-dir build --output-on-failure`.
- Units are millimetres and MPa throughout.
- Add-in tests (Revit-free code, any OS): `dotnet test revit/RcDetailer.Revit.Tests`.
- Log through `rcd::Logger` / `LogStage` (core) and `RunLog` (Revit); never write files or use a global logger in `core/`.
- Every PR that changes what a user sees updates the matching page in `docs/user-guide/` and adds a line to `docs/user-guide/whats-new.md`. A new command also needs a `commands` entry in `docs/user-guide/guide.json` (the add-in tests check this).
- IFC importer tests: `cd tools/ifc2rcd && RCD_BIN=../../build/rcd python -m unittest test_ifc2rcd` (needs `pip install ifcopenshell`).
