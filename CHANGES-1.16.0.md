<style>
body, p, li { font-size: 10pt; line-height: 1.15; }
</style>

# OrganCore 1.16.0 — shoe curves, shoe position bars, and a tidier config screen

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

## ConfigData lines to add to every existing console

For a console that behaves exactly as before (linear calibrated shoes, no bars), add this include after `<OrganCore.h>`:

```cpp
#include <ExpressionCurveDefaults.h>   // no shoe curves, no position bars
```

`ExpressionCurveDefaults.h` defines `exprCurveNumPoints` (all 0), `exprCurveRaw`, and `SHOW_SHOE_BARS` false. A console that wants curves or bars leaves it out and defines its three symbols itself:

```cpp
const uint8_t  exprCurveNumPoints[] = { 9, 9 };
const uint16_t exprCurveRaw[][EXPR_CURVE_MAX_POINTS] = {
    {  60,  72,  99, 128, 157, 229, 355,  607, 1020 },
    {  36,  50,  63,  87, 120, 150, 276,  666, 1020 },
};
const bool     SHOW_SHOE_BARS = true;
```

The contact lockout that 1.16.0 first shipped was replaced by a scan debounce in 1.17.0; see `CHANGES-1.17.0.md`.
