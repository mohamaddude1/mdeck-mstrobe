// SPDX-License-Identifier: MPL-2.0
/* Parked-witness seam, implemented (pure logic, host-tested in
 * tests/test_witness.cpp, gate matrix included).
 *
 * Car feedback 2026-12-15 (v0.3.9): Ready on screen but
 * every start/manual toggle said "Can't start right now" while
 * Shift showed gear P, speed 0, LIVE. Gear encoding was not it
 * (3=P, same decoder family as Shift) and neither was the speed
 * parser. The fragile leg was the third witness: start required a
 * successful stand-still PROBE round-trip (hand-back frame to BDC
 * 0x40 answered within 500 ms) before any output frame. A probe
 * timeout / no-route / busy (gateway search or lease, MOST tunnel
 * not reaching 0x40, ECU slow to answer) therefore vetoed start
 * in Park at speed 0, and the UI hid which leg failed.
 *
 * Gate now, fail-closed, correctly accepting P+0:
 * 1. Gear Park fresh (<=2 s): iDrive car data `driving.gear`,
 *    1=N 2=R 3=P (car-proven encoding, Shift LIVE), explicit
 *    "P"/"Park" also counts. Unknown/stale/not-Park blocks.
 * 2. Speed exactly 0 fresh (<=2 s): `driving.speedActual`;
 *    missing/stale/sentinel 65535/>0 blocks (known-zero only).
 * 3. Manager enforcement (not app-optional): the signed policy is
 *    control without `drive`, so the Manager re-reads
 *    driving.speedActual and refuses every control/session frame
 *    with kNotParked unless it reads 0 (diag_service parked()).
 *    An explicit kNotParked verdict vetoes start and auto-STOPs a
 *    running pattern; it expires after 2 s so one stale verdict
 *    cannot lock the app forever (each start re-probes).
 * The probe still runs before start (route/policy proof, clears a
 * not-parked verdict when forwarded) but a probe timeout/no-route/
 * busy no longer vetoes fresh P+0: those frames simply did not
 * light anything, and the real output frames face the same
 * Manager parked check. Probe refused/malformed/no-channel (the
 * policy or channel itself says no) still vetoes, so the app
 * never shows ACTIVE when outputs/hand-back cannot be sent.
 * diag + car-data are required caps (package.args), not optional:
 * optional could silently degrade to Ready-but-blocked, and the
 * Manager host only publishes the speed name its parked() reads
 * when car-data is granted / the policy clears.
 *
 * Exact gate reason is diagnosed here (diagnose_gate) and shown
 * as a short factual line on screen + in the log; there is no
 * park-warning banner. Gate failure sends zero output
 * frames (only the hand-back probe may have been sent). STOP is
 * never gated and its hand-back is unchanged. */
#ifndef MDECK_MSTROBE_WITNESS_HPP
#define MDECK_MSTROBE_WITNESS_HPP
#include <ctype.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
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
  uint32_t manager_not_parked_at_ms;  // verdict time; expires (below)
  GearReading gear;
  uint32_t gear_at_ms;      // last successful gear poll
  SpeedReading speed;
  uint32_t speed_at_ms;     // last successful speed poll
};

inline bool fresh_age(uint32_t now_ms, uint32_t at_ms) {
  return (uint32_t)(now_ms - at_ms) <= MS_WITNESS_FRESH_MS;
}
inline bool manager_veto(const WitnessInputs& in, uint32_t now_ms) {
  return in.manager_not_parked &&
         fresh_age(now_ms, in.manager_not_parked_at_ms);
}

inline ms_witness build_witness(const WitnessInputs& in, uint32_t now_ms) {
  ms_witness w;
  memset(&w, 0, sizeof(w));
  w.brake_on = 0;  // unknown from these sources; not gated
  const bool gear_fresh = in.gear.present && fresh_age(now_ms, in.gear_at_ms);
  const bool speed_fresh =
      in.speed.present && fresh_age(now_ms, in.speed_at_ms);
  w.gear_park = (gear_fresh && in.gear.park) ? 1 : 0;
  if ((speed_fresh && !in.speed.zero) || manager_veto(in, now_ms)) {
    // Known moving, or the Manager explicitly refused a control
    // frame as not-known-still: fresh MOVING witness, engine
    // auto-STOPs a running pattern and blocks start.
    w.valid = 1;
    w.at_ms = now_ms;
    w.speed_kmh_x10 = 10;
    return w;
  }
  // Fresh P-source + fresh known-zero speed is the witness. The
  // Manager probe verdict is NOT required (see header): a probe
  // timeout/no-route/busy must not veto Park + 0. at_ms is the
  // older poll so the engine stale check tracks the stalest leg.
  w.valid = (gear_fresh && speed_fresh && in.speed.zero) ? 1 : 0;
  w.at_ms = in.gear_at_ms < in.speed_at_ms ? in.gear_at_ms
                                            : in.speed_at_ms;
  w.speed_kmh_x10 = 0;
  return w;
}

/* Exact reason a start would be blocked, for screen + log. */
enum GateReason {
  kGateOk = 0,
  kGateNoDiag,          // diag cap not granted
  kGateNoCarData,       // car-data cap not granted
  kGateManagerNotParked,// Manager kNotParked verdict, still fresh
  kGateSpeedUnknown,    // missing / sentinel / unparseable
  kGateSpeedStale,      // last good speed poll >2 s ago
  kGateSpeedMoving,     // fresh speed > 0
  kGateGearUnknown,     // missing / unparseable
  kGateGearStale,       // last good gear poll >2 s ago
  kGateGearNotPark,     // fresh gear, not Park (raw shown)
  kGateProbeRefused     // probe refused/malformed/no-channel
};

inline GateReason diagnose_gate(const WitnessInputs& in, uint32_t now_ms,
                                bool diag_ok, bool car_data_ok) {
  if (!diag_ok) return kGateNoDiag;
  if (!car_data_ok) return kGateNoCarData;
  if (manager_veto(in, now_ms)) return kGateManagerNotParked;
  if (!in.speed.present) return kGateSpeedUnknown;
  if (!fresh_age(now_ms, in.speed_at_ms)) return kGateSpeedStale;
  if (!in.speed.zero) return kGateSpeedMoving;
  if (!in.gear.present) return kGateGearUnknown;
  if (!fresh_age(now_ms, in.gear_at_ms)) return kGateGearStale;
  if (!in.gear.park) return kGateGearNotPark;
  return kGateOk;
}

inline const char* gate_reason_name(GateReason r) {
  switch (r) {
    case kGateOk: return "ok";
    case kGateNoDiag: return "no-diag";
    case kGateNoCarData: return "no-car-data";
    case kGateManagerNotParked: return "manager-not-parked";
    case kGateSpeedUnknown: return "speed-unknown";
    case kGateSpeedStale: return "speed-stale";
    case kGateSpeedMoving: return "speed-moving";
    case kGateGearUnknown: return "gear-unknown";
    case kGateGearStale: return "gear-stale";
    case kGateGearNotPark: return "gear-not-park";
    case kGateProbeRefused: return "probe-refused";
  }
  return "?";
}

/* Short factual line, e.g. "gear-not-park gear=1 speed=0
 * probe=timeout" (numeric gear/speed so it fits the hero card;
 * full raw JSON is in the log on change). No warning banner
 * wording. probe_name may be NULL ("-" shown). */
inline void format_gate_reason(char* out, size_t n, GateReason r,
                               const WitnessInputs& in,
                               const char* probe_name) {
  if (!out || !n) return;
  char gear[32], speed[32];
  if (in.gear.has_numeric)
    snprintf(gear, sizeof(gear), "%d", in.gear.numeric);
  else
    snprintf(gear, sizeof(gear), "%s", in.gear.raw[0] ? in.gear.raw : "-");
  if (in.speed.present)
    snprintf(speed, sizeof(speed), "%g", in.speed.value);
  else
    snprintf(speed, sizeof(speed), "%s",
             in.speed.raw[0] ? in.speed.raw : "-");
  snprintf(out, n, "%s gear=%s speed=%s probe=%s", gate_reason_name(r),
           gear, speed, probe_name ? probe_name : "-");
}

}  // namespace mstrobe
}  // namespace mdeck
#endif
