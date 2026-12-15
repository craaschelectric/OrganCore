// DisplayManager.cpp
// Run screen + config screen, on TeensyUserInterface. The console names itself
// via CONSOLE_NAME in its ConfigData.
//
// Run screen (top to bottom):
//   - Title bar showing CONSOLE_NAME, with a Config button at its right end.
//   - Memory control band: [-100] [-1]  nnn  [+1] [+100]. The buttons call
//     combinationMemStep(), which wraps 0..COMBO_MEM_LEVELS-1 and persists the
//     level. The coarse step is 100 (the level space is 1024 deep, so 32 was
//     a long walk); the physical Mem+/Mem- pistons are unchanged. The readout
//     is the bare level in Arial_32_Bold, as tall as the buttons beside it.
//   - Last-general line: the name of the last general piston pressed. Divisional
//     pistons never write lastGeneralName, so only generals show here; GC clears
//     it. When the combination card is unavailable, the error text shows here in
//     yellow instead.
//   - An 4x2 grid of the first 8 screen-stop tabs. Each tab label is up to three
//     lines, taken from screenStopName[] / screenStopNameLine2[] /
//     screenStopNameLine3[] and centred independently, so the strings need no
//     padding spaces. Tabs paint from stopCommandedState[] so a lamp follows the
//     actual stop state. A tab touch writes the stop's virtual chain-3 input bit;
//     the tested processStopInputs() path then does the toggle + MIDI on the next
//     scan.
//
// At most 8 tabs are drawn/handled: if NUM_SCREEN_STOPS is larger the remaining
// screen stops still exist in the config, they just have no touch tab.
//
// EXPANDED LAYOUT (NUM_SCREEN_STOPS == 0). A console whose stops live on the
// sample engine's own touch page draws no tabs, which used to leave the bottom
// 60% of the screen black. With no tabs the run screen instead uses that space:
//   - The four memory buttons [-100] [-1] [+1] [+100] become full stop-tab size
//     (TAB_W x TAB_H, on the tab grid's own columns) across the top of it.
//   - The memory level as a bare number in Arial_40_Bold, centered, alone on
//     its line (the buttons above it are label enough).
//   - The last general name in Arial_24_Bold at the left of its line, with a
//     yellow SET badge in a reserved field at the right of that same line,
//     shown only while the SET piston is held.
//   - The blind-crescendo indicator, centered, on its own line (not
//     right-justified into the general line as in the compact layout).
//   - The combination error text, centered, on its own line.
// Every line repaints on its own value. The choice is automatic: expandedLayout
// is set from numTabs in displayInit(). The title bar and Config button are
// identical in both layouts; the memory band and touch rects are not, so each
// layout has its own.
//
// Config screen: a small blocking menu (Calibration + Back), room to grow. While
// it is open, currentScreen == SCREEN_CONFIG and displayScanChainsActive()
// returns false, so the main loop pauses scanning and the blocking screen owns
// the CPU. That is fine during config -- the instrument is not being played.
//
// PISTON-DRIVEN MODE (TOUCH_ENABLED == false, 1.12.0). The touch layer is off
// and the console's own pistons drive the display instead; the menu and its
// screens live in PistonMenu.cpp. On the run screen:
//   - No Config button and no memory buttons; the memory level is a bare
//     readout (full width in the compact layout, and in the expanded layout the
//     lines move up into the space the four big buttons used).
//   - No on-screen stops. A screen-stop tab whose stop is STOP_SCREEN (a stop
//     that exists only as a touch target) is not drawn, since nothing could
//     operate it. Tabs that MIRROR a real console stop (screenStopIndex[] points
//     at a stop with a physical contact or a host-driven state) are still drawn,
//     read-only, lamping from stopCommandedState[] as always. If no tabs remain
//     the expanded layout is used.
//   - The menu opens when the organist holds SET and presses GENERAL CANCEL.
//     The combination back-end (CombinationSD.cpp / PistonHandler.cpp) sees the
//     chord, does NOT cancel, and sets displayMenuRequested; displayUpdate()
//     then runs the blocking menu. So a sketch needs nothing new in loop().

#include "DisplayManager.h"
#include "Display.h"            // shared ui instance
#include "OrganConfig.h"        // TFT_CS_PIN/TFT_DC_PIN/TOUCH_CS_PIN contract
#include "Debug.h"              // debugPrintTouch()
#include "ScanChain.h"         // inputBuffer + bit-address macros
#include "StopHandler.h"       // stopCommandedState[]
#include "PistonHandler.h"     // lastGeneralName, generalDisplayDirty
#include "Combination.h"       // combinationAvailable/MemoryLevel/ErrorText, combinationMemStep
#include "Crescendo.h"         // crescendo overlay level + programming screen API
#include "OrganDiag.h"         // diagLinkLostNotice for the title bar, diagPoll in the menu pump
#include "ExpressionCalScreen.h"
#include "ExpressionHandler.h"  // expressionNeedsCalibration(), expressionPosition()
#include "PistonMenu.h"         // the TOUCH_ENABLED=false (piston-driven) menu and screens
#include "AboutScreen.h"        // aboutScreenPaint() for the About entry in runConfigScreen()
#include "TuningConfig.h"
#include "TuningScreen.h"
#include "PitchManager.h"      // pitchManagerPoll() - see the pump block in runConfigScreen()
#include "OrganPower.h"       // powerPoll() - the power switch works on every screen
#include "TempSensor.h"        // tempSensorPoll()   - see the pump block in runConfigScreen()

#include <stdio.h>
#include <string.h>

// The one shared UI instance (declared extern in Display.h).
TeensyUserInterface ui;

uint8_t currentScreen = SCREEN_OPERATIONAL;   // set again in displayInit()
bool    displayReady  = false;                // set true at the end of displayInit()

// ------------------------------------------------------------
// Pin assignments for the ILI9341 + XPT2046 (TeensyUserInterface owns the SPI
// bus) come from the OrganConfig.h contract -- TFT_CS_PIN/TFT_DC_PIN/
// TOUCH_CS_PIN, defined per-instrument in ConfigData.cpp -- so each console's
// wiring is sketch data, not a library edit.
// ------------------------------------------------------------

// The ORIENT_* values in CoreConfig.h are mirrors of TeensyUserInterface's, so
// a sketch's ConfigData.cpp needn't include the TUI header. Catch any drift here,
// where both headers are visible.
static_assert((int)ORIENT_PORTRAIT_4PIN_TOP    == LCD_ORIENTATION_PORTRAIT_4PIN_TOP,
              "ORIENT_* drifted from TeensyUserInterface's LCD_ORIENTATION_*");
static_assert((int)ORIENT_LANDSCAPE_4PIN_LEFT  == LCD_ORIENTATION_LANDSCAPE_4PIN_LEFT,
              "ORIENT_* drifted from TeensyUserInterface's LCD_ORIENTATION_*");
static_assert((int)ORIENT_PORTRAIT_4PIN_BOTTOM == LCD_ORIENTATION_PORTRAIT_4PIN_BOTTOM,
              "ORIENT_* drifted from TeensyUserInterface's LCD_ORIENTATION_*");
static_assert((int)ORIENT_LANDSCAPE_4PIN_RIGHT == LCD_ORIENTATION_LANDSCAPE_4PIN_RIGHT,
              "ORIENT_* drifted from TeensyUserInterface's LCD_ORIENTATION_*");

// ------------------------------------------------------------
// Run-screen layout (320x240 landscape -- both landscape orientations give the
// same 320x240 space, so TFT_ORIENTATION only changes which way up it reads)
// ------------------------------------------------------------
static const int SCREEN_W = 320;
static const int SCREEN_H = 240;
static const int TITLE_H  = 32;                  // TUI title bar height (standard 32px; was mistakenly 24, which slid the band under the bar)

// Up to 8 screen stops get a tab, in a 4-wide, 2-tall grid. A console with no
// screen stops at all (NUM_SCREEN_STOPS == 0 -- e.g. one whose stops live on
// the sample engine's own touch page) draws no tabs and never reads
// screenStopIndex[] / screenStopName[], which it then need not populate.
// numTabs is set once in displayInit(); MAX_TABS bounds the grid geometry.
static const int MAX_TABS  = 8;
static const int GRID_COLS = 4;
static const int GRID_ROWS = 2;
static uint8_t   numTabs   = 0;

// Which screen stop each drawn tab shows: tab position p paints screen stop
// tabSlot[p] (an index into screenStopIndex[] / screenStopName[]). With touch
// on this is simply p. In piston-driven mode STOP_SCREEN stops are skipped, so
// the mirrors that remain close up into consecutive positions.
static uint8_t   tabSlot[MAX_TABS];

// Set by the combination back-end when SET+GENERAL CANCEL is pressed in
// piston-driven mode; consumed by displayUpdate(). See DisplayManager.h.
bool displayMenuRequested = false;

// Config button: a tappable rect at the right end of the title bar.
static const int CFG_BTN_W = 60;
static const int CFG_BTN_H = TITLE_H - 4;
static const int CFG_BTN_X = SCREEN_W - CFG_BTN_W - 2;
static const int CFG_BTN_Y = 2;

// Memory control band, just below the title bar.
static const int MEM_BAND_Y   = TITLE_H + 2;     // 34 (just below the 32px title bar)
static const int MEM_BAND_H   = 40;              // 26..66
static const int MEM_BTN_Y    = MEM_BAND_Y + 4;  // buttons inset in the band
static const int MEM_BTN_H    = MEM_BAND_H - 8;
static const int MEM_BTN_W    = 50;
static const int MEM_M100_X    = 4;
static const int MEM_M1_X     = MEM_M100_X + MEM_BTN_W + 4;   // 58
static const int MEM_P100_X    = SCREEN_W - MEM_BTN_W - 4;    // 266
static const int MEM_P1_X     = MEM_P100_X - MEM_BTN_W - 4;   // 212
// Readout sits centered between the -1 and +1 buttons.
static const int MEM_READ_X   = MEM_M1_X + MEM_BTN_W;        // 108
static const int MEM_READ_W   = MEM_P1_X - MEM_READ_X;       // 104

// Last-general line, below the memory band.
static const int GEN_Y = MEM_BAND_Y + MEM_BAND_H + 2;        // 76
static const int GEN_H = 20;                                 // 76..96

// Expanded layout (no screen stops) -- set in displayInit() from numTabs.
static bool expandedLayout = false;

// Tab grid fills the rest of the screen.
static const int GRID_TOP = GEN_Y + GEN_H;                   // 96
static const int TAB_GAP  = 3;
static const int TAB_LINE_GAP = 2;   // vertical space between tab label lines
static const int TAB_W    = (SCREEN_W - (GRID_COLS + 1) * TAB_GAP) / GRID_COLS;
static const int TAB_H    = (SCREEN_H - GRID_TOP - (GRID_ROWS + 1) * TAB_GAP) / GRID_ROWS;

// Expanded-layout geometry. The four memory buttons are exactly the size of an
// LCD stop tab (TAB_W x TAB_H) and sit on the tab grid's own column positions,
// filling the top row of the freed space. Everything below is a full-width,
// centered line. Derived from the tab constants so the two can't drift.
static const int BIG_BTN_W    = TAB_W;                          // 76
static const int BIG_BTN_H    = TAB_H;                          // 67
static const int BIG_BTN_Y    = TITLE_H + TAB_GAP;              // 35 .. 102
static const int BIG_M100_X   = TAB_GAP;                        // 3
static const int BIG_M1_X     = TAB_GAP + (TAB_W + TAB_GAP);    // 82
static const int BIG_P1_X     = TAB_GAP + 2 * (TAB_W + TAB_GAP);// 161
static const int BIG_P100_X   = TAB_GAP + 3 * (TAB_W + TAB_GAP);// 240

// The line Y positions are variables, not consts, because piston-driven mode
// (TOUCH_ENABLED false) has no button row and moves every line up -- see
// displayInit(). The values here are the touch layout.
static const int BIG_MEM_H    = 48;                             // Arial_40_Bold, full width
static const int BIG_GEN_H    = 32;                             // Arial_24_Bold
static const int BIG_SET_W    = 76;                             // SET field at the right end of the general line
static const int BIG_SET_X    = SCREEN_W - BIG_SET_W - 4;       // 240
static const int BIG_CRESC_H  = 24;                             // Arial_20_Bold
static int bigMemY   = BIG_BTN_Y + BIG_BTN_H + 4;               // 106 (touch) / 44 (pistons)
static int bigGenY   = bigMemY + BIG_MEM_H + 2;                 // 156 / 94
static int bigCrescY = bigGenY + BIG_GEN_H + 2;                 // 190 / 128
static int bigErrY   = bigCrescY + BIG_CRESC_H + 2;             // 216 / 154
static int bigErrH   = 24;                                      // Arial_20_Bold

// Shoe position bars (1.16.0), expanded layout only: one thermometer bar per
// EXPR_ANALOG shoe, stacked in a strip along the bottom of the run screen. The
// strip is SHOE_BARS_H tall whatever the shoe count; each bar's height is the
// strip divided among the shoes. With touch on, the expanded layout's last
// line (the combination error text) sits where the strip goes, so the error
// text then shares the crescendo line's row instead -- see errSharesCrescRow.
static const int SHOE_BARS_H     = 24;
static const int SHOE_BARS_Y     = SCREEN_H - SHOE_BARS_H;          // 216
static const int SHOE_BAR_MARGIN = 4;                                // left and right
static const int SHOE_BAR_GAP    = 2;                                // between bars
static bool     shoeBarsOn         = false;   // set in displayInit()
static bool     errSharesCrescRow  = false;   // error text drawn on the crescendo row
static uint8_t  shoeBarCount       = 0;
static uint8_t  shoeBarSlot[MAX_EXPRESSIONS]; // which expression slot each bar shows
static uint8_t  lastPaintedShoePos[MAX_EXPRESSIONS]; // 0xFF = repaint

// Colors (set in displayInit once ui exists).
static uint16_t COLOR_TAB_ON;
static uint16_t COLOR_TAB_OFF;
static uint16_t COLOR_TAB_FRAME;
static uint16_t COLOR_TAB_TEXT_ON;
static uint16_t COLOR_TAB_TEXT_OFF;
static uint16_t COLOR_STATUS_BG;
static uint16_t COLOR_STATUS_TEXT;
static uint16_t COLOR_ERROR_TEXT;
static uint16_t COLOR_SHOE_BAR_FILL;

// ------------------------------------------------------------
// Repaint bookkeeping -- the run screen repaints reactively, not every loop,
// so SPI writes don't starve the scan/coil loop.
// ------------------------------------------------------------
static bool    lastTabOn[MAX_STOPS];       // last painted lamp state per tab
static uint16_t lastMemLevel;              // last painted memory level
static bool    lastCombinationAvailable;   // last painted availability
static char    lastPaintedGeneral[8];      // last painted general name
static bool    runScreenNeedsFullPaint;    // force a full repaint (e.g. on entry)
static bool    lastPaintedSetHeld;         // last painted SET badge state (expanded layout only)
static uint8_t lastPaintedCrescLevel;      // last painted operational crescendo level (0 = none)
static bool    lastPaintedTutti;           // last painted tutti-engaged state (1.13.0)

// Crescendo programming screen (SCREEN_CRESCENDO): a control band above the same
// 8-tab grid the run screen uses (tab coords are identical), plus a Done button
// in the title bar. Level readout + Down/Up + SET live in the band.
static uint8_t lastPaintedProgLevel;       // last painted programming level
static bool    crescScreenNeedsFullPaint;

static const int CR_BTN_Y   = MEM_BAND_Y;   // 34; align with the run-screen memory band, below the 32px title bar (was hardcoded 30, which overlapped it)
static const int CR_BTN_H   = 40;
static const int CR_DOWN_X  = 4;
static const int CR_DOWN_W  = 44;
static const int CR_READ_X  = 52;
static const int CR_READ_W  = 116;
static const int CR_UP_X    = 172;
static const int CR_UP_W    = 44;
static const int CR_SET_X   = 220;
static const int CR_SET_W   = 96;

// Per-tab pending virtual-bit clear: when a tab is tapped we set its chain-3
// input bit; one loop later we clear it, giving a single clean rising edge
// (one toggle) per tap -- the virtual equivalent of a piston press-and-release.
static bool tabBitPendingClear[MAX_STOPS];

// ------------------------------------------------------------
// Small helpers (multi-call: used by both full and reactive repaint)
// ------------------------------------------------------------

// Geometry of tab t (0..numTabs-1) in row-major order.
static void tabRect(uint8_t t, int& x, int& y, int& w, int& h) {
    int col = t % GRID_COLS;
    int row = t / GRID_COLS;
    x = TAB_GAP + col * (TAB_W + TAB_GAP);
    y = GRID_TOP + TAB_GAP + row * (TAB_H + TAB_GAP);
    w = TAB_W;
    h = TAB_H;
}

// Draw one tab reflecting the stop's commanded (lamp) state.
static void paintTab(uint8_t t) {
    uint8_t  slot    = tabSlot[t];
    uint16_t stopIdx = screenStopIndex[slot];
    bool on = stopCommandedState[stopIdx];

    int x, y, w, h;
    tabRect(t, x, y, w, h);

    uint16_t fill = on ? COLOR_TAB_ON : COLOR_TAB_OFF;
    uint16_t txt  = on ? COLOR_TAB_TEXT_ON : COLOR_TAB_TEXT_OFF;

    ui.lcdDrawFilledRectangle(x, y, w, h, fill);
    ui.lcdDrawRectangle(x, y, w, h, COLOR_TAB_FRAME);

    ui.lcdSetFont(Arial_9_Bold);
    ui.lcdSetFontColor(txt);

    // Up to three label lines, each centred on its own so no padding spaces are
    // needed in the strings. Empty or null lines are skipped and the remaining
    // lines are centred in the tab as a block, so a one-line name sits exactly
    // where it always did.
    const char* labelLine1 = screenStopName[slot];
    const char* labelLine2 = screenStopNameLine2[slot];
    const char* labelLine3 = screenStopNameLine3[slot];

    int lineHeight = ui.lcdGetFontHeightWithoutDecenders() + TAB_LINE_GAP;
    int lineCount = 0;
    if (labelLine1 && labelLine1[0]) lineCount++;
    if (labelLine2 && labelLine2[0]) lineCount++;
    if (labelLine3 && labelLine3[0]) lineCount++;

    int lineY = y + (h - (lineCount * lineHeight - TAB_LINE_GAP)) / 2;

    if (labelLine1 && labelLine1[0]) {
        ui.lcdSetCursorXY(x + w / 2, lineY);
        ui.lcdPrintCentered((char*)labelLine1);
        lineY += lineHeight;
    }
    if (labelLine2 && labelLine2[0]) {
        ui.lcdSetCursorXY(x + w / 2, lineY);
        ui.lcdPrintCentered((char*)labelLine2);
        lineY += lineHeight;
    }
    if (labelLine3 && labelLine3[0]) {
        ui.lcdSetCursorXY(x + w / 2, lineY);
        ui.lcdPrintCentered((char*)labelLine3);
    }

    lastTabOn[t] = on;
}

// Shared tab machinery — the run screen and the crescendo programming screen use
// the same grid coords, so both drive screen stops identically (virtualized
// chain-3 toggle). Kept in one place so the two screens can't drift.

// Clear any virtual bit set on the previous tap (one clean rising edge per tap).
static void retireTabBits() {
    for (uint8_t t = 0; t < numTabs; t++) {
        if (tabBitPendingClear[t]) {
            uint16_t addr = stopSenseAddr[screenStopIndex[tabSlot[t]]];
            inputBuffer[ADDR_CHAIN(addr)][ADDR_WORD(addr)] &= ~(1 << ADDR_BIT(addr));
            tabBitPendingClear[t] = false;
        }
    }
}

// A release inside a tab writes that stop's virtual chain-3 input bit for one
// scan; processStopInputs() sees the edge and toggles + sends MIDI.
static bool processTabTouch() {
    for (uint8_t t = 0; t < numTabs; t++) {
        int x, y, w, h;
        tabRect(t, x, y, w, h);
        if (ui.checkForTouchEventInRect(TOUCH_RELEASED_EVENT, x, y, x + w, y + h)) {
            uint16_t addr = stopSenseAddr[screenStopIndex[tabSlot[t]]];
            inputBuffer[ADDR_CHAIN(addr)][ADDR_WORD(addr)] |= (1 << ADDR_BIT(addr));
            tabBitPendingClear[t] = true;
            return true;    // one tab per touch
        }
    }
    return false;
}

// Repaint any tab whose lamp (commanded) state changed.
static void repaintChangedTabs() {
    for (uint8_t t = 0; t < numTabs; t++) {
        uint16_t stopIdx = screenStopIndex[tabSlot[t]];
        if (stopCommandedState[stopIdx] != lastTabOn[t]) {
            paintTab(t);
        }
    }
}

// Draw a flat button (config + memory controls share this look).
static void paintFlatButton(int x, int y, int w, int h, const char* label) {
    ui.lcdDrawFilledRectangle(x, y, w, h, COLOR_TAB_OFF);
    ui.lcdDrawRectangle(x, y, w, h, COLOR_TAB_FRAME);
    ui.lcdSetFont(Arial_9_Bold);
    ui.lcdSetFontColor(COLOR_TAB_TEXT_OFF);
    ui.lcdSetCursorXY(x + w / 2, y + (h - ui.lcdGetFontHeightWithoutDecenders()) / 2);
    ui.lcdPrintCentered((char*)label);
}

// Draw the SET badge in the reserved right-hand field of the general line. It
// owns that field: paintGeneralLine() clears only up to BIG_SET_X, so the two
// never overwrite each other and a SET press repaints 76x32 pixels rather than
// a whole line -- the scan loop stalls for the SPI write. Expanded layout only.
static void paintSetIndicator() {
    ui.lcdDrawFilledRectangle(BIG_SET_X, bigGenY, BIG_SET_W, BIG_GEN_H, COLOR_STATUS_BG);
    if (setHeld) {
        ui.lcdSetFont(Arial_24_Bold);
        ui.lcdSetFontColor(COLOR_ERROR_TEXT);     // yellow, same as the other alert text
        ui.lcdSetCursorXY(BIG_SET_X + BIG_SET_W / 2,
                          bigGenY + (BIG_GEN_H - ui.lcdGetFontHeightWithoutDecenders()) / 2);
        ui.lcdPrintCentered((char*)"SET");
    }
    lastPaintedSetHeld = setHeld;
}

// Draw the blind-crescendo indicator on its own line (expanded layout only --
// the compact layout still right-justifies it into the general line).
static void paintCrescendoLine() {
    ui.lcdDrawFilledRectangle(0, bigCrescY, SCREEN_W, BIG_CRESC_H, COLOR_STATUS_BG);
    // When the shoe bars have taken the error line's place, an error shows here
    // instead of the crescendo text -- a broken combination store matters more
    // than the blind-crescendo reminder, and the reminder returns when it clears.
    if (errSharesCrescRow && !combinationAvailable && combinationErrorText != NULL) {
        ui.lcdSetFont(Arial_20_Bold);
        ui.lcdSetFontColor(COLOR_ERROR_TEXT);
        ui.lcdSetCursorXY(SCREEN_W / 2,
                          bigCrescY + (BIG_CRESC_H - ui.lcdGetFontHeightWithoutDecenders()) / 2);
        ui.lcdPrintCentered((char*)combinationErrorText);
    } else if (crescendoLevel > 0 || tuttiEngaged) {
        // Both blind overlays share this line (1.13.0).
        char buf[24];
        if (tuttiEngaged && crescendoLevel > 0) snprintf(buf, sizeof(buf), "TUTTI + CRESC %u", crescendoLevel);
        else if (tuttiEngaged)                  snprintf(buf, sizeof(buf), "TUTTI");
        else                                    snprintf(buf, sizeof(buf), "CRESCENDO %u", crescendoLevel);
        ui.lcdSetFont(Arial_20_Bold);
        ui.lcdSetFontColor(COLOR_ERROR_TEXT);     // yellow
        ui.lcdSetCursorXY(SCREEN_W / 2,
                          bigCrescY + (BIG_CRESC_H - ui.lcdGetFontHeightWithoutDecenders()) / 2);
        ui.lcdPrintCentered(buf);
    }
    lastPaintedCrescLevel = crescendoLevel;
    lastPaintedTutti      = tuttiEngaged;
}

// Draw the combination error text on its own line (expanded layout only). Blank
// while the combination store is healthy.
static void paintErrorLine() {
    if (errSharesCrescRow) {
        lastCombinationAvailable = combinationAvailable;
        paintCrescendoLine();    // owns the shared row
        return;
    }
    ui.lcdDrawFilledRectangle(0, bigErrY, SCREEN_W, bigErrH, COLOR_STATUS_BG);
    if (!combinationAvailable && combinationErrorText != NULL) {
        ui.lcdSetFont(Arial_20_Bold);
        ui.lcdSetFontColor(COLOR_ERROR_TEXT);
        ui.lcdSetCursorXY(SCREEN_W / 2,
                          bigErrY + (bigErrH - ui.lcdGetFontHeightWithoutDecenders()) / 2);
        ui.lcdPrintCentered((char*)combinationErrorText);
    }
    lastCombinationAvailable = combinationAvailable;
}

// Draw just the "MEM nnn" readout: between the -1 and +1 buttons in the compact
// layout, or large below the button band in the expanded one.
static void paintMemoryLevel() {
    if (expandedLayout) {
        // The whole line is the number, bare and centered on the full screen
        // width -- the -100/-1/+1/+100 buttons directly above it say what it is,
        // and dropping the label leaves the digits all the room on the line.
        ui.lcdDrawFilledRectangle(0, bigMemY, SCREEN_W, BIG_MEM_H, COLOR_STATUS_BG);
        char bigBuf[16];
        snprintf(bigBuf, sizeof(bigBuf), "%u", combinationMemoryLevel);
        ui.lcdSetFont(Arial_40_Bold);
        ui.lcdSetFontColor(COLOR_STATUS_TEXT);
        ui.lcdSetCursorXY(SCREEN_W / 2,
                          bigMemY + (BIG_MEM_H - ui.lcdGetFontHeightWithoutDecenders()) / 2);
        ui.lcdPrintCentered(bigBuf);
        lastMemLevel = combinationMemoryLevel;
        return;
    }

    // Compact layout: the bare number too, sized to the -100/-1/+1/+100 buttons
    // flanking it (MEM_BTN_H is 32). It sits in the band between the -1 and +1
    // buttons, which is 104 wide -- four digits at 32 point come to about 75.
    // With touch off there are no buttons beside it, so it centres on the
    // full width.
    const int readX = TOUCH_ENABLED ? MEM_READ_X : 0;
    const int readW = TOUCH_ENABLED ? MEM_READ_W : SCREEN_W;
    ui.lcdDrawFilledRectangle(readX, MEM_BAND_Y, readW, MEM_BAND_H, COLOR_STATUS_BG);
    char buf[16];
    snprintf(buf, sizeof(buf), "%u", combinationMemoryLevel);
    ui.lcdSetFont(Arial_32_Bold);
    ui.lcdSetFontColor(COLOR_STATUS_TEXT);
    ui.lcdSetCursorXY(readX + readW / 2,
                      MEM_BAND_Y + (MEM_BAND_H - ui.lcdGetFontHeightWithoutDecenders()) / 2);
    ui.lcdPrintCentered(buf);
    lastMemLevel = combinationMemoryLevel;
}

// Draw the last-general line. In the expanded layout it carries the name at the
// left and the SET badge at the right; the crescendo indicator and error text
// have their own lines, painted by paintCrescendoLine()/paintErrorLine(), which
// also own their last-painted trackers. The clear here stops at BIG_SET_X so
// paintSetIndicator() alone owns that field. In the compact layout the name,
// crescendo and error still share this one line as they always did.
static void paintGeneralLine() {
    if (expandedLayout) {
        ui.lcdDrawFilledRectangle(0, bigGenY, BIG_SET_X, BIG_GEN_H, COLOR_STATUS_BG);
        ui.lcdSetFont(Arial_24_Bold);
        ui.lcdSetFontColor(COLOR_STATUS_TEXT);
        ui.lcdSetCursorXY(6, bigGenY + (BIG_GEN_H - ui.lcdGetFontHeightWithoutDecenders()) / 2);
        ui.lcdPrint(lastGeneralName);
        strncpy(lastPaintedGeneral, lastGeneralName, sizeof(lastPaintedGeneral) - 1);
        lastPaintedGeneral[sizeof(lastPaintedGeneral) - 1] = '\0';
        return;
    }

    ui.lcdDrawFilledRectangle(0, GEN_Y, SCREEN_W, GEN_H, COLOR_STATUS_BG);
    ui.lcdSetFont(Arial_10_Bold);
    if (!combinationAvailable && combinationErrorText != NULL) {
        ui.lcdSetFontColor(COLOR_ERROR_TEXT);
        ui.lcdSetCursorXY(6, GEN_Y + 3);
        ui.lcdPrint((char*)combinationErrorText);
    } else {
        ui.lcdSetFontColor(COLOR_STATUS_TEXT);
        ui.lcdSetCursorXY(6, GEN_Y + 3);
        ui.lcdPrint((char*)lastGeneralName);
    }

    // Blind-crescendo indicator: "CRESCENDO nn" in yellow, right-justified on
    // this same line, whenever the crescendo is engaged (level > 0).
    if (crescendoLevel > 0 || tuttiEngaged) {
        // Both blind overlays share this right-side field (1.13.0).
        char cbuf[24];
        if (tuttiEngaged && crescendoLevel > 0) snprintf(cbuf, sizeof(cbuf), "TUTTI + CRESC %u", crescendoLevel);
        else if (tuttiEngaged)                  snprintf(cbuf, sizeof(cbuf), "TUTTI");
        else                                    snprintf(cbuf, sizeof(cbuf), "CRESCENDO %u", crescendoLevel);
        ui.lcdSetFont(Arial_10_Bold);
        ui.lcdSetFontColor(COLOR_ERROR_TEXT);           // yellow
        ui.lcdSetCursorXY(SCREEN_W - 116, GEN_Y + 3);   // fixed right-side field
        ui.lcdPrint(cbuf);
    }
    lastPaintedCrescLevel = crescendoLevel;
    lastPaintedTutti      = tuttiEngaged;

    lastCombinationAvailable = combinationAvailable;
    strncpy(lastPaintedGeneral, lastGeneralName, sizeof(lastPaintedGeneral) - 1);
    lastPaintedGeneral[sizeof(lastPaintedGeneral) - 1] = '\0';
}

// Draw shoe position bar b (0..shoeBarCount-1): a thin outlined thermometer that
// fills left to right with the shoe's 0-31 position. Only the two rectangles
// that change are drawn, so a moving shoe costs two small fills, not a repaint.
static void paintShoeBar(uint8_t b) {
    uint8_t slot = shoeBarSlot[b];
    uint8_t pos  = expressionPosition(slot);
    if (pos > 31) pos = 31;

    int barH = (SHOE_BARS_H - (shoeBarCount - 1) * SHOE_BAR_GAP) / shoeBarCount;
    int x = SHOE_BAR_MARGIN;
    int y = SHOE_BARS_Y + b * (barH + SHOE_BAR_GAP);
    int w = SCREEN_W - 2 * SHOE_BAR_MARGIN;

    // Inside the 1-pixel frame.
    int innerX = x + 1, innerY = y + 1, innerW = w - 2, innerH = barH - 2;
    int fillW = (pos * innerW) / 31;

    if (lastPaintedShoePos[b] == 0xFF) {
        ui.lcdDrawRectangle(x, y, w, barH, COLOR_TAB_FRAME);   // frame only on a full repaint
    }
    if (fillW > 0) {
        ui.lcdDrawFilledRectangle(innerX, innerY, fillW, innerH, COLOR_SHOE_BAR_FILL);
    }
    if (fillW < innerW) {
        ui.lcdDrawFilledRectangle(innerX + fillW, innerY, innerW - fillW, innerH, COLOR_STATUS_BG);
    }
    lastPaintedShoePos[b] = pos;
}

// Repaint just the bars whose shoe moved since they were last drawn.
static void repaintChangedShoeBars() {
    if (!shoeBarsOn) return;
    for (uint8_t b = 0; b < shoeBarCount; b++) {
        uint8_t pos = expressionPosition(shoeBarSlot[b]);
        if (pos > 31) pos = 31;
        if (pos != lastPaintedShoePos[b]) paintShoeBar(b);
    }
}

// Draw one expanded-layout memory button: same size, colors and frame as an LCD
// stop tab, with a label big enough to match.
static void paintBigMemButton(int x, const char* label) {
    ui.lcdDrawFilledRectangle(x, BIG_BTN_Y, BIG_BTN_W, BIG_BTN_H, COLOR_TAB_OFF);
    ui.lcdDrawRectangle(x, BIG_BTN_Y, BIG_BTN_W, BIG_BTN_H, COLOR_TAB_FRAME);
    ui.lcdSetFont(Arial_20_Bold);
    ui.lcdSetFontColor(COLOR_TAB_TEXT_OFF);
    ui.lcdSetCursorXY(x + BIG_BTN_W / 2,
                      BIG_BTN_Y + (BIG_BTN_H - ui.lcdGetFontHeightWithoutDecenders()) / 2);
    ui.lcdPrintCentered((char*)label);
}

// Full run-screen repaint (title, config button, memory band, general, tabs).
static void paintRunScreenFull() {
    // After a USB link drop the engine is no longer listening to this console;
    // say so in place of the console name until the next power-up (OrganDiag).
    ui.drawTitleBar(diagLinkLostNotice ? "MIDI LINK LOST - RESTART ORGAN" : CONSOLE_NAME);
    // Piston-driven mode has no Config button: SET + GENERAL CANCEL opens the menu.
    if (TOUCH_ENABLED) {
        paintFlatButton(CFG_BTN_X, CFG_BTN_Y, CFG_BTN_W, CFG_BTN_H, "Config");
    }

    // Clear the ENTIRE display space (below the title bar) before painting, so
    // nothing from the previous screen survives in the gaps between the bands and
    // tabs or below the last tab row. Everything below is painted on top.
    ui.lcdDrawFilledRectangle(0, TITLE_H, SCREEN_W, SCREEN_H - TITLE_H, COLOR_STATUS_BG);

    if (expandedLayout) {
        if (TOUCH_ENABLED) {
            paintBigMemButton(BIG_M100_X, "-100");
            paintBigMemButton(BIG_M1_X,   "-1");
            paintBigMemButton(BIG_P1_X,   "+1");
            paintBigMemButton(BIG_P100_X, "+100");
        }
        paintMemoryLevel();      // big centered number, full width
        paintGeneralLine();
        paintSetIndicator();
        paintCrescendoLine();
        paintErrorLine();
        if (shoeBarsOn) {
            for (uint8_t b = 0; b < shoeBarCount; b++) {
                lastPaintedShoePos[b] = 0xFF;      // forces the frame to be drawn too
                paintShoeBar(b);
            }
        }
        runScreenNeedsFullPaint = false;
        return;
    }

    ui.lcdDrawFilledRectangle(0, MEM_BAND_Y, SCREEN_W, MEM_BAND_H, COLOR_STATUS_BG);
    if (TOUCH_ENABLED) {
        paintFlatButton(MEM_M100_X, MEM_BTN_Y, MEM_BTN_W, MEM_BTN_H, "-100");
        paintFlatButton(MEM_M1_X,  MEM_BTN_Y, MEM_BTN_W, MEM_BTN_H, "-1");
        paintFlatButton(MEM_P1_X,  MEM_BTN_Y, MEM_BTN_W, MEM_BTN_H, "+1");
        paintFlatButton(MEM_P100_X, MEM_BTN_Y, MEM_BTN_W, MEM_BTN_H, "+100");
    }
    paintMemoryLevel();

    paintGeneralLine();

    for (uint8_t t = 0; t < numTabs; t++) {
        paintTab(t);
    }
    runScreenNeedsFullPaint = false;
}

// ------------------------------------------------------------
// Crescendo programming screen (SCREEN_CRESCENDO, non-blocking): a control band
// [Down] LEVEL nn [Up] [SET] above the same 8 screen-stop tabs as the run
// screen, with a Done button in the title bar. Scanning keeps running (the loop
// treats this like the run screen), so physical drawstops and the tabs set the
// registration live; SET stores it to the displayed level. Recall here is NOT
// blind -- it moves commanded state + lamps so a level can be seen and edited.
// ------------------------------------------------------------

// Just the "LEVEL nn" readout (reactive repaint on Up/Down/SET auto-increment).
static void paintCrescLevel() {
    ui.lcdDrawFilledRectangle(CR_READ_X, CR_BTN_Y, CR_READ_W, CR_BTN_H, COLOR_STATUS_BG);
    char buf[16];
    snprintf(buf, sizeof(buf), "LEVEL %u", crescendoProgLevel);
    ui.lcdSetFont(Arial_10_Bold);
    ui.lcdSetFontColor(COLOR_STATUS_TEXT);
    ui.lcdSetCursorXY(CR_READ_X + CR_READ_W / 2,
                      CR_BTN_Y + (CR_BTN_H - ui.lcdGetFontHeightWithoutDecenders()) / 2);
    ui.lcdPrintCentered(buf);
    lastPaintedProgLevel = crescendoProgLevel;
}

static void paintCrescendoScreenFull() {
    ui.drawTitleBar("Crescendo Program");
    paintFlatButton(CFG_BTN_X, CFG_BTN_Y, CFG_BTN_W, CFG_BTN_H, "Done");

    // Clear the ENTIRE display space before painting, so neither the config
    // menu's text nor any prior screen survives in the gaps between the control
    // band and tabs (or in the TAB_GAP margins between/around tabs).
    ui.lcdDrawFilledRectangle(0, TITLE_H, SCREEN_W, SCREEN_H - TITLE_H, COLOR_STATUS_BG);
    paintFlatButton(CR_DOWN_X, CR_BTN_Y, CR_DOWN_W, CR_BTN_H, "-");
    paintFlatButton(CR_UP_X,   CR_BTN_Y, CR_UP_W,   CR_BTN_H, "+");
    paintFlatButton(CR_SET_X,  CR_BTN_Y, CR_SET_W,  CR_BTN_H, "SET");
    paintCrescLevel();

    for (uint8_t t = 0; t < numTabs; t++) paintTab(t);
    crescScreenNeedsFullPaint = false;
}

static void crescendoUpdate() {
    if (crescScreenNeedsFullPaint) {
        paintCrescendoScreenFull();
        return;
    }
    if (crescendoProgLevel != lastPaintedProgLevel) {
        paintCrescLevel();
    }
    repaintChangedTabs();   // stops toggled on this screen update their tab lamps
}

// Touch handling for the crescendo screen (called from displayProcessTouch).
static void crescendoHandleTouch() {
    retireTabBits();
    uiGetTouchEvents();

    if (ui.checkForTouchEventInRect(TOUCH_RELEASED_EVENT,
                                    CFG_BTN_X, CFG_BTN_Y,
                                    CFG_BTN_X + CFG_BTN_W, CFG_BTN_Y + CFG_BTN_H)) {
        crescendoProgExit();
        currentScreen = SCREEN_OPERATIONAL;
        runScreenNeedsFullPaint = true;
        return;
    }
    if (ui.checkForTouchEventInRect(TOUCH_RELEASED_EVENT,
                                    CR_DOWN_X, CR_BTN_Y, CR_DOWN_X + CR_DOWN_W, CR_BTN_Y + CR_BTN_H)) {
        crescendoProgNav(-1);
        return;
    }
    if (ui.checkForTouchEventInRect(TOUCH_RELEASED_EVENT,
                                    CR_UP_X, CR_BTN_Y, CR_UP_X + CR_UP_W, CR_BTN_Y + CR_BTN_H)) {
        crescendoProgNav(+1);
        return;
    }
    if (ui.checkForTouchEventInRect(TOUCH_RELEASED_EVENT,
                                    CR_SET_X, CR_BTN_Y, CR_SET_X + CR_SET_W, CR_BTN_Y + CR_BTN_H)) {
        crescendoProgStore();
        return;
    }
    processTabTouch();
}

// ------------------------------------------------------------
// Config screen: a small blocking menu. Room to grow -- add entries here.
// ------------------------------------------------------------
static void runConfigScreen() {
    while (true) {
        ui.drawTitleBar("Configuration");
        ui.clearDisplaySpace();

        // Entries stacked from the TOP of the display space. TUI buttons are
        // center-anchored, so a button's top edge is centerY - height/2; anchor
        // the first center at displaySpaceTopY + margin + height/2 so it clears
        // the title bar. The count varies with compile-time features (piston
        // the tuning entry) without overlapping.
        const int btnH = 32;
        int   row = 0;
        auto  rowY = [&](int n) { return ui.displaySpaceTopY + 6 + btnH / 2 + n * (btnH + 6); };

        // The calibration entry appears only if some shoe needs calibrating. A
        // shoe with a curve table (1.16.0) is not calibrated, so a console whose
        // every shoe has one gets no row, and the entries below it move up.
        bool anyShoeNeedsCal = false;
        for (uint8_t s = 0; s < NUM_EXPRESSIONS; s++) {
            if (expressionNeedsCalibration(s)) anyShoeNeedsCal = true;
        }
        BUTTON calBtn   = { "Expression Calibration", 0, 0, 0, 0 };
        if (anyShoeNeedsCal) {
            calBtn = BUTTON{ "Expression Calibration",
                             ui.displaySpaceCenterX, rowY(row++), 260, btnH };
            ui.drawButton(calBtn);
        }

        // No crescendo shoe assigned means there is nothing to program: no row.
        const bool showCrescBtn = crescendoShoeAssigned();
        BUTTON crescBtn = { "Crescendo Program", 0, 0, 0, 0 };
        if (showCrescBtn) {
            crescBtn = BUTTON{ "Crescendo Program",
                               ui.displaySpaceCenterX, rowY(row++), 260, btnH };
            ui.drawButton(crescBtn);
        }

        // The tuning entry is instrument config, not a build option: a console
        // with no pipes simply doesn't get the row, and the entries below it
        // move up.
        BUTTON tuneBtn = { "Tuning / Temperature", 0, 0, 0, 0 };
        if (ORGAN_TUNING_PRESENT) {
            tuneBtn = BUTTON{ "Tuning / Temperature",
                              ui.displaySpaceCenterX, rowY(row++), 260, btnH };
            ui.drawButton(tuneBtn);
        }
        BUTTON aboutBtn = { "About",
                            ui.displaySpaceCenterX, rowY(row++), 260, btnH };
        ui.drawButton(aboutBtn);

        BUTTON backBtn  = { "Back",
                            ui.displaySpaceCenterX, rowY(row++), 160, btnH };
        ui.drawButton(backBtn);

        bool leaveMenu = false;
        while (!leaveMenu) {
            // This menu BLOCKS loop(), and it is the parent of every blocking
            // sub-screen -- you sit here before and after each of them. So the
            // same pump the sub-screens need belongs here too. The pitch path is
            // the one that bites: a nudge note-on has its note-off in
            // pitchManagerPoll(), and GrandOrgue's reply is parsed by
            // usbMIDI.read(). Miss either and the note is stranded on, the reply
            // is lost, and pulseActive stays true -- after which every later
            // trim is a no-op, because recalcAndApply() guards
            // startPulseSequence() on !pulseActive.
            scanAllChains();            // refresh inputs so powerPoll() sees the switch
            powerPoll();                // the power switch works on every screen
            diagPoll(false);            // USB link monitor + serial dump (no re-init in a menu)
            uiGetTouchEvents();
            usbMIDI.read();             // GrandOrgue's pitch reports arrive here
            tempSensorPoll();           // keep the temperature reading live
            pitchManagerPoll();         // nudge note-offs and retry timeouts

            if (anyShoeNeedsCal && ui.checkForButtonClicked(calBtn)) {
                expressionCalScreenRun();   // blocking; returns here on Save/Cancel
                break;                       // redraw this menu
            }
            if (showCrescBtn && ui.checkForButtonClicked(crescBtn)) {
                // Hand off to the NON-blocking crescendo screen: set the state and
                // return so the main loop resumes scanning (drawstops/tabs live).
                currentScreen = SCREEN_CRESCENDO;
                return;
            }
            if (ORGAN_TUNING_PRESENT && ui.checkForButtonClicked(tuneBtn)) {
                tuningScreenRun();           // blocking; returns here on Back
                break;                       // redraw this menu
            }
            if (ui.checkForButtonClicked(aboutBtn)) {
                // Read-only screen, written inline because nothing else calls it.
                aboutScreenPaint();
                BUTTON aboutBackBtn = { "Back",
                                        ui.displaySpaceCenterX, ui.displaySpaceBottomY - 22, 160, btnH };
                ui.drawButton(aboutBackBtn);

                bool leaveAbout = false;
                while (!leaveAbout) {
                    // The same pump as the menu above, for the same reasons.
                    scanAllChains();
                    powerPoll();
                    diagPoll(false);
                    uiGetTouchEvents();
                    usbMIDI.read();
                    tempSensorPoll();
                    pitchManagerPoll();

                    if (ui.checkForButtonClicked(aboutBackBtn)) leaveAbout = true;
                }
                break;                       // redraw this menu
            }
            if (ui.checkForButtonClicked(backBtn)) {
                leaveMenu = true;
            }
        }

        if (leaveMenu) return;
    }
}

// ------------------------------------------------------------
// Public interface
// ------------------------------------------------------------

void displayForceRepaint() {
    // A blocking screen (e.g. the startup wait) overpainted the run screen;
    // request a full repaint on the next displayUpdate().
    runScreenNeedsFullPaint = true;
}

// Touch polling for the whole library. TUI writes screen-pixel coordinates into
// the public touchEventX/touchEventY; flipping them here is equivalent to
// reversing an axis of its calibration, which cannot be done from outside the
// class because the calibration constants are private members.
//
// Inverting one axis is a mirror -- the thing no orientation value can express,
// as on a panel whose touch layer is reversed along only one edge. Inverting
// both is a 180-degree rotation of the touch layer.
void uiGetTouchEvents() {
    // Master touch cutoff. TOUCH_ENABLED=false makes the panel inert everywhere
    // in one place: every screen samples through this function, so returning
    // here means no tab, button or menu ever sees a press. Since 1.12.0 it also
    // switches the display to piston-driven mode (see the top of this file and
    // PistonMenu.h), so the menu stays reachable without touch.
    if (!TOUCH_ENABLED) return;

    ui.getTouchEvents();

    if (ui.touchEventType == TOUCH_NO_EVENT) return;

    if (TOUCH_INVERT_X) ui.touchEventX = (ui.lcdWidth  - 1) - ui.touchEventX;
    if (TOUCH_INVERT_Y) ui.touchEventY = (ui.lcdHeight - 1) - ui.touchEventY;
}

void displayInit() {
    // Backlight: simple always-on. BACKLIGHT_PIN=255 disables (no backlight
    // control on this instrument), matching the POWER_SUPPLY_PIN sentinel
    // convention. SCREEN1_BACKLIGHT_SECONDS is not used by this simple form;
    // it's left in the contract for a possible future timeout/dim feature.
    if (BACKLIGHT_PIN != 255) {
        pinMode(BACKLIGHT_PIN, OUTPUT);
        digitalWrite(BACKLIGHT_PIN, HIGH);
    }

    // Orientation is instrument config, not a library fact.
    ui.begin(TFT_CS_PIN, TFT_DC_PIN, TOUCH_CS_PIN,
             (int)TFT_ORIENTATION, Arial_9_Bold);

    // Touch inversion is NOT applied here. TUI keeps its calibration constants
    // private, so they cannot be negated from outside the class; the inversion
    // is done instead in uiGetTouchEvents(), which flips the finished screen
    // coordinates. Same result, public API only.

    ui.setColorPaletteGray();

    COLOR_TAB_ON       = ui.lcdMakeColor(6, 40, 10);    // lit green
    COLOR_TAB_OFF      = ui.lcdMakeColor(6, 12, 6);     // dim
    COLOR_TAB_FRAME    = LCD_LIGHTGREY;
    COLOR_TAB_TEXT_ON  = LCD_WHITE;
    COLOR_TAB_TEXT_OFF = LCD_LIGHTGREY;
    COLOR_STATUS_BG    = LCD_BLACK;
    COLOR_STATUS_TEXT  = LCD_WHITE;
    COLOR_ERROR_TEXT   = LCD_YELLOW;
    COLOR_SHOE_BAR_FILL = ui.lcdMakeColor(8, 56, 8);   // bright green, brighter than a lit tab

    // Choose the tabs. With touch on, the first MAX_TABS screen stops, as
    // always. In piston-driven mode, skip any STOP_SCREEN stop -- it exists only
    // as a touch target and nothing could operate it -- and keep the mirrors of
    // real console stops, read-only.
    numTabs = 0;
    for (uint8_t slot = 0; slot < NUM_SCREEN_STOPS && numTabs < MAX_TABS; slot++) {
        if (!TOUCH_ENABLED && (stopFlags[screenStopIndex[slot]] & STOP_SCREEN)) {
            Serial.print("DBG: touch off -> screen stop tab ");
            Serial.print(slot);
            Serial.println(" not drawn (STOP_SCREEN, nothing could operate it)");
            continue;
        }
        tabSlot[numTabs] = slot;
        numTabs++;
    }

    // No tabs to draw means the bottom of the screen is free: use the expanded
    // run-screen layout. Automatic, so a console gets it purely by having
    // NUM_SCREEN_STOPS == 0 -- no extra config value to set or forget.
    expandedLayout = (numTabs == 0);

    // Piston-driven mode has no big-button row, so the expanded layout's lines
    // move up to just below the title bar.
    if (!TOUCH_ENABLED) {
        bigMemY   = TITLE_H + 12;
        bigGenY   = bigMemY + BIG_MEM_H + 2;
        bigCrescY = bigGenY + BIG_GEN_H + 2;
        bigErrY   = bigCrescY + BIG_CRESC_H + 2;
        pistonMenuInit();    // looks up SET / GC / Next / Prev / Mem+ / Mem- once
    }

    // Shoe position bars (1.16.0): the expanded layout only, and only when the
    // console asks for them and has an analog shoe to show.
    shoeBarCount = 0;
    for (uint8_t s = 0; s < NUM_EXPRESSIONS; s++) {
        if (exprType[s] == EXPR_ANALOG) {
            shoeBarSlot[shoeBarCount] = s;
            lastPaintedShoePos[shoeBarCount] = 0xFF;
            shoeBarCount++;
        }
    }
    shoeBarsOn = SHOW_SHOE_BARS && expandedLayout && shoeBarCount > 0;
    errSharesCrescRow = false;
    if (shoeBarsOn && bigErrY + bigErrH > SHOE_BARS_Y) {
        // The error line would sit under the bars: put it on the crescendo row.
        errSharesCrescRow = true;
        bigErrY = bigCrescY;
    }

    for (uint16_t i = 0; i < MAX_STOPS; i++) {
        lastTabOn[i] = false;
        tabBitPendingClear[i] = false;
    }
    lastMemLevel = 0xFFFF;              // force first readout paint (beyond any real level)
    lastCombinationAvailable = true;
    lastPaintedGeneral[0] = '\0';
    lastPaintedSetHeld = false;

    // Go straight to the operational run screen.
    currentScreen = SCREEN_OPERATIONAL;
    runScreenNeedsFullPaint = true;
    paintRunScreenFull();

    displayReady = true;
}

// Re-initialize the panel and repaint the current screen. For a panel that has
// lost its configuration (brownout) while the Teensy kept running. Called by
// OrganDiag (1.13.0).
//
// This calls TeensyUserInterface's public begin() again, which re-runs the
// ILI9341 init sequence and re-selects the rotation. (1.13.0 called
// lcdInitialize() directly; that method is private in the TeensyUserInterface
// that ships with Teensyduino, so the library did not compile.) begin() also
// re-initializes the touch controller and restores its default calibration for
// the orientation; touch inversion is applied to finished coordinates in
// uiGetTouchEvents(), so it is unaffected. The palette is set again, as in
// displayInit(); the tab selection and screen state are untouched.
void displayReinit() {
    ui.begin(TFT_CS_PIN, TFT_DC_PIN, TOUCH_CS_PIN,
             (int)TFT_ORIENTATION, Arial_9_Bold);
    ui.setColorPaletteGray();
    displayForceRepaint();
}

void displayUpdate() {
    // Piston-driven mode: SET + GENERAL CANCEL was pressed this pass. Run the
    // blocking menu, then repaint the run screen from scratch.
    if (!TOUCH_ENABLED && displayMenuRequested) {
        displayMenuRequested = false;
        currentScreen = SCREEN_CONFIG;
        pistonMenuRun();
        currentScreen = SCREEN_OPERATIONAL;
        runScreenNeedsFullPaint = true;
    }

    if (currentScreen == SCREEN_CRESCENDO) {
        crescendoUpdate();
        return;
    }
    // The config screen is blocking and paints itself; nothing to do here while
    // it owns the loop.
    if (currentScreen != SCREEN_OPERATIONAL) return;

    if (runScreenNeedsFullPaint) {
        paintRunScreenFull();
        return;
    }

    // Reactive repaint: only redraw what changed.

    // Memory readout: level changed (e.g. a -100/-1/+1/+100 tap, or a physical
    // Mem+/Mem- piston).
    if (combinationMemoryLevel != lastMemLevel) {
        paintMemoryLevel();
    }

    if (expandedLayout) {
        // Each line repaints on its own value, so a SET press doesn't redraw the
        // 40-point number and a crescendo change doesn't redraw the general name.
        if (setHeld != lastPaintedSetHeld) {
            paintSetIndicator();
        }
        if (generalDisplayDirty ||
            strncmp(lastGeneralName, lastPaintedGeneral, sizeof(lastPaintedGeneral)) != 0) {
            paintGeneralLine();
            generalDisplayDirty = false;
        }
        if (crescendoLevel != lastPaintedCrescLevel || tuttiEngaged != lastPaintedTutti) {
            paintCrescendoLine();
        }
        if (combinationAvailable != lastCombinationAvailable) {
            paintErrorLine();
        }
        repaintChangedShoeBars();
        return;   // no tabs in this layout
    }

    // Compact layout -- one shared line: availability, general name, the dirty
    // flag, or the crescendo indicator level changed.
    if (combinationAvailable != lastCombinationAvailable ||
        generalDisplayDirty ||
        crescendoLevel != lastPaintedCrescLevel ||
        tuttiEngaged != lastPaintedTutti ||
        strncmp(lastGeneralName, lastPaintedGeneral, sizeof(lastPaintedGeneral)) != 0) {
        paintGeneralLine();
        generalDisplayDirty = false;
    }

    // Tabs: repaint any whose lamp state (commanded) changed -- this covers both
    // a local toggle and a combination recall, since both land in
    // stopCommandedState[].
    repaintChangedTabs();
}

void displayProcessTouch() {
    // Piston-driven mode: nothing on the screen can be touched.
    if (!TOUCH_ENABLED) return;

    if (currentScreen == SCREEN_CRESCENDO) {
        crescendoHandleTouch();
        return;
    }
    if (currentScreen != SCREEN_OPERATIONAL) return;

    // Retire any virtual bits set on the previous tap (one clean rising edge).
    retireTabBits();

    uiGetTouchEvents();

#if DEBUG_ENABLED
    // ui.touchEventType/touchEventX/touchEventY are public members TUI sets
    // inside getTouchEvents() -- confirmed against TeensyUserInterface.h.
    // touchEventX/Y are already LCD/screen-pixel coordinates (TUI applies its
    // calibration constants before setting these), not raw ADC counts.
    if (ui.touchEventType == TOUCH_PUSHED_EVENT) {
        debugPrintTouch(ui.touchEventX, ui.touchEventY, false);
    } else if (ui.touchEventType == TOUCH_RELEASED_EVENT) {
        debugPrintTouch(ui.touchEventX, ui.touchEventY, true);
    }
#endif

    // Config button (title bar): enter the config menu. It is blocking; on Back
    // it returns here and we repaint the run screen. If the menu handed off to
    // the crescendo screen, it set currentScreen = SCREEN_CRESCENDO -- honor that
    // and paint the crescendo screen instead of forcing OPERATIONAL.
    if (ui.checkForTouchEventInRect(TOUCH_RELEASED_EVENT,
                                    CFG_BTN_X, CFG_BTN_Y,
                                    CFG_BTN_X + CFG_BTN_W, CFG_BTN_Y + CFG_BTN_H)) {
        currentScreen = SCREEN_CONFIG;    // pauses scanning via displayScanChainsActive()
        runConfigScreen();                // blocking menu (may set SCREEN_CRESCENDO)
        if (currentScreen == SCREEN_CRESCENDO) {
            crescendoProgEnter();
            crescScreenNeedsFullPaint = true;
        } else {
            currentScreen = SCREEN_OPERATIONAL;
            runScreenNeedsFullPaint = true;   // repaint on next displayUpdate()
        }
        return;
    }

    // Memory control buttons: step the level (combinationMemStep wraps + persists).
    // The two layouts put them in different places, so each has its own rects.
    if (expandedLayout) {
        if (ui.checkForTouchEventInRect(TOUCH_RELEASED_EVENT,
                                        BIG_M100_X, BIG_BTN_Y,
                                        BIG_M100_X + BIG_BTN_W, BIG_BTN_Y + BIG_BTN_H)) {
            combinationMemStep(-100);
            return;
        }
        if (ui.checkForTouchEventInRect(TOUCH_RELEASED_EVENT,
                                        BIG_M1_X, BIG_BTN_Y,
                                        BIG_M1_X + BIG_BTN_W, BIG_BTN_Y + BIG_BTN_H)) {
            combinationMemStep(-1);
            return;
        }
        if (ui.checkForTouchEventInRect(TOUCH_RELEASED_EVENT,
                                        BIG_P1_X, BIG_BTN_Y,
                                        BIG_P1_X + BIG_BTN_W, BIG_BTN_Y + BIG_BTN_H)) {
            combinationMemStep(1);
            return;
        }
        if (ui.checkForTouchEventInRect(TOUCH_RELEASED_EVENT,
                                        BIG_P100_X, BIG_BTN_Y,
                                        BIG_P100_X + BIG_BTN_W, BIG_BTN_Y + BIG_BTN_H)) {
            combinationMemStep(100);
            return;
        }
        return;    // no stop tabs in this layout
    }

    if (ui.checkForTouchEventInRect(TOUCH_RELEASED_EVENT,
                                    MEM_M100_X, MEM_BTN_Y,
                                    MEM_M100_X + MEM_BTN_W, MEM_BTN_Y + MEM_BTN_H)) {
        combinationMemStep(-100);
        return;
    }
    if (ui.checkForTouchEventInRect(TOUCH_RELEASED_EVENT,
                                    MEM_M1_X, MEM_BTN_Y,
                                    MEM_M1_X + MEM_BTN_W, MEM_BTN_Y + MEM_BTN_H)) {
        combinationMemStep(-1);
        return;
    }
    if (ui.checkForTouchEventInRect(TOUCH_RELEASED_EVENT,
                                    MEM_P1_X, MEM_BTN_Y,
                                    MEM_P1_X + MEM_BTN_W, MEM_BTN_Y + MEM_BTN_H)) {
        combinationMemStep(1);
        return;
    }
    if (ui.checkForTouchEventInRect(TOUCH_RELEASED_EVENT,
                                    MEM_P100_X, MEM_BTN_Y,
                                    MEM_P100_X + MEM_BTN_W, MEM_BTN_Y + MEM_BTN_H)) {
        combinationMemStep(100);
        return;
    }

    // Screen-stop tabs: a release writes that stop's virtual chain-3 bit for one
    // scan; processStopInputs() sees the edge and toggles + sends MIDI.
    processTabTouch();
}

bool displayPowerShouldBeOn() {
    // Console power supply stays on whenever the display module is running.
    return true;
}

bool displayScanChainsActive() {
    // Scanning runs on the operational run screen AND the crescendo programming
    // screen (which is non-blocking and needs live drawstops/tabs). The config
    // menu is blocking, so we return false there and the main loop skips
    // scanning while the config UI owns the CPU.
    return currentScreen == SCREEN_OPERATIONAL || currentScreen == SCREEN_CRESCENDO;
}
