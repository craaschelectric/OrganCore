# OrganCore

Shared embedded firmware core for Craasch Electric organ consoles (Teensy 4.1, Arduino/C++).
One library, many instruments: a console is a thin sketch that supplies `Config.h` +
`ConfigData.cpp` and wires up USB-MIDI; everything else lives here.

## Layout

The repo root is the Arduino library. Drop it in your sketchbook's `libraries/OrganCore/`.

- `src/` — the library modules (`.h`/`.cpp` pairs)
- `CoreConfig.h` — instrument-**invariant** constants: array caps, address macros
  (`0xCWB`, `ADDR_DISABLED`), chain/piston/stop enums, and the combination-mode ids.
- `OrganConfig.h` — the per-instrument **contract**: every instrument symbol declared
  `extern const`, defined by the sketch's `ConfigData.cpp`. Static arrays are sized by the
  `MAX_*` caps in `CoreConfig.h`, so `ConfigData` values need not be compile-time constants.
  **Include-order rule:** `ConfigData.cpp` must include the contract header *before* it
  defines the consts, or they won't get external linkage.

## How a console is built

A sketch supplies `Config.h` (build options), `ConfigData.cpp` (the instrument tables), and
the `usbMIDI` NoteOn/Off/SysEx handlers, then calls each module's `xxxInit()` in `setup()` and
`xxxPoll()`/process step in `loop()`. The library never names a serial port or calls `begin()`;
the sketch owns every `begin()` and passes ports in via `xxxAttach()`.

Key modules: `ScanChain` (CWB input/output buffers + `readInput`/`inputChanged`/`setOutput`),
`StopHandler` (stop state, SAM coils, MIDI), `PistonHandler` / `CombinationSD` (pistons +
combination action), `KeyboardHandler`, `ExpressionHandler`, `Crescendo`, `MidiOut` (the single
USB-MIDI transmit path; `midiOutNoteOn(note, vel, channel)` with a **1-based** channel),
`SerialMidi`, `DisplayManager`, `StartupScreen`, `PersistentConfig`, plus optional
`PitchManager`/`TempSensor` behind `ORGAN_HAS_TUNING`.

## Combination action

Chosen at run time by `COMBINATION_HOST_OWNED` in the instrument's `ConfigData.cpp` (1.15.0; it was
the `ORGAN_COMBINATION_MODE` build flag until then):

- `true` — pistons are Hauptwerk-side (piston → MIDI note → the PC engine builds
  the registration and commands stops back). No combination memory is kept here.
- `false` — pistons are **local**. Capture/recall run on the controller against the storage medium
  (one small file per piston and level, `CB_<level>_<addr>.DAT`): 1024 memory levels × 64-byte
  (512-bit) stop bitsets. SET+piston captures; the piston alone
  recalls. A Next/Prev sequencer walks the general list and wraps by stepping the memory level.

`STORAGE_ENABLED` false (1.15.0) is the No Storage setting: neither SD nor QSPI is fitted, nothing is
mounted, and only EEPROM is used. It is the right setting for a console whose host owns the
combinations. Local combinations with no storage are a configuration error and say
"STORAGE DISABLED" on the display.

**Capture scope is computed, never stored.** A general captures every stop flagged
`STOP_IN_GENERALS`; a divisional captures `STOP_IN_DIVISIONALS` stops whose `stopDivision`
matches the piston's division. `stopDivision` (control scope) and the capture flags (mask
membership) are independent — a stop can be in a division yet excluded from its divisional.

## Display: touch or pistons

`TOUCH_ENABLED` in the instrument config chooses how the 3.2" display is driven.

- **true** — the touchscreen interface: run screen with memory buttons and a Config button,
  screen-stop tabs, and the touch config menu.
- **false** (piston-driven, 1.12.0) — the touch layer is off and the console's pistons drive
  the display (`PistonMenu.*`, grown out of the Opus 57 `DisplayLocal` module). The run screen
  shows the memory level, last general, SET, crescendo level and storage errors, with no buttons.
  There are **no on-screen stops**: a tab whose stop is `STOP_SCREEN` is not drawn. Tabs that
  **mirror** a real console stop (as on Opus 62) are still drawn, read-only. **Hold SET and press
  GENERAL CANCEL** to open the menu (that press does not cancel). In the menu and its screens,
  SET acts, GENERAL CANCEL goes back, MEM+/MEM− move in a list (falling back to NEXT/PREV), and
  NEXT/PREV step a value (falling back to MEM+/MEM−). Items: *Calibrate Shoes* (every analog shoe,
  crescendo shoe included), *Crescendo* (when present), *Tuning* (when `ORGAN_TUNING_PRESENT`),
  *Diagnostics*, and *About* (OrganCore version, `FIRMWARE_VERSION`, `ABOUT_DESCRIPTION`; 1.14.0,
  also on the touch config menu).
  The sketch's `loop()` needs nothing new: the combination back-end flags the chord and
  `displayUpdate()` runs the menu.

## Combination storage on QSPI flash

With `COMBINATION_USE_SPIFLASH` true, the files live on the Teensy 4.1's QSPI NOR flash through
`OrganQSPIFlash` (1.12.0), OrganCore's own copy of LittleFS's QSPI back-end. Its chip table is the
full stock LittleFS table plus the Boya BY25Q128ES (JEDEC `68 40 18`), so no patched LittleFS is
needed; delete any patched copy from your sketchbook's `libraries/LittleFS`. NOR only. A chip
that is absent or unknown prints its JEDEC ID on the serial line at mount; to support a new part,
add a row to the table in `OrganQSPIFlash.cpp`.

Builder piston assignment (the *Assign Pistons* screen and `REMAP.DAT`) was **removed in 1.12.0**.
Duplicate buttons are still merged by the const `remapFrom[]`/`remapTo[]` tables.

## Stop truth

`stopCommandedState[]` holds each stop's state. A stop with a valid coil address is a **SAM**
stop (physical sense is truth; coils fire on mismatch with pulse/retry). A stop with **no coil
address** is commanded-is-truth: `stopSetState()` sends its MIDI directly. Incoming stop MIDI
from Hauptwerk is dispatched to `onStopMidiReceived(channel, note, on)`, which resolves
`(channel, note) → stop` via `midiToStopIndex` and updates state.

## Fully-virtual (Hauptwerk-touch) console recipe

No new engine code — it's configuration:

- Every stop has **no** coil/sense/light address (all `ADDR_DISABLED`) → commanded-is-truth.
  Its input arrives over MIDI, not the scan. (`STOP_SCREEN` is a defined-but-unused flag; the
  no-coil condition is what matters.)
- `stopMidiChannel`/`stopMidiNote` across the two stop channels; `STOP_IN_GENERALS` /
  `STOP_IN_DIVISIONALS` + `stopDivision` as the masks; pistons in the CWB table;
  `COMBINATION_HOST_OWNED = false`.
- Stops on Hauptwerk's own touch page, so `NUM_SCREEN_STOPS = 0` (the local TFT shows only
  combination status).
- Incoming touches are **not** echoed (Hauptwerk already knows; echoing risks a feedback loop).
  Outbound stop MIDI happens only when the combination system recalls/cancels, which reports
  every in-scope stop. This is loop-safe by structure: `onStopMidiReceived` never emits, and the
  only emitters (`stopSetState`, and the blind overlay through `stopSendToEngine`) are called
  only by local recall/cancel and the crescendo/tutti. The host echoes the overlay's own sends;
  `onStopMidiReceived` ignores a stop note within `STOP_ECHO_IGNORE_MS` of the overlay's send
  (1.14.2).

## Shoes: calibrated linear, or a curve table

An `EXPR_ANALOG` shoe is scaled linearly between a min and max calibrated on the config screen
and kept in EEPROM. A shoe whose sensor is not linear can instead have a piecewise-linear curve
(1.16.0): `exprCurveNumPoints[slot]` readings, 2 to `EXPR_CURVE_MAX_POINTS` (16), in
`exprCurveRaw[slot][]`, taken at equal steps of shoe travel from fully closed to fully open.
The output is still 0 to 31. A shoe with a curve is not calibrated, and when no shoe needs
calibrating the config screen has no calibration entry. With `SHOW_SHOE_BARS` true, the
expanded run-screen layout (no screen stops) draws a position bar per analog shoe along the
bottom. The Crescendo programming entry appears only when an `EXPR_CRESCENDO` shoe is assigned.

## Scan debounce

`chainDebounceScans[chain]` (1.17.0, replacing the 1.16.0 lockout) debounces a physical input
chain by consecutive scans: a bit changes only after it has read the new state that many scans
in a row, so contact bounce is ignored and a real press is reported (N - 1) scan periods late.
0 or 1 is off. See `CHANGES-1.17.0.md`.

## Documentation

- **[docs/OPERATING-MODES.md](docs/OPERATING-MODES.md)** — every mode axis in one place:
  combination action, storage medium, per-stop truth model, crescendo, tuning, screen states
  and orientation, builder piston assignment, chain types, expression types, and a table of
  which switch is compile-time and which is runtime. Read this before adding a console.

## Changelog

- **1.17.1** — Fix: when `chainBitsUsed` is not a multiple of 16, the inversion mask turned the
  bits of the last word that were never clocked in into ones, so they read as pressed. Those
  bits are now cleared. A 129-bit chain showed this as phantom inputs from bit 129 to 143. See `CHANGES-1.17.1.md`.

- **1.17.0** — The 1.16.0 contact lockout is replaced by a per-chain scan debounce,
  `chainDebounceScans[chain]`: a bit changes only after reading the new state that many scans
  in a row. `ScanLockoutDefaults.h` becomes `ScanDebounceDefaults.h`. See `CHANGES-1.17.0.md`.

- **1.7.0** — Two fixes, both "instrument facts don't belong in the library" in the same
  spirit as 1.6.0.

  **One medium for every file.** `CRESC.DAT` and `REMAP.DAT` were written against the global
  `SD` object and never converted when 1.2.0 made the medium selectable, so a
  `COMBINATION_USE_SPIFLASH` console silently lost its crescendo (Crescendo called
  `SD.begin()` itself and failed with no card) and its builder piston assignment (an explicit
  `!COMBINATION_USE_SPIFLASH` guard skipped `remapStoreInit()`). The mount moved out of
  `CombinationSD.cpp` into a new **`OrganStorage`** module that owns `organFS` and an
  idempotent `organStorageMount()`; Combination, Crescendo and RemapStore all go through it,
  so all three files follow `COMBINATION_USE_SPIFLASH` together. Together they are about 3 KB
  next to the 8 MB combination file, so nothing about the flash budget changes. Side effects:
  the mount is order-independent, so `crescendoInit()` no longer has to follow
  `combinationInit()`; `CRESCENDO_SD_CS` is gone (`COMBINATION_SD_CS` is the one override);
  and a HW-mode build now links LittleFS, which it previously didn't. **Existing consoles
  are on SD, where nothing changes.** A console being *switched* to flash starts with empty
  files on the new medium — the card's contents are not migrated.

  **Display orientation and touch inversion are config.** `displayInit()` hard-coded one
  `LCD_ORIENTATION_*` constant for both the glass and the touch layer. The display is now
  `TFT_ORIENTATION`, a new mirrored `ORIENT_*` value from `CoreConfig.h` (mirrored so a
  `ConfigData.cpp` needn't include the TUI header; `static_assert`s in `DisplayManager.cpp`
  catch drift). **Landscape only:** the run screen's layout is fixed 320×240, so use
  `ORIENT_LANDSCAPE_4PIN_LEFT` / `ORIENT_LANDSCAPE_4PIN_RIGHT`, which differ by exactly the
  180° flip an inverted mount needs.

  Touch is handled separately by `TOUCH_INVERT_X` / `TOUCH_INVERT_Y`, one flag per axis,
  applied on top of that orientation. Panels vary in how the touch layer is wired relative to
  the glass: some are mirrored on one axis, some end-for-end on both. A second orientation
  value could only ever express the second case — an orientation rotates, and a single-axis
  mirror is not a rotation of anything. Inverting both axes *is* a 180° touch rotation, so
  the two flags are strictly more general. Implementation needs no touch code and no TUI
  change: `ui.begin()` loads TUI's calibration for the display orientation, which maps a raw
  reading as `lcd = raw / scaler - offset`, and reversing an axis end-for-end is a negated
  scaler with a re-derived offset, since
  `(span-1) - (raw/S - O) == raw/(-S) - (-((span-1) + O))`.

  **Sketch migration** (`ConfigData.cpp`): define `TFT_ORIENTATION`, `TOUCH_INVERT_X` and
  `TOUCH_INVERT_Y`. All three are required — a sketch that omits them fails to link with an
  undefined reference, which is the failure you want. Drop any `-DCRESCENDO_SD_CS`.


- **1.4.0** — **Builder piston assignment** (see the section above): a touchscreen
  `Config → Assign Pistons` flow that funnels builder-pressed physical pistons onto frozen
  canonical virtual slots via an SD-backed remap table (`REMAP.DAT`), for local-capture on
  SD-card media, gated by the new `ORGAN_ENABLE_PISTON_ASSIGN` switch (default `1`; set `0`
  to compile the feature out entirely on fully-config-defined consoles like Opus 62). The
  three conditions — local-capture mode, SD-card media, and the enable flag — together
  define the guard `ORGANCORE_HAS_REMAP_STORE` that all the feature's files key on. Enabling
  constants changed, all
  backward-compatible in the append-only sense (grow RAM/format caps, never move a stored
  record): `MAX_CHAINS` 8 → 12 with the CWB chain field widened to 4 bits; `ADDR_DISABLED`
  `0x800` → `0xF00` (0x800 became a real address — chain 8 — once chains 8–11 exist);
  `MAX_REMAPS` 16 → 256 (now `uint16_t`); new frozen `REMAP_SLOT_*` layout constants; new
  `RemapStore`, `PistonAssignScreen`, and pure/host-tested `PistonAssignSlots`. **Sketch
  migration** (`ConfigData.cpp`): define `NUM_REMAPS` as `uint16_t`, add `NUM_DIVISIONS`,
  replace any raw `0x800` disabled-address literals with `ADDR_DISABLED`, and add
  `static_assert(NUM_CHAINS <= REMAP_SLOT_CHAIN, "...")`. `applyRemaps()` selects the live vs
  const source at compile time; HW and SPI-flash builds are unaffected. The
  `ORGANCORE_HAS_REMAP_STORE` guard is computed in `CombinationConfig.h` and every
  consumer guards its `#include`s on it, so a disabled build needs none of the
  feature's source files present.

  Also fixes three config-screen bugs found on first hardware bring-up, independent
  of the piston feature: (a) **Expression Calibration** and **Tuning / Temperature**
  touch was unresponsive because both screens repainted their full readout every
  loop iteration, flooding the SPI bus and starving touch sampling — they now repaint
  only on change (tuning) or on a timer (expression, whose ADC readout jitters), and
  sample touch every loop, matching the run/crescendo reactive-repaint discipline;
  (b) Tuning's −/+/Reset buttons overlapped the text block and were erased by the
  readout blit — moved below it; (c) Expression's readout ran across the Min buttons —
  the Min/Max buttons moved right of a wider text field; (d) the **Crescendo Program**
  full paint didn't clear the tab-grid region, so config-menu text bled through the
  gaps between stop tabs — it now clears that region first. And a second layout pass
  after further bring-up: the title-bar height constant `TITLE_H` was 24 but the TUI
  draws a 32px bar, so the run/crescendo memory band and everything derived from it sat
  under the bar — corrected to 32, which cascades to every derived coordinate and
  auto-fits the tabs; the run and crescendo full paints now clear the ENTIRE display
  space on entry so nothing from the previous screen survives in the gaps; the
  config-menu and Expression buttons (which are center-anchored) were re-anchored to
  `displaySpaceTopY` so their top edges clear the bar; and the crescendo control band
  (`CR_BTN_Y`, previously a hardcoded 30) now derives from `MEM_BAND_Y` so it clears the
  bar and tracks `TITLE_H`.

- **1.3.0** — First-boot format now shows a "Preparing Memory" screen with a progress
  bar (the QSPI-flash format blanks the full 8 MB and can take ~1-3 min). A new
  `displayReady` flag makes the progress draw a no-op until `displayInit()` has run, so
  it is safe regardless of order. **To see the bar, the sketch must call `displayInit()`
  before `combinationInit()`.**

- **1.2.0** — Storage medium is now selectable with `ORGAN_COMBINATION_MEDIA`
  (`COMBINATION_MEDIA_SD` default, or `COMBINATION_MEDIA_SPIFLASH` for the Teensy 4.1
  on-board QSPI flash via LittleFS). The combination file layout is byte-identical on
  both media; only `begin()` and the filesystem handle differ. Assumes a 16 MB QSPI
  part, which holds the full 8 MB file. Combination logic unchanged.

- **1.1.0** — `MAX_PISTONS` 48 → 128 (== `COMBO_PISTON_CAP`) and `MAX_SEQUENCER_PISTONS`
  24 → 64, so a virtual console can carry up to 64 generals per memory level plus divisionals.
  Backward-compatible: only grows RAM arrays; never moves a stored SD record.
- **1.0.0** — Baseline (Opus 62 line): HW/SD combination back-ends, SAM + light + screen stops,
  crescendo, expression, keyboards, tuning, startup handshake.

## Dependencies

Arduino `SD` library (Teensy build) for the SD combination store. Treated as an external
dependency, not vendored here.
