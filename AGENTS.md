# AGENTS.md — sow-skip-intro

## Build & Test
```bash
cmake --preset msvc-x64
cmake --build --preset release
ctest --preset release --output-on-failure
```
- Toolchain: MSVC 2022 x64, C++20, CMake ≥ 3.24, static CRT (`/MT`), `/W4 /permissive- /utf-8`.
- Depends on `sow-modloader` via `-DSOW_MODLOADER_DIR` (default `../sow-modloader`) for `include/sml/plugin_api.h` and `thirdparty/imgui`; do not vendor copies.
- Output artifact: `mods/skip-intro/skip-intro.dll` (`skip-intro.ini`).

## Core Invariants
- **Bink 2 safety (`src/skip_intro.cpp`):** Guard reentrant `BinkOpen`/`BinkOpenWithOptions` calls with `thread_local OpenGuard`; never let exceptions escape a Bink detour; check `BinkHeader` plausibility (`width`, `height`, `frames`, `frame_num`) before calling `BinkGoto` in `jump_to_end` mode.
- **Default skip list:** Never add `sow_logo4k_*.vib` (title screen animated background).
- **Thread safety:** Guard live `VideoFilter` updates from the render-thread ImGui panel with `g_filter_mutex`; use atomics for `Enabled`, `Method`, and session counts.
- **Testable separation:** Keep wildcard/path filtering pure inside `src/video_filter.*` with full coverage in `tests/video_filter_test.cpp`.

## Docs & Repo Hygiene
- Keep `README.md` and `docs/` (`architecture.md`, `hooks-and-bink.md`) compact and aligned with `sow-modloader`'s style.
- Run `ctest --preset release` after every change; never commit `build/`, `*.pdb`, `*.log`, or IDA databases.
