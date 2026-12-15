// SPDX-License-Identifier: MPL-2.0
/* MDeck MStrobe - native QNX program (Diag is native-only; in a module
 * or guest Diag::init() fails, SDK docs/api.md). Signed policy
 * 40:read+control,43:read+control,44:read+control (bridge 1.20 unified, parked-only, no `drive`
 * verb), plus car-data driving.speedActual + driving.gear for
 * the internal speed==0 / Park gate. diag + car-data are
 * required caps (optional silently degraded to Ready-but-blocked
 * on the car, v0.3.9); touch stays
 * --bridge-optional (no-touch car must still start); status +
 * live-settings optional: tick() sends the status line and
 * reloads Manager/phone settings mirroring the OPTIONS keys
 * (<=6 choices each, so flash/headlights live choices are a
 * coarse subset of the OPTIONS range). No dev/HMAC signer:
 * policy_signed = the signed diag channel was granted.
 *
 * Transport seam: the C engine's raw-UDS callback over
 * nbt::app::Diag::request for 10/2E/2F/31/3E, all forwarded - nothing
 * absorbed. Manager diag-bridge policy (docs/diag-bridge.md): control
 * class allows 10 01/03 + 2E/2F/31 standing still; TesterPresent
 * 3E 00 is in the read class only (3E 80 is not listed), so the
 * signed policy is read+control per ECU and the engine keepalives
 * with 3E 00 every 1.5 s while running. The Manager host docs do not
 * promise host-side tester-present, so the app must send it or FLM01
 * extended session can drop (~5 s S3) between slow/manual steps.
 * First parked car test proves the bridge passes 10 03 + 31 to
 * 0x43/0x44; an ECU NRC is logged and shown, never hidden. Diag
 * calls block, so a
 * worker thread owns the engine, the diag channel and car-data, ticks
 * the pattern, refreshes the witness and publishes UI snapshots.
 *
 * Witness seam (src/witness.hpp): fresh driving.gear Park
 * (1=N 2=R 3=P) AND fresh driving.speedActual known exactly 0
 * (each <=2 s), plus the Manager's own parked enforcement on
 * every control frame (control without `drive`: kNotParked
 * unless speedActual reads 0). The harmless hand-back probe
 * still runs before start, but a probe timeout/no-route/busy no
 * longer vetoes fresh P+0 (v0.3.9 car bug: Ready, every start
 * "Can't start right now", Shift showing P/0/LIVE); explicit
 * kNotParked and probe refused/malformed/no-channel still veto.
 * Exact gate reason (raw gear/speed + probe status) is shown as
 * a short factual line and logged; no park-warning banner. Gate
 * failure sends zero output frames. STOP is never gated, on
 * every screen; pause/stopping, exit and timeouts (witness
 * stale, UI-loop watchdog >3 s) fail-safe STOP with ungated
 * hand-back to 0x40/0x43/0x44 (ms_stop_failsafe). Heartbeat:
 * lifecycle.tick() each UI loop, Lifecycle::Beat around the
 * blocking worker join on exit (manager kills 3 s silence). The car build never fakes
 * diag or witness (mock lives only in the sim renderer).
 *
 * Options (OPTION button or the home Options tile): default mode,
 * flash rate, headlights %, manual steady - wheel scrolls, push
 * changes, tilt adjusts, BACK returns; values persist in
 * data_dir/mstrobe-settings.txt and apply live. Exit routes, all
 * STOP + hand back first: Exit app tile on home (and in Options),
 * BACK on home, MENU, touch top-right, long BACK (kQuit).
 * (Exit was broken on the
 * car: BACK on home and OPTION used to do nothing.)
 * Health check (NBT_LAUNCH=check) exits 0 with no window and no diag. */
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "mstrobe.h"
#include "pages.hpp"
#include "settings.hpp"
#include "transport_map.hpp"
#include "witness.hpp"
#include "nbt/app/car_data.hpp"
#include "nbt/app/clock.hpp"
#include "nbt/app/diag.hpp"
#include "nbt/app/lifecycle.hpp"
#include "nbt/app/log.hpp"
#include "nbt/ui/window.hpp"
#include "nbt/controller_wire.h"

using namespace mdeck::mstrobe;

namespace {

struct DiagCtx {
  nbt::app::Diag diag;
  uint32_t now_ms;
  uint32_t manager_ok_at_ms;
  bool manager_ok_valid;
  bool manager_not_parked;
  uint32_t manager_not_parked_at_ms;
  int last_status;      // last Diag::Status, -1 = none yet
  int last_via;         // last Diag::Via
  unsigned timeout_ms;  // per-request ECU timeout (probe raises it)
  DiagCtx() : now_ms(0), manager_ok_at_ms(0), manager_ok_valid(false),
              manager_not_parked(false), manager_not_parked_at_ms(0),
              last_status(-1), last_via(0), timeout_ms(500) {}
  bool init() { return diag.init(); }
};

int diag_transport(void* ctx, uint8_t target, const uint8_t* uds,
                   size_t len, uint8_t* resp, size_t* resp_len) {
  DiagCtx* d = static_cast<DiagCtx*>(ctx);
  const size_t cap = *resp_len;
  // Forward everything, including 10 03 / 10 01 / 3E 00: policy
  // read+control allows them parked; absorbing them would leave the
  // FLM session to time out unproven (preflight audit 2026-12-14).
  size_t size = 0;
  const nbt::app::Diag::Status st = d->diag.request(
      target, uds, len, resp, cap, &size, d->timeout_ms);
  const TransportResult r = map_status((int)st, resp, size);
  // Verdict timestamps are completion times: a slow probe must not
  // look stale (or fresh) by its start time.
  const uint32_t done_ms = (uint32_t)nbt::app::monotonic_ms();
  d->last_status = (int)st;
  d->last_via = (int)d->diag.last_via();
  if (r.forwarded) {
    d->manager_ok_valid = true;
    d->manager_ok_at_ms = done_ms;
    d->manager_not_parked = false;
  }
  if (r.not_parked) {
    d->manager_not_parked = true;
    d->manager_not_parked_at_ms = done_ms;
    d->manager_ok_valid = false;
    nbt::app::log_info("mstrobe: manager kNotParked, witness invalid");
  }
  if (r.rc != 0)
    nbt::app::log_info("mstrobe diag ecu=%02X uds=%02X%02X rc=%02X status=%d",
                       target, uds[0], len > 1 ? uds[1] : 0, r.rc, (int)st);
  *resp_len = size;
  return r.rc;
}

AppState g_state;
pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
volatile bool g_quit = false;
enum Command { kCmdNone, kCmdStart, kCmdManual, kCmdStop };
volatile int g_cmd = kCmdNone;
volatile int g_cmd_arg = 0;   // pattern, or ms_group for manual
volatile int g_cmd_on = 0;
/* Settings: loaded before the worker starts, then UI edits set
 * g_settings_dirty and the worker applies the latest values. */
ms_settings g_initial_settings;
volatile int g_pending_default_mode = MS_PAT_WIGWAG;
volatile int g_pending_flash_ms = 250;
volatile int g_pending_headlight_pct = 100;
volatile int g_pending_manual_steady = 1;
volatile bool g_settings_dirty = false;
char g_data_dir[512] = "";
volatile uint32_t g_last_ui_ms = 0;  // UI-loop watchdog for worker
void queue_settings(const ms_settings& s) {
  g_pending_default_mode = s.default_mode;
  g_pending_flash_ms = s.flash_ms;
  g_pending_headlight_pct = s.headlight_pct;
  g_pending_manual_steady = s.manual_steady;
  g_settings_dirty = true;
}

void publish(const ms_engine& e, ms_gate gate, bool diag_ok,
             const char* toast, const char* gate_reason = NULL) {
  pthread_mutex_lock(&g_mu);
  g_state.engine = e;
  g_state.gate = gate;
  g_state.diag_available = diag_ok;
  if (toast) snprintf(g_state.toast, sizeof(g_state.toast), "%s", toast);
  if (gate_reason)
    snprintf(g_state.gate_reason, sizeof(g_state.gate_reason), "%s",
             gate_reason);
  pthread_mutex_unlock(&g_mu);
}
struct CarReadings {
  GearReading gear;
  uint32_t gear_at_ms;
  SpeedReading speed;
  uint32_t speed_at_ms;
  CarReadings() : gear_at_ms(0), speed_at_ms(0) {
    gear.init(); speed.init();
  }
};
WitnessInputs witness_inputs(DiagCtx* real, const CarReadings& car) {
  WitnessInputs in;
  in.manager_ok_valid = real->manager_ok_valid;
  in.manager_ok_at_ms = real->manager_ok_at_ms;
  in.manager_not_parked = real->manager_not_parked;
  in.manager_not_parked_at_ms = real->manager_not_parked_at_ms;
  in.gear = car.gear;
  in.gear_at_ms = car.gear_at_ms;
  in.speed = car.speed;
  in.speed_at_ms = car.speed_at_ms;
  return in;
}
struct CarPoller {
  CarReadings car;
  char gear_raw[64];
  char speed_raw[64];
  CarPoller() { gear_raw[0] = 0; speed_raw[0] = 0; }
  /* One speed+gear poll; raw values logged on change. A failed
   * read leaves the timestamp old: >2 s without a successful poll
   * invalidates the witness (timeout fail-safe). */
  void poll(nbt::app::CarData& car_data, uint32_t now) {
    char value[201];
    uint64_t seq = 0;
    if (car_data.read("driving.speedActual", value, sizeof(value),
                      &seq)) {
      SpeedReading sp = parse_speed(value);
      if (strcmp(sp.raw, speed_raw) != 0)
        nbt::app::log_info(
            "mstrobe driving.speedActual raw='%s' present=%d zero=%d",
            sp.raw, sp.present ? 1 : 0, sp.zero ? 1 : 0);
      car.speed = sp;
      car.speed_at_ms = now;
      snprintf(speed_raw, sizeof(speed_raw), "%s", sp.raw);
    }
    if (car_data.read("driving.gear", value, sizeof(value), &seq)) {
      GearReading g = parse_gear(value, kCdsGearParkNumeric);
      if (strcmp(g.raw, gear_raw) != 0)
        nbt::app::log_info(
            "mstrobe driving.gear raw='%s' numeric=%d has_numeric=%d "
            "park=%d reverse=%d",
            g.raw, g.numeric, g.has_numeric ? 1 : 0, g.park ? 1 : 0,
            g.reverse ? 1 : 0);
      car.gear = g;
      car.gear_at_ms = now;
      snprintf(gear_raw, sizeof(gear_raw), "%s", g.raw);
    }
  }
};
void set_witness_from(DiagCtx* real, const CarReadings& car,
                      ms_engine* engine, uint32_t now) {
  ms_set_witness(engine, build_witness(witness_inputs(real, car), now));
}
/* Exact gate reason line for screen + log ("" when gate is ok). */
void gate_reason_line(DiagCtx* real, const CarReadings& car, uint32_t now,
                      bool diag_ok, bool car_data_ok, char* out,
                      size_t n) {
  const WitnessInputs in = witness_inputs(real, car);
  GateReason r = diagnose_gate(in, now, diag_ok, car_data_ok);
  if (r == kGateOk && probe_vetoes(real->last_status))
    r = kGateProbeRefused;
  if (r == kGateOk) {
    if (n) out[0] = 0;
    return;
  }
  format_gate_reason(out, n, r, in,
                     real->last_status >= 0
                         ? diag_status_name(real->last_status)
                         : NULL);
}

// Harmless stand-still probe: hand back an output we do not hold
// (lights nothing), or end the D542 function when every BDC output is
// held and D542 is not in use. Skipped when pattern frames are already
// proving stand-still (fresh manager verdict).
int probe(DiagCtx* d, const ms_engine& e, uint32_t now, bool force) {
  if (!force && d->manager_ok_valid &&
      (uint32_t)(now - d->manager_ok_at_ms) < 900)
    return d->last_status;
  uint8_t frame[8];
  size_t n = 0;
  uint8_t target = MS_BDC;
  for (int i = 0; i < MS_OUT_COUNT; ++i) {
    if (!(e.held_mask & (1u << i))) {
      n = ms_frame_bdc_handback(ms_bdc_outputs[i], 0, frame);
      break;
    }
  }
  if (n == 0) {
    if (e.d542_active) return d->last_status;  // police frames prove it
    n = ms_frame_d542_high(10, frame);  // ticks=1: end function, no light
  }
  uint8_t resp[64];
  size_t rl = sizeof(resp);
  d->now_ms = now;
  // 1500 ms ECU timeout for the probe only: gateway lease/search
  // and the MOST tunnel can be slow to first answer; pattern
  // frames keep 500 ms. A probe timeout still does not veto P+0.
  d->timeout_ms = 1500;
  const int rc = diag_transport(d, target, frame, n, resp, &rl);
  d->timeout_ms = 500;
  nbt::app::log_info("mstrobe probe status=%s via=%d rc=%02X",
                     diag_status_name(d->last_status), d->last_via, rc);
  return d->last_status;
}

void* worker(void*) {
  DiagCtx real;
  const bool diag_ok = real.init();
  nbt::app::CarData car_data;
  const bool car_data_ok = car_data.init();
  ms_engine engine;
  ms_init(&engine, &diag_transport, &real, diag_ok ? 1 : 0);
  ms_set_settings(&engine, g_initial_settings, 0);
  CarPoller poller;
  CarReadings& car = poller.car;
  uint64_t last_car_poll = 0;
  bool ever_active = false;  // outputs/sessions touched: exit hand-back
  nbt::app::log_info("mstrobe diag %s car-data %s",
                     diag_ok ? "ready" : "unavailable",
                     car_data_ok ? "ready" : "unavailable");
  {
    char reason[128];
    gate_reason_line(&real, car, 0, diag_ok, car_data_ok, reason,
                     sizeof(reason));
    publish(engine, ms_gate_check(&engine, 0), diag_ok,
            diag_ok ? NULL : "Diagnostics not available", reason);
  }

  while (!g_quit) {
    const uint64_t now64 = nbt::app::monotonic_ms();
    const uint32_t now = (uint32_t)now64;
    real.now_ms = now;

    // Speed + gear witness sources, polled every 200 ms.
    if (car_data_ok && now64 - last_car_poll >= 200) {
      last_car_poll = now64;
      poller.poll(car_data, now);
    }
    if (engine.running != MS_PAT_NONE || engine.held_mask ||
        engine.session_mask)
      ever_active = true;
    // UI-loop watchdog (pause/stall timeout): main loop silent
    // >3 s while outputs live = fail-safe STOP, ungated hand-back.
    if (ever_active && engine.running != MS_PAT_NONE &&
        (uint32_t)(now - g_last_ui_ms) > 3000) {
      nbt::app::log_info("mstrobe watchdog: UI silent, fail-safe STOP");
      ms_stop_failsafe(&engine, now);
      char reason[128];
      gate_reason_line(&real, car, now, diag_ok, car_data_ok, reason,
                       sizeof(reason));
      publish(engine, ms_gate_check(&engine, now), diag_ok,
              "Stopped - outputs handed back", reason);
      continue;
    }

    if (g_settings_dirty) {
      g_settings_dirty = false;
      ms_settings s;
      s.default_mode = g_pending_default_mode;
      s.flash_ms = (uint16_t)g_pending_flash_ms;
      s.headlight_pct = (uint8_t)g_pending_headlight_pct;
      s.manual_steady = g_pending_manual_steady;
      set_witness_from(&real, car, &engine, now);
      ms_set_settings(&engine, s, now);  // live; gate-checked inside
      nbt::app::log_info(
          "mstrobe settings default=%s flash=%u headlights=%u steady=%d",
          pattern_name(engine.settings.default_mode),
          (unsigned)engine.settings.flash_ms,
          (unsigned)engine.settings.headlight_pct,
          engine.settings.manual_steady);
    }

    const int cmd = g_cmd;
    if (cmd != kCmdNone) {
      const int arg = g_cmd_arg;
      const int on = g_cmd_on;
      g_cmd = kCmdNone;
      char toast[96];
      toast[0] = 0;
      if (cmd == kCmdStop) {
        ms_stop(&engine, now);  // never gated, no probe first
        snprintf(toast, sizeof(toast), "Stopped - outputs handed back");
      } else if (cmd == kCmdManual && !on &&
                 engine.running == MS_PAT_MANUAL) {
        // Turning a manual group OFF is the safe direction: never
        // probe/gate it (engine allows it gate-lost too).
        ms_manual_toggle(&engine, (ms_group)arg, 0, now);
      } else {
        // Fresh readings, probe, then re-poll: a slow probe must
        // not stale the P+0 it is checking, and the gate is judged
        // at post-probe time.
        if (car_data_ok) poller.poll(car_data, now);
        const int probe_status =
            diag_ok ? probe(&real, engine, now, true) : -1;
        const uint32_t now2 = (uint32_t)nbt::app::monotonic_ms();
        if (car_data_ok) poller.poll(car_data, now2);
        last_car_poll = now2;
        set_witness_from(&real, car, &engine, now2);
        const WitnessInputs in = witness_inputs(&real, car);
        GateReason reason =
            diagnose_gate(in, now2, diag_ok, car_data_ok);
        if (reason == kGateOk && probe_vetoes(probe_status))
          reason = kGateProbeRefused;
        if (reason != kGateOk) {
          char line[128];
          format_gate_reason(line, sizeof(line), reason, in,
                             probe_status >= 0
                                 ? diag_status_name(probe_status)
                                 : NULL);
          nbt::app::log_info("mstrobe start blocked: %s", line);
          snprintf(toast, sizeof(toast), "Can't start: %s", line);
        } else {
          const ms_gate g = cmd == kCmdStart
                                ? ms_start(&engine, (ms_pattern)arg, now2)
                                : ms_manual_toggle(&engine, (ms_group)arg,
                                                   on, now2);
          if (g != MS_GATE_OK) {
            char line[128];
            format_gate_reason(line, sizeof(line),
                               diagnose_gate(in, now2, diag_ok,
                                             car_data_ok),
                               in,
                               probe_status >= 0
                                   ? diag_status_name(probe_status)
                                   : NULL);
            nbt::app::log_info("mstrobe start blocked: gate=%s %s",
                               ms_gate_str(g), line);
            snprintf(toast, sizeof(toast), "Can't start: %s", line);
          } else if (cmd == kCmdStart) {
            snprintf(toast, sizeof(toast), "%s running",
                     pattern_name(arg));
          }
        }
      }
      {
        const uint32_t now3 = (uint32_t)nbt::app::monotonic_ms();
        char reason[128];
        gate_reason_line(&real, car, now3, diag_ok, car_data_ok, reason,
                         sizeof(reason));
        set_witness_from(&real, car, &engine, now3);
        publish(engine, ms_gate_check(&engine, now3), diag_ok,
                toast[0] ? toast : NULL, reason);
      }
      continue;
    }

    if (engine.running != MS_PAT_NONE && diag_ok)
      probe(&real, engine, now, false);  // 1 s stand-still refresh
    set_witness_from(&real, car, &engine, now);
    const ms_pattern was = engine.running;
    ms_tick(&engine, now);  // auto-STOPs on witness loss/movement
    const char* toast = NULL;
    if (was != MS_PAT_NONE && engine.running == MS_PAT_NONE)
      toast = "Stopped - outputs handed back";
    {
      char reason[128];
      gate_reason_line(&real, car, now, diag_ok, car_data_ok, reason,
                       sizeof(reason));
      publish(engine, ms_gate_check(&engine, now), diag_ok, toast,
              reason);
    }
    usleep(20000);  // tick >= every 50 ms
  }
  // Exit/pause/stopping always hands everything back, gate or
  // no gate: ungated ReturnControl 0x40 + routine-stop 0x43/0x44
  // whenever anything was ever run (state may have desynced).
  real.now_ms = (uint32_t)nbt::app::monotonic_ms();
  if (diag_ok && (ever_active || engine.running != MS_PAT_NONE ||
                  engine.held_mask || engine.session_mask))
    ms_stop_failsafe(&engine, real.now_ms);
  else
    ms_stop(&engine, real.now_ms);
  return NULL;
}

volatile bool g_menu_exit = false;
struct MenuObserver : nbt::ui::InputObserver {
  void on_controller(const nbt_controller_wire_state&,
                     const nbt::controller::Event& event) override {
    if (event.pressed & NBT_CONTROLLER_MENU) g_menu_exit = true;
    if (event.rotation || event.pressed)
      nbt::app::log_info("mstrobe input rotation=%d pressed=%x",
                         (int)event.rotation, (unsigned)event.pressed);
  }
};
/* Manager live-settings overlay. At startup only non-default
 * values overlay the OPTIONS file (the Manager snapshot always
 * carries declared defaults; overlaying them would erase OPTIONS
 * edits every launch). On a settings_changed tick the user just
 * edited in Manager/phone, so every value applies, defaults too. */
bool apply_live_settings(const nbt::app::Lifecycle& lifecycle,
                         ms_settings* io, bool only_non_default) {
  static const struct { const char* key; const char* def; } kDecl[] = {
      {"default_mode", "wigwag"}, {"flash_ms", "250"},
      {"headlights_pct", "100"}, {"manual_steady", "on"}};
  bool changed = false;
  const nbt::app::Settings& live = lifecycle.settings();
  for (size_t i = 0; i < live.count(); ++i) {
    const nbt::app::Setting& kv = live.at(i);
    if (only_non_default) {
      bool is_default = false;
      for (size_t j = 0; j < sizeof(kDecl) / sizeof(kDecl[0]); ++j)
        if (!strcmp(kv.key, kDecl[j].key) &&
            !strcmp(kv.value, kDecl[j].def))
          is_default = true;
      if (is_default) continue;
    }
    if (settings_apply_live_pair(io, kv.key, kv.value)) changed = true;
  }
  return changed;
}
void start_cmd(int cmd, int arg, int on) {
  if (g_cmd != kCmdNone && cmd != kCmdStop) return;  // STOP jumps the queue
  g_cmd_arg = arg;
  g_cmd_on = on;
  g_cmd = cmd;
}

}  // namespace

int main(int argc, char** argv) {
  g_state.init();
  g_initial_settings = ms_settings_default();
  nbt::app::log_init("mdeck-mstrobe");
  nbt::app::Lifecycle lifecycle;
  if (int rc = lifecycle.init(argc, argv)) return rc;
  nbt::app::log_install_crash_handlers();
  if (lifecycle.is_check_mode()) {  // health check: no window, no diag
    lifecycle.send_ready();
    lifecycle.close_fds();
    return 0;
  }
  // Persisted settings (Options menu); defaults when absent/corrupt.
  snprintf(g_data_dir, sizeof(g_data_dir), "%s", lifecycle.data_dir());
  ms_settings loaded;
  const bool have_saved = settings_load(g_data_dir, &loaded);
  const bool live_overlay =
      lifecycle.has_cap("live-settings") &&
      apply_live_settings(lifecycle, &loaded, true);
  nbt::app::log_info("mstrobe caps='%s' status=%d live-settings=%d "
                     "live-overlay=%d",
                     lifecycle.bridge_caps(),
                     lifecycle.has_cap("status") ? 1 : 0,
                     lifecycle.has_cap("live-settings") ? 1 : 0,
                     live_overlay ? 1 : 0);
  g_initial_settings = loaded;
  g_state.settings = loaded;
  g_state.screen =
      loaded.default_mode == MS_PAT_MANUAL ? kManual : kHome;
  nbt::app::log_info(
      "mstrobe settings %s default=%s flash=%u headlights=%u steady=%d",
      have_saved ? "loaded" : "default",
      pattern_name(loaded.default_mode), (unsigned)loaded.flash_ms,
      (unsigned)loaded.headlight_pct, loaded.manual_steady);

  nbt::ui::Window window;
  nbt::ui::WindowConfig config = {"MDeck MStrobe", 1440, 540, false, NULL, 0};
  if (!window.open(lifecycle, config)) return 1;
  // Touch proof in the log: fd < 0 means the manager did not grant
  // the (optional) touch capability; fd >= 0 + no nav lines means
  // samples never arrived. Controller works either way.
  nbt::app::log_info("mstrobe touch fd=%d controller fd=%d",
                     lifecycle.touch_fd(), lifecycle.controller_fd());
  if (!lifecycle.send_ready()) return 1;

  g_last_ui_ms = (uint32_t)nbt::app::monotonic_ms();
  pthread_t th;
  const bool have_worker = pthread_create(&th, NULL, worker, NULL) == 0;

  static View view;
  static MenuObserver observer;
  window.observe(&observer);
  // Default mode is focused on open (Manual opens on its screen).
  size_t focus = g_state.screen == kManual
                     ? 0
                     : (size_t)(loaded.default_mode - MS_PAT_WIGWAG);
  size_t return_focus = focus;  // focus to restore leaving Options
  uint64_t toast_until = 0;
  char toast_shown[96] = "";
  bool exit_requested = false;

  while (!lifecycle.stopping() && !exit_requested) {
    const uint64_t now = nbt::app::monotonic_ms();
    g_last_ui_ms = (uint32_t)now;  // worker watchdog heartbeat
    AppState snap;
    pthread_mutex_lock(&g_mu); snap = g_state; pthread_mutex_unlock(&g_mu);
    nbt::ui::Page page;
    view.build(snap, page, focus);
    if (focus >= view.items.count() && view.items.count())
      focus = view.items.count() - 1;
    page.focus = focus;

    window.poll(now);
    if (g_menu_exit) {
      nbt::app::log_info("mstrobe exit: Menu");
      exit_requested = true;
      break;
    }
    for (nbt::ui::NavEvent ev; window.next(now, &ev);) {
      nbt::app::log_info("mstrobe nav key=%d x=%d y=%d focus=%u",
                         (int)ev.key, ev.x, ev.y, (unsigned)focus);
      // Header only (y < 80): home tiles start at y=94, so a wider
      // region would steal taps on the Police tile's top strip.
      if ((ev.key == nbt::ui::kNavTap || ev.key == nbt::ui::kNavHold) &&
          ev.x > 1240 && ev.y < 80) {
        nbt::app::log_info("mstrobe exit: touch top-right");
        exit_requested = true;
        break;
      }
      const nbt::ui::Action a = window.handle(page, ev);
      focus = page.focus;
      pthread_mutex_lock(&g_mu); snap = g_state; pthread_mutex_unlock(&g_mu);
      // Edit one setting: apply live, persist at once, toast result.
      // (A lambda would need <functional> capture plumbing; inline
      // via a small block in each case instead is avoided by this
      // shared tail: set edit_field/edit_delta/edit_wrap then fall
      // through to apply_edit.)
      int edit_field = -1, edit_delta = 0;
      bool edit_wrap = false;
      switch (a.kind) {
        case nbt::ui::Action::kQuit:  // long BACK hold
          nbt::app::log_info("mstrobe exit: long Back");
          exit_requested = true;
          break;
        case nbt::ui::Action::kBack: {
          const int next = nav_back(snap.screen, snap.options_return);
          if (next < 0) {
            nbt::app::log_info("mstrobe exit: Back on home");
            exit_requested = true;
          } else {
            pthread_mutex_lock(&g_mu); g_state.screen = next;
            pthread_mutex_unlock(&g_mu);
            focus = snap.screen == kOptions ? return_focus : 3;
          }
          break;
        }
        case nbt::ui::Action::kOption: {
          const int next = nav_option(snap.screen, snap.options_return);
          pthread_mutex_lock(&g_mu);
          if (next == kOptions) {
            g_state.options_return = snap.screen;
            return_focus = focus;
            focus = 0;
          } else {
            focus = return_focus;
          }
          g_state.screen = next;
          pthread_mutex_unlock(&g_mu);
          break;
        }
        case nbt::ui::Action::kOther:
          // Tilt left/right adjusts the focused setting in Options.
          if (snap.screen == kOptions && focus < view.items.count() &&
              view.actions[focus] == kActSetting &&
              (ev.key == nbt::ui::kNavLeft ||
               ev.key == nbt::ui::kNavRight)) {
            edit_field = view.action_arg[focus];
            edit_delta = ev.key == nbt::ui::kNavRight ? 1 : -1;
          }
          break;
        case nbt::ui::Action::kHold:  // finger held on a tile = tap it
        case nbt::ui::Action::kChoose: {
          if (a.index >= view.items.count()) break;
          const int act = view.actions[a.index];
          const int arg = view.action_arg[a.index];
          switch (act) {
            case kActWigwag:
            case kActPolice:
            case kActCovert: {
              const int pat = act == kActWigwag ? MS_PAT_WIGWAG
                              : act == kActPolice ? MS_PAT_POLICE
                                                  : MS_PAT_COVERT;
              // Push starts at once (no confirm dialog); pushing the
              // running pattern again stops it. STOP always there.
              if (snap.engine.running == pat)
                start_cmd(kCmdStop, 0, 0);
              else
                start_cmd(kCmdStart, pat, 0);
              break;
            }
            case kActManualPage:
              pthread_mutex_lock(&g_mu); g_state.screen = kManual;
              pthread_mutex_unlock(&g_mu);
              focus = 0;
              break;
            case kActOptions:
              pthread_mutex_lock(&g_mu);
              g_state.options_return = snap.screen;
              g_state.screen = kOptions;
              pthread_mutex_unlock(&g_mu);
              return_focus = focus;
              focus = 0;
              break;
            case kActExit:
              nbt::app::log_info("mstrobe exit: Exit app");
              exit_requested = true;
              break;
            case kActSetting:  // push cycles; tap left/right half -/+
              edit_field = arg;
              edit_delta = 1;
              edit_wrap = true;
              if (ev.key == nbt::ui::kNavTap ||
                  ev.key == nbt::ui::kNavHold) {
                for (int i = 0; i < view.hits.count; ++i) {
                  const mdeck::cards::Rect& r = view.hits.rects[i];
                  if (r.slot == (int)a.index &&
                      ev.x < r.x + r.w / 2)
                    edit_delta = -1;
                }
              }
              break;
            case kActGroup: {
              static const unsigned masks[4] = {MS_MASK_FL, MS_MASK_FR,
                                                MS_MASK_RL, MS_MASK_RR};
              const bool on = arg == MS_GRP_HIGH
                                  ? snap.engine.manual_high != 0
                                  : (snap.engine.manual_mask & masks[arg]) != 0;
              start_cmd(kCmdManual, arg, on ? 0 : 1);
              break;
            }
            case kActStop: start_cmd(kCmdStop, 0, 0); break;
            case kActHome: {  // Back tile (manual/options)
              const int next = snap.screen == kOptions
                                   ? snap.options_return
                                   : kHome;
              pthread_mutex_lock(&g_mu); g_state.screen = next;
              pthread_mutex_unlock(&g_mu);
              focus = snap.screen == kOptions ? return_focus : 3;
              break;
            }
            default: break;
          }
          break;
        }
        default: break;
      }
      if (edit_field >= 0) {
        const ms_settings next = settings_adjust(
            snap.settings, edit_field, edit_delta, edit_wrap);
        const bool saved = settings_save(g_data_dir, next);
        pthread_mutex_lock(&g_mu);
        g_state.settings = next;
        snprintf(g_state.toast, sizeof(g_state.toast), "%s",
                 saved ? "Settings saved" : "Settings not saved");
        pthread_mutex_unlock(&g_mu);
        queue_settings(next);  // worker applies live
        toast_until = 0;
        nbt::app::log_info("mstrobe setting field=%d saved=%d",
                           edit_field, saved ? 1 : 0);
      }
      if (exit_requested) break;
      pthread_mutex_lock(&g_mu); snap = g_state; pthread_mutex_unlock(&g_mu);
      view.build(snap, page, focus);
      if (focus >= view.items.count() && view.items.count())
        focus = view.items.count() - 1;
      page.focus = focus;
    }
    if (exit_requested) break;

    pthread_mutex_lock(&g_mu); snap = g_state; pthread_mutex_unlock(&g_mu);
    if (strcmp(snap.toast, toast_shown) != 0) {
      snprintf(toast_shown, sizeof(toast_shown), "%s", snap.toast);
      toast_until = snap.toast[0] ? now + 3500 : 0;
    }
    if (toast_until && now > toast_until) {
      pthread_mutex_lock(&g_mu); g_state.toast[0] = 0;
      pthread_mutex_unlock(&g_mu);
      toast_until = 0;
      toast_shown[0] = 0;
      snap.toast[0] = 0;
    }
    view.build(snap, page, focus);
    if (focus >= view.items.count() && view.items.count())
      focus = view.items.count() - 1;
    page.focus = focus;
    char status[25];
    if (snap.engine.running != MS_PAT_NONE)
      snprintf(status, sizeof(status), "%s", pattern_name(snap.engine.running));
    else if (!snap.diag_available)
      snprintf(status, sizeof(status), "No diag channel");
    else
      snprintf(status, sizeof(status), "Ready");
    bool settings_changed = false;
    lifecycle.tick(now, status, &settings_changed);
    if (settings_changed && lifecycle.has_cap("live-settings")) {
      // Manager/phone edit: apply live, mirror into OPTIONS state
      // and the data_dir file, worker applies to the engine.
      ms_settings next = snap.settings;
      if (apply_live_settings(lifecycle, &next, false)) {
        settings_save(g_data_dir, next);
        pthread_mutex_lock(&g_mu);
        g_state.settings = next;
        snprintf(g_state.toast, sizeof(g_state.toast),
                 "Settings updated");
        pthread_mutex_unlock(&g_mu);
        queue_settings(next);
        nbt::app::log_info(
            "mstrobe live-settings applied default=%s flash=%u "
            "headlights=%u steady=%d",
            pattern_name(next.default_mode), (unsigned)next.flash_ms,
            (unsigned)next.headlight_pct, next.manual_steady);
      }
    }
    window.show(page, now);
    window.wait(50);
  }
  // Every exit route lands here, incl. lifecycle.stopping()
  // (SIGTERM / iDrive retaking the screen = pause): STOP + full
  // fail-safe hand-back in the worker, then close. Never gated.
  if (lifecycle.stopping())
    nbt::app::log_info("mstrobe exit: stopping (pause/SIGTERM)");
  start_cmd(kCmdStop, 0, 0);
  lifecycle.request_stop();
  g_quit = true;  // worker stops (hand-back) before exiting
  if (have_worker) {
    // Hand-back can take seconds if diag frames time out (500 ms
    // each, retries); keep the heartbeat up so the manager does not
    // kill the app mid-hand-back (silent for 3 s = stopped).
    nbt::app::Lifecycle::Beat beat(lifecycle);
    pthread_join(th, NULL);
  }
  window.close();
  lifecycle.close_fds();
  return 0;
}
