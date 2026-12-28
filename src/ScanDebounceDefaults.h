// ScanDebounceDefaults.h
// The scan-debounce contract (1.17.0), defined at "off" for every chain, for a
// console that does not debounce any input chain.
//
// Include this ONCE, from the same file that defines the rest of the contract:
//
//     #include <OrganCore.h>
//     #include <ScanDebounceDefaults.h>      // no scan debounce on any chain
//
// It defines chainDebounceScans with a zero for every possible chain (MAX_CHAINS
// entries), so the chain count does not matter. A console that wants debounce on
// some chain does NOT include this file and defines chainDebounceScans itself,
// one entry per chain, in ConfigData.h:
//
//     const uint8_t chainDebounceScans[] = { 0, 3, 0 };   // 3 scans on chain 1 only
//
// These are definitions, not declarations, so this header belongs in exactly one
// translation unit, like TuningDefaults.h.

#ifndef ORGANCORE_SCANDEBOUNCEDEFAULTS_H
#define ORGANCORE_SCANDEBOUNCEDEFAULTS_H

#include "OrganConfig.h"   // the extern declaration this definition satisfies

const uint8_t chainDebounceScans[MAX_CHAINS] = {};

#endif // ORGANCORE_SCANDEBOUNCEDEFAULTS_H
