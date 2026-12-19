#include "mstrobe.h"
#include <string.h>

const uint8_t ms_bdc_outputs[MS_OUT_COUNT] = {0x0D, 0x0E, 0x10, 0x11, 0x20, 0x21};

size_t ms_frame_bdc_held(uint8_t out, int on, uint8_t *b) {
  b[0]=0x2F; b[1]=0x45; b[2]=0x01; b[3]=0x03; b[4]=out; b[5]=on?0x01:0x00;
  return 6;
}
size_t ms_frame_bdc_handback(uint8_t out, int long_form, uint8_t *b) {
  b[0]=0x2F; b[1]=0x45; b[2]=0x01; b[3]=0x00; b[4]=out;
  if (long_form) { b[5]=0x00; return 6; }
  return 5;
}
size_t ms_frame_d542_high(uint16_t ms, uint8_t *b) {
  uint32_t ticks = (ms + 5) / 10; if (ticks < 1) ticks = 1; if (ticks > 65535) ticks = 65535;
  b[0]=0x2E; b[1]=0xD5; b[2]=0x42; b[3]=0x00; b[4]=0x05;
  b[5]=(uint8_t)(ticks >> 8); b[6]=(uint8_t)ticks;
  return 7;
}
static int flm_channel_on(ms_flm_mode mode, int ch1based) {
  if (mode == MS_FLM_HIGH) return ch1based == 5 || ch1based == 7;
  if (mode == MS_FLM_COVERT) return ch1based == 1 || ch1based == 10 || ch1based == 4;
  return 0;
}
size_t ms_frame_flm_pwm(ms_flm_mode mode, int pct, uint8_t *b) {
  int ch; size_t n = 0;
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;
  b[n++]=0x31; b[n++]=0x01; b[n++]=0x30; b[n++]=0x00;
  for (ch = 1; ch <= 12; ch++) {
    b[n++]=0x32;
    b[n++]=(uint8_t)(flm_channel_on(mode, ch) ? pct : 0);
  }
  return n; /* 28 */
}
size_t ms_frame_flm(ms_flm_mode mode, uint8_t *b) {
  return ms_frame_flm_pwm(mode, MS_HEADLIGHT_PWM, b);
}

ms_settings ms_settings_default(void) {
  ms_settings s;
  s.default_mode = MS_PAT_WIGWAG;
  s.flash_ms = 250;
  s.headlight_pct = MS_HEADLIGHT_PWM;
  s.manual_steady = 1;
  return s;
}
ms_settings ms_settings_clamped(ms_settings s) {
  if (s.default_mode < MS_PAT_WIGWAG || s.default_mode > MS_PAT_MANUAL)
    s.default_mode = MS_PAT_WIGWAG;
  if (s.flash_ms < MS_FLASH_MIN_MS) s.flash_ms = MS_FLASH_MIN_MS;
  if (s.flash_ms > MS_FLASH_MAX_MS) s.flash_ms = MS_FLASH_MAX_MS;
  if (s.headlight_pct < MS_HEADLIGHT_MIN_PCT)
    s.headlight_pct = MS_HEADLIGHT_MIN_PCT;
  if (s.headlight_pct > 100) s.headlight_pct = 100;
  s.manual_steady = s.manual_steady ? 1 : 0;
  return s;
}
size_t ms_frame_flm_stop(uint8_t *b) { b[0]=0x31;b[1]=0x02;b[2]=0x30;b[3]=0x00; return 4; }

static int xfer(ms_engine *e, uint8_t target, const uint8_t *uds, size_t len) {
  uint8_t resp[64]; size_t rl = sizeof resp;
  int rc = e->send(e->ctx, target, uds, len, resp, &rl);
  if (rc > 0) e->last_nrc = rc;
  return rc;
}
static void ensure_session(ms_engine *e, int which) { /* 0 BDC 1 FLM_L 2 FLM_R */
  static const uint8_t addr[3] = {MS_BDC, MS_FLM_L, MS_FLM_R};
  static const uint8_t open_f[2] = {0x10, 0x03};
  if (e->session_mask & (1u << which)) return;
  e->session_mask |= (1u << which); /* mark first: no duplicate opens */
  xfer(e, addr[which], open_f, 2);
}

/* Hand one output back: per-output form (the form that works on F90),
 * retry busy/timeout up to 3, long form on hard refusal 12/13/31.
 * Returns 1 when the output is back with the car (or at least held
 * off); 0 when every attempt failed, so the caller keeps the held
 * bit and STOP retries it. */
static int handback_one(ms_engine *e, uint8_t out) {
  uint8_t f[6]; int attempt, long_form = 0;
  for (attempt = 0; attempt < 3; attempt++) {
    size_t n = ms_frame_bdc_handback(out, long_form, f);
    int rc = xfer(e, MS_BDC, f, n);
    if (rc == 0) return 1;
    if ((rc == 0x12 || rc == 0x13 || rc == 0x31) && !long_form) { long_form = 1; continue; }
    if (rc > 0 && rc != 0x21 && rc != 0x22) break;
  }
  /* Last resort: held-off so nothing stays lit; BDC reclaims at IO timeout. */
  { size_t n = ms_frame_bdc_held(out, 0, f);
    return xfer(e, MS_BDC, f, n) == 0; }
}

/* Hand back every BDC output; returns the mask of outputs whose
 * hand-back totally failed, so STOP can keep those bits (and the
 * session) and a later STOP retries exactly them. */
static unsigned handback_all(ms_engine *e) {
  unsigned failed = 0; int i;
  for (i = 0; i < MS_OUT_COUNT; i++)
    if (!handback_one(e, ms_bdc_outputs[i])) failed |= 1u << i;
  return failed;
}

static void apply_bdc_mask(ms_engine *e, unsigned want) {
  uint8_t f[6]; int i;
  if (want == e->held_mask) return;
  ensure_session(e, 0);
  for (i = 0; i < MS_OUT_COUNT; i++) /* offs first: hand back, car reclaims */
    if ((e->held_mask & (1u << i)) && !(want & (1u << i))) {
      /* Keep the bit when hand-back totally failed: the next mask
       * change (and STOP, which hands back all outputs) retries. */
      if (handback_one(e, ms_bdc_outputs[i]))
        e->held_mask &= ~(1u << i);
    }
  for (i = 0; i < MS_OUT_COUNT; i++)
    if ((want & (1u << i)) && !(e->held_mask & (1u << i))) {
      size_t n = ms_frame_bdc_held(ms_bdc_outputs[i], 1, f);
      if (xfer(e, MS_BDC, f, n) == 0) e->held_mask |= (1u << i);
    }
}

static void flm_send_now(ms_engine *e, int side, ms_flm_mode mode, uint32_t now) {
  uint8_t f[28]; size_t n;
  ensure_session(e, side + 1);
  n = ms_frame_flm_pwm(mode, e->settings.headlight_pct, f);
  if (xfer(e, side ? MS_FLM_R : MS_FLM_L, f, n) == 0) {
    e->flm_mode[side] = mode; e->flm_started[side] = 1; e->flm_last_ms[side] = now;
  }
  e->flm_pending_valid[side] = 0;
}
static void flm_apply(ms_engine *e, int side, ms_flm_mode mode, uint32_t now) {
  if (e->flm_started[side] && e->flm_mode[side] == mode && !e->flm_pending_valid[side]) return;
  if (e->flm_started[side] && (uint32_t)(now - e->flm_last_ms[side]) < MS_FLM_PACING_MS) {
    e->flm_pending[side] = mode; e->flm_pending_valid[side] = 1; return; /* coalesce */
  }
  flm_send_now(e, side, mode, now);
}

/* Re-send the side's current FLM mode (headlight % changed live),
 * still honouring the 250 ms pacing via the pending slot. */
static void flm_resend(ms_engine *e, int side, uint32_t now) {
  if (!e->flm_started[side] || e->flm_mode[side] == MS_FLM_OFF) return;
  if ((uint32_t)(now - e->flm_last_ms[side]) < MS_FLM_PACING_MS) {
    e->flm_pending[side] = e->flm_mode[side];
    e->flm_pending_valid[side] = 1;
    return;
  }
  flm_send_now(e, side, e->flm_mode[side], now);
}

/* Manual FLM: only touch the FLMs when high beam is selected or a
 * routine was already started - never open FLM sessions just to
 * send OFF (blink-off phase with indicators only). */
static void manual_flm_apply(ms_engine *e, int on, uint32_t now) {
  if (!on && !e->flm_started[0] && !e->flm_started[1]) return;
  flm_apply(e, 0, on ? MS_FLM_HIGH : MS_FLM_OFF, now);
  flm_apply(e, 1, on ? MS_FLM_HIGH : MS_FLM_OFF, now);
}

/* Pattern steps. flm: -1 leave, else ms_flm_mode. d542: 1 = high for step.
 * Step ms are the base times at flash_ms=250; the editable flash rate
 * scales every pattern proportionally (defaults = original timing). */
typedef struct { uint16_t ms; unsigned mask; int flm_l, flm_r, d542; } step;
static const step wigwag[] = { /* FLM high alternates; indicators same side */
  {250, MS_MASK_FL|MS_MASK_RL, MS_FLM_HIGH, MS_FLM_OFF, 0},
  {250, MS_MASK_FR|MS_MASK_RR, MS_FLM_OFF, MS_FLM_HIGH, 0},
};
static const step police[] = { /* double-flash all indicators + D542 high */
  {120, MS_MASK_ALL_IND, -1, -1, 1},
  {120, 0, -1, -1, 0},
  {120, MS_MASK_ALL_IND, -1, -1, 1},
  {420, 0, -1, -1, 0},
};
static const step covert[] = { /* DRL/ring + side marker, slow, no indicators */
  {900, 0, MS_FLM_COVERT, MS_FLM_COVERT, 0},
  {900, 0, MS_FLM_OFF, MS_FLM_OFF, 0},
};
static const step *steps_for(ms_pattern p, size_t *count) {
  switch (p) {
    case MS_PAT_WIGWAG: *count = 2; return wigwag;
    case MS_PAT_POLICE: *count = 4; return police;
    case MS_PAT_COVERT: *count = 2; return covert;
    default: *count = 0; return NULL;
  }
}
static uint32_t step_ms(const ms_engine *e, const step *s) {
  uint32_t ms = (uint32_t)s->ms * e->settings.flash_ms / 250;
  return ms < 60 ? 60 : ms;
}
static void apply_step(ms_engine *e, const step *s, uint32_t now) {
  uint8_t f[7];
  apply_bdc_mask(e, s->mask);
  if (s->flm_l >= 0) flm_apply(e, 0, (ms_flm_mode)s->flm_l, now);
  if (s->flm_r >= 0) flm_apply(e, 1, (ms_flm_mode)s->flm_r, now);
  if (s->d542) {
    ensure_session(e, 0);
    if (xfer(e, MS_BDC, f, ms_frame_d542_high((uint16_t)step_ms(e, s), f)) == 0)
      e->d542_active = 1;
  } else if (e->d542_active) { /* end early: ticks=1 */
    xfer(e, MS_BDC, f, ms_frame_d542_high(10, f));
    e->d542_active = 0;
  }
}

void ms_init(ms_engine *e, ms_transport_fn send, void *ctx, int policy_signed) {
  memset(e, 0, sizeof *e); e->send = send; e->ctx = ctx;
  e->policy_signed = policy_signed; e->running = MS_PAT_NONE;
  e->settings = ms_settings_default();
  e->manual_blink_on = 1;
}

void ms_set_settings(ms_engine *e, ms_settings s, uint32_t now) {
  e->settings = ms_settings_clamped(s);
  /* Store always; touch outputs only while something runs. */
  if (e->running == MS_PAT_NONE)
    return;
  if (e->running == MS_PAT_MANUAL) {
    /* Re-apply the manual selection under the new steady/blink rule
     * and headlight % at once; blink phase restarts lit. */
    int side;
    e->manual_blink_on = 1;
    e->next_blink_ms = now + e->settings.flash_ms;
    apply_bdc_mask(e, e->manual_mask);
    for (side = 0; side < 2; side++) {
      if (e->manual_high && e->flm_started[side] &&
          e->flm_mode[side] == MS_FLM_HIGH)
        flm_resend(e, side, now); /* already lit: new % only */
      else if (e->manual_high || e->flm_started[side])
        flm_apply(e, side, e->manual_high ? MS_FLM_HIGH : MS_FLM_OFF, now);
    }
  } else {
    flm_resend(e, 0, now); /* lit side picks up the new % */
    flm_resend(e, 1, now);
  }
}
ms_gate ms_gate_check(const ms_engine *e) {
  /* No speed/Park/witness gate: only the signed diag channel. */
  return e->policy_signed ? MS_GATE_OK : MS_GATE_UNSIGNED_POLICY;
}
const char *ms_gate_str(ms_gate g) {
  switch (g) {
    case MS_GATE_OK: return "Ready";
    case MS_GATE_UNSIGNED_POLICY: return "Diagnostics not available";
  }
  return "?";
}

ms_gate ms_start(ms_engine *e, ms_pattern p, uint32_t now) {
  ms_gate g = ms_gate_check(e);
  size_t count; const step *steps;
  e->last_gate = g;
  if (g != MS_GATE_OK) return g; /* sends nothing */
  if (e->running != MS_PAT_NONE) ms_stop(e, now); /* one owner at a time */
  e->running = p; e->step_idx = 0; e->manual_mask = 0; e->manual_high = 0;
  e->manual_blink_on = 1; e->next_blink_ms = now + e->settings.flash_ms;
  e->last_keepalive_ms = now;
  steps = steps_for(p, &count);
  if (steps) {
    apply_step(e, &steps[0], now);
    e->next_step_ms = now + step_ms(e, &steps[0]);
  }
  return MS_GATE_OK;
}

void ms_tick(ms_engine *e, uint32_t now) {
  int side;
  if (e->running == MS_PAT_NONE) return;
  /* No movement auto-STOP: tick keeps the pattern running. */
  for (side = 0; side < 2; side++)
    if (e->flm_pending_valid[side] &&
        (uint32_t)(now - e->flm_last_ms[side]) >= MS_FLM_PACING_MS)
      flm_send_now(e, side, e->flm_pending[side], now);
  if ((uint32_t)(now - e->last_keepalive_ms) >= MS_KEEPALIVE_MS) {
    static const uint8_t addr[3] = {MS_BDC, MS_FLM_L, MS_FLM_R};
    static const uint8_t ka[2] = {0x3E, 0x00}; /* bridge read class: 3E 00 only */
    int i; e->last_keepalive_ms = now;
    for (i = 0; i < 3; i++) if (e->session_mask & (1u << i)) xfer(e, addr[i], ka, 2);
  }
  if (e->running == MS_PAT_MANUAL && !e->settings.manual_steady &&
      (int32_t)(now - e->next_blink_ms) >= 0) {
    /* Manual steady off: blink the selection at the flash rate.
     * Off phase hands BDC outputs back; STOP still hands back all. */
    e->manual_blink_on = !e->manual_blink_on;
    e->next_blink_ms = now + e->settings.flash_ms;
    apply_bdc_mask(e, e->manual_blink_on ? e->manual_mask : 0);
    manual_flm_apply(e, e->manual_blink_on && e->manual_high, now);
  }
  if (e->running != MS_PAT_MANUAL && (int32_t)(now - e->next_step_ms) >= 0) {
    size_t count; const step *steps = steps_for(e->running, &count);
    e->step_idx = (e->step_idx + 1) % count;
    apply_step(e, &steps[e->step_idx], now);
    e->next_step_ms = now + step_ms(e, &steps[e->step_idx]);
  }
}

ms_gate ms_manual_toggle(ms_engine *e, ms_group grp, int on, uint32_t now) {
  ms_gate g = ms_gate_check(e);
  e->last_gate = g;
  /* Turning a manual group OFF while manual is running is the safe
   * direction and is never blocked (like STOP). Turning ON needs
   * only the signed diag channel - no moving-car gate. */
  if (g != MS_GATE_OK && (on || e->running != MS_PAT_MANUAL)) return g;
  if (e->running != MS_PAT_MANUAL) {
    g = ms_start(e, MS_PAT_MANUAL, now); if (g != MS_GATE_OK) return g;
  }
  /* Any toggle restarts the blink phase lit, so the selection the
   * user just made is what shows (steady on: held until toggled). */
  e->manual_blink_on = 1;
  e->next_blink_ms = now + e->settings.flash_ms;
  if (grp == MS_GRP_HIGH) {
    e->manual_high = on;
    manual_flm_apply(e, on, now);
    apply_bdc_mask(e, e->manual_mask);
  } else {
    static const unsigned masks[4] = {MS_MASK_FL, MS_MASK_FR, MS_MASK_RL, MS_MASK_RR};
    if (on) e->manual_mask |= masks[grp]; else e->manual_mask &= ~masks[grp];
    apply_bdc_mask(e, e->manual_mask);
    if (e->manual_high) manual_flm_apply(e, 1, now);
  }
  return MS_GATE_OK;
}

void ms_stop(ms_engine *e, uint32_t now) {
  uint8_t f[28]; int i;
  (void)now; /* STOP ignores pacing and gates: hand-back is always allowed */
  if (e->d542_active) { xfer(e, MS_BDC, f, ms_frame_d542_high(10, f)); e->d542_active = 0; }
  /* Hand back ALL outputs whenever we ever opened the BDC
   * session, not only held_mask bits: a held-on frame whose reply
   * was lost (timeout/NRC) can leave an output lit that held_mask
   * never recorded. Returning control of an output we do not hold
   * is harmless (the stand-still probe relies on it). No session
   * and nothing held = no frames, so exit before any start is
   * silent. Outputs whose hand-back totally failed stay in
   * held_mask with the session open, so pressing STOP again
   * retries them instead of claiming everything is back. */
  if ((e->session_mask & 1u) || e->held_mask)
    e->held_mask = handback_all(e);
  for (i = 0; i < 2; i++) {
    static const uint8_t close_f[2] = {0x10, 0x01};
    e->flm_pending_valid[i] = 0;
    /* Stop the routine whenever the session was opened, even if the
     * start frame's reply was lost and flm_started never set. A
     * failed stop/close keeps the started/session bits so a later
     * STOP retries; only success clears them. */
    if (e->flm_started[i] || (e->session_mask & (1u << (i + 1)))) {
      if (xfer(e, i ? MS_FLM_R : MS_FLM_L, f, ms_frame_flm_stop(f)) == 0) {
        e->flm_started[i] = 0; e->flm_mode[i] = MS_FLM_OFF;
        if ((e->session_mask & (1u << (i + 1))) &&
            xfer(e, i ? MS_FLM_R : MS_FLM_L, close_f, 2) == 0)
          e->session_mask &= ~(1u << (i + 1));
      } else {
        e->flm_started[i] = 1;
      }
    }
  }
  if ((e->session_mask & 1u) && !e->held_mask) {
    static const uint8_t close_f[2] = {0x10, 0x01};
    /* After hand-backs: BDC reclaims outputs. A failed close keeps
     * the session bit so a later STOP retries it. */
    if (xfer(e, MS_BDC, close_f, 2) == 0)
      e->session_mask &= ~1u;
  }
  e->running = MS_PAT_NONE; e->manual_mask = 0; e->manual_high = 0;
  e->manual_blink_on = 1;
}

void ms_stop_failsafe(ms_engine *e, uint32_t now) {
  uint8_t f[28]; int i;
  (void)now; /* ungated: no pacing or session check */
  if (e->d542_active) { xfer(e, MS_BDC, f, ms_frame_d542_high(10, f)); e->d542_active = 0; }
  /* 0x40: ReturnControl every BDC output, held or not. Failed
   * hand-backs stay in held_mask/session_mask for a STOP retry. */
  e->held_mask = handback_all(e);
  e->session_mask = e->held_mask ? 1u : 0;
  /* 0x43/0x44: stop the FLM routine, then default session. */
  for (i = 0; i < 2; i++) {
    static const uint8_t close_f[2] = {0x10, 0x01};
    e->flm_pending_valid[i] = 0;
    if (xfer(e, i ? MS_FLM_R : MS_FLM_L, f, ms_frame_flm_stop(f)) == 0) {
      e->flm_started[i] = 0; e->flm_mode[i] = MS_FLM_OFF;
      if (xfer(e, i ? MS_FLM_R : MS_FLM_L, close_f, 2) != 0)
        e->session_mask |= 1u << (i + 1);
    } else {
      e->flm_started[i] = 1;
      e->session_mask |= 1u << (i + 1);
    }
  }
  if (!e->held_mask) {
    static const uint8_t close_f[2] = {0x10, 0x01};
    if (xfer(e, MS_BDC, close_f, 2) != 0)
      e->session_mask |= 1u;
  }
  e->running = MS_PAT_NONE; e->manual_mask = 0; e->manual_high = 0;
  e->manual_blink_on = 1;
}
