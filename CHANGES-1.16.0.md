<style>
body, p, li { font-size: 10pt; line-height: 1.15; }
</style>

# OrganCore 1.16.0 — shoe curves, shoe position bars, contact lockout, and a tidier config screen

Contract change: every console's `ConfigData.cpp` needs two include lines, listed at the end. Written for Opus 11A, whose shoe sensors are decidedly nonlinear.

## Piecewise-linear shoe curves

An `EXPR_ANALOG` shoe may now carry a curve table. `exprCurveNumPoints[slot]` is the number of readings (2 to `EXPR_CURVE_MAX_POINTS`, 16), or 0 for no curve. `exprCurveRaw[slot][0..n-1]` are the raw ADC readings at n equally spaced positions of shoe travel, fully closed first and fully open last. The firmware finds the segment the live reading falls in and interpolates linearly inside it, so the output is exact at every table point and still 0 to 31. Readings at or beyond either end clamp to 0 or 31. The table may rise or fall from closed to open, but it must be strictly monotonic.

`expressionInit()` checks each table. A table that is too short or long, repeats a reading, reverses direction, or sits on a slot that is not `EXPR_ANALOG` is reported on Serial and ignored, and that shoe goes back to its calibrated linear scale. The existing deadband and the intermediate-CC burst are unchanged. `EXPR_CRESCENDO` shoes do not use curves; they keep using calibration.

## No calibration for a curve shoe

`expressionNeedsCalibration(slot)` is true for a crescendo shoe and for an analog shoe with no valid curve. The touch config screen shows "Expression Calibration" only if some shoe needs it, the calibration screen lists only those shoes, and the piston-driven menu's "Calibrate Shoes" follows the same rule. A console whose shoes all have curves has no calibration entry, and the entries below it move up.

## Shoe position bars on the run screen

With `SHOW_SHOE_BARS` true, the expanded run-screen layout (a console with no screen stops) draws a thin outlined thermometer bar per `EXPR_ANALOG` shoe in a 24-pixel strip along the bottom. The bars fill left to right with the 0 to 31 position, whichever way the shoe is wired, and repaint only when a shoe moves. With touch on, the expanded layout's last line used to be the combination error text. That text now shares the crescendo line's row, and an error replaces the crescendo text until it clears. The tabbed layout never draws bars. `expressionPosition(slot)` returns the position the bars draw from.

## Crescendo programming needs a crescendo shoe

When no `EXPR_CRESCENDO` shoe is assigned (the crescendo shoe slot is 0xFF), the config screen no longer shows "Crescendo Program", and the piston-driven menu no longer shows "Crescendo". The crescendo could never play without a shoe, so there was nothing to program. `crescendoShoeAssigned()` reports it. A console that has a crescendo shoe is unchanged. A console without one loses an entry that did nothing useful.

## Contact lockout, per chain

`chainLockoutMs[chain]` turns on a lockout debounce for one physical input chain; 0 is off, and an off chain is scanned exactly as before. With a value N, a change in any bit of that chain is accepted and reported at once, and the bit is then held at that state for N ms whatever the contact does. When the window ends the bit is read again, so a real change that happened inside it is reported then. Contact bounce on make and on break follows the first edge, so a real press or release gains no latency. Only a second change within N ms of the first is held back, and a real re-strike inside 10 or 15 ms is not playable anyway.

It runs in `scanAllChains()` after the inversion mask, so it sees the real pressed or released state, and every handler downstream (keyboards, pistons, stops) gets the cleaned buffer without change. The window is in milliseconds, not scans, so it stays the same when the scan rate changes. It costs about 15 KB of RAM (a timestamp and a flag for every bit of every possible chain) and about one comparison per bit on enabled chains only. Virtual and output chains are ignored. Typical values are 5 to 15; Opus 11A uses 12 on its piston chain.

## ConfigData lines to add to every existing console

For a console that behaves exactly as before (linear calibrated shoes, no bars, no lockout), add two includes after `<OrganCore.h>`:

```cpp
#include <ExpressionCurveDefaults.h>   // no shoe curves, no position bars
#include <ScanLockoutDefaults.h>       // no contact lockout on any chain
```

`ExpressionCurveDefaults.h` defines `exprCurveNumPoints` (all 0), `exprCurveRaw`, and `SHOW_SHOE_BARS` false. `ScanLockoutDefaults.h` defines `chainLockoutMs` as all zero. A console that wants curves or bars leaves out the first and defines its three symbols itself, and a console that wants lockout leaves out the second and defines `chainLockoutMs` with one entry per chain:

```cpp
const uint8_t  exprCurveNumPoints[] = { 9, 9 };
const uint16_t exprCurveRaw[][EXPR_CURVE_MAX_POINTS] = {
    {  60,  72,  99, 128, 157, 229, 355,  607, 1020 },
    {  36,  50,  63,  87, 120, 150, 276,  666, 1020 },
};
const bool     SHOW_SHOE_BARS = true;
```

```cpp
const uint8_t chainLockoutMs[] = { 0, 12, 0 };   // 12 ms on chain 1 only
```
