// SPDX-License-Identifier: MPL-2.0
/* Parked-witness seam, implemented (pure logic, host-tested in
 * tests/test_witness.cpp). Two real sources, both required:
 *
 * 1. Speed 0 / stand-still: the Manager's parked enforcement. The
 *    signed policy is control without `drive`, so the Manager forwards
 *    a control request only when the car is known to stand still and
 *    refuses with kNotParked otherwise (SDK docs/api.md, diag.hpp).
 *    The worker proves freshness with a harmless hand-back probe
 *    (2F 45 01 00 <not-held output>: returns that output to the car,
 *    lights nothing) before start and every 1 s while running; every
 *    forwarded control frame also refreshes the verdict. A kNotParked
 *    verdict invalidates the witness at once (auto-STOP in the engine).
 * 2. Speed exactly 0: iDrive car data `driving.speedActual`
 *    (--bridge-cds driving.speedActual,driving.gear). Known-zero
 *    only: missing, stale (>2 s since a successful poll), sentinel
 *    65535, out-of-range or >0 all fail closed. Internal gate only;
 *    no park/speed warning text in the UI.
 * 3. Gear Park: iDrive car data `driving.gear` (capability car-data).
 *    Numeric encoding captured on the reference F90: 1=N, 2=R, 3=P
 *    (kCdsGearParkNumeric); an explicit "P"/"Park" value also counts.
 *    Any other or unknown gear = outputs locked, fail-closed. Other
 *    cars may encode gear differently: verify before trusting it.
 *
 * Gate failure therefore sends zero output frames; the only frame a
 * blocked start may have sent is the hand-back probe, which can only
 * return an output to the car. */
#ifndef MDECK_MSTROBE_WITNESS_HPP
#define MDECK_MSTROBE_WITNESS_HPP
#include <ctype.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "mstrobe.h"

namespace mdeck {
namespace mstrobe {

// driving.gear numeric value for Park, captured on the reference F90
// (1=N, 2=R, 3=P). Verify on any other car before relying on it.
static const int kCdsGearParkNumeric = 3;  // learned: 1=N 2=R 3=P
static const int kCdsGearReverseNumeric = 2;  // captured: 2 = R

struct GearReading {
  bool present;
  bool has_numeric;
  int numeric;
  bool park;
  bool reverse;
  char raw[64];
  void init() {
    present = false; has_numeric = false; numeric = -1;
    park = false; reverse = false; raw[0] = 0;
  }
};

inline bool word_is(const char* w, size_t n, const char* want) {
  if (strlen(want) != n) return false;
  for (size_t i = 0; i < n; ++i)
    if (tolower((unsigned char)w[i]) != want[i]) return false;
  return true;
}

inline GearReading parse_gear(const char* text, int park_numeric) {
  GearReading g;
  g.init();
  if (!text || !text[0]) return g;
  g.present = true;
  size_t w = 0;
  for (size_t i = 0; text[i] && w + 1 < sizeof(g.raw); ++i)
    if (text[i] >= 0x20 && text[i] < 0x7F) g.raw[w++] = text[i];
  g.raw[w] = 0;
  // First integer in the value ({"gear":2}, "2", ...).
  for (size_t i = 0; text[i]; ++i) {
    if (isdigit((unsigned char)text[i]) ||
        (text[i] == '-' && isdigit((unsigned char)text[i + 1]))) {
      int sign = 1, v = 0;
      if (text[i] == '-') { sign = -1; ++i; }
      for (; isdigit((unsigned char)text[i]); ++i)
        v = v * 10 + (text[i] - '0');
      g.numeric = sign * v;
      g.has_numeric = true;
      break;
    }
  }
  // Alphabetic words: explicit P/Park, R/Reverse.
  for (size_t i = 0; text[i];) {
    if (!isalpha((unsigned char)text[i])) { ++i; continue; }
    size_t j = i;
    while (isalpha((unsigned char)text[j])) ++j;
    if (word_is(text + i, j - i, "p") || word_is(text + i, j - i, "park"))
      g.park = true;
    if (word_is(text + i, j - i, "r") || word_is(text + i, j - i, "reverse"))
      g.reverse = true;
    i = j;
  }
  if (g.has_numeric && g.numeric == kCdsGearReverseNumeric) g.reverse = true;
  if (g.reverse) g.park = false;
  if (park_numeric >= 0 && g.has_numeric && g.numeric == park_numeric &&
      !g.reverse)
    g.park = true;
  return g;
}

struct SpeedReading {
  bool present;   // a usable numeric value (0..400, not sentinel)
  bool zero;      // present && value == 0 exactly
  double value;   // raw CDS number, unit unconfirmed; only 0 is trusted
  char raw[64];
  void init() { present = false; zero = false; value = -1; raw[0] = 0; }
};

/* {"speedActual":0} -> zero. Anything else usable is moving; sentinel
 * 65535 / >400 / negative / no number = not present (fail closed). */
inline SpeedReading parse_speed(const char* text) {
  SpeedReading r;
  r.init();
  if (!text || !text[0]) return r;
  size_t w = 0;
  for (size_t i = 0; text[i] && w + 1 < sizeof(r.raw); ++i)
    if (text[i] >= 0x20 && text[i] < 0x7F) r.raw[w++] = text[i];
  r.raw[w] = 0;
  const char* key = strstr(text, "\"speedActual\"");
  const char* p = key ? strchr(key, ':') : NULL;
  if (!p) {  // bare number fallback
    p = text;
    while (*p == ' ') ++p;
    if (!isdigit((unsigned char)*p) && *p != '-') return r;
    --p;
  }
  char* end = NULL;
  const double v = strtod(p + 1, &end);
  if (end == p + 1 || v != v || v < 0 || v > 400) return r;
  r.present = true;
  r.value = v;
  r.zero = (v == 0);
  return r;
}

struct WitnessInputs {
  bool manager_ok_valid;    // a control frame was forwarded (stand-still)
  uint32_t manager_ok_at_ms;
  bool manager_not_parked;  // last verdict was kNotParked
  GearReading gear;
  uint32_t gear_at_ms;      // last successful gear poll
  SpeedReading speed;
  uint32_t speed_at_ms;     // last successful speed poll
};

inline ms_witness build_witness(const WitnessInputs& in, uint32_t now_ms) {
  ms_witness w;
  memset(&w, 0, sizeof(w));
  w.at_ms = in.manager_ok_at_ms;
  w.brake_on = 0;  // unknown from these sources; displayed, not gated
  const bool gear_fresh = in.gear.present &&
      (uint32_t)(now_ms - in.gear_at_ms) <= MS_WITNESS_FRESH_MS;
  const bool speed_fresh = in.speed.present &&
      (uint32_t)(now_ms - in.speed_at_ms) <= MS_WITNESS_FRESH_MS;
  w.gear_park = (gear_fresh && in.gear.park) ? 1 : 0;
  if (speed_fresh && !in.speed.zero) {
    // Known moving from CDS even if the manager probe has not run:
    // fresh MOVING witness, engine auto-STOPs a running pattern.
    w.valid = 1;
    w.at_ms = now_ms;
    w.speed_kmh_x10 = 10;
    return w;
  }
  if (in.manager_not_parked) {
    // Manager says not known to stand still: report moving so the
    // engine gate fails as MOVING and auto-STOPs a running pattern.
    w.valid = 1;
    w.at_ms = now_ms;
    w.speed_kmh_x10 = 10;
    return w;
  }
  // All three required: manager stand-still + gear Park source +
  // speedActual known exactly 0, each fresh. Unknown speed locks.
  w.valid = (in.manager_ok_valid && gear_fresh && speed_fresh &&
             in.speed.zero) ? 1 : 0;
  w.speed_kmh_x10 = 0;  // only trusted while at_ms is fresh (engine checks)
  return w;
}

}  // namespace mstrobe
}  // namespace mdeck
#endif
