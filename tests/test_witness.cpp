// Witness seam + transport mapping (src/witness.hpp,
// src/transport_map.hpp). Engine exact-frame tests stay in
// tests/test_mstrobe.c, unchanged.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../src/transport_map.hpp"
#include "../src/witness.hpp"

using namespace mdeck::mstrobe;

int main() {
  // Gear parsing: explicit Park counts, Reverse blocks, unknown
  // numeric Park encoding is NOT guessed (fail-closed).
  GearReading g = parse_gear("{\"gear\":\"P\"}", kCdsGearParkNumeric);
  assert(g.present && g.park && !g.reverse);
  g = parse_gear("Park", kCdsGearParkNumeric);
  assert(g.park);
  g = parse_gear("{\"gear\":2}", kCdsGearParkNumeric);
  assert(g.has_numeric && g.numeric == 2 && g.reverse && !g.park);
  g = parse_gear("{\"gear\":1}", kCdsGearParkNumeric);
  assert(g.has_numeric && !g.park && !g.reverse);  // unproven: locked
  g = parse_gear("{\"gear\":1}", 1);  // after a parked capture proves it
  assert(g.park);
  g = parse_gear("", kCdsGearParkNumeric);
  assert(!g.present && !g.park);
  g = parse_gear("{\"gear\":\"R\"}", kCdsGearParkNumeric);
  assert(g.reverse && !g.park);

  // Speed parsing: known-zero only; sentinel/unknown fail closed.
  SpeedReading sp = parse_speed("{\"speedActual\":0}");
  assert(sp.present && sp.zero);
  sp = parse_speed("{\"speedActual\":12}");
  assert(sp.present && !sp.zero);
  sp = parse_speed("{\"speedActual\":65535}");
  assert(!sp.present && !sp.zero);
  sp = parse_speed("");
  assert(!sp.present);
  sp = parse_speed("{\"speedActual\":-1}");
  assert(!sp.present);

  // Witness build: manager stand-still + speed 0 + gear Park.
  WitnessInputs in;
  in.manager_ok_valid = true;
  in.manager_ok_at_ms = 1000;
  in.manager_not_parked = false;
  in.gear = parse_gear("{\"gear\":\"P\"}", kCdsGearParkNumeric);
  in.gear_at_ms = 1400;
  in.speed = parse_speed("{\"speedActual\":0}");
  in.speed_at_ms = 1400;
  ms_witness w = build_witness(in, 1500);
  assert(w.valid && w.gear_park && w.speed_kmh_x10 == 0 && w.at_ms == 1000);
  // kNotParked verdict: moving, fresh, gate must fail as MOVING.
  in.manager_not_parked = true;
  w = build_witness(in, 1500);
  assert(w.valid && w.speed_kmh_x10 != 0 && w.at_ms == 1500);
  // No manager verdict yet: invalid witness.
  in.manager_not_parked = false;
  in.manager_ok_valid = false;
  w = build_witness(in, 1500);
  assert(!w.valid);
  // No gear value: invalid witness even with stand-still.
  in.manager_ok_valid = true;
  in.gear.init();
  w = build_witness(in, 1500);
  assert(!w.valid && !w.gear_park);
  // Speed gate: unknown speed locks, known moving = MOVING witness,
  // stale speed (>2 s) locks even at zero.
  in.gear = parse_gear("{\"gear\":3}", kCdsGearParkNumeric);
  in.gear_at_ms = 1400;
  in.speed.init();
  w = build_witness(in, 1500);
  assert(!w.valid);
  in.speed = parse_speed("{\"speedActual\":5}");
  in.speed_at_ms = 1400;
  w = build_witness(in, 1500);
  assert(w.valid && w.speed_kmh_x10 != 0);
  in.speed = parse_speed("{\"speedActual\":0}");
  in.speed_at_ms = 1400;
  in.gear_at_ms = 3400;
  w = build_witness(in, 3401);
  assert(!w.valid);  // speed poll stale
  in.speed_at_ms = 3400;
  in.manager_ok_at_ms = 3400;
  w = build_witness(in, 3401);
  assert(w.valid && w.gear_park && w.speed_kmh_x10 == 0);

  // Transport mapping.
  const uint8_t pos[] = {0x6F, 0x45, 0x01};
  const uint8_t neg[] = {0x7F, 0x2F, 0x31};
  TransportResult r = map_status(0, pos, sizeof(pos));
  assert(r.rc == 0 && r.forwarded && !r.not_parked);
  r = map_status(0, neg, sizeof(neg));
  assert(r.rc == 0x31 && r.forwarded && !r.not_parked);
  r = map_status(1, NULL, 0);  // timeout
  assert(r.rc == -1 && !r.forwarded);
  r = map_status(3, NULL, 0);  // no route
  assert(r.rc == -1 && !r.forwarded);
  r = map_status(4, NULL, 0);  // not parked
  assert(r.rc == 0x22 && r.not_parked && !r.forwarded);
  r = map_status(5, NULL, 0);  // busy -> engine retry NRC
  assert(r.rc == 0x21);
  r = map_status(2, NULL, 0);  // refused
  assert(r.rc == 0x22 && !r.forwarded);
  r = map_status(7, NULL, 0);  // no channel
  assert(r.rc == 0x22 && !r.forwarded);
  printf("mstrobe witness/transport: ok\n");
  return 0;
}
