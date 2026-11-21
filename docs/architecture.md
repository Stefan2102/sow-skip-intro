# Architecture — sow-skip-intro

## Overview

`sow-skip-intro` hooks Bink 2 (`bink2w64.dll`, statically imported by `ShadowOfWar.exe`) during `sml_plugin_load` so startup splash videos are intercepted before the title screen appears.

## Hook Flow (`src/skip_intro.cpp`)

1. **Targets:** `BinkOpen` and `BinkOpenWithOptions` resolved from loaded `bink2w64.dll`, plus `BinkGoto` for `jump_to_end` fallback.
2. **Reentrancy guard (`OpenGuard`):** `BinkOpenWithOptions` and `BinkOpen` can call each other internally; `thread_local bool t_inside_open` ensures each video open is judged and counted once.
3. **Path resolution:** Supports both string filenames and Win32 `HANDLE` opens (`flags & 0x00800000` `BINKFILEHANDLE` via `GetFinalPathNameByHandleW`).
4. **Matching (`src/video_filter.cpp`):** Extracts the base filename (after last `/` or `\`) and performs case-insensitive `*`/`?` wildcard matching against the parsed comma/semicolon-separated skip list.
5. **Skip execution:**
   - `fail_open`: sets `ERROR_FILE_NOT_FOUND` and returns `nullptr` so the game immediately advances.
   - `jump_to_end`: opens the video, validates `BinkHeader` (`width`, `height`, `frames`, `frame_num`) plausibility before calling `BinkGoto(bink, frames, 0)`.

## Overlay & Thread Safety

- Registers `"Skip Intro"` with `sow-modloader` (`SML_IMGUI_VERSION == IMGUI_VERSION_NUM`).
- `Enabled`, `Method`, `g_skipped_count`, and `g_played_count` use `std::atomic`; `VideoFilter` is guarded by `g_filter_mutex` so live edits from the render-thread ImGui panel safely apply to future video opens and persist immediately to `mods/skip-intro/skip-intro.ini`.
- Unit tests in `tests/video_filter_test.cpp` validate list parsing, wildcard matching, and path normalization (`ctest --preset release`).
