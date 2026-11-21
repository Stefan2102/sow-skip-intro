# Hooks & Bink 2 Internals — sow-skip-intro

Low-level reference for `src/skip_intro.cpp` and `src/video_filter.cpp`.

## 1. Bink 2 Exports (`bink2w64.dll`)

`ShadowOfWar.exe` statically imports `bink2w64.dll`, so it is already loaded when `sml_plugin_load` runs. Targets are resolved by export name via `GetProcAddress` (no byte patterns needed).

| Export | Calling Convention | Usage |
|---|---|---|
| `BinkOpen` | `void* __stdcall(const char* name, unsigned flags)` | Hooked via `host->hook_create`/`enable` |
| `BinkOpenWithOptions` | `void* __stdcall(const char* name, const void* options, unsigned flags)` | Hooked via `host->hook_create`/`enable` |

## 2. Reentrancy, Path Resolution & Skipping

- **`OpenGuard` (`thread_local bool t_inside_open`):** `BinkOpenWithOptions` and `BinkOpen` can call each other internally. Only the outermost call on the current thread evaluates the filter.
- **Filename vs. Win32 `HANDLE`:**
  - If `(flags & 0x00800000) == 0` (`BINKFILEHANDLE` clear): `name` is a C-string path.
  - If `(flags & 0x00800000) != 0` (`BINKFILEHANDLE` set): `name` is a Win32 `HANDLE`, resolved to a normalized UTF-8 path via `GetFinalPathNameByHandleW(..., FILE_NAME_NORMALIZED)` + `WideCharToMultiByte`.
- **Built-in splash list (`src/video_filter.cpp`):** Strips directory components (`base_name`) and matches `legal_splash.vib` and `middleware_splash.vib` case-insensitively (excluding `sow_logo4k_*.vib`, the animated title-screen background).
- **Skip mechanism:** Calls `SetLastError(ERROR_FILE_NOT_FOUND)` and returns `nullptr` without opening the video.
