# AIMP Desktop Lyric

[English](README.md) | [简体中文](README_zh-CN.md)

![Language](https://img.shields.io/badge/language-C%2B%2B-00599C)
![Version](https://img.shields.io/badge/version-v1.0.1-blue)
![License](https://img.shields.io/badge/license-MIT-green)
![AIMP](https://img.shields.io/badge/AIMP-5%2B-orange)

A desktop lyrics overlay plugin for [AIMP](https://www.aimp.ru/) 5.x.

Displays synchronized, karaoke-style lyrics in a semi-transparent,
always-on-top window with per-line colors, gradients, outlines and smooth
~60 fps panning for long lines.

## Features

- Synchronized LRC lyrics: embedded, local `.lrc`, AIMP lyrics service
- Auto reload of a late-arriving local `.lrc` (5 retries, 250 ms..5 s)
- Long-intro placeholder (artist - title until the first lyric)
- Preset color schemes and a custom palette that is backed up
- Font / color / opacity / gradient settings in AIMP Preferences
- Pin, lock, drag and Ctrl+D toggle

## Build

Requirements: Visual Studio 2019, Windows 10 SDK, CMake, Ninja.

The AIMP SDK C++ headers are expected at `../Sources/Cpp` relative to this
repository (clone it next to an AIMP SDK checkout). Use `-DAIMP_SDK_DIR=...`
to point at a different location.

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

Outputs: `build/aimp_desktop_lyric.dll` (plugin) and
`build/test_lyrics_window.exe` (standalone test).

To distribute, package the plugin as an `.aimppack` (a zip containing the
`aimp_desktop_lyric` folder with the 64-bit DLL under `x64/` and `Langs/`).

## Install

Install the packaged `.aimppack` via AIMP:

Main Menu -> Options... -> Plugins -> Install, select the `.aimppack`,
then restart AIMP.

## Usage

- `Ctrl+D` toggles the lyrics overlay.
- Right-click the overlay for settings, pin and lock.
- The "Desktop Lyric" page lives in AIMP Preferences.

Author: 0x114514BB
