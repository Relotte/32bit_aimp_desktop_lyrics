# AIMP Desktop Lyrics

[English](README.md) | [简体中文](README_zh-CN.md) | [Русский](README_ru-RU.md)

![Language](https://img.shields.io/badge/language-C%2B%2B-00599C)
![Version](https://img.shields.io/github/v/release/cirtuslab/aimp_desktop_lyrics?label=version&color=blue)
![License](https://img.shields.io/badge/license-MIT-green)
![AIMP](https://img.shields.io/badge/AIMP-5%2B-orange)

A desktop lyrics overlay plugin for [AIMP](https://www.aimp.ru/) 5.x.

Developed with reference to NetEase Cloud Music's desktop lyrics, it
displays synchronized, karaoke-style lyrics in a semi-transparent,
always-on-top window with per-line colors, gradients, outlines and smooth
~60 fps panning for long lines.


## What's New in v1.0.2

- CUE tracks with empty embedded lyrics now fall back to a local `.lrc`
  instead of showing blank lyrics.
- Local `.lrc` lookup tries the audio file name first, then the entry name
  (`Artist - Title.lrc`), so CUE tracks whose LRC is named after the track
  title are found too.
- Usable local `.lrc` lyric files now take priority over embedded lyrics;
  enhanced LRC word-time tags are hidden until word-level highlighting is
  implemented.
- Long-line panning now has seek-aware anchoring and pause/resume freezing to
  avoid the pause-time backward spring.
- The right-click menu adds localized player controls. Locked mode is
  click-through and has a DPI-aware, interactive hover-to-unlock button.
- AIMP Preferences now offers an optional RGB/opacity window background;
  lyric-line changes can use a pause-aware, seek-safe crossfade that is
  enabled by default and can be disabled from Window > Display. The crossfade
  remains active across delayed or repeated adjacent position reports.
- Outlines now use single-pass DirectWrite glyph geometry, avoiding opacity
  accumulation from shifted text copies. The renderer prefers Direct2D 1.3,
  falls back through 1.1 to 1.0, and can guide Windows 7 users to the required
  Platform Update without repeatedly prompting after they opt out.
- Preferences are split into Window, Styles and About tabs to fit AIMP's
  fixed-size settings page: display/background/behavior settings are under
  Window, font/colors under Styles, and About explains the context menu,
  default hotkey and locked-window unlock flow before the project links.
- CI/release packaging and English, Chinese and Russian documentation were
  expanded for the renamed `cirtuslab/aimp_desktop_lyrics` project.

See [CHANGELOG.md](CHANGELOG.md) for the full history.

## Features

- Synchronized LRC lyrics: embedded, local `.lrc`, AIMP lyrics service
  (local `.lrc` files take priority over embedded lyrics)
- Bilingual lyrics with automatic detection of `GBK`, `UTF-8` and
  `Shift-JIS` encodings
- No lyric placeholder (singer - title)
- Preset color schemes and a custom palette
- Font / color / opacity / gradient / window-background settings in AIMP
  Preferences
- Optional smooth line-change crossfades that freeze while playback is paused
- Pin, lock, drag and hotkey toggle (`Ctrl+D`)

## Install

Double-click the packaged `.aimppack` to install.

Alternatively, install it via AIMP: Main Menu -> Options... -> Plugins ->
Install, select the `.aimppack`, then restart AIMP.

## Usage

- `Ctrl+D` toggles the lyrics overlay.
- Right-click the overlay for settings, pin and lock.

## Other

See [BUILD.md](BUILD.md) for build instructions.

Author: 0x114514BB

Built with DeepSeek V4 Flash and Codex.
