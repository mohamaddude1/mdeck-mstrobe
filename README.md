# MDeck MStrobe v0.4.7 (native SDK)

> **Personal app, not in the NBTFoundry catalogue** (catalogue submission closed unmerged; driving strobe is not catalogue-acceptable). This repo is the sanitized source of the current personal build: no personal logo bitmap, no VIN, no signing keys. 0.4.7: STOP hand-back retry with honest unconfirmed toast, Manual-page focus memory, heartbeat before render. Not yet car-tested as packaged.

Exterior light patterns (wigwag, police, covert, manual) for the
reference car, a 2019 BMW F90 M5 pre-LCI (NBTevo_W20204I, 1440x540),
driven natively over the NBTFoundry SDK diagnostic bridge: FLM01
headlamp modules (0x43/0x44) for high beam / DRL, BDC (0x40) held
outputs for indicators. App id `mdeck-mstrobe`, bridge 1.20, signed
diag policy `40:read+control+drive,43:read+control+drive,44:read+control+drive`.

> **Warning - no moving-car gate (since v0.4.1).** Patterns and manual
> toggles can start and continue **while the car is moving**. There is
> no speed/Park/witness check, no auto-STOP on movement and no
> park-warning UI. Flashing exterior-light patterns may be illegal
> on public roads and can distract the driver and others.
> **Legality and distraction are entirely the user's
> responsibility.** Use only where legal; if in doubt, do not
> install or do not run it. STOP, exit, pause and the UI watchdog
> still hand every output back, ungated, exactly as before.
>
> **Car proof is pending.** This native build has passed host tests,
> simulator renders (mock car) and a QNX ARM build only. It has **not**
> yet been proven end-to-end in a car through the signed bridge.
> The BDC/FLM01 output map was captured on the reference F90 and
> **may not fit other cars** - on a different car the patterns could
> light the wrong channels. Verify on your own car, one output at a
> time, before trusting any pattern. Installing v0.4.1 may require
> re-approving the added `drive` permission ("control the car even
> while driving") in the Manager.

## Safety case

- **No moving-car gate, by design (since v0.4.1).** The signed policy
  requests `read+control+drive` on BDC 0x40 and FLM01 0x43/0x44;
  the `drive` verb lifts the Manager standing-still gate, and the
  app itself has no speed/Park/witness check, no car-data cap, no
  auto-STOP on movement and no park-warning UI. Patterns/manual
  can start and continue while moving. Legality/distraction is
  the user's responsibility (warning above). The `read` class
  exists only for the TesterPresent `3E 00` keepalive. The policy
  is fixed in `release/package.args` and asserted by
  `tools/check_policy.py` in `make test`.
- **STOP is never gated.** STOP is visible on every screen and its
  hand-back frames ignore FLM pacing: it ends the D542 timed
  function (ticks=1), returns all six BDC outputs per-output
  (ReturnControl, busy-retried, held-off last resort), stops FLM
  routines (`31 02 30 00`) and closes sessions (`10 01`).
- **Exit, pause and watchdog hand back too.** Every exit route
  (Exit tile, BACK on home, MENU, long BACK), pause/stopping
  (SIGTERM / iDrive retake) and a UI-watchdog timeout (>3 s main
  loop silent while running) run the same ungated failsafe
  hand-back on 0x40/0x43/0x44, even if session state has desynced.
- **FLM pacing.** FLM01 routine frames are paced >=250 ms per side
  (deferred and coalesced), so patterns cannot flood the headlamp
  modules; the flash-rate setting floor is the same 250 ms.
- **Manual means steady.** Manual toggles are steady on/off by
  default (blinking only if the user turns "Manual steady" off),
  and patterns never auto-start: opening the app lights nothing.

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
"STOP hands everything back" (there is no auto-stop on
movement and no park-warning text). Not running, the hero shows
Ready when the signed diag channel was granted, otherwise
"Not connected". BACK in Manual/Options goes back one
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
nbt_6.5_armv7/--bridge 1.20/--bridge-uses show,controller,diag/
--bridge-optional touch,status,live-settings/
--bridge-diag 40:read+control+drive,43:read+control+drive,44:read+control+drive/
--setting x4/--icon/--name MDeck MStrobe/--text`): 3 rules / 65
chars (cap 12/160; read class exists for TesterPresent `3E 00`;
`drive` lifts the Manager standing-still gate so control frames
are forwarded while moving). There is **no car-data cap and no
`--bridge-cds` speed/gear declaration**. Bridge 1.20 unified;
`diag` is a required cap; `touch` stays optional, never in uses.
Installing this update may require re-approving the added drive
permission ("control the car even while driving") in the
Manager; if it is not approved, control frames while moving may
be refused `kNotParked` (logged; the app itself never vetoes or
auto-STOPs on that). Icon is own artwork (`tools/make_icon.py`).
**No dev/HMAC signer**: signing is the Manager packager +
production key only, supplied by the signer at packaging time; no key is in this repo. `policy_signed` means
the signed diag channel was granted (`Diag::init()`).

## Transport seam (implemented)

`src/main.cpp`: a worker thread owns the engine and
`nbt::app::Diag`, ticks >= every 50 ms, publishes UI snapshots.
Engine frames `10`/`2E`/`2F`/`31`/`3E` all go via `Diag::request`
(500 ms timeout), nothing absorbed: bridge policy `control`
allows `10 01/03`+`2E/2F/31`, `drive` lifts standing-still from
control, `read` allows TesterPresent `3E 00` (engine keepalive
every 1.5 s while running; `3E 80` is not bridge-listed and the
Manager host promises no tester-present of its own). An ECU NRC
is logged with ECU/service/rc, never hidden. Status mapping is
pure and host-tested (`src/transport_map.hpp`): `7F` answer =
that NRC, timeout/no-route = -1, busy = NRC 0x21 (hand-back
retry), `kNotParked` = NRC 0x22 logged only (drive grant missing;
never a veto or auto-STOP in the app).

**There is no witness/speed/Park gate** (removed entirely in
v0.4.1, along with the car-data cap, the `--bridge-cds`
declaration and the start probe): a start/manual toggle needs
only the signed diag channel and sends its frames at once,
moving or not, and `ms_tick` never auto-STOPs on movement.
Manual group OFF while manual runs is ungated (safe direction,
like STOP). STOP is never gated and ignores FLM pacing: ends
D542 (ticks=1), hands back all six BDC outputs per-output
(ReturnControl `2F 45 01 00 <out>`; retry busy x3, long form on
NRC 12/13/31, held-off last resort), stops FLM routines
(`31 02 30 00`) and closes sessions (`10 01` FLMs, then BDC).
Pause/stopping (SIGTERM/iDrive retake), exit and UI-watchdog
timeout (>3 s main loop silent while running) use
`ms_stop_failsafe`: same ungated hand-back attempted on
0x40/0x43/0x44 even if session/held state desynced. Heartbeat is
`lifecycle.tick()` each UI loop plus `Lifecycle::Beat` around
the blocking worker join on exit, so hand-back is not killed as
silent. Health check (`NBT_LAUNCH=check`) exits 0 with no window
and no diag. The car build never fakes diag (mock only in the
sim renderer).

## Single- / twin-DME compatibility

MStrobe has **no DME dependency and no DME setting** - deliberately.
It never talks to an engine ECU (no 0x12/0x13 diag targets, no
twin-bank or powertrain logic): lighting is BDC (0x40) held outputs
plus FLM01 headlamp modules (0x43/0x44), and it reads no car
data at all. So it
behaves identically on single-DME and twin-DME cars; what decides
whether it works on a given car is the BDC/FLM01 hardware and
channel/output map (captured on the reference F90, may differ
elsewhere - see the warning above), not the engine or DME count.
There is nothing to configure for engine type.

## Build / test / simulator

```sh
make test            # exact-frame engine + settings tests (ASan+UBSan) +
                     # transport/no-gate + settings/nav + policy exactness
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

Car-proven: **not yet** for v0.4.1 - host tests, sim renders
(mock data) and a QNX ARM binary only; the no-gate/drive
behaviour is not car-proven and the Manager drive grant may
need re-approval on install. First car steps, in order: signed
install + approve drive permission, one manual toggle, STOP
hand-back verified per output, then patterns (see
`PREFLIGHT.md`).

## Screenshots

Simulator renders of the real 1440x540 UI (mock car, original
MDECK marks - no third-party logos, no car photos):

| Home - Ready | Wigwag running |
|---|---|
| ![Home, Ready](screenshots/01-home-ready.png) | ![Wigwag running, ACTIVE](screenshots/02-wigwag-running.png) |

| Manual toggles | Options |
|---|---|
| ![Manual steady toggles](screenshots/03-manual.png) | ![Options](screenshots/04-options.png) |

More renders in [`screenshots/`](screenshots/): edited options,
toasts, and the diagnostics-unavailable screens
(`10-home-no-diag.png`, `11-manual-no-diag.png`).

## Licence

MPL-2.0 (see `LICENSE`). The icon is original artwork generated by
`tools/make_icon.py` (see `release/ICON-LICENSE.md`); no third-party
logos or trademarks are used. BMW, M and model names belong to their
owners and are used only to describe compatibility.
