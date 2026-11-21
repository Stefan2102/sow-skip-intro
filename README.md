# sow-skip-intro

[sow-modloader](https://github.com/Stefan2102/sow-modloader) plugin for *Middle-earth: Shadow of War* (Steam x64) that skips startup legal and middleware splash videos. No game files are modified.

## Features

- **Bink 2 Hooking:** Intercepts `BinkOpen` and `BinkOpenWithOptions` in `bink2w64.dll` and skips videos matching the configured wildcard list (`*`, `?`).
- **Two Skip Methods:** `fail_open` (reports video missing — fastest) and `jump_to_end` (opens and seeks to last frame — fallback if `fail_open` causes issues).
- **Live Overlay Controls:** Open the `sow-modloader` overlay (`Insert` → **Skip Intro**) to toggle skipping, switch methods, edit patterns, or view session skipped/played counts. Changes save immediately.

## Settings

Auto-created at `x64/mods/skip-intro/skip-intro.ini`:

| Key (`[Settings]`) | Default | Description |
|---|---|---|
| `Enabled` | `true` | `false` plays all videos normally |
| `Skip` | `legal_splash.vib, middleware_splash.vib` | Comma-separated filenames (`*` / `?` wildcards) |
| `Method` | `fail_open` | `fail_open` or `jump_to_end` |

- Set `LogLevel = debug` in `x64/mods/loader.ini` to log every opened video (`Playing <file>` / `Skipped <file>`) in `x64/mods/loader.log`.
- Do not add `sow_logo4k_*.vib` — it is the animated title-screen background.

## Building

Requires Visual Studio 2022 (MSVC x64, C++20), CMake ≥ 3.24, and `sow-modloader` cloned beside this repository (override via `-DSOW_MODLOADER_DIR=<path>`).

```bash
cmake --preset msvc-x64
cmake --build --preset release
ctest --preset release
```

## Installing

```bash
cmake --install build --config Release --prefix "<game folder>/x64"
```

Installs to `x64/mods/skip-intro/skip-intro.dll`. Delete the `x64/mods/skip-intro/` folder to uninstall.

## Documentation

- [docs/architecture.md](docs/architecture.md) — module layout, lifecycle, and threading model
- [docs/hooks-and-bink.md](docs/hooks-and-bink.md) — Bink 2 exports, `BINKFILEHANDLE` resolution, `BinkHeader` validation, and debug-log video discovery

## License

GPL-3.0, see [LICENSE](LICENSE). Uses `sow-modloader`'s plugin API header under its plugin exception.
