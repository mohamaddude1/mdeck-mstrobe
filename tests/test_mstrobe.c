#include "../src/mstrobe.h"
#include <stdio.h>
#include <string.h>
#include <assert.h>

static char logbuf[65536]; static size_t loglen;
static int script_nrc_at = -1, script_nrc = 0, call_count;
static int mock(void *ctx, uint8_t t, const uint8_t *u, size_t n,
                uint8_t *r, size_t *rl) {
  size_t i; (void)ctx;
  loglen += (size_t)snprintf(logbuf+loglen, sizeof logbuf-loglen, "%02X:", t);
  for (i=0;i<n;i++) loglen += (size_t)snprintf(logbuf+loglen, sizeof logbuf-loglen, "%02X", u[i]);
  loglen += (size_t)snprintf(logbuf+loglen, sizeof logbuf-loglen, "\n");
  if (call_count++ == script_nrc_at) return script_nrc;
  r[0]=(uint8_t)(u[0]+0x40); *rl=1; return 0;
}
static void reset(void){loglen=0;logbuf[0]=0;call_count=0;script_nrc_at=-1;}
static void expect(const char *want){
  if (strcmp(logbuf,want)){printf("FAIL\n--- got ---\n%s--- want ---\n%s",logbuf,want);assert(0);}
}
static ms_engine eng(int signed_){
  ms_engine e; ms_witness w={0,1,1,1000,1};
  ms_init(&e,mock,NULL,signed_); ms_set_witness(&e,w); return e;
}
static void wit(ms_engine*e,uint32_t now){ms_witness w={0,1,1,now,1};ms_set_witness(e,w);}

int main(void){
  uint8_t f[28]; char hex[128]; size_t i,n;
  /* 1 exact frame builders */
  n=ms_frame_bdc_held(0x0D,1,f); assert(n==6&&!memcmp(f,"\x2F\x45\x01\x03\x0D\x01",6));
  n=ms_frame_bdc_handback(0x21,0,f); assert(n==5&&!memcmp(f,"\x2F\x45\x01\x00\x21",5));
  n=ms_frame_d542_high(250,f); assert(n==7&&!memcmp(f,"\x2E\xD5\x42\x00\x05\x00\x19",7));
  n=ms_frame_d542_high(120,f); assert(!memcmp(f,"\x2E\xD5\x42\x00\x05\x00\x0C",7));
  n=ms_frame_flm(MS_FLM_HIGH,f); assert(n==28);
  for(i=0;i<n;i++) snprintf(hex+i*2,3,"%02X",f[i]);
  assert(!strcmp(hex,"31013000320032003200320032643200326432003200320032003200"));
  n=ms_frame_flm(MS_FLM_COVERT,f);
  for(i=0;i<n;i++) snprintf(hex+i*2,3,"%02X",f[i]);
  assert(!strcmp(hex,"31013000326432003200326432003200320032003200326432003200")); /* CH1,4,10=100 */

  /* 2 gates: moving / not park / stale / unsigned -> zero frames */
  { ms_engine e=eng(1); ms_witness w={50,1,1,1000,1}; ms_set_witness(&e,w); reset();
    assert(ms_start(&e,MS_PAT_WIGWAG,1000)==MS_GATE_MOVING); expect(""); }
  { ms_engine e=eng(1); ms_witness w={0,0,1,1000,1}; ms_set_witness(&e,w); reset();
    assert(ms_start(&e,MS_PAT_POLICE,1000)==MS_GATE_NOT_PARK); expect(""); }
  { ms_engine e=eng(1); reset();
    assert(ms_start(&e,MS_PAT_COVERT,1000+2001)==MS_GATE_STALE_WITNESS); expect(""); }
  { ms_engine e=eng(0); reset();
    assert(ms_start(&e,MS_PAT_WIGWAG,1000)==MS_GATE_UNSIGNED_POLICY); expect(""); }
  /* 2b manual OFF while manual runs is ungated (safe direction);
   * manual ON gate-lost still sends zero frames. */
  { ms_engine e=eng(1); reset();
    assert(ms_manual_toggle(&e,MS_GRP_FL,1,1000)==MS_GATE_OK);
    { ms_witness w={30,0,0,1100,1}; ms_set_witness(&e,w); } reset();
    assert(ms_manual_toggle(&e,MS_GRP_FR,1,1100)==MS_GATE_MOVING);
    expect("");
    assert(ms_manual_toggle(&e,MS_GRP_FL,0,1100)==MS_GATE_OK);
    expect("40:2F4501000D\n40:2F45010010\n"); assert(e.manual_mask==0);
    ms_stop(&e,1200); }

  /* 3 wigwag exact sequence, FLM pacing 250 */
  { ms_engine e=eng(1); reset();
    assert(ms_start(&e,MS_PAT_WIGWAG,1000)==MS_GATE_OK);
    wit(&e,1250); ms_tick(&e,1250);
    wit(&e,1500); ms_stop(&e,1500);
    expect(
     "40:1003\n" "40:2F4501030D01\n" "40:2F4501031001\n" "40:2F4501032001\n"
     "43:1003\n" "43:31013000320032003200320032643200326432003200320032003200\n"
     "44:1003\n" "44:31013000320032003200320032003200320032003200320032003200\n"
     "40:2F4501000D\n" "40:2F45010010\n" "40:2F45010020\n"
     "40:2F4501030E01\n" "40:2F4501031101\n" "40:2F4501032101\n"
     "43:31013000320032003200320032003200320032003200320032003200\n"
     "44:31013000320032003200320032643200326432003200320032003200\n"
     /* STOP hands back all six outputs (held-mask desync cover) */
     "40:2F4501000D\n" "40:2F4501000E\n" "40:2F45010010\n"
     "40:2F45010011\n" "40:2F45010020\n" "40:2F45010021\n"
     "43:31023000\n" "43:1001\n" "44:31023000\n" "44:1001\n" "40:1001\n");
    assert(e.session_mask==0); }

  /* 4 police: D542 ticks=12, all indicators, end ticks=1 */
  { ms_engine e=eng(1); reset(); ms_start(&e,MS_PAT_POLICE,1000);
    wit(&e,1120); ms_tick(&e,1120);
    expect(
     "40:1003\n"
     "40:2F4501030D01\n" "40:2F4501030E01\n" "40:2F4501031001\n"
     "40:2F4501031101\n" "40:2F4501032001\n" "40:2F4501032101\n"
     "40:2ED5420005000C\n"
     "40:2F4501000D\n" "40:2F4501000E\n" "40:2F45010010\n"
     "40:2F45010011\n" "40:2F45010020\n" "40:2F45010021\n"
     "40:2ED54200050001\n");
    ms_stop(&e,1200); }

  /* 5 covert: FLM only, no BDC lamp frames */
  { ms_engine e=eng(1); reset(); ms_start(&e,MS_PAT_COVERT,1000);
    assert(!strstr(logbuf,"2F45")); assert(strstr(logbuf,"43:310130003264"));
    assert(strstr(logbuf,"44:310130003264")); ms_stop(&e,1100); }

  /* 6 manual steady: held, no blink frames over 5 s (keepalive only) */
  { ms_engine e=eng(1); reset();
    assert(ms_manual_toggle(&e,MS_GRP_FL,1,1000)==MS_GATE_OK);
    reset(); wit(&e,3000); ms_tick(&e,3000); wit(&e,6000); ms_tick(&e,6000);
    assert(!strstr(logbuf,"2F45")); assert(strstr(logbuf,"40:3E00")); assert(!strstr(logbuf,"3E80"));
    reset(); wit(&e,6100); ms_manual_toggle(&e,MS_GRP_FL,0,6100);
    expect("40:2F4501000D\n40:2F45010010\n");
    /* manual high = FLM both sides 100% */
    reset(); wit(&e,6200); ms_manual_toggle(&e,MS_GRP_HIGH,1,6200);
    assert(strstr(logbuf,"43:1003")); assert(strstr(logbuf,"44:1003"));
    assert(strstr(logbuf,"3264")); ms_stop(&e,6300); }

  /* 7 movement mid-run auto-STOP hands back; STOP works gate-lost */
  { ms_engine e=eng(1); ms_start(&e,MS_PAT_WIGWAG,1000); reset();
    { ms_witness w={30,0,0,1100,1}; ms_set_witness(&e,w); }
    ms_tick(&e,1100);
    assert(e.running==MS_PAT_NONE); assert(e.held_mask==0);
    assert(strstr(logbuf,"40:2F4501000D")); assert(strstr(logbuf,"43:31023000")); assert(strstr(logbuf,"43:1001"));
    assert(strstr(logbuf,"40:1001")); assert(e.session_mask==0); }

  /* 8 hand-back NRC 0x13 -> long form; busy 0x21 -> retry same form */
  { ms_engine e=eng(1); ms_manual_toggle(&e,MS_GRP_RL,1,1000); reset();
    script_nrc_at=0; script_nrc=0x13; ms_stop(&e,1100);
    expect("40:2F4501000D\n40:2F4501000D00\n40:2F4501000E\n"
           "40:2F45010010\n40:2F45010011\n40:2F45010020\n"
           "40:2F45010021\n40:1001\n"); }
  { ms_engine e=eng(1); ms_manual_toggle(&e,MS_GRP_RR,1,1000); reset();
    script_nrc_at=0; script_nrc=0x21; ms_stop(&e,1100);
    expect("40:2F4501000D\n40:2F4501000D\n40:2F4501000E\n"
           "40:2F45010010\n40:2F45010011\n40:2F45010020\n"
           "40:2F45010021\n40:1001\n"); }

  /* 9 FLM pacing deferral: off at +100 sent at +250, coalesced */
  { ms_engine e=eng(1); wit(&e,1000); ms_manual_toggle(&e,MS_GRP_HIGH,1,1000);
    reset(); wit(&e,1100); ms_manual_toggle(&e,MS_GRP_HIGH,0,1100);
    expect(""); wit(&e,1249); ms_tick(&e,1249); expect("");
    wit(&e,1250); ms_tick(&e,1250);
    assert(strstr(logbuf,"43:310130003200")); assert(strstr(logbuf,"44:310130003200"));
    ms_stop(&e,1300); }

  /* 10 settings: defaults, clamp, headlight % frame */
  { ms_settings d=ms_settings_default();
    assert(d.default_mode==MS_PAT_WIGWAG&&d.flash_ms==250&&
           d.headlight_pct==100&&d.manual_steady==1);
    n=ms_frame_flm_pwm(MS_FLM_HIGH,60,f);
    for(i=0;i<n;i++) snprintf(hex+i*2,3,"%02X",f[i]);
    assert(!strcmp(hex,"310130003200320032003200323C3200323C32003200320032003200")); }

  /* 11 flash rate: wigwag step 500 ms, headlights 60% in FLM frame */
  { ms_engine e=eng(1); ms_settings s=ms_settings_default();
    s.flash_ms=500; s.headlight_pct=60;
    wit(&e,1000); ms_set_settings(&e,s,1000); reset();
    assert(ms_start(&e,MS_PAT_WIGWAG,1000)==MS_GATE_OK);
    assert(strstr(logbuf,"43:310130003200320032003200323C"));
    reset(); wit(&e,1250); ms_tick(&e,1250); expect(""); /* not yet */
    wit(&e,1500); ms_tick(&e,1500);
    assert(strstr(logbuf,"40:2F4501030E01")); /* right side at +500 */
    ms_stop(&e,1600); }

  /* 12 police scales: flash 500 -> on-step 240 ms, D542 ticks=24 */
  { ms_engine e=eng(1); ms_settings s=ms_settings_default();
    s.flash_ms=500; wit(&e,1000); ms_set_settings(&e,s,1000); reset();
    ms_start(&e,MS_PAT_POLICE,1000);
    assert(strstr(logbuf,"40:2ED54200050018")); /* 24 ticks */
    reset(); wit(&e,1120); ms_tick(&e,1120); expect("");
    wit(&e,1240); ms_tick(&e,1240);
    assert(strstr(logbuf,"40:2ED54200050001")); /* ended at +240 */
    ms_stop(&e,1300); }

  /* 13 manual steady off: selection blinks, STOP hands back all */
  { ms_engine e=eng(1); ms_settings s=ms_settings_default();
    s.manual_steady=0; wit(&e,1000); ms_set_settings(&e,s,1000);
    assert(ms_manual_toggle(&e,MS_GRP_FL,1,1000)==MS_GATE_OK);
    assert(e.held_mask==MS_MASK_FL);
    reset(); wit(&e,1250); ms_tick(&e,1250); /* off phase: handed back */
    expect("40:2F4501000D\n40:2F45010010\n");
    assert(e.held_mask==0);
    reset(); wit(&e,1500); ms_tick(&e,1500); /* on phase again */
    expect("40:2F4501030D01\n40:2F4501031001\n");
    reset(); ms_stop(&e,1600);
    assert(strstr(logbuf,"40:2F4501000D")); assert(e.held_mask==0);
    assert(e.session_mask==0); }

  /* 14 live headlight %: manual high re-sent at 60%, pacing kept */
  { ms_engine e=eng(1); ms_settings s=ms_settings_default();
    assert(ms_manual_toggle(&e,MS_GRP_HIGH,1,1000)==MS_GATE_OK);
    s.headlight_pct=60; reset(); wit(&e,2000);
    ms_set_settings(&e,s,2000);
    assert(strstr(logbuf,"43:310130003200320032003200323C"));
    assert(strstr(logbuf,"44:310130003200320032003200323C"));
    /* steady back on after blink-off re-lights the selection */
    s.manual_steady=0; wit(&e,3000); ms_set_settings(&e,s,3000);
    ms_manual_toggle(&e,MS_GRP_RL,1,3000);
    wit(&e,3250); ms_tick(&e,3250); assert(!(e.held_mask&MS_MASK_RL));
    s.manual_steady=1; reset(); wit(&e,3300);
    ms_set_settings(&e,s,3300);
    assert(e.held_mask&MS_MASK_RL);
    ms_stop(&e,3400); }

  /* 15 settings never start outputs / never bypass the gate */
  { ms_engine e=eng(1); ms_settings s=ms_settings_default();
    s.headlight_pct=50; reset(); ms_set_settings(&e,s,1000); expect("");
    ms_start(&e,MS_PAT_WIGWAG,1000); reset();
    { ms_witness w={30,0,0,1100,1}; ms_set_witness(&e,w); }
    ms_set_settings(&e,s,1100); expect(""); /* gate lost: store only */
    ms_tick(&e,1100); /* auto-STOP hands back */
    assert(e.running==MS_PAT_NONE); assert(e.held_mask==0); }

  /* 16 STOP desync cover: held_mask/flm_started lost (reply lost on
   * the start frame) still hands everything back; STOP before any
   * session sends nothing (silent exit). */
  { ms_engine e=eng(1); reset(); ms_stop(&e,1000); expect(""); }
  { ms_engine e=eng(1); ms_manual_toggle(&e,MS_GRP_FL,1,1000);
    e.held_mask=0; /* simulate lost held-on replies */
    reset(); ms_stop(&e,1100);
    assert(strstr(logbuf,"40:2F4501000D"));
    assert(strstr(logbuf,"40:2F45010010"));
    assert(strstr(logbuf,"40:2F45010021"));
    assert(strstr(logbuf,"40:1001")); assert(e.session_mask==0); }
  { ms_engine e=eng(1); ms_manual_toggle(&e,MS_GRP_HIGH,1,1000);
    e.flm_started[0]=0; e.flm_started[1]=0;
    reset(); ms_stop(&e,1100);
    assert(strstr(logbuf,"43:31023000")); assert(strstr(logbuf,"44:31023000"));
    assert(strstr(logbuf,"43:1001")); assert(strstr(logbuf,"44:1001"));
    assert(e.session_mask==0); }

  /* 17 fail-safe STOP: ungated hand-back to 40/43/44 even with
   * session/held state lost and gate lost (pause/exit/timeout). */
  { ms_engine e=eng(1); reset(); ms_stop_failsafe(&e,1000);
    assert(strstr(logbuf,"40:2F4501000D"));
    assert(strstr(logbuf,"40:2F45010021"));
    assert(strstr(logbuf,"43:31023000")); assert(strstr(logbuf,"44:31023000"));
    assert(strstr(logbuf,"43:1001")); assert(strstr(logbuf,"44:1001"));
    assert(strstr(logbuf,"40:1001"));
    assert(e.running==MS_PAT_NONE && e.session_mask==0 && e.held_mask==0); }
  { ms_engine e=eng(0); /* unsigned policy: STOP still attempts */
    { ms_witness w={30,0,0,1000,1}; ms_set_witness(&e,w); }
    reset(); ms_stop_failsafe(&e,1000);
    assert(strstr(logbuf,"40:2F4501000D"));
    assert(strstr(logbuf,"43:31023000")); }

  printf("mstrobe: all tests pass\n");
  return 0;
}
