# TODO / v1.0.2 Development Plan

This file is the working plan for AIMP Desktop Lyrics v1.0.2. Keep the
checkboxes synchronized with the actual working tree. v1.0.2 is a stability
and existing-WIP release; large rendering features are explicitly deferred so
they do not block the patch release.

## Release goal

Ship the CUE/LRC fixes and current overlay improvements with stable horizontal
panning, reliable pause/resume and lock behavior, two small visual options,
consistent v1.0.2 metadata, and a locally installable `.aimppack`.

## Completed since v1.0.1

These items are already implemented in `HEAD` or the current working tree.
They belong to the v1.0.2 release even though the remaining P0 runtime checks
and release-readiness work below are not complete yet.

### Lyrics and playback

- [x] Fall back to a local `.lrc` when a CUE entry has no usable embedded
  lyrics, before showing the artist-title placeholder.
- [x] Search local lyrics by both the audio filename and the sanitized
  `Artist - Title.lrc` entry name.
- [x] Give a usable local timed `.lrc` priority over embedded lyrics while
  retaining plain embedded text as a fallback and the late-LRC retry path.
- [x] Strip valid enhanced-LRC `<mm:ss[.fff]>` word timestamps from displayed
  text until word-level highlighting exists. Preserve ordinary angle-bracket
  text such as `<3>` and cover enhanced bilingual input with automated tests.
- [x] Add localized right-click player commands: Play/Pause, Stop, Previous,
  Next and Open Main Window.

### Overlay behavior

- [x] Rework long-line panning around a per-line wall-clock anchor instead of
  re-anchoring on every ~10 fps AIMP position event; add explicit seek
  re-anchoring and a 500 ms sanity threshold for discontinuities.
- [x] Prevent the horizontal pan from springing backwards on pause. Freeze the
  currently displayed 60 fps interpolated clock rather than the last ~10 fps
  AIMP position report; preserve that frozen value during repeated paused
  reports and re-anchor on the first advancing report after resume
  (implemented 2026-08-09).
- [x] Add the locked-mode click-through foundation and a separate topmost,
  hover-to-unlock button with a packaged icon. Its remaining placement and
  visibility defects are tracked as a P0 hardening item below.
- [x] Restyle the unlock button as a 44dp dark translucent rounded card with
  borderless neutral/hover/pressed states, background/opacity feedback, crisp
  DPI-scaled icon loading and a vector fallback. Clamp placement to the active
  monitor work area and fix packaged/development icon lookup (2026-08-09).
- [x] Generate a transparent multi-resolution `unlock.ico` from the 512x512
  SVG with 16/20/24/32/40/48/64/96/128/256 px frames. On DPI changes, reload
  the closest frame and update button/icon size, corner region and gap while
  retaining compatibility with systems without `GetDpiForWindow`.

### Project and release engineering

- [x] Rename and transfer the repository to
  `cirtuslab/aimp_desktop_lyrics`; update project links and the release badge.
- [x] Add Russian README/build documentation alongside English and Chinese.
- [x] Update CI to build and upload `.aimppack` artifacts and publish
  tag-specific packages to GitHub Releases using current Node 24 actions.
- [x] Include `assets/unlock.ico` in local packages; complete a successful
  Release build and automated test run; overwrite the local install-test
  `.aimppack` on 2026-08-09.

## Phase 1 - Stability blockers (P0)

- [x] Validate pause/resume in AIMP with a long line that is actively panning:
  pause at the start, middle and end; leave it paused for both less and more
  than 500 ms; resume; seek in both directions; repeat with translated lyrics.
  Acceptance: the offset is monotonic while playing, motionless while paused,
  and does not jump backward or forward on pause/resume. Passed on real AIMP
  hardware/software by the user on 2026-08-09.
- [x] Confirm the previously reported in-motion panning stutter/offset glitch
  ("卡顿偏移") no longer reproduces with the anchored-clock implementation.
  Real-AIMP scrolling validation passed on 2026-08-09; reopen and instrument
  reported/anchor/interpolated time only if the symptom returns.
- [ ] Validate and harden the restyled unlock button in AIMP. Cover hover
  delay, normal/hover/pressed appearance, leaving/re-entering the lyric window,
  top-edge fallback, moving the overlay, DPI scaling and multiple monitors.
  Acceptance: the button appears predictably, remains clickable and always
  disappears after unlock or the configured leave grace period.

## Phase 2 - Small v1.0.2 visual features (P1)

- [x] Add configurable window background: `show background`, RGB color and
  opacity in the AIMP Preferences page, persisted through the existing config
  service. Acceptance: disabling it is fully transparent; enabling it paints
  consistently both while idle and dragging; settings survive restart.
- [x] Add an enabled-by-default Boolean option to the Display group on the
  Window tab for a short fade transition on lyric-line changes without
  changing lyric selection or panning time. Acceptance: disabling it switches
  lines immediately; transitions finish deterministically, seeking does not
  leave a half-faded line, and pause freezes all animation.
- [x] Replace the eight overlapping shifted-text outline passes with
  `GetGlyphRunOutline` geometry rendered by one `DrawGeometry` stroke and one
  `FillGeometry` fill. Foreground and outline transition opacity are now each
  applied once without suppressing the existing line-change animation. A
  follow-up keeps natural adjacent changes fading across delayed/repeated AIMP
  position reports and clamps a delayed animation step so one stall cannot
  skip the entire visual transition.
- [x] Prefer a capability-probed Direct2D 1.3 device context on Windows 10/11,
  use the shared Direct2D 1.1 path on Windows 8/8.1 and Windows 7 with the
  Platform Update, and retain the Direct2D 1.0 DCRenderTarget fallback. The
  DLL has no static `d2d1_3.dll` import. On Windows 7 without Direct2D 1.1,
  show a localized KB2670838 guidance dialog with a persisted "do not show
  again" checkbox.
- [x] Split the fixed-size AIMP Preferences page into localized Window, Styles
  and About tabs. Window contains display/background/window behavior; Styles
  contains font/lyric colors; About contains a localized Instructions group
  covering the context menu, default hotkey and locked-window unlock flow,
  followed by project links. Every setting remains reachable without changing
  persistence or behavior.

## Phase 3 - Release readiness

- [x] At feature freeze, change user-visible version strings in
  `src/plugin.cpp` and `packaging/ReadMe.txt` from v1.0.1 to v1.0.2; align the
  final README summaries and replace the changelog's `Unreleased` marker with
  the actual release date.
- [x] Review all current uncommitted WIP together: repository rename links,
  CUE/local-LRC fallback, right-click player controls, enhanced-LRC tag
  stripping, animation changes, localization and unlock assets.
- [x] Run `build.ps1 -SkipSdk`, require all automated tests to pass, and
  overwrite the local `aimp_desktop_lyric.aimppack` after every successful
  final build so it is ready for installation testing.
- [ ] Install the package in AIMP and manually smoke-test: first run, plugin
  reload, embedded/local/CUE lyrics, bilingual display, long intro, late LRC
  reload, transport menu, pin/lock, pause/resume, seek and multiple DPI values.
  Also verify background enable/color/0-100% opacity persistence while idle
  and dragging, plus natural line crossfade, pause/resume during a transition
  and seek in both directions while a transition is active; repeat line changes
  with the smooth-transition option disabled. Open each Window, Styles and
  About tab at multiple DPI values; verify every control
  is visible, verify the font-size label and SpinEdit are vertically centered,
  and confirm Apply, Reset, tab switching and dialog reopen preserve state.
  Also validate the geometry outline and line-crossfade alpha on the 1.3/1.1
  path, force the 1.0 fallback once, and verify the Windows 7 Platform Update
  prompt plus its persisted "do not show again" checkbox on an actual or VM
  Windows 7 installation.
- [x] Confirm the release diff contains every required asset and no generated
  `build/`, local `.aimppack` or `codex-context/` content.

## Deferred beyond v1.0.2

- [ ] **v1.1.0:** Word-level lyrics. Preserve and parse enhanced-LRC
  `<mm:ss[.fff]>` timestamps, map timestamps to text ranges, highlight played
  words and add played/unplayed style configuration. Tags are intentionally
  stripped for display in v1.0.2.
- [ ] **v1.1.0:** Configurable lyric shadow, glow and outline width: direction,
  colors and sizes. The current outline is a fixed 1 px vector-geometry stroke;
  Direct2D 1.1/1.3 effect capability probing is already available for soft
  shadow/glow, with the 1.0 backend reserved for hard-shadow fallback.
