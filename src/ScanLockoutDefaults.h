// ScanLockoutDefaults.h
// The contact-lockout contract (1.16.0), defined at "off" for every chain, for a
// console that does not debounce any input chain.
//
// Include this ONCE, from the same file that defines the rest of the contract:
//
//     #include <OrganCore.h>
//     #include <ScanLockoutDefaults.h>       // no contact lockout on any chain
//
// It defines chainLockoutMs with a zero for every possible chain (MAX_CHAINS
// entries), so the chain count does not matter. A console that wants lockout on
// some chain does NOT include this file and defines chainLockoutMs itself, one
// entry per chain, in ConfigData.h:
//
//     const uint8_t chainLockoutMs[] = { 0, 12, 0 };   // 12 ms on chain 1 only
//
// These are definitions, not declarations, so this header belongs in exactly one
// translation unit, like TuningDefaults.h.

#ifndef ORGANCORE_SCANLOCKOUTDEFAULTS_H
#define ORGANCORE_SCANLOCKOUTDEFAULTS_H

#include "OrganConfig.h"   // the extern declaration this definition satisfies

const uint8_t chainLockoutMs[MAX_CHAINS] = {};

#endif // ORGANCORE_SCANLOCKOUTDEFAULTS_H
