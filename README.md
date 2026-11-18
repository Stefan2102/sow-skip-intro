# sow-skip-intro

A [sow-modloader](https://github.com/Stefan2102/sow-modloader) plugin that skips
the legal and middleware splash videos *Middle-earth: Shadow of War* plays on
every start, so you get from launching the game to the title screen, and into
the game, faster. The title screen itself keeps its animated logo.

No game files are changed. Delete the `skip_intro` folder, or set
`Enabled = false`, and the videos play again.

## How it works

The game plays its videos with Bink 2 (`bink2w64.dll`). The plugin hooks
`BinkOpen` and `BinkOpenWithOptions` in that DLL. When the game opens a video
whose file name is on the skip list, the plugin skips it. Every video opened is
logged, so the list is easy to extend.

## Building

Requires Visual Studio 2022 (MSVC, C++20) and CMake 3.24 or newer. Run
`build.bat` (optionally `build.bat Debug`). It configures, builds and runs the
tests, then waits for a key press.

The loader's plugin API header is vendored in `thirdparty/sml/`, so the loader
repository is not needed to build.

## Installing

Requires sow-modloader in the game. Copy `build/Release/skip_intro.dll` to
`<game>/x64/mods/skip_intro/`, or:

```bash
cmake --install build --config Release --prefix "<game folder>/x64"
```

The plugin keeps everything in its own folder:

```
x64/mods/skip_intro/
├── skip_intro.dll
└── settings.ini      created on the first run
```

## Settings

`x64/mods/skip_intro/settings.ini` is created on the first run:

```ini
[Settings]
; false = play all videos normally
Enabled = true
; file names to skip, separated by commas; * and ? are wildcards
Skip = legal_splash.vib, middleware_splash.vib
; fail_open:   report the video as missing, so the game moves on
; jump_to_end: open the video and jump to its last frame
Method = fail_open
```

To find the names of other videos, set `LogLevel = debug` in
`x64/mods/loader.ini`. Every video the game opens then appears in
`x64/mods/loader.log` as `Playing <file>`, and skipped ones as
`Skipped <file>`.

Do not add `sow_logo4k_*.vib`: it is the animated background of the title
screen ("press to continue"), not an intro, and skipping it leaves that screen
with only text.

If skipping with `fail_open` causes a black screen or other problems in a
later game version, switch to `jump_to_end`.

## License

GPL-3.0, see [LICENSE](LICENSE). `thirdparty/sml/plugin_api.h` is part of
sow-modloader and is used under its plugin exception.
