# Rules for working in this repo

Standing rule from Tom: code must always be well architected and structured.

- Read `ARCHITECTURE.md` first. Keep it up to date in the same PR as any structural change.
- Keep the core engine (`core/`) free of I/O, UI and Revit code. Front ends call `rcd::runDetailing`.
- Respect the dependency direction: `app → io → core`, `examples → core`.
- Modern C++20: RAII, value types, `std::optional`, no raw `new`/`delete`, no globals.
- Code rules (EC2 UK NA, BS 8666) live in `core/*/codes/` as pure functions with clause references in comments.
- Every new rule or behaviour gets a unit test in `tests/` with a hand-checked value.
- Build must stay warning-free (`-Werror` / `/WX` on by default).
- Build and test: `cmake -S . -B build && cmake --build build && ctest --test-dir build --output-on-failure`.
- Units are millimetres and MPa throughout.
