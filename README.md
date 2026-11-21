# sow-skip-intro

[sow-modloader](https://github.com/Stefan2102/sow-modloader) plugin for *Middle-earth: Shadow of War* (Steam x64) that skips startup legal and middleware splash videos. No game files are modified.

## Features

- **Bink 2 Hooking:** Intercepts `BinkOpen` and `BinkOpenWithOptions` in `bink2w64.dll` and fails opens for `legal_splash.vib` and `middleware_splash.vib` with `ERROR_FILE_NOT_FOUND` so the game skips straight to the title screen (preserving `sow_logo4k_*.vib`, the animated title-screen background).
- **Live Overlay Toggle:** Open the `sow-modloader` overlay (`Insert` → **Skip Intro**) to enable or disable startup video skipping. Changes save immediately.

## Settings

Auto-created at `x64/mods/skip-intro/skip-intro.ini`:

| Key (`[Settings]`) | Default | Description |
|---|---|---|
| `Enabled` | `true` | `false` plays startup splash videos normally |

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
- [docs/hooks-and-bink.md](docs/hooks-and-bink.md) — Bink 2 exports and `BINKFILEHANDLE` path resolution

## License

GPL-3.0, see [LICENSE](LICENSE). Uses `sow-modloader`'s plugin API header under its plugin exception.
