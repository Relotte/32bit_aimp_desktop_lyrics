# Changelog

All notable changes to this project are documented here.

## [v1.0.2] - 2026-08-11

### Fixed

- CUE tracks with empty embedded lyrics no longer block a local `.lrc`:
  when the lyrics service returns no usable lyrics, the plugin now falls
  back to the local `.lrc` before showing the placeholder.
- Local `.lrc` lookup now tries the audio file name first (e.g.
  `Disc 1.lrc` for `Disc 1.flac`), then the entry name formatted like the
  placeholder (`Artist - Title.lrc`), so CUE tracks whose LRC is named
  after the track title are found as well.
- Valid enhanced-LRC inline word timestamps (`<mm:ss[.fff]>`) are stripped
  from displayed text until word-level highlighting is implemented, while
  ordinary text such as `<3>` is preserved.
- Pausing an actively panning long line freezes its currently displayed
  interpolated position instead of snapping back to the last lower-rate AIMP
  position sample; resume re-anchors on the first advancing position report.
- The font-size label and quick-adjust SpinEdit now use symmetric vertical
  margins in their settings row instead of mismatched top-only offsets.
- Lyric outlines are generated from DirectWrite glyph geometry and stroked
  once instead of accumulating alpha through eight shifted text passes. This
  keeps outline opacity aligned with the gradient foreground during normal
  display and line crossfades.
- Simplified Chinese now consistently labels both lyric alpha sliders as
  "不透明度"; the existing background label was checked and already used
  "背景不透明度" correctly.
- Natural adjacent line changes no longer lose their crossfade when a delayed
  AIMP position report exceeds the panning clock's 500 ms re-anchor threshold
  or repeats the previous position. Explicit seeks, backwards moves and
  multi-line jumps still switch immediately; delayed timer frames are capped
  so one stall cannot consume the complete transition invisibly.

### Added

- Localized player controls in the lyric window's context menu: Play/Pause,
  Stop, Previous, Next and Open Main Window.
- Locked-mode click-through behavior and a restyled hover-to-unlock button:
  dark translucent rounded card, hover/press feedback, DPI-scaled icon with a
  vector fallback, and monitor-work-area-aware placement.
- A 10-frame unlock ICO generated from the vector source (16 through 256 px),
  with runtime frame reselection and button-metric updates when DPI changes.
- Explicit position-seek handling for immediate panning-clock re-anchoring.
- Optional window background settings in AIMP Preferences: enable/disable,
  RGB color and 0-100% opacity, persisted through AIMP's config service.
- AIMP Preferences are organized into Window, Styles and About tabs so all
  controls remain accessible within the fixed-size options dialog. Display,
  background and window behavior are grouped under Window; font and lyric
  colors are under Styles; About contains localized instructions for the
  context menu, default hotkey and locked-window unlock button, followed by
  project links.
- An optional 220 ms crossfade between complete lyric blocks, enabled by
  default in the Display group on the Window tab. Pausing freezes the
  transition, while explicit seeks and large position jumps finish it
  immediately so no half-faded line remains.
- Enhanced-LRC and bilingual regression fixtures/tests.
- GitHub Actions workflow: builds the plugin, uploads the `.aimppack`
  artifact with a tag-specific filename and publishes it to GitHub Releases
  on `v*` tags (Node 24 runtime actions).
- `BUILD.md` with English, Chinese and Russian build instructions and tested
  toolchain versions; a Russian README was added as well.
- Dynamic version badge in the README.
- Capability-probed rendering backends: Direct2D 1.3 is preferred where
  `ID2D1DeviceContext2` is available, Direct2D 1.1 is used otherwise when
  available, and the existing Direct2D 1.0 DCRenderTarget remains the final
  fallback. Windows 7 systems missing Direct2D 1.1 receive a localized
  KB2670838 guidance dialog with a persisted "do not show again" checkbox.

### Changed

- Usable local `.lrc` lyric files now take priority over embedded lyrics;
  plain embedded text remains available as a fallback.
- Long-line panning now uses a per-line anchored ~60 fps wall clock instead
  of re-anchoring on every ~10 fps AIMP position update. Line changes, seeks
  and deviations over 500 ms still trigger a re-anchor.
- The project was renamed and transferred to
  `cirtuslab/aimp_desktop_lyrics`; documentation and package links now use the
  organization repository.
- Local packaging now includes the hover-unlock icon asset.

## [v1.0.1] - 2026-08-06

Initial public release.

### Added

- Synchronized karaoke-style desktop lyrics overlay for AIMP 5.x with
  semi-transparent, always-on-top window.
- Embedded, local `.lrc` and AIMP lyrics service support; local `.lrc`
  files take priority over embedded lyrics.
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
