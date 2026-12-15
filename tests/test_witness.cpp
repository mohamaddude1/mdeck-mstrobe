// Witness seam + transport mapping + gate matrix (src/witness.hpp,
// src/transport_map.hpp). Engine exact-frame tests stay in
// tests/test_mstrobe.c. Gate matrix covers the 2026-12-15 car bug:
// Ready + "Can't start right now" in Park at speed 0 (Shift P/0/
// LIVE) because a probe timeout/no-route/busy vetoed fresh P+0.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../src/transport_map.hpp"
#include "../src/witness.hpp"

using namespace mdeck::mstrobe;

static WitnessInputs parked_inputs(uint32_t now) {
  WitnessInputs in;
  in.manager_ok_valid = false;  // probe has not forwarded (yet/ever)
  in.manager_ok_at_ms = 0;
  in.manager_not_parked = false;
  in.manager_not_parked_at_ms = 0;
  in.gear = parse_gear("{\"gear\":3}", kCdsGearParkNumeric);  // 3=P
  in.gear_at_ms = now;
  in.speed = parse_speed("{\"speedActual\":0}");
  in.speed_at_ms = now;
  return in;
}

int main() {
  GearReading g = parse_gear("{\"gear\":3}", kCdsGearParkNumeric);
  assert(g.present && g.park && !g.reverse && g.numeric == 3);
  g = parse_gear("{\"gear\":1}", kCdsGearParkNumeric);
  assert(g.present && !g.park && !g.reverse);  // N
  g = parse_gear("{\"gear\":2}", kCdsGearParkNumeric);
  assert(g.has_numeric && g.reverse && !g.park);  // R
  g = parse_gear("{\"gear\":5}", kCdsGearParkNumeric);
  assert(g.present && !g.park);  // gear 1
  g = parse_gear("{\"gear\":\"P\"}", kCdsGearParkNumeric);
  assert(g.present && g.park && !g.reverse);
  g = parse_gear("Park", kCdsGearParkNumeric);
  assert(g.park);
  g = parse_gear("", kCdsGearParkNumeric);
  assert(!g.present && !g.park);
  g = parse_gear("{\"gear\":\"R\"}", kCdsGearParkNumeric);
  assert(g.reverse && !g.park);

  SpeedReading sp = parse_speed("{\"speedActual\":0}");
  assert(sp.present && sp.zero);
  sp = parse_speed("{\"speedActual\":0.0}");
  assert(sp.present && sp.zero);
  sp = parse_speed("{\"speedActual\":12}");
  assert(sp.present && !sp.zero);
  sp = parse_speed("{\"speedActual\":65535}");
  assert(!sp.present && !sp.zero);
  sp = parse_speed("");
  assert(!sp.present);
  sp = parse_speed("{\"speedActual\":-1}");
  assert(!sp.present);

  // --- Gate matrix ---
  const uint32_t now = 10000;
  WitnessInputs in = parked_inputs(now);
  // THE car bug: fresh P+0, probe never forwarded (timeout /
  // no-route / busy) -> gate must PASS.
  ms_witness w = build_witness(in, now);
  assert(w.valid && w.gear_park && w.speed_kmh_x10 == 0);
  assert(diagnose_gate(in, now, true, true) == kGateOk);
  in.manager_ok_valid = true;
  in.manager_ok_at_ms = now;
  w = build_witness(in, now);
  assert(w.valid && w.gear_park);
  assert(diagnose_gate(in, now, true, true) == kGateOk);
  in = parked_inputs(now);
  // Freshness boundary: exactly 2000 ms ok, 2001 stale (each leg).
  assert(build_witness(in, now + 2000).valid);
  assert(!build_witness(in, now + 2001).valid);
  assert(diagnose_gate(in, now + 2001, true, true) == kGateSpeedStale);
  in.speed_at_ms = now + 2001;
  assert(diagnose_gate(in, now + 2001, true, true) == kGateGearStale);
  in = parked_inputs(now);
  const char* not_park[] = {"{\"gear\":1}", "{\"gear\":2}",
                            "{\"gear\":5}", "{\"gear\":12}"};
  for (size_t i = 0; i < sizeof(not_park) / sizeof(not_park[0]); ++i) {
    in.gear = parse_gear(not_park[i], kCdsGearParkNumeric);
    w = build_witness(in, now);
    assert(w.valid && !w.gear_park && w.speed_kmh_x10 == 0);
    assert(diagnose_gate(in, now, true, true) == kGateGearNotPark);
  }
  in.gear.init();
  assert(!build_witness(in, now).valid);
  assert(diagnose_gate(in, now, true, true) == kGateGearUnknown);
  in = parked_inputs(now);
  in.speed = parse_speed("{\"speedActual\":5}");
  w = build_witness(in, now);
  assert(w.valid && w.speed_kmh_x10 != 0 && w.at_ms == now);
  assert(diagnose_gate(in, now, true, true) == kGateSpeedMoving);
  in.speed = parse_speed("{\"speedActual\":65535}");
  assert(!build_witness(in, now).valid);
  assert(diagnose_gate(in, now, true, true) == kGateSpeedUnknown);
  in.speed.init();
  assert(diagnose_gate(in, now, true, true) == kGateSpeedUnknown);
  in = parked_inputs(now);
  // Manager kNotParked: vetoes while fresh, expires after 2000 ms.
  in.manager_not_parked = true;
  in.manager_not_parked_at_ms = now;
  w = build_witness(in, now);
  assert(w.valid && w.speed_kmh_x10 != 0);
  assert(diagnose_gate(in, now, true, true) == kGateManagerNotParked);
  assert(build_witness(in, now + 2000).speed_kmh_x10 != 0);
  in.gear_at_ms = in.speed_at_ms = now + 2001;
  w = build_witness(in, now + 2001);
  assert(w.valid && w.gear_park && w.speed_kmh_x10 == 0);
  assert(diagnose_gate(in, now + 2001, true, true) == kGateOk);
  in = parked_inputs(now);
  assert(diagnose_gate(in, now, false, true) == kGateNoDiag);
  assert(diagnose_gate(in, now, true, false) == kGateNoCarData);
  assert(diagnose_gate(in, now, false, false) == kGateNoDiag);
  in.gear = parse_gear("{\"gear\":1}", kCdsGearParkNumeric);
  char line[128];
  format_gate_reason(line, sizeof(line),
                     diagnose_gate(in, now, true, true), in, "timeout");
  assert(!strcmp(line, "gear-not-park gear=1 speed=0 probe=timeout"));
  format_gate_reason(line, sizeof(line), kGateSpeedUnknown, in, NULL);
  assert(strstr(line, "speed-unknown") && strstr(line, "probe=-"));

  // Probe veto matrix.
  assert(!probe_vetoes(0) && !probe_vetoes(1) && !probe_vetoes(3));
  assert(!probe_vetoes(4) && !probe_vetoes(5) && !probe_vetoes(8));
  assert(probe_vetoes(2) && probe_vetoes(6) && probe_vetoes(7));
  assert(!strcmp(diag_status_name(1), "timeout"));
  assert(!strcmp(diag_status_name(4), "not-parked"));

  // Transport mapping (unchanged).
  const uint8_t pos[] = {0x6F, 0x45, 0x01};
  const uint8_t neg[] = {0x7F, 0x2F, 0x31};
  TransportResult r = map_status(0, pos, sizeof(pos));
  assert(r.rc == 0 && r.forwarded && !r.not_parked);
  r = map_status(0, neg, sizeof(neg));
  assert(r.rc == 0x31 && r.forwarded && !r.not_parked);
  r = map_status(1, NULL, 0);
  assert(r.rc == -1 && !r.forwarded && !r.not_parked);
  r = map_status(3, NULL, 0);
  assert(r.rc == -1 && !r.forwarded);
  r = map_status(4, NULL, 0);
  assert(r.rc == 0x22 && r.not_parked && !r.forwarded);
  r = map_status(5, NULL, 0);
  assert(r.rc == 0x21 && !r.forwarded);
  r = map_status(2, NULL, 0);
  assert(r.rc == 0x22 && !r.forwarded);
  r = map_status(7, NULL, 0);
  assert(r.rc == 0x22 && !r.forwarded);
  printf("mstrobe witness/transport/gate-matrix: ok\n");
  return 0;
}
