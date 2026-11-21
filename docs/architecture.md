# Architecture — sow-skip-intro

High-level runtime design of `sow-skip-intro`. For Bink 2 export details, `BINKFILEHANDLE` resolution, and `BinkHeader` validation see [hooks-and-bink.md](hooks-and-bink.md).

## Module Layout

| File(s) | Responsibility |
|---|---|
| `src/video_filter.h/.cpp` | Pure, unit-testable list parser (`parse_list`), path basename extractor (`base_name`), and `*`/`?` wildcard matcher |
| `src/skip_intro.cpp` | `sow-modloader` API v2 exports, Bink 2 hooks, `skip-intro.ini` persistence, and `"Skip Intro"` ImGui panel |
| `tests/video_filter_test.cpp` | Unit tests for list parsing, wildcard matching, and path handling (`ctest --preset release`) |

## Threading & Lifecycle

1. **`sml_plugin_load` (loader thread):** Reads `Enabled`, `Skip`, and `Method` from `mods/skip-intro/skip-intro.ini` (writing defaults on first run), registers the `"Skip Intro"` overlay panel, and hooks `BinkOpen` / `BinkOpenWithOptions` in `bink2w64.dll` (which is already loaded as a static game import).
2. **Video playback (game threads):** Detours are `noexcept`-guarded (`try/catch(...)` inside `should_skip`), acquire `g_filter_mutex` briefly for `VideoFilter::matches`, and update atomic session counters (`g_skipped_count`, `g_played_count`).
3. **Overlay rendering (render thread):** Reads atomic flags/counters and updates `g_filter` under `g_filter_mutex` when the user edits patterns or resets defaults, saving immediately via `host->config_set`.
