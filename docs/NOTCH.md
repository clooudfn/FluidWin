# The notch: use cases, gaps and roadmap

Read-only analysis of the notch (Dec 2026). No source file was changed. The source of truth is
`notch.h` (~1,800 lines), wired from `fluidwin.cpp`, `dock.h`, `sensori.h`, `comodita.h`,
`musica.h`, `notifiche.h`, `centro.h` and `impostazioni.h`.

## 1. What it is

A layered, always-on-top window at the top centre of the dock's screen. It is click-through until
the mouse rests on it (150 / 300 / 450 ms, setting "Apertura") or a notification needs a click;
hover inflates it slightly. It hides itself over fullscreen apps. With the notch turned off it
parks above the screen edge and slides down only when it has something to say; music and the
timer then live in a capsule at the start of the dock.

## 2. Scenes: the complete use-case inventory

| # | Scene | Trigger | Content | Interaction | Life |
|---|-------|---------|---------|-------------|------|
| 1 | ORA | idle | clock, weekday, date; shelved-file badge; cup / moon signs; mic and camera dots | click anywhere opens the notification panel (`apriCentro(P_NOTIFICHE)`); hovering the cup or moon opens its panel | permanent |
| 2 | MUSICA | a media session is playing | cover, animated bars, clock | click opens the app that is playing (AUMID); hover (fixed notch) opens APERTO | while playing |
| 3 | APERTO | hover on the music | 62 px cover, title, artist, progress bar, prev / play-pause / next | drag the progress bar to seek; click the arrows | while hovered |
| 4 | TIMER | a countdown is running | ring, remaining time in orange | hover opens TIMER_APERTO | while running |
| 5 | TIMER_APERTO | hover on the timer | large countdown, `+1 min`, pause / resume, stop | three buttons | while hovered |
| 6 | SVEGLIO | hover on the cup | "Keep awake", expiry, `+1 hour`, off | two buttons; a click keeps the panel 4 s (touch) | while hovered |
| 7 | SILENZIO | hover on the moon | "Do not disturb", expiry, `+1 hour`, off | two buttons | while hovered |
| 8 | VOLUME | volume keys | speaker, waves, `%` or "Muted" | none | 1.4 s |
| 9 | NOTIFICA | a FluidWin notification | app icon, app, title, body | click opens the app, X drops it | 5.5 s of visible time (paused while covered by a more important scene, extended 1.5 s while hovered) |
| 10 | AVVISO | built-in short notices | AI agent status 3.2 s (green done / amber waiting / red error), battery, charging, headphones with `%` 2.5 s, always-on-top pin 1.6 s | none | per notice |
| 11 | SUONA | the timer fired | pulsing orange ring, "Timer done / Click to stop" | click silences | until silenced |
| 12 | SCAFFALE | files dragged onto the notch, or hover while it holds files | drop zone / shelf: up to 200 entries, thumbnails for the first 12, 6 visible + "+N", "All", "Clear" | drop files, click to open, drag out (own thread, entry removed after a successful drag) | while it holds files |

Sources: microphone and camera are detected in `sensori.h` (WASAPI sessions; Windows privacy
registry for the webcam), battery and Bluetooth headphones in the same file, keep-awake / DND /
timer in `comodita.h`, media in `musica.h`, notifications in `notifiche.h`, AI agent status in
`centro.h`.

## 3. Boundary behaviour to preserve

- Hit-testing is off by default (`WS_EX_TRANSPARENT`) so the notch does not steal the window-drag
  area; it becomes clickable only on hover, on a notification, or while a shelf drag is in flight.
- Fullscreen apps: the notch is hidden, volume falls back to the glass OSD, notifications are
  silenced (`gBanner.silenzio`).
- Dock on the top edge moves the notch to the bottom edge (shape flipped, content offset).
- Size setting 0.85 / 1.0 / 1.25, corner setting, per-monitor DPI, text truncated with `…`.
- Polling: 50 ms while visible or animating, 250 ms while retracted; partial redraws for the music
  bars (~3% CPU) and the progress bar (4 Hz).

## 4. Gaps found (with evidence)

| # | Gap | Evidence |
|---|-----|----------|
| G1 | ~~The shelf is not persisted~~ | **Fixed 2026-12-08**: up to 200 paths in `HKCU\Software\FluidWin\Scaffale` (`Percorsi`, `REG_MULTI_SZ`), restored in `crea()`, missing paths skipped, thumbnails read lazily in `controlla()` |
| G2 | ~~No brightness feedback~~ | **Fixed 2026-12-08**: `WM_POWERBROADCAST` / `PBT_POWERSETTINGCHANGE` on the notch window (`GUID_DEVICE_POWER_POLICY_VIDEO_BRIGHTNESS` and `GUID_VIDEO_CURRENT_MONITOR_BRIGHTNESS`) drives the volume scene with a sun. `RegisterPowerSettingNotification` works, `PowerSettingRegisterNotification` returns 87 on this build. **Known noise**: the same notifications arrive for the automatic idle dim and its undo, so the scene can appear without a key press (measured below) |
| G3 | Windows notification actions and inline replies are lost; long bodies clip | the notch receives `app, titolo, testo, icon` only; notification width is clamped to 372 px |
| G4 | Shelf thumbnails are read on the UI thread during Drop | `miniatura()` calls `IShellItemImageFactory` inside `Drop` (known as R20261121-123420-S4) |
| G5 | Hidden mode needs a 200 × 18 px drop target | `zonaFile()` returns `100 * dpi` half-width and `18 * dpi` height |
| G6 | Text formats are created with a hard-coded Italian locale | `preparaFormati()` passes `L"it-it"` to `CreateTextFormat` |
| G7 | One notification at a time, no stack hint; shelf items can only be cleared all at once | single notification state; `SVUOTA` is the only bulk action |
| G8 | No accessibility: no UIA name/role, no reduced-motion or high-contrast path | the notch is always opaque black with custom springs |
| G9 | Mic / camera dots cannot be hidden, and there is no screen-recording indicator | dots are unconditional in fixed mode; no recording sensor exists |

### The idle dim also triggers the scene (measured 2026-12-08)

The scene is driven by Windows, so it also appears when Windows dims the panel by itself after a
few idle minutes, and when the panel comes back. Measured with a logger on `WM_POWERBROADCAST`
(laptop on battery, internal panel `LGD065C`, dimmed brightness = 50 % of the normal, display off
after 180 s):

| Time | Power setting | Value | Idle | What happened |
|------|---------------|-------|------|----------------|
| 16:06:31 | policy + monitor | 40 | 143 s | Windows re-applies the scheme before dimming (same value) |
| 16:06:53 | monitor only | 20 | 165 s | idle dim: 40 -> 20 (50 %) |
| 16:07:07 | monitor only | 40 | 179 s | undo of the dim, as the key is pressed |
| 16:07:07-11 | policy + monitor | 30, 20, 10, 0, 10 ... 70 | 179-182 s | brightness keys: **the idle timer is not reset** |
| 16:09:52 | monitor only | 10 | 344 s | second idle dim (50 % of 20) |
| 16:22:07 | monitor + policy | 14, then 20 | 626 s | battery saver on, then off |

What the log says:

- The idle timer cannot separate a gesture from the dim: the hardware brightness keys do not reset
  it (idle kept growing from 179 s to 182 s while the value swept 30 -> 0 -> 70).
- A gesture always arrives as a **policy + monitor pair with the new value**; the dim and its undo
  arrive as **monitor-only**.
- The policy event that opens the dim repeats the current value (40), so it is not a change.

Fix, not built yet (six lines): register only `GUID_DEVICE_POWER_POLICY_VIDEO_BRIGHTNESS` and show
the scene only when its value differs from the last one shown. `GUID_VIDEO_CURRENT_MONITOR_BRIGHTNESS`
is dropped, because it is the only source of the dim and of the undo. Battery saver still shows (it
changes the policy), which is right: the screen really changed.

## 5. Recommendations, ranked (guard: no over-engineering)

Effort: S = half a day, M = up to two days.

### Ship next, all small and inside the existing design

1. **Persist the shelf** (S) - **Done 2026-12-08**: up to 200 paths under
   `HKCU\Software\FluidWin\Scaffale` (`Percorsi`, `REG_MULTI_SZ`), read back in `crea()` with no
   shell calls, paths that no longer exist skipped, saved on drop / Clear / remove / drag-out.
2. **Remove one shelf item** (S) - **Done 2026-12-08**: right-click on an item opens "Open" /
   "Remove from shelf", with the file name as title; removal is by path, so a shelf that changes
   under the menu cannot take the wrong entry. "Clear" is unchanged.
3. **Brightness in the notch** (M) - **Done 2026-12-08**: the same scene as the volume with a sun
   instead of the speaker (disc + eight rays, no waves). The trigger is Windows itself:
   `WM_POWERBROADCAST` / `PBT_POWERSETTINGCHANGE` for `GUID_DEVICE_POWER_POLICY_VIDEO_BRIGHTNESS`
   and `GUID_VIDEO_CURRENT_MONITOR_BRIGHTNESS`, value = DWORD 0..100. No DDC reads of our own:
   `sistema.h` already reads and writes brightness per monitor, and the notch only has to show the
   change. Silent when the notch is hidden (full screen), where a glass OSD would show a speaker.
   **Open**: the automatic idle dim also shows the scene; cause and the six-line fix are in
   section 4.
4. **Thumbnails off the UI thread** (S) - read them in the existing `pool.h` worker during Drop and
   marshal pixels back; this removes the only blocking shell call from the notch.
5. **Notification queue hint** (S) - a small `+N` while more are waiting. No stack UI, no history
   in the notch: the control centre already owns both.
6. **Locale fix** (S) - create the notch text formats with the app's language instead of `it-it`.

### Worth doing later

7. **Accessibility pass** (M): a UIA name and role for the notch window, springs skipped when
   reduced motion is on, a high-contrast colour variant.
8. **Drop-target polish** (S/M): a 24 px strip, a clearer hover outline and an arrow hint while a
   file is being dragged.
9. **Optional battery glyph at rest** for laptops (S): bolt plus `%`, reused from
   `batteriaSimbolo`, behind a setting.

### Do not build

A notification centre or stack inside the notch, a calendar grid, weather or news, always-on
system widgets, arbitrary drop formats (text, URLs), live activity streams. Each one duplicates
the control centre, adds CPU while idle, or breaks the quiet design. Screen-recording and other
privacy indicators are also out: Windows has no reliable API for them and watching drivers would
be invasive.

## 6. Icons needed, only if approved

- **Sun** for brightness: eight rays and a disc, 1.6-1.7 px strokes, drawn like the speaker in
  `volumeScena`.
- **Remove**: reuse the small × of `spegniSimbolo` inside the shelf item menu; no new asset.
- Battery bolt already exists (`batteriaSimbolo(..., carica)`), headphones, cup, moon, AI spark,
  note, tray and pin already exist.

## 7. Verification plan for whatever gets built

`compila.ps1`; then: idle, hover, music panel, seek drag, volume, notification click and X, shelf
drop and drag-out, shelf after a restart, hidden mode, dock on the top edge, two monitors,
125% / 150% scaling, Arabic and Turkish interface.

Verified on 2026-12-08 (1280 × 720, internal panel `LGD065C`): shelf restored after a restart
(two existing paths, one missing path skipped, thumbnails read on first open), right-click menu
and removal wrote the registry back, brightness 30 -> 46 from WMI showed the sun, volume 20 still
showed the speaker and its waves. Known noise at this point: the automatic idle dim shows the scene
too (section 4), which no longer happens once the fix above is built.
