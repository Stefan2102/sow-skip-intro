# Architecture — sow-skip-intro

High-level runtime design of `sow-skip-intro`. For Bink 2 export details and `BINKFILEHANDLE` path resolution see [hooks-and-bink.md](hooks-and-bink.md).

## Module Layout

| File(s) | Responsibility |
|---|---|
| `src/video_filter.h/.cpp` | Pure, unit-testable path basename extractor (`base_name`) and built-in startup splash matcher (`is_startup_splash`) |
| `src/skip_intro.cpp` | `sow-modloader` API v2 exports, Bink 2 hooks, `skip-intro.ini` persistence, and `"Skip Intro"` ImGui panel |
| `tests/video_filter_test.cpp` | Unit tests for path handling and splash matching (`ctest --preset release`) |

## Threading & Lifecycle

1. **`sml_plugin_load` (loader thread):** Reads `[Settings] Enabled` from `mods/skip-intro/skip-intro.ini` (writing `true` on first run), registers the `"Skip Intro"` overlay panel, and hooks `BinkOpen` / `BinkOpenWithOptions` in `bink2w64.dll` (already loaded as a static game import).
2. **Video playback (game threads):** Detours are `noexcept`-guarded (`try/catch(...)` inside `should_skip`) with `thread_local OpenGuard` reentrancy protection; matching splash opens fail immediately with `ERROR_FILE_NOT_FOUND`.
3. **Overlay rendering (render thread):** Reads/updates `g_enabled` atomically and saves immediately via `host->config_set`.
