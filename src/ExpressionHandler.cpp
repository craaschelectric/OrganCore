// ExpressionHandler.cpp

#include "ExpressionHandler.h"
#include "MidiOut.h"
#include "ExpressionCalibration.h"
#include "Debug.h"

static uint8_t exprLastSent[MAX_EXPRESSIONS];
static uint16_t exprLastRawBucket[MAX_EXPRESSIONS];

// Latest computed 0-31 position per shoe, before the deadband (1.16.0). The run
// screen's position bars read this through expressionPosition().
static uint8_t exprPositionNow[MAX_EXPRESSIONS];

// True for a slot whose curve table passed validation in expressionInit(). A
// slot with no table, or a bad one, scales linearly from its calibration.
static bool exprCurveValid[MAX_EXPRESSIONS];

void expressionInit() {
    memset(exprLastSent, 0xFF, sizeof(exprLastSent));  // Force first send
    memset(exprPositionNow, 0, sizeof(exprPositionNow));
    memset(exprCurveValid, 0, sizeof(exprCurveValid));
    
    for (uint8_t i = 0; i < NUM_EXPRESSIONS; i++) {
        if (exprType[i] == EXPR_ANALOG || exprType[i] == EXPR_CRESCENDO) {
            pinMode(exprAnalogPin[i], INPUT);
        }
        // Discrete inputs are already configured by scanInit()

        // Validate this shoe's curve table (1.16.0). Only an analog shoe may
        // have one. A table must have 2 to EXPR_CURVE_MAX_POINTS readings that
        // all move the same way, closed to open, with no repeats; anything else
        // is reported and the shoe falls back to its calibrated linear scale.
        uint8_t n = exprCurveNumPoints[i];
        if (n == 0) continue;
        bool ok = (exprType[i] == EXPR_ANALOG) && n >= 2 && n <= EXPR_CURVE_MAX_POINTS;
        if (ok) {
            bool rising = exprCurveRaw[i][n - 1] > exprCurveRaw[i][0];
            for (uint8_t k = 1; k < n; k++) {
                bool stepRises = exprCurveRaw[i][k] > exprCurveRaw[i][k - 1];
                bool stepFalls = exprCurveRaw[i][k] < exprCurveRaw[i][k - 1];
                if ((rising && !stepRises) || (!rising && !stepFalls)) ok = false;
            }
        }
        exprCurveValid[i] = ok;
        if (!ok) {
            Serial.print("WARN: Expr ");
            Serial.print(i);
            Serial.println(" curve table ignored (needs an analog shoe and 2.."
                           "EXPR_CURVE_MAX_POINTS strictly monotonic readings); using calibrated linear");
        }
    }
}

bool expressionNeedsCalibration(uint8_t slot) {
    if (slot >= NUM_EXPRESSIONS) return false;
    if (exprType[slot] == EXPR_CRESCENDO) return true;
    return exprType[slot] == EXPR_ANALOG && !exprCurveValid[slot];
}

uint8_t expressionPosition(uint8_t slot) {
    return slot < MAX_EXPRESSIONS ? exprPositionNow[slot] : 0;
}

void processExpressions() {
    for (uint8_t i = 0; i < NUM_EXPRESSIONS; i++) {
        uint8_t value;

        // A crescendo shoe drives stop recall (crescendoPoll), not a CC — skip.
        if (exprType[i] == EXPR_CRESCENDO) continue;

        if (exprType[i] == EXPR_ANALOG) {
            uint16_t raw = analogRead(exprAnalogPin[i]);

            // Debug: print raw value only when it moves 8+ counts away from last printed value
            if ((uint16_t)abs((int16_t)raw - (int16_t)exprLastRawBucket[i]) >= 8) {
                exprLastRawBucket[i] = raw;
                Serial.print("DBG: Expr ");
                Serial.print(i);
                Serial.print(" raw=");
                Serial.println(raw);
            }

            if (exprCurveValid[i]) {
                // Piecewise-linear curve (1.16.0). The table's n readings sit at
                // n equal steps of shoe travel, closed first, so reading k is
                // position k/(n-1). Find the segment the raw reading falls in and
                // interpolate linearly within it. Both readings and spans may be
                // negative (a shoe whose reading falls as it opens); the signs
                // cancel in the division. Beyond either end the value clamps.
                const uint16_t* pts = exprCurveRaw[i];
                int32_t n = exprCurveNumPoints[i];
                int32_t r = raw;
                bool rising = pts[n - 1] > pts[0];
                if (rising ? (r <= (int32_t)pts[0])     : (r >= (int32_t)pts[0])) {
                    value = 0;
                } else if (rising ? (r >= (int32_t)pts[n - 1]) : (r <= (int32_t)pts[n - 1])) {
                    value = 31;
                } else {
                    int32_t seg = 0;
                    while (seg < n - 2 &&
                           (rising ? (r >= (int32_t)pts[seg + 1]) : (r <= (int32_t)pts[seg + 1]))) {
                        seg++;
                    }
                    int32_t segSpan = (int32_t)pts[seg + 1] - (int32_t)pts[seg];
                    int32_t intoSeg = r - (int32_t)pts[seg];
                    value = (uint8_t)(((seg * segSpan + intoSeg) * 31) / ((n - 1) * segSpan));
                }
                exprPositionNow[i] = value;
            } else {

            // Scale raw ADC value within [min, max] to 0-31. The live min/max
            // come from the EEPROM-backed calibration (defaults seeded from the
            // ConfigData exprAnalogMin/Max on first boot), set on the config
            // screen and persisted there.
            //
            // Min is the reading for "closed" (0) and Max the reading for "full"
            // (31), whichever voltage each is. A shoe wired reversed calibrates
            // with Min above Max and is scaled in reverse (1.11.1). Only Min ==
            // Max is degenerate (no travel): held at 0 until re-calibrated.
            uint16_t lo = calibratedExprMin[i];
            uint16_t hi = calibratedExprMax[i];
            if (hi == lo) {
                value = 0;
            } else if (hi > lo) {
                // Normal: reading rises from closed to full.
                uint16_t clamped = raw < lo ? lo : (raw > hi ? hi : raw);
                value = (uint8_t)(((uint32_t)(clamped - lo) * 31) / (hi - lo));
            } else {
                // Reversed: reading falls from closed (lo) to full (hi).
                uint16_t clamped = raw > lo ? lo : (raw < hi ? hi : raw);
                value = (uint8_t)(((uint32_t)(lo - clamped) * 31) / (lo - hi));
            }
            exprPositionNow[i] = value;
            }   // end calibrated-linear branch (no curve)
            
        } else {
            // EXPR_DISCRETE: count HIGH inputs in the CWB range
            uint16_t startAddr = exprDiscreteStart[i];
            uint16_t endAddr   = exprDiscreteEnd[i];
            if (!ADDR_VALID(startAddr)) continue;
            
            uint8_t chain = ADDR_CHAIN(startAddr);
            uint16_t startBit = ADDR_WORD(startAddr) * 16 + ADDR_BIT(startAddr);
            uint16_t endBit   = ADDR_WORD(endAddr) * 16 + ADDR_BIT(endAddr);
            
            uint8_t activeCount = 0;
            for (uint16_t bitIdx = startBit; bitIdx <= endBit; bitIdx++) {
                uint8_t word = bitIdx / 16;
                uint8_t bit  = bitIdx % 16;
                if ((inputBuffer[chain][word] >> bit) & 1) {
                    activeCount++;
                }
            }
            value = activeCount;
        }
        
        // Hysteresis: require value to move at least exprDeadband steps before sending
        if (abs((int16_t)value - (int16_t)exprLastSent[i]) < exprDeadband[i]) continue;
        
        // Send all intermediate values between old and new
        uint8_t ch = exprMidiChannel[i];
        uint8_t cc = exprMidiCC[i];
        
        if (exprLastSent[i] == 0xFF) {
            // First send after init — just send current value
            midiSendControlChange(cc, value, ch);
        } else if (value > exprLastSent[i]) {
            for (uint8_t v = exprLastSent[i] + 1; v <= value; v++) {
                midiSendControlChange(cc, v, ch);
            }
        } else {
            for (uint8_t v = exprLastSent[i] - 1; v != (uint8_t)(value - 1); v--) {
                midiSendControlChange(cc, v, ch);
            }
        }
        
        exprLastSent[i] = value;
    }
}
