// SPDX-License-Identifier: MPL-2.0
/* Diag::Status + raw answer -> engine transport result. Pure mapping,
 * host-tested (tests/test_witness.cpp). Status values mirror
 * nbt::app::Diag::Status: 0 ok, 1 timeout, 2 refused, 3 no-route,
 * 4 not-parked, 5 busy, 6 malformed, 7 no-channel, 8 cancelled.
 * Engine: 0 positive, >0 NRC, -1 timeout.
 *   kOk + 7F answer      -> that NRC (ECU answered; Manager forwarded,
 *                           so stand-still was proven at send time)
 *   kOk positive         -> 0, forwarded
 *   kTimeout / kNoRoute  -> -1 (no stand-still proof either way)
 *   kNotParked           -> NRC 0x22 + not_parked flag (witness dies)
 *   kBusy                -> NRC 0x21 (engine hand-back retry logic)
 * Probe veto (start gate): only refused/malformed/no-channel veto
 * fresh Park+0 (policy/channel itself says no; outputs and STOP
 * hand-back could not be sent either). Timeout/no-route/busy do
 * not veto: nothing lit, and every real control frame still faces
 * the Manager's parked enforcement. kNotParked vetoes via the
 * witness (manager_not_parked), not here.
 *   refused/malformed/   -> NRC 0x22
 *   no-channel/cancelled
 * Session (10 03/10 01) and keepalive (3E 00) DO reach here and are
 * forwarded: bridge policy read+control allows them parked, and the
 * Manager host does not promise its own tester-present. */
#ifndef MDECK_MSTROBE_TRANSPORT_MAP_HPP
#define MDECK_MSTROBE_TRANSPORT_MAP_HPP
#include <stddef.h>
#include <stdint.h>

namespace mdeck {
namespace mstrobe {

struct TransportResult {
  int rc;
  bool forwarded;   // Manager sent it: stand-still proven at that moment
  bool not_parked;  // Manager refused: not known to stand still
};

inline TransportResult map_status(int diag_status, const uint8_t* resp,
                                  size_t resp_len) {
  TransportResult r;
  r.rc = 0x22; r.forwarded = false; r.not_parked = false;
  switch (diag_status) {
    case 0:  // kOk: positive or 7F negative answer from the ECU
      r.forwarded = true;
      r.rc = (resp && resp_len >= 3 && resp[0] == 0x7F) ? resp[2] : 0;
      break;
    case 1:  // kTimeout
    case 3:  // kNoRoute
      r.rc = -1;
      break;
    case 4:  // kNotParked
      r.rc = 0x22;
      r.not_parked = true;
      break;
    case 5:  // kBusy
      r.rc = 0x21;
      break;
    default:  // kRefused / kMalformed / kNoChannel / kCancelled
      r.rc = 0x22;
      break;
  }
  return r;
}


inline const char* diag_status_name(int diag_status) {
  switch (diag_status) {
    case 0: return "ok";
    case 1: return "timeout";
    case 2: return "refused";
    case 3: return "no-route";
    case 4: return "not-parked";
    case 5: return "busy";
    case 6: return "malformed";
    case 7: return "no-channel";
    case 8: return "cancelled";
    default: return "?";
  }
}

/* Start-probe result that must veto even fresh Park+0. */
inline bool probe_vetoes(int diag_status) {
  return diag_status == 2 || diag_status == 6 || diag_status == 7;
}

}  // namespace mstrobe
}  // namespace mdeck
#endif
