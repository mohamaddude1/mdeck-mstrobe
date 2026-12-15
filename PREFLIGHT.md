# MDeck MStrobe native - preflight

## v0.4.1 - moving-car gates removed (current)

**Warning - no moving-car gate (v0.4.1).** Patterns and manual
toggles can start and continue **while the car is moving**. There is
no speed/Park/witness check, no auto-STOP on movement and no
park-warning UI. Flashing exterior-light patterns may be illegal
on public roads and can distract the driver and others.
**Legality and distraction are entirely the user's
responsibility.** Use only where legal; if in doubt, do not
install or do not run it. STOP, exit, pause and the UI watchdog
still hand every output back, ungated, exactly as before.

Signed policy is now `40:read+control+drive,43:read+control+drive,44:read+control+drive`
(3 rules / 65 chars): `drive` lifts the Manager standing-still
gate. The app witness/speed/Park gate, car-data cap,
`--bridge-cds driving.speedActual,driving.gear` declaration,
start probe and movement auto-STOP are all deleted. STOP, exit,
pause/stopping and the UI watchdog hand-back are unchanged and
ungated. Not car-proven: installing may require re-approving
the added drive permission in the Manager; if not approved,
control while moving may be refused `kNotParked` (logged only).
Verify in order: install + approve drive, one manual toggle,
STOP hand-back per output, exit/pause hand-back, then patterns.
Everything below about parked gates/witness/probe is historical
(v0.4.0 and earlier) and superseded.

Status: **native car proof pending.** Host tests, simulator renders
(mock car) and the QNX ARM build pass; nothing in this app has yet
been proven end-to-end in a car through the signed diagnostic bridge.
Do not treat a signed package as car-proven. The BDC/FLM01 output map
and the `driving.gear` numeric encoding (1=N, 2=R, 3=P) were captured
on the reference 2019 F90 M5 pre-LCI and are F90-specific; other cars
may differ.

Legality: flashing exterior-light patterns may be illegal on public
roads. Off-road / show / private-property use only, parked, and
legality is the user's responsibility (see README warning).

## What must be proven parked, in order

1. **Gate blocked = zero output frames.** With gear out of Park (or
   speed unknown), try to start a pattern: the app must refuse
   ("Can't start right now") and send no output frames - only the
   harmless hand-back probe may appear in the log.
2. **One manual toggle.** In Park, speed 0: toggle one manual output
   (e.g. front left indicator+mirror). This proves the bridge passes
   control frames to BDC 0x40 under the parked-only policy.
3. **STOP hand-back, per output.** STOP must return every held BDC
   output, stop FLM routines and close sessions, with no NRC in the
   log. Repeat for a manual high-beam toggle (proves `10 03` +
   `31 01 30 00` to FLM01 0x43/0x44, CH5+CH7).
4. **Exit / pause hand-back.** With an output on, exit the app and
   confirm everything hands back; repeat with iDrive retaking the
   screen (pause/stopping path).
5. **Patterns last.** Wigwag 30 s: true L/R alternation at >=250 ms
   FLM pacing, no FLM timeout or new fault codes. Then police and
   covert. Check for fault codes afterwards.

## Known risks to watch

- Manager bridge behaviour on this head unit: does it forward
  `10 03`/`31` to 0x43/0x44 parked, and does it refuse hand-back
  frames while moving (`kNotParked`)? If hand-back is refused while
  moving, ECU IO-control timeout reclaim is the backstop.
- FLM session behaviour through the bridge (keepalive is
  TesterPresent `3E 00` every 1.5 s; `3E 80` is not bridge-listed).
- Fault-code fallout from FLM routines / BDC held outputs.
- Gear/speed witness freshness on other cars (encodings may differ).

## Build check before packaging

```sh
make test   # exact frames, witness/transport, settings, policy
make sim    # screenshot renders (mock car) -> screenshots/
make qnx NBT_SDK_DIR=<sdk> NBT_TOOLCHAIN=<toolchain>
            # payload: build/mdeck-mstrobe-qnx
```

Signing is done by the coordinator with a key supplied at packaging
time (`make package MANAGER_DIR=... APP_KEY=... SEQ=...`); no key,
sequence default or dev/HMAC signer is in this repository.
