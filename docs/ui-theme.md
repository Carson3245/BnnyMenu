# BnnyUI - theme and layout

Win32 + GDI, no toolkit. Rebuilt 2026-12-22 against antislop (core + ui) in
`during` mode.

Source is split by responsibility:

| File | Owns |
|---|---|
| `src/ui/theme.h` / `theme.cpp` | palette, DPI scale, six Consolas fonts, `Mix` |
| `src/ui/widgets.h` / `widgets.cpp` | fill, panel, hairline, text, scanlines, corner ticks, segmented state bar, button states |
| `src/ui/rainfx.h` / `rainfx.cpp` | two-layer digital rain |
| `src/ui/main.cpp` | layout, status, jobs, log, input, window lifecycle |

## Design Read

Direction: Matrix terminal control panel for a single-operator game launcher,
built as a desktop instrument rather than a marketing page. The focal point is
the primary `MAP & VERIFY` action, then the 2 x 2 status grid; the log is the
quiet third read. Dial declaration: ENERGY 4, RHYTHM 3, MOTION 4. Dark base is
the branding direction, not a default.

## Direction

Phosphor terminal. One dark surface, one green accent, one typeface (Consolas),
one motion (digital rain). No gradients, no rounded corners, no drop shadows,
no icon set, no second accent.

## Tokens

| Token | Value | Use |
|---|---|---|
| `kBg` | `#040705` | client base, action-rail plate |
| `kPanel` | `#090E0A` | header band, card fill, caption colour |
| `kPanelHi` | `#0F1811` | hovered secondary button |
| `kPanelLo` | `#060A07` | pressed secondary button, unlit surfaces |
| `kBorder` | `#1A2C1F` | 1 px rules and panel edges |
| `kBorderHi` | `#366040` | hovered secondary border, log corner ticks |
| `kEdgeDim` | `#16261C` | disabled border |
| `kTrack` | `#121E15` | unlit activity track |
| `kText` | `#CEF6D6` | primary text, caption text |
| `kMuted` | `#7AA084` | labels, hints |
| `kDim` | `#648770` | timestamps, disabled text; 4.86:1 on `kPanel` |
| `kAccent` | `#3AE86E` | primary action, focus ring, good state |
| `kAccentHi` | `#7AFFA2` | primary hover, focus corner ticks |
| `kAccentLo` | `#229647` | primary pressed |
| `kOnAccent` | `#030C06` | text on the primary fill |
| `kGreen` | `#3AE86E` | good state |
| `kAmber` | `#E0B042` | busy / warning state |
| `kRed` | `#FF5C5C` | error state |
| `kLogBg` | `#060A07` | log well |
| `kScanline` | `#060C08` | CRT scanline in the header band |
| `kLogText` | `#B2E2BE` | log body |
| `kRain[0..5]` | `#09160C` to `#4AB058` | rain trail, darkest to head |

Type scale: title 22 bold, value 12 bold, label 8 bold tracked +2, button 9 bold
tracked +1, body and log 9 regular. All Consolas.

## Layout

Two columns under a 76 px header band. The band carries the mark, the target
line and the session state, and is the only surface with scanlines.

```
┌────────────────────────── 900 × 620 ──────────────────────────┐
│ BNNY   GTA V ENHANCED / BATTLE-EYE                  STANDBY   │  band + rain
├────────────────┬──────────────────────────────────────────────┤
│ MAP & VERIFY   │ SHIELD            │ GAME FOLDER               │  2 × 2 cards
│ LAUNCH GAME    │ BATTLE-EYE        │ GAME PROCESS              │
│ INJECT         ├──────────────────────────────────────────────┤
│ DUMP BE        │ LOG                                      3   │
│ UNINSTALL      │                                               │
│ REFRESH        │                                               │
│                │                                               │
│ keyboard       │                                               │
└────────────────┴──────────────────────────────────────────────┘
```

- Left rail: 196 px wide, primary action 52 px tall, five secondary actions
  40 px tall with 8 px gaps. The rail sits on a solid `kBg` plate with a 1 px
  right rule, so rain never crosses the button stack or the hint text.
- Right column: 2 × 2 cards, 70 px tall, 12 px gaps, over a log that takes the
  remaining height.
- Cards carry corner ticks and a 4-cell segmented state bar on the leading edge.
  Lit cells encode the state: 4 good/error, 2 warning, 1 idle. The colour is
  the state, so the card is readable before the text is.
- Log corner ticks use `kBorderHi`; the header shows `LOG` and a live line count.
- Window opens 900 x 620. Minimum track size is 800 x 560, which keeps the
  three-line legend and the card subtitles whole without clipping or ellipsis.

## Motion

Digital rain runs behind the panels and in the margins only; the header band
paints it over its scanlines, while the rail plate, cards and log cover it.
Columns are capped at 260, ticked every 33 ms, and rebuilt on `WM_SIZE`.
Positions are fixed-point (1000 units per pixel), so speed is independent of
DPI. Each column has its own rate and trail length; the trail fades along the
ramp, the head glyph mutates, and a column occasionally breaks into a glitch
burst with jitter and two streaks. Head brightness stays below text brightness.

Rain starts only when `SPI_GETCLIENTAREAANIMATION` is on and `R` toggles it at
runtime.

## Keyboard

| Key | Action |
|---|---|
| Tab / Shift+Tab | move focus forward / back, skipping disabled actions |
| Left / Right | move focus, skipping disabled actions |
| Enter / Space | run the focused action (primary when nothing is focused) |
| F5 | refresh status |
| R | toggle rain |
| Esc | close |

Focus draws a 1 px inner ring plus corner ticks; the ring uses `kOnAccent` on
the filled primary and `kAccent` on secondary buttons. The hint block under the
rail shows the hovered or focused action, or why it is unavailable, and the
keyboard legend when nothing is hot.

While a job runs, the session state reads `WORKING` in amber and a segment
sweeps a short track under it. The 33 ms timer redraws while the rain or a job
is active.

## States

Every control has five: idle, hover, focus, pressed, disabled.

- hover: secondary fill steps to `kPanelHi`, border to `kBorderHi`; primary
  fill steps to `kAccentHi`.
- pressed: the button face drops 2 px into the plate with a shadow on the top
  and left edge; the label drops 1 px. Mouse activation fires on release only
  when the same button is under the cursor.
- focus: inner ring and corner ticks, same control size.
- disabled: `kPanelLo` or a dimmed `kAccentLo`, `kEdgeDim` border, `kDim` text.
  Never reduced alpha.
- pointer: hand on a live action, no-entry on a disabled one, arrow elsewhere.

Log lines are stamped and typed: `[-]` red for failure, `[!]` amber for a
warning, `[+]` accent for a result, `[*]` / `[=]` / `[i]` muted for notes, body
`kLogText`.

## Build

```
msbuild src\ui\build\BnnyUI.vcxproj /p:Configuration=Release /p:Platform=x64 /m
```

Both `BnnyUI.vcxproj` and `CMakeLists.txt` list `theme.cpp`, `widgets.cpp` and
`rainfx.cpp`. `--check` runs the non-elevated preflight and writes
`BnnyUI.check.txt` next to the exe; used as the smoke test for this pass (exit
0, shield online, build 26300).
