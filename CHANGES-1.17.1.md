# OrganCore 1.17.1 — phantom inputs past the end of a chain whose length is not a multiple of 16

## The bug

When `chainBitsUsed` for a physical input chain is not a multiple of 16, the last word of that chain's input buffer is only partly read. The scan writes only the bits it clocks in, so the rest of that word keeps whatever it held before. `scanAllChains()` then XORs the whole word with `inputInvertMask`, which flipped those never-read bits on every scan. They toggled between 0 and 1 and showed up in the debug output as inputs changing, for example `Input changed 0x187 -> HIGH` on a 129-bit chain (bits 129 to 143).

No handler used those bits, so nothing played or toggled by mistake, but the debug log filled with phantom changes, and any console that assigned a control to an address past the end of its chain would have seen it fire.

It was not new in 1.17.0. The inversion loop has been this way since at least 1.15.0. It never showed because every physical chain until now was a multiple of 16 bits (192 bits, for example). A chain of 128 bits plus one release clock, 129 clocks, was the first that left a partly read word.

## The fix

After the inversion, `scanAllChains()` clears every bit at or past `chainBitsUsed` in the last word of each physical input chain. A chain whose length is a multiple of 16 is unchanged. Virtual chains are not touched.

## Nothing to change in ConfigData

No `ConfigData.h` change is needed. A console only needs the 1.17.1 library files.
