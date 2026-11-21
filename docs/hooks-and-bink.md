# Hooks & Bink 2 Internals — sow-skip-intro

Low-level reference for `src/skip_intro.cpp` and `src/video_filter.cpp`.

## 1. Bink 2 Exports (`bink2w64.dll`)

`ShadowOfWar.exe` statically imports `bink2w64.dll`, so it is already loaded when `sml_plugin_load` runs. All targets are resolved by export name via `GetProcAddress` (no byte patterns needed).

| Export | Calling Convention | Usage |
|---|---|---|
| `BinkOpen` | `void* __stdcall(const char* name, unsigned flags)` | Hooked via `host->hook_create`/`enable` |
| `BinkOpenWithOptions` | `void* __stdcall(const char* name, const void* options, unsigned flags)` | Hooked via `host->hook_create`/`enable` |
| `BinkGoto` | `void __stdcall(void* bink, unsigned frame, int flags)` | Direct call for `jump_to_end` method |

## 2. Reentrancy & Path Resolution

- **`OpenGuard` (`thread_local bool t_inside_open`):** `BinkOpenWithOptions` and `BinkOpen` can call each other internally. Only the outermost call on the current thread evaluates the filter and increments session stats.
- **Filename vs. Win32 `HANDLE`:**
  - If `(flags & 0x00800000) == 0` (`BINKFILEHANDLE` clear): `name` is a C-string path.
  - If `(flags & 0x00800000) != 0` (`BINKFILEHANDLE` set): `name` is a Win32 `HANDLE`, resolved to a normalized UTF-8 path via `GetFinalPathNameByHandleW(..., FILE_NAME_NORMALIZED)` + `WideCharToMultiByte`.
- **Filter (`src/video_filter.cpp`):** Strips directory components (`base_name`, handling `/` and `\`) and runs case-insensitive wildcard matching (`*` = any run, `?` = single char) over the comma/semicolon-separated `Skip` list.

## 3. Skip Methods & `BinkHeader` Safety

- **`fail_open` (default):** Calls `SetLastError(ERROR_FILE_NOT_FOUND)` and returns `nullptr` without opening the video.
- **`jump_to_end` (fallback):** Calls original `BinkOpen*`, inspects the first 16 bytes of the opaque `HBINK` handle as `BinkHeader`, and seeks to the final frame via `BinkGoto(bink, header->frames, 0)`:

| Offset | Type | Field | Plausibility Check |
|---|---|---|---|
| `+0x00` | `uint32_t` | `width` | `1 .. 16384` |
| `+0x04` | `uint32_t` | `height` | `1 .. 16384` |
| `+0x08` | `uint32_t` | `frames` | `1 .. 10,000,000` |
| `+0x0C` | `uint32_t` | `frame_num` | `<= frames` |

If any bound fails (e.g., future Bink struct layout change), the plugin logs a warning and lets the video play normally instead of corrupting memory.

## 4. Discovering Video Names

Set `[General] LogLevel = debug` in `x64/mods/loader.ini` and launch the game. `x64/mods/loader.log` will record `Playing <file>` or `Skipped <file>` for every Bink video opened. Never add `sow_logo4k_*.vib` (animated title-screen background).
