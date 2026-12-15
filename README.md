# MDeck MStrobe v0.4.0 (native SDK)

Exterior light patterns (wigwag, police, covert, manual) for the
reference car, a 2019 BMW F90 M5 pre-LCI (NBTevo_W20204I, 1440x540),
driven natively over the NBTFoundry SDK diagnostic bridge: FLM01
headlamp modules (0x43/0x44) for high beam / DRL, BDC (0x40) held
outputs for indicators. App id `mdeck-mstrobe`, bridge 1.20, signed
diag policy `40:read+control,43:read+control,44:read+control`
(parked-only, no `drive` verb).

> **Warning - read before installing.** This app controls exterior
> lights, including flashing patterns that imitate emergency-vehicle
> lighting. Use it only where that is legal: off public roads, at
> shows, or on private property, and only while parked. **Legality is
> entirely the user's responsibility**; flashing-light laws vary by
> jurisdiction and penalties can be severe. The authors provide this
> software under MPL-2.0 with no warranty and accept no liability for
> its use. If in doubt, do not install it.
>
> **Car proof is pending.** This native build has passed host tests,
> simulator renders (mock car) and a QNX ARM build only. It has **not**
> yet been proven end-to-end in a car through the signed bridge:
> bridge pass-through of `10 03`/`31` to the FLMs, STOP hand-back
> while moving, and fault-code fallout are all still to verify parked
> (see `PREFLIGHT.md`). The underlying BDC/FLM01 output map was
> captured on the reference F90; **the FLM01 channel map and gear
> encoding are F90-specific and may not fit other cars** - on a
> different car the patterns could light the wrong channels or not
> start at all. Verify on your own car, parked, one output at a time,
> before trusting any pattern.

## Safety case

Exterior light control is the highest-risk capability in this app, so
the design is fail-closed at every layer:

- **Parked-only signed policy.** The package requests
  `40:read+control,43:read+control,44:read+control` with **no
  `drive` verb**: the Manager forwards control frames only when the
  car is known to stand still. The `read` class exists only for the
  TesterPresent `3E 00` keepalive. Nothing in the app can widen this;
  it is fixed in `release/package.args` and asserted by
  `tools/check_policy.py` in `make test`.
- **Fresh speed-0 + Park gate before any output.** Starting a pattern
  requires fresh (<=2 s) iDrive `driving.speedActual` exactly 0
  (missing/stale/sentinel/>0 all fail closed) and `driving.gear` in
  Park (numeric 3 on the reference F90, or explicit Park text), plus
  the Manager's own parked enforcement on every control frame
  (control without `drive` is refused `kNotParked` unless the
  Manager reads speed 0). A harmless hand-back probe still runs
  before start, but a probe timeout/no-route/busy no longer vetoes
  fresh Park + 0 (the v0.3.9 car bug: Ready on screen, every start
  blocked in Park at speed 0); an explicit `kNotParked` verdict and
  probe refused/malformed/no-channel still veto. A blocked start
  sends **zero output frames** - only the hand-back probe may have
  been sent - and shows the exact gate reason (raw gear/speed +
  probe status) on screen and in the log. There is deliberately no
  park-warning banner in the UI; this README warning is the
  user-facing notice.
- **Auto-STOP on witness loss.** While running, the witness is
  re-probed every 1 s; movement, a `kNotParked` verdict, stale
  speed/gear, or a transport timeout stops the pattern and hands
  every output back.
- **STOP is never gated.** STOP is visible on every screen and its
  hand-back frames ignore the parked gate and FLM pacing: it ends
  the D542 timed function (ticks=1), returns all six BDC outputs
  per-output (ReturnControl, busy-retried, held-off last resort),
  stops FLM routines (`31 02 30 00`) and closes sessions (`10 01`).
- **Exit, pause and watchdog hand back too.** Every exit route
  (Exit tile, BACK on home, MENU, long BACK), pause/stopping
  (SIGTERM / iDrive retake) and a UI-watchdog timeout (>3 s main
  loop silent while running) run the same ungated failsafe
  hand-back on 0x40/0x43/0x44, even if session state has desynced.
  Residual risk, stated plainly: if the Manager also refuses
  hand-back frames while moving, the ECUs' own IO-control timeout
  reclaim is the backstop - verify hand-back parked before patterns.
- **FLM pacing.** FLM01 routine frames are paced >=250 ms per side
  (deferred and coalesced), so patterns cannot flood the headlamp
  modules; the flash-rate setting floor is the same 250 ms.
- **Manual means steady.** Manual toggles are steady on/off by
  default (blinking only if the user turns "Manual steady" off), and
  patterns never auto-start: opening the app lights nothing.
  Turning a manual group **off** while manual is running is never
  gate-blocked (the safe direction, like STOP); turning on, or
  toggling when manual is not running, stays fully gated.

**Native QNX program, not module/guest** - SDK Diag (`nbt::app::Diag`)
is native-only; `init()` fails in modules/guests. UI is the SDK LVGL
kit (`nbt::ui` Pages/Window) with a Custom card canvas (`src/ui.hpp`):
charcoal #0D1015, off-white/slate type, blue #0066B1, amber #FF5500,
crimson #E11D48, thin #262D37 bezels, plain-text MDECK header with an
original two-tone underline mark, hero status card + large tiles,
plain-English labels. Items, focus order and touch slots are the
kit's; the canvas only draws and records touch rectangles.
Controller + touch. The C99 engine (`src/mstrobe.c`) keeps its exact
default frames (host tests assert the full UDS sequences) and takes
editable settings live.

## Options / settings / exit

OPTION button (or the home Options tile) opens Options; wheel
scrolls, push changes a value (cycles), tap left/right half of a
setting tile decreases/increases, tilt left/right adjusts,
BACK returns to the screen Options was opened from. Editable,
applied live, persisted at once to
`data_dir/mstrobe-settings.txt` (atomic tmp+rename, plain
key=value, defaults on missing/corrupt):

- **Default mode** (Wigwag default) — focused on open, `Default`
  pill on its tile; Manual default opens on the Manual screen.
  Never auto-starts lights.
- **Flash rate** 250-1000 ms in 50 ms steps (250 default = FLM
  pacing floor) — Wigwag step time; Police/Covert scale from it.
- **Headlights** 10-100% in 10% steps (100% default) — FLM high
  beam / DRL channels; the Police D542 timed function has no %.
- **Manual steady** On default — manual toggles stay on; Off
  blinks the manual selection at the flash rate.

Manager/phone live-settings mirror the same four keys
(`--bridge-optional status,live-settings` + four `--setting`
lines; Manager GUI allows ≤6 choices each, so live flash choices
are 250/400/550/700/850/1000 and headlights 10/30/50/70/90/100 —
OPTIONS keeps the full ranges). `lifecycle.tick()` reloads them;
an edit applies live, mirrors into OPTIONS + the data_dir file.
At startup only non-default Manager values overlay the file, so
OPTIONS edits are not erased by declared defaults. SDK settings
are read-only to the app: OPTIONS cannot write back to Manager.
`status` sends the 24-char Ready/pattern line via the same tick.

STOP is on every screen (home, manual, options) and never gated.
Push starts a pattern at once (no confirm dialog); pushing the
running pattern again stops it. The home bottom row is
STOP / Options / **Exit app**, all always visible. Exit (all
STOP + full hand-back first): the Exit app tile on home or in
Options, BACK on home, MENU, touch top-right, or long BACK.
Toasts ("Settings saved", "Diagnostics not available", ...) draw
in reserved space — the hero card on home, the status band on
Manual/Options — never over STOP/Back/Exit, and tiles never move
when one appears. Running shows an **ACTIVE** warning plus
"Auto-stops if the car moves". Not running, the hero shows Ready
only when the gate really passes; otherwise "Can't start" plus the
exact factual gate reason (raw gear/speed + probe status). There
is no park-warning banner. BACK in Manual/Options goes back one
screen (swipe right on touch is BACK too). Touch: tap or hold a
tile to choose it, drag vertically to scroll focus; touch
rectangles survive static-screen rebuilds (keyed to the drawn
model, stale-screen taps rejected). `touch` stays
`--bridge-optional` (SDK/manager docs): the manager grants the
channel the same from uses or optional, and required would only
refuse the start on a car without touch. Startup logs the touch
fd. Focus is part of the canvas
redraw key so wheel scrolling visibly moves the highlight.

## Patterns

- **Wigwag** — FLM01 high beam (CH5+CH7, headlights %) alternates
  L/R every flash-rate ms, front+mirror+rear indicators same side.
- **Police** — double-flash all indicators (120/120/120/420 ms) with
  D542 high-beam function `2E D5 42 00 05 00 0C` (ticks = ms/10),
  ended early with ticks=1.
- **Covert** — FLM DRL/ring (CH1+CH10) + side marker (CH4) at
  headlights %, slow (900/900 ms at default rate), no indicators.
- **Manual** — toggles: front L/R (indicator+mirror), rear L/R,
  high (FLM both sides, headlights %). Steady by default; steady
  Off blinks the selection at the flash rate.

Car facts baked in: BDC 0x40 held outputs boolean `01` (front
indicator 0x0D/0x0E, mirror 0x10/0x11, rear 0x20/0x21, DID 0x4501);
FLM01 0x43/0x44 symmetric 12 channels (DRL CH1+CH10, low CH2+CH3+CH9,
high CH5+CH7, cornering CH6, marker CH4, CH8/CH11/CH12 nothing, no
front-indicator channel); FLM frames paced ≥250 ms per side
(deferred + coalesced); headlights default 100% (editable); no
geofence restrictions (legality is the user's responsibility).

## Signed policy

`release/package.args` is complete (`--app mdeck-mstrobe/--compat
nbt_6.5_armv7/--bridge 1.20/--bridge-uses show,controller,diag,car-data/
--bridge-optional touch,status,live-settings/
--bridge-diag 40:read+control,43:read+control,44:read+control/
--bridge-cds driving.speedActual,driving.gear/--setting x4/
--icon/--name MDeck MStrobe/--text`): 3 rules / 47
chars (cap 12/160; read class exists for TesterPresent `3E 00`),
**parked-only — no `drive` verb, keep it that way**. Bridge 1.20
unified; `diag` + `car-data` are **required** caps (optional could
silently degrade to Ready-but-blocked, and the Manager host only
publishes the speed name its parked check reads when car-data is
granted); `touch` stays optional, never in uses. Icon is own artwork (`tools/make_icon.py`).
**No dev/HMAC signer**: the old `policy.json` / `app.json` / `.nbtapp`
source-zip package is deleted; signing is the Manager packager +
production key only, supplied by the signer at packaging time; no key is in this repo. `policy_signed` means
the signed diag channel was granted (`Diag::init()`).

## Transport + witness seams (implemented)

`src/main.cpp`: a worker thread owns the engine, `nbt::app::Diag` and
car-data, ticks ≥ every 50 ms, publishes UI snapshots. Engine frames
`10`/`2E`/`2F`/`31`/`3E` all go via `Diag::request` (500 ms timeout),
nothing absorbed: bridge policy `control` allows `10 01/03`+`2E/2F/31`
parked, `read` allows TesterPresent `3E 00` (engine keepalive every
1.5 s while running; `3E 80` is not bridge-listed and the Manager
host promises no tester-present of its own — preflight audit
2026-12-14, see `PREFLIGHT.md`). First parked car test proves the
bridge passes `10 03`+`31` to 0x43/0x44 (an ECU NRC is logged with
ECU/service/rc and shown, never hidden). Status mapping is pure and host-tested
(`src/transport_map.hpp`): `7F` answer = that NRC, timeout/no-route =
-1, busy = NRC 0x21 (hand-back retry), `kNotParked` kills the witness.

Parked witness (`src/witness.hpp`, host-tested gate matrix),
fail-closed and correctly accepting Park + 0:

1. **Gear Park fresh (≤2 s)** — iDrive car data `driving.gear`,
   1=N, 2=R, 3=P (captured encoding, `kCdsGearParkNumeric`), explicit
   `P`/`Park` also counts. Unknown/stale/not-Park blocks.
2. **Speed exactly 0 fresh (≤2 s)** — `driving.speedActual`;
   known-zero only (missing/stale/sentinel 65535/>0 fail closed).
3. **Manager parked enforcement** — control without `drive` is
   forwarded only when the Manager's own `driving.speedActual` read
   is 0; otherwise every control/session frame is refused
   `kNotParked`. An explicit `kNotParked` verdict vetoes start and
   auto-STOPs a running pattern (expires after 2 s; each start
   re-probes).

The harmless hand-back probe still runs before start (1500 ms
timeout, route/policy proof, gear/speed re-polled after it so a
slow probe cannot stale Park + 0), but a probe timeout/no-route/
busy no longer vetoes fresh Park + 0 — that was the v0.3.9 car
bug. Probe refused/malformed/no-channel still vetoes. The exact
gate reason (e.g. `gear-not-park gear=1 speed=0 probe=timeout`)
is shown on the hero/manual band and in the log; there is no
park-warning banner.

Gate failure sends **zero output frames** (only the hand-back probe
may have been sent). Witness loss/movement/timeout mid-run
auto-STOPs. STOP is never gated and ignores FLM pacing: ends D542
(ticks=1), hands back all six BDC outputs per-output (ReturnControl
`2F 45 01 00 <out>`; retry busy ×3, long form on NRC 12/13/31,
held-off last resort), stops FLM routines (`31 02 30 00`) and
closes sessions (`10 01` FLMs, then BDC). Pause/stopping
(SIGTERM/iDrive retake), exit and UI-watchdog timeout (>3 s main
loop silent while running) use `ms_stop_failsafe`: same ungated
hand-back attempted on 0x40/0x43/0x44 even if session/held state
desynced. Heartbeat is `lifecycle.tick()` each UI loop plus
`Lifecycle::Beat` around the blocking worker join on exit, so
hand-back is not killed as silent. Residual risk to prove parked: if the Manager also blocks
hand-back frames while moving (`kNotParked`), BDC IO-control timeout
reclaim is the backstop — verify hand-back on the first car test
before any pattern. Health check (`NBT_LAUNCH=check`) exits 0 with
no window and no diag. The car build never fakes diag or witness
(mock only in the sim renderer).

## Single- / twin-DME compatibility

MStrobe has **no DME dependency and no DME setting** - deliberately.
It never talks to an engine ECU (no 0x12/0x13 diag targets, no
twin-bank or powertrain logic): lighting is BDC (0x40) held outputs
plus FLM01 headlamp modules (0x43/0x44), and the parked gate reads
only iDrive car data (`driving.speedActual`, `driving.gear`). So it
behaves identically on single-DME and twin-DME cars; what decides
whether it works on a given car is the BDC/FLM01 hardware and
channel/output map (captured on the reference F90, may differ
elsewhere - see the warning above), not the engine or DME count.
There is nothing to configure for engine type.

## Build / test / simulator

```sh
make test            # exact-frame engine + settings tests (ASan+UBSan) +
                     # witness/transport + settings/nav + policy exactness
make sim             # LVGL screenshot renders -> screenshots/*.png (mock)
make qnx             # build/mdeck-mstrobe-qnx (QNX 6.5 ARMv7)
make check           # test + qnx + kdMain/static-init checks
make package-staging # unsigned payload set + SHA256SUMS (not installable)
make package MANAGER_DIR=<manager> APP_KEY=<signer key> SEQ=<coordinator>
                     # signed .nbt via manager packager; SEQ has no default
                     # (0.3.7 was sequence 20012; coordinator assigns the next)
```

SDK/toolchain defaults: `../sdk` (pinned in `release/sdk.ref`) and
`../nbt-toolchain`. Override either, e.g.
`make qnx NBT_SDK_DIR=/path/to/sdk NBT_TOOLCHAIN=/path/to/toolchain`.
The payload is `build/mdeck-mstrobe-qnx`. Each app builds the SDK
into its own `build/sdk`; `TMPDIR=build`.

Car-proven: **not yet** - host tests, sim renders (mock data) and a
QNX ARM binary only. First car steps, in order, parked: signed
install, gate blocked = zero output frames, one manual toggle, STOP
hand-back verified per output, then patterns (see `PREFLIGHT.md`).

## Licence

MPL-2.0 (see `LICENSE`). The icon is original artwork generated by
`tools/make_icon.py` (see `release/ICON-LICENSE.md`); no third-party
logos or trademarks are used. BMW, M and model names belong to their
owners and are used only to describe compatibility.
