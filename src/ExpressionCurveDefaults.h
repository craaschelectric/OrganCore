// ExpressionCurveDefaults.h
// The shoe-curve contract (1.16.0), defined at "no curves, no bars", for a
// console whose shoes are all linear.
//
// Include this ONCE, from the same file that defines the rest of the contract:
//
//     #include <OrganCore.h>
//     #include <ExpressionCurveDefaults.h>   // linear shoes, no position bars
//
// It defines exprCurveNumPoints (all zero, so every shoe is scaled linearly
// between its calibrated min and max, exactly as before 1.16.0), exprCurveRaw,
// and SHOW_SHOE_BARS false. A console with a nonlinear shoe or position bars
// must NOT include this file; it defines all three itself in ConfigData.h.
//
// These are definitions, not declarations, so this header belongs in exactly one
// translation unit, like TuningDefaults.h.

#ifndef ORGANCORE_EXPRESSIONCURVEDEFAULTS_H
#define ORGANCORE_EXPRESSIONCURVEDEFAULTS_H

#include "OrganConfig.h"   // the extern declarations these definitions satisfy

const uint8_t  exprCurveNumPoints[MAX_EXPRESSIONS] = { 0, 0, 0, 0 };
const uint16_t exprCurveRaw[MAX_EXPRESSIONS][EXPR_CURVE_MAX_POINTS] = {};
const bool     SHOW_SHOE_BARS = false;

#endif // ORGANCORE_EXPRESSIONCURVEDEFAULTS_H
