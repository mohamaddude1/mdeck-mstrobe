// SPDX-License-Identifier: MPL-2.0
/* Scripted mock transport for the desktop simulator renderer ONLY.
 * Never compiled into the car (QNX) binary: main.cpp does not include
 * this header, and the Makefile links it only into sim. Records frames
 * and answers every request positively. */
#ifndef MDECK_MSTROBE_MOCK_HPP
#define MDECK_MSTROBE_MOCK_HPP
#include <string.h>
#include "mstrobe.h"

namespace mdeck {
namespace mstrobe {

struct Mock {
  int calls;
  char log[8192];
  Mock() : calls(0) { log[0] = 0; }
};

inline int mock_transport(void* ctx, uint8_t target, const uint8_t* uds,
                          size_t len, uint8_t* resp, size_t* resp_len) {
  Mock* m = static_cast<Mock*>(ctx);
  if (m) {
    m->calls++;
    const size_t used = strlen(m->log);
    int w = snprintf(m->log + used, sizeof(m->log) - used, "%02X:", target);
    for (size_t i = 0; i < len && w > 0; ++i)
      w += snprintf(m->log + used + w, sizeof(m->log) - used - w, "%02X",
                    uds[i]);
    if (w > 0)
      snprintf(m->log + used + w, sizeof(m->log) - used - w, "\n");
  }
  resp[0] = (uint8_t)(uds[0] + 0x40);
  *resp_len = 1;
  return 0;
}

inline void mock_parked_witness(ms_engine* e, uint32_t now_ms) {
  ms_witness w;
  w.speed_kmh_x10 = 0;
  w.gear_park = 1;
  w.brake_on = 1;
  w.at_ms = now_ms;
  w.valid = 1;
  ms_set_witness(e, w);
}

}  // namespace mstrobe
}  // namespace mdeck
#endif
