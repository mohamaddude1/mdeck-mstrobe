// Transport mapping (src/transport_map.hpp). There is no witness /
// speed / Park gate to test any more (v0.4.1 removed it entirely;
// engine no-gate behaviour is in tests/test_mstrobe.c). A Manager
// kNotParked verdict is only mapped/logged - it never vetoes a
// start or auto-STOPs in the app.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../src/transport_map.hpp"

using namespace mdeck::mstrobe;

int main() {
  assert(!strcmp(diag_status_name(0), "ok"));
  assert(!strcmp(diag_status_name(1), "timeout"));
  assert(!strcmp(diag_status_name(4), "not-parked"));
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
  r = map_status(4, NULL, 0);  // kNotParked: mapped, never a veto
  assert(r.rc == 0x22 && r.not_parked && !r.forwarded);
  r = map_status(5, NULL, 0);
  assert(r.rc == 0x21 && !r.forwarded);
  r = map_status(2, NULL, 0);
  assert(r.rc == 0x22 && !r.forwarded);
  r = map_status(7, NULL, 0);
  assert(r.rc == 0x22 && !r.forwarded);
  printf("mstrobe transport mapping (no gate): ok\n");
  return 0;
}
