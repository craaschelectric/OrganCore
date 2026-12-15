// ExpressionHandler.h
// Expression pedal handler - supports two types:
//
// EXPR_ANALOG:   Reads an analog pin and produces a CC value 0-31. A shoe with
//                a curve table (exprCurveNumPoints > 0, 1.16.0) is interpolated
//                piecewise-linearly through the table's readings; any other
//                shoe is scaled linearly between its calibrated min and max.
//                Serial debug prints raw value whenever it changes.
// EXPR_DISCRETE: Counts HIGH inputs in a CWB range, CC value = count of HIGHs.
//                When value changes, sends all intermediate CC values in one burst.

#ifndef EXPRESSION_HANDLER_H
#define EXPRESSION_HANDLER_H

#include "OrganCore.h"
#include "ScanChain.h"

void expressionInit();
void processExpressions();

// True when this slot is an analog shoe that the config screen must calibrate:
// an EXPR_CRESCENDO slot, or an EXPR_ANALOG slot with no (valid) curve table.
// A shoe with a curve table is not calibrated. Valid after expressionInit().
bool expressionNeedsCalibration(uint8_t slot);

// The shoe's current position, 0 to 31, before the send deadband (0 until the
// first reading). The run screen's position bars draw from this.
uint8_t expressionPosition(uint8_t slot);

#endif // EXPRESSION_HANDLER_H
