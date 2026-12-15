/* MStrobe native (NBTFoundry SDK) - the reference F90 pre-LCI.
 * Pure C99 engine. Production transport = nbt::app::Diag in the native
 * QNX program (src/main.cpp): 2F/31/2E via Diag::request under the
 * signed parked-only policy 40:read+control,43:read+control,
 * 44:read+control (bridge 1.20 control, no `drive` verb; read class
 * is for TesterPresent 3E 00 keepalive - bridge diag-bridge.md:
 * control allows 10 01/03 + 2E/2F/31, read allows 3E 00). policy_signed means that signed diag
 * channel was granted (Diag::init()); there is no dev/HMAC policy
 * signer. Host tests use a mock recording exact UDS frames.
 * Nothing here installs or talks to a car by itself.
 *
 * Car-proven facts baked in (2026-12-14):
 *  BDC 0x40 held outputs, boolean value 0x01: front indicator 0x0D/0x0E,
 *  mirror repeater 0x10/0x11, rear indicator 0x20/0x21 (DID 0x4501, 2F).
 *  Headlight timed function DID 0xD542: 2E D5 42 00 05 <ticks=ms/10>.
 *  FLM01 0x43/0x44 symmetric, routine 0x3000, 12 channels (CHn = pair n-1):
 *  DRL/ring CH1+CH10, low CH2+CH3+CH9, high CH5+CH7, cornering CH6,
 *  side marker CH4, CH8/CH11/CH12 nothing, NO front-indicator channel.
 *  FLM frames paced >=250 ms per side. Headlight channels default
 *  100% (editable in Options, persisted by the app shell).
 *  Manual indicators steady by default (editable: steady off blinks
 *  the manual selection at the flash rate).
 *  No geofence restrictions. Parked gates only (internal safety
 *  gate + hand-back; no park-warning banner in the UI). Legality of
 *  any pattern is the user's responsibility (see README).
 */
#ifndef MSTROBE_H
#define MSTROBE_H
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MS_BDC 0x40
#define MS_FLM_L 0x43
#define MS_FLM_R 0x44
#define MS_FLM_PACING_MS 250
#define MS_WITNESS_FRESH_MS 2000
#define MS_KEEPALIVE_MS 1500
#define MS_HEADLIGHT_PWM 100

/* Transport: send one UDS request, wait for final response (SDK layer owns
 * NRC 0x78 response-pending extension; do not resend on 0x78).
 * Return 0 = positive response in resp, >0 = NRC code, -1 = timeout/no answer. */
typedef int (*ms_transport_fn)(void *ctx, uint8_t target, const uint8_t *uds,
                               size_t len, uint8_t *resp, size_t *resp_len);

typedef struct {
  int16_t speed_kmh_x10; /* 0 required */
  int gear_park;         /* 1 required */
  int brake_on;          /* displayed in UI, not gated (witness may lack it) */
  uint32_t at_ms;        /* witness timestamp, must be fresh */
  int valid;
} ms_witness;

typedef enum {
  MS_GATE_OK = 0, MS_GATE_UNSIGNED_POLICY, MS_GATE_NO_WITNESS,
  MS_GATE_STALE_WITNESS, MS_GATE_MOVING, MS_GATE_NOT_PARK
} ms_gate;

typedef enum { MS_PAT_NONE = 0, MS_PAT_WIGWAG, MS_PAT_POLICE, MS_PAT_COVERT,
               MS_PAT_MANUAL } ms_pattern;

/* BDC output bits, in hand-back order. */
enum { MS_OUT_FI_L = 0, MS_OUT_FI_R, MS_OUT_MIR_L, MS_OUT_MIR_R,
       MS_OUT_RI_L, MS_OUT_RI_R, MS_OUT_COUNT };
extern const uint8_t ms_bdc_outputs[MS_OUT_COUNT]; /* 0D 0E 10 11 20 21 */
#define MS_MASK_FL ((1u << MS_OUT_FI_L) | (1u << MS_OUT_MIR_L))
#define MS_MASK_FR ((1u << MS_OUT_FI_R) | (1u << MS_OUT_MIR_R))
#define MS_MASK_RL (1u << MS_OUT_RI_L)
#define MS_MASK_RR (1u << MS_OUT_RI_R)
#define MS_MASK_ALL_IND (MS_MASK_FL | MS_MASK_FR | MS_MASK_RL | MS_MASK_RR)

typedef enum { MS_GRP_FL = 0, MS_GRP_FR, MS_GRP_RL, MS_GRP_RR,
               MS_GRP_HIGH } ms_group;

typedef enum { MS_FLM_OFF = 0, MS_FLM_HIGH, MS_FLM_COVERT } ms_flm_mode;

/* Editable settings (Options menu; persisted by the app shell in
 * data_dir, applied live by ms_set_settings). Defaults are exactly
 * the original behaviour: Wigwag default, 250 ms flash step (the
 * FLM pacing floor; Police/Covert step times scale from it),
 * headlights 100%, manual steady on. */
#define MS_FLASH_MIN_MS 250
#define MS_FLASH_MAX_MS 1000
#define MS_HEADLIGHT_MIN_PCT 10
typedef struct {
  int default_mode;      /* ms_pattern MS_PAT_WIGWAG..MS_PAT_MANUAL */
  uint16_t flash_ms;     /* 250..1000 */
  uint8_t headlight_pct; /* 10..100, FLM channels (D542 has no %) */
  int manual_steady;     /* 1 steady (default), 0 blink selection */
} ms_settings;
ms_settings ms_settings_default(void);
ms_settings ms_settings_clamped(ms_settings s);

typedef struct {
  ms_transport_fn send;
  void *ctx;
  int policy_signed; /* signed diag channel granted (Diag::init()) */
  ms_witness witness;
  ms_pattern running;
  unsigned held_mask;        /* BDC outputs currently held by us */
  unsigned session_mask;     /* bit0 BDC, bit1 FLM_L, bit2 FLM_R */
  ms_flm_mode flm_mode[2];
  ms_flm_mode flm_pending[2]; /* deferred by pacing, -1 = none (int) */
  int flm_pending_valid[2];
  int flm_started[2];
  uint32_t flm_last_ms[2];
  int d542_active;
  unsigned manual_mask;
  int manual_high;
  ms_settings settings;
  int manual_blink_on;       /* manual_steady off: current phase */
  uint32_t next_blink_ms;
  size_t step_idx;
  uint32_t next_step_ms;
  uint32_t last_keepalive_ms;
  int last_nrc;
  ms_gate last_gate;
} ms_engine;

/* Exact frame builders (return length). */
size_t ms_frame_bdc_held(uint8_t out, int on, uint8_t *buf);      /* 2F450103<out><01|00> */
size_t ms_frame_bdc_handback(uint8_t out, int long_form, uint8_t *buf); /* 2F450100<out>[00] */
size_t ms_frame_d542_high(uint16_t ms, uint8_t *buf);              /* 2ED5420005<ticks> */
size_t ms_frame_flm(ms_flm_mode mode, uint8_t *buf);               /* 31013000 + 12*(32<pwm>), 100% */
size_t ms_frame_flm_pwm(ms_flm_mode mode, int pct, uint8_t *buf);  /* same, pct 0..100 */
size_t ms_frame_flm_stop(uint8_t *buf);                            /* 31023000 */

void ms_init(ms_engine *e, ms_transport_fn send, void *ctx, int policy_signed);
/* Apply settings live (clamped): flash rate from the next step,
 * headlight % re-sent to any lit FLM side (pacing respected),
 * manual steady/blink re-applied at once. Never starts anything. */
void ms_set_settings(ms_engine *e, ms_settings s, uint32_t now_ms);
void ms_set_witness(ms_engine *e, ms_witness w);
ms_gate ms_gate_check(const ms_engine *e, uint32_t now_ms);
/* Start pattern (MANUAL = steady toggles). Switching stops the old pattern
 * first (full hand-back). Returns gate result; on failure sends nothing. */
ms_gate ms_start(ms_engine *e, ms_pattern p, uint32_t now_ms);
/* Advance pattern, pacing deferrals, keepalive; auto-STOP if gate is lost. */
void ms_tick(ms_engine *e, uint32_t now_ms);
/* Manual steady toggle; gate-checked for ON / starting manual.
 * OFF while manual runs is ungated (safe direction, like STOP). */
ms_gate ms_manual_toggle(ms_engine *e, ms_group g, int on, uint32_t now_ms);
/* STOP: always allowed, even with gate lost / unsigned. Ends D542, hands
 * back all six BDC outputs per-output whenever the BDC session was
 * opened (covers a held-on frame whose reply was lost), stops FLM
 * routines (31 02 30 00) on every opened FLM session and closes
 * every opened session with 10 01. */
void ms_stop(ms_engine *e, uint32_t now_ms);
/* Fail-safe STOP for pause/stopping, exit and watchdog/witness
 * timeout: ungated like ms_stop, but attempts hand-back on all
 * three ECUs whether or not session_mask/held_mask still remember
 * them (state lost to a timeout or desync must not strand outputs):
 * BDC 0x40 ReturnControl (2F 45 01 00 <out>) for all six outputs,
 * FLM 0x43/0x44 routine stop (31 02 30 00), then default session
 * (10 01) on 43/44/40. A manager kNotParked refusal is the
 * manager's call; the app always attempts. Caller skips it only
 * when no diag channel was ever granted / nothing was ever run. */
void ms_stop_failsafe(ms_engine *e, uint32_t now_ms);
const char *ms_gate_str(ms_gate g);
#ifdef __cplusplus
}  /* extern "C" */
#endif
#endif
