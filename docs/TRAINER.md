# CC700 trainer, virtual shifting and bell

Version 0.1 · 3 December 2026 · enhancement to spec 0.5 (out of v1 scope there; this is the plan for it)

## What exists

| Piece | Where | State |
| --- | --- | --- |
| FTMS codec (encode control point, parse Indoor Bike Data, features, ranges, responses, status) | `core/include/cc700/ftms.h`, `core/src/ftms.c` | Host-tested. Not run against a trainer |
| Control sequencer (Request Control → Start → targets; one write in flight; coalescing; SIM rate limit with urgent bypass for shifts; timeout/retry; re-request on Control Lost, Reset or "not permitted"; keep-alive; power clamp) | `trainer.h`, `trainer.c` | Host-tested with a scripted fake |
| Virtual-shift gearbox (24 gears, grade scaling, trainer-mass correction, gain, trim, saturation, ERG offset) | `vshift.h`, `vshift.c` | Host-tested; cross-checked against the Python port |
| Bell trigger (power short press, double tap, shared cooldown, scroll suppression) and tone pattern | `bell.h`, `bell.c`, `hal/hal_sound.h` | Host-tested. No sound backend yet |
| Bench program for the Volt (laptop, BLE) | `tools/trainer_bench/volt_bench.py`, `vshift.py` | Run against the real Volt on 6 December 2026 (info, data, ERG, sim, shift): see Bench results |
| Bell audio | `tools/bell/bell.wav` (16 kHz sample for phone or I2S), `bell_piezo_preview.wav` | Generated |
| Trainer controller (ERG from the workout step, simulation through the virtual gear otherwise; shifts and mode changes urgent) and its place in the ride (trainer power, cadence and speed when no power meter or fix) | `trainer_ctl.h`, `trainer_ctl.c`, `core.c` (`cc_on_trainer_*`, `cc_cmd_trainer_shift`, `view.trainer`) | Host-tested (`test_trainer_ctl`). Not run on the unit (Q57) |
| Firmware link: pairing as a third sensor kind, GATT set-up, control point writes | `fw/main/sensors.c`, `sens_logic.c` | Compiles; not run on the unit |
| Trainer page (gear or ERG target, trainer readings, touch shifting) | `ui/src/screens_trainer.c`, `ui_app.c` | Lint-clean in four scenarios (`Trainer:sim/max/erg/searching`) |

Build and test: `make test-c` (the three new tests are `test_ftms`, `test_trainer`, `test_vshift_bell`). The bench tool's analysis is covered by `tools/tests/test_trainer_bench.py` (mock trainer, no BLE).

## Trainer: JetBlack Volt V1

The V1 has no native virtual shifting. JetBlack's Zwift-shifting firmware (3.1.84) is V2-only, and JetBlack says not to install it on a V1. The plan uses only standard FTMS: ERG (0x05) for workouts and simulation (0x11) for free riding and virtual shifting. The V1 takes one BLE connection, so Zwift and the JetBlack app must be closed while the CC700 owns it.

### Control rules the sequencer enforces

1. Indications on 0x2AD9 are enabled before any write (fw does this, then calls `cc_trainer_on_ready`).
2. Request Control (0x00), then Start (0x07). A "not supported" Start is accepted.
3. One control-point write in flight. Only the newest desired target is sent (a burst of shifts collapses into one write).
4. SIM writes at most every 500 ms, except urgent (a shift), which goes as soon as the previous write is answered.
5. ERG targets are sent on change, and every 5 s as a keep-alive. Clamped to the Supported Power Range.
6. No response in 2 s: resend, up to 3 times, then back off 1 s and request control again.
7. Status 0xFF (Control Permission Lost), status 0x01 (Reset) or result 0x05 (not permitted): request control again, then restore the current target.
8. A rejected target (not supported, invalid, failed) is counted and not resent in a loop.

### Virtual shifting maths

The trainer stays in one real gear, r_phys (default 50×17 = 2.94). The CC700 holds a virtual gear r_virt. With k = trim·r_virt/r_phys, v = trainer speed from Indoor Bike Data, the same cadence and crank torque in both cases:

  F_trainer = k · F_virtual
  F_virtual = m_r g (Crr + G) + Cw (k v)²
  F_trainer = m_t g (Crr + G′) + Cw v²
  ⇒ G′ = [ k (m_r g (Crr + G) + Cw k² v²) − Cw v² ] / (m_t g) − Crr

m_r is rider plus bike. m_t is the mass the Volt assumes when it turns grade into force. FTMS never sends mass, so m_t is measured on the bench (the `sim` step) instead of assumed. With m_t = m_r this reduces to the published form k(Crr+G) − Crr + Cw v²(k³−1)/(m g).

The gear table is 24 ratios from 0.75 to 5.49 (Zwift-style spacing). The CC700 starts in the gear nearest r_phys, so k ≈ 1. `gain` (0 to 1) softens steps, and `trim` (0.6 to 1.6) scales the whole table. Outside the trainer's grade limits the value is clamped and the UI shows MAX or MIN.

The behaviour to expect at 80 kg, flat road, 50×17: easy gears ask for −1 to −8% (so the Volt must honour negative grade), and top gears ask for more than 16% above about 25 km/h (saturation in a sprint, which is expected).

### On the unit (built 6 December 2026, Q57)

1. Close Zwift and the JetBlack app (the Volt takes one connection). Menu → Sensors → Add sensor, pedal
   to wake the Volt, select it ("Smart trainer"). It is saved once set up and reconnects by itself.
2. Start a ride. Press the left button to reach the Trainer page (after Main). Tap the left half to
   shift easier, the right half harder. With a workout loaded, the trainer runs ERG at each step's
   target; taps then trim it by 5 W.
3. With no power meter on the bike, the ride records the trainer's power and cadence; indoors with no
   GPS, its speed and distance.

### Buttons on the Trainer page (proposal; touch built instead, Q50)

In SIM mode: bottom-left short = easier, bottom-right short = harder. In ERG mode the same presses are −5 / +5 W. Holds keep their riding meanings (hold left = previous page, hold right 1 s = pause). Laps move to the pause menu while on the Trainer page. This needs a spec change (spec 4) and Daniel's decision.

## Bell

The primary trigger is the power button's short press while riding (currently ignored). The secondary trigger is a double tap on riding pages: two taps each shorter than 250 ms, within 350 ms and 30 px of each other, and not within 1 s of a scroll. Both triggers share a 1 s cooldown and both can be switched off.

Sound backends, in order of preference:

1. **Internal buzzer via the nRF link.** Already decoded from the stock firmware (`docs/NRF-PROTOCOL.md`, "Additional outbound commands on id 16"): kind 2, id 16, payload `e2 01 <tone> 00 00 00 00 00`, tone below `0x1C` (`0x18`/`0x19` are key clicks). It plays fixed stock tones, so the bell becomes one or two tone codes, not the frequency pattern. Approved by Daniel on 3 December 2026 (Q51) and wired: power short press while recording, or a double tap on a ride page, sends one tone (`CC_BELL_TONE`, provisional 0x01). Which code sounds most like a bell, and how loud it is at 1 m, are to be found by ear.
2. **Phone relay.** The Android app plays `bell.wav` when the unit sends a bell event. No hardware needed.
3. **External BLE bell pod.** ESP32-C3 plus a sealed piezo or a MAX98357A and a small speaker.

Keep a mechanical bell fitted. WA requires an effective warning device, and a sealed head-unit beeper is unlikely to be loud enough.

## Bench test plan (laptop + Volt, no CC700 needed)

Setup: Python 3.11+, `pip install bleak`, then run from `tools/trainer_bench`. Close Zwift and the JetBlack app, and turn off Bluetooth on the phone if it auto-connects. Dry-run any step first with `--mock --time-scale 20`.

| # | Command | Time | What you do | What it tells us |
| --- | --- | --- | --- | --- |
| 1 | `scan` | 10 s | Pedal to wake the Volt | Address; whether it advertises FTMS; whether a Zwift FC82 service is present (expected absent on V1) |
| 2 | `info --address A` | 5 s | Nothing | Full GATT dump, feature bits (ERG? SIM?), power and resistance ranges |
| 3 | `data --address A` | 30 s | Pedal normally | Notification rate; which fields the Volt sends (speed, cadence, power, HR?) |
| 4 | `control --address A` | 25 s | Pedal | Whether control is granted; 100 W ERG feels right; SIM 0 % accepted; round-trip times |
| 5 | `erg --address A` | 2.5 min | 50×17, steady 85–90 rpm | Settle time and steady error per step (100/150/200/150/250 W) |
| 6 | `sim --address A` | ~6 min | **One gear, one cadence throughout** (34×25 at ~70 rpm, ~12 km/h). Peaks around 400 W briefly at 16 % | m_t (trainer mass), the grade ceiling, whether negative grade is honoured and down to what |
| 7 | `shift --address A --m-trainer M --ring 50 --cog 17 --grade-min X --grade-max Y` | 3–5 min | Type `+`/`-` + Enter, hold cadence after each shift; `q` to end | Feel, and the median 63 % response time per shift |

`all --address A` runs steps 2 to 6 with a pause between each. Every step writes `runs/<time>_<step>.csv` (every notification) and `.json` (summary plus every control-point result and round-trip time). Send me the `runs` folder afterwards.

What I need from steps 6 and 7 to finish the firmware defaults: m_t, grade-min and grade-max (these become `cc_vshift_t` defaults), whether gain 1.0 feels right or too steppy, and the shift response time. If negative grade is not honoured, the fix is to ride a smaller real gear (e.g. 34×21) so that most of the virtual gears sit at k > 1.

## Bench results

### 6 December 2026 · info, data, ERG (Linux Mint laptop, BlueZ)

Run by Daniel from a 2011 MacBook Air on Linux Mint (the PC has no Bluetooth). Files: `20261206_111617_info`,
`_111707_data`, `_111804_erg` (`.csv` and `.json`), kept by Daniel. Connecting needed `volt_bench.py` to scan
for the address before connecting (`02480d7`): a bare address failed with "device not found" on BlueZ.

- **Services.** Fitness Machine (0x1826) with Feature, Supported Power Range, Supported Resistance Level
  Range, Indoor Bike Data, Control Point and Status; also Cycling Power, Cycling Speed and Cadence, Heart
  Rate, Device Information, Nordic Buttonless DFU (0xFE59) and a vendor service `c4630001-003f-4cec-8994-e489b04d857f`.
  **No Zwift FC82 or 19CA service**: no native virtual shifting on the V1, as expected.
- **Features.** Machine `0x00004487`: average speed, cadence, total distance, resistance level, heart rate,
  power. Target `0x0000E00C`: resistance, power (ERG), indoor bike simulation, wheel circumference, spin-down.
- **Ranges.** Power 0 to 1000 W, step 1. Resistance level 0 to 100, step 1.
- **Indoor Bike Data.** 1.03 Hz, with speed, cadence, power, resistance and heart rate (0 with no strap
  paired to the trainer). Cadence reads 0 for the first few seconds of pedalling. The resistance field
  stayed at 20 throughout, ERG included.
- **Control.** Request Control, Start and every Set Target Power (100, 150, 200, 150, 250 W) returned
  success, with 237 to 300 ms round trips. Status echoed Started (0x04) and Target Power Changed (0x08) with
  each target. Control rule 1 to 5 hold on the real trainer.
- **ERG.** At 150 W, once pedalled steadily (67 to 71 rpm), power held 147 to 157 W, median 152 W.
  The other steps were not pedalled (Daniel rode without cycling shoes), so settle times are unmeasured.
  Daniel: ERG "seemed to be working at 150 W just fine".

### 6 December 2026 · sim, shift

Files: `20261206_130427_sim` and `20261206_131054_shift` (`.csv` and `.json`), kept by Daniel.

- **Trainer mass m_t ≈ 65 kg.** Force rose about 12.5 N per 2 % from 0 to 6 % (6.3, 18.6, 32.1, 44.5 N),
  intercept 6.2 N. The tool's own summary said 51.2 kg and a 2 % ceiling because its fit took in the 8 %
  point, already past saturation; `analyse_sweep` now fits only the rising part, and on the same data
  gives 65.3 kg and a 6 % ceiling. `cc_vshift_init` now defaults `m_trainer_kg` to 65.
- **Ceiling about 6 % at these speeds.** From 8 to 16 % the force stayed at 44 to 49 N while speed fell to
  6 to 8 km/h. That may be the brake's low-speed limit rather than a grade limit, so `grade_max_pct` stays
  16 until a sweep at road speed (a higher gear, 20+ km/h) shows where it really stops.
- **Negative grade honoured to -3 %.** Load came off as predicted at -1, -2, -3 % (ratios 0.94 to 0.99);
  -4 % gave the same force as -3 % (ratio 0.74), about 6 N, which looks like the brake's minimum.
  `grade_min_pct` stays -10 for now (below the floor the trainer simply saturates); easy virtual gears
  below the floor will all feel the same.
- **Shift.** 50 x 17, m_t 80 (run before the mass was corrected), 15 shifts up from gear 16 to 22 and back
  to 14. Power followed each shift; median time to 63 % of the step 1.13 s (0.33 to 4.88 s). Gear 22
  added nothing (176 to 170 W, at the ceiling).

Still to run: `sim` at road speed for the real ceiling; a full `erg` with steady pedalling, for settle
times; `shift` again with `--m-trainer 65`.

## Open items

- FTMS byte layouts follow the spec as summarised in research and are not yet checked against the SIG PDF. Bench step 2–4 checks them in practice.
- The Volt's grade limits, minimum brake load and internal mass are unknown until step 6.
- Firmware glue (NimBLE central for 0x1826, fourth BLE link, `BT_NIMBLE_MAX_CONNECTIONS` ≥ 5) is not written: it belongs in `fw/`, behind the hardware gate.
- The Trainer page UI and the button change need a mockup board and a spec 4 amendment.
- Zwift Click as a shifter: later, one extra BLE link.
