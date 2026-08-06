# Changelog

All notable changes to this project are documented here.

## [v1.0.2] - 2026-08-06

### Fixed

- CUE tracks with empty embedded lyrics no longer block a local `.lrc`:
  when the lyrics service returns no usable lyrics, the plugin now falls
  back to the local `.lrc` before showing the placeholder.
- Local `.lrc` lookup now tries the audio file name first (e.g.
  `Disc 1.lrc` for `Disc 1.flac`), then the entry name formatted like the
  placeholder (`Artist - Title.lrc`), so CUE tracks whose LRC is named
  after the track title are found as well.

### Added

- GitHub Actions workflow: builds the plugin, uploads the `.aimppack`
  artifact and publishes it to GitHub Releases on `v*` tags
  (Node 24 runtime actions).
- `BUILD.md` with bilingual build instructions and tested toolchain
  versions.
- Dynamic version badge in the README.

## [v1.0.1] - 2026-08-06

Initial public release.

### Added

- Synchronized karaoke-style desktop lyrics overlay for AIMP 5.x with
  semi-transparent, always-on-top window.
- Embedded, local `.lrc` and AIMP lyrics service support; embedded lyrics
  take priority over local `.lrc` files.
- Bilingual lyrics with automatic `GBK`, `UTF-8` and `Shift-JIS` detection.
- Long-intro placeholder (artist - title until the first lyric).
- Local `.lrc` auto-reload (5 retries, 250 ms..5 s) for late-arriving
  files.
- ~60 fps panning for long lines with 0.5 s holds (gap > 3 s).
- Preset color schemes (Ringo Red / Meow-dad Orange / Mango Yellow /
  Vanilla Green / DeepSeek Blue / ZTMY Purple / Custom) with a backed-up
  custom palette.
- Font / color / opacity / gradient settings, pin / lock / drag and a
  `Ctrl+D` toggle.
