# OrganCore 1.17.0 — scan debounce replaces the contact lockout

## Lockout removed

1.16.0's `chainLockoutMs[]` and `ScanLockoutDefaults.h` are gone. The lockout reported the first edge of a change at once and then held the bit for a window in milliseconds. It is replaced by the debounce below, which waits for the new state to repeat before reporting it.

## Debounce, per chain

`chainDebounceScans[chain]` turns on a debounce for one physical input chain. 0 or 1 is off, and an off chain is scanned exactly as before. With a value N of 2 or more, a bit changes in the reported inputs only after it has read the new state in N scans in a row. Any scan that reads the old state again starts the count over, so a contact that chatters between open and closed never gets through until it settles.

The delay is counted in scans. A real press or release is reported (N - 1) scan periods after the first scan that saw it, and a bounce shorter than that is ignored. Because the unit is a scan, the same N means a shorter time when the scanners get faster:

| Scan period | N = 2 | N = 3 | N = 4 |
|---|---|---|---|
| about 6 ms (192 bits, 10 us bit time) | 6 ms | 12 ms | 18 ms |
| about 1.6 ms (128 bits, 4 us bit time) | 1.6 ms | 3.2 ms | 4.8 ms |

These are added to the average half-scan latency that every input already has. The Teensy loop time stretches the scan period if the rest of the loop is slow.

It runs in `scanAllChains()` after the inversion mask, so it sees the real pressed or released state, and every handler downstream (keyboards, pistons, stops, and `applyRemaps()`) gets the cleaned buffer without change. It applies to every bit of the chain it is enabled on, so keyboards that share a chain with pistons get the same N. It costs about 1 KB of RAM (a counter for every bit of every possible chain) and one comparison per bit on enabled chains only. Virtual and output chains are ignored.

## ConfigData lines to change

A console that included `<ScanLockoutDefaults.h>` (only Opus 11A had 1.16.0 lockout in use) replaces it with:

```cpp
#include <ScanDebounceDefaults.h>      // no scan debounce on any chain
```

A console that defined `chainLockoutMs` replaces it with `chainDebounceScans`, one entry per chain, in scans:

```cpp
const uint8_t chainDebounceScans[] = { 0, 3, 0 };   // 3 scans on chain 1 only
```
