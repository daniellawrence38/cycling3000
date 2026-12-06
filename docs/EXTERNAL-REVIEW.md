# Review of related open-source projects · 6 December 2026

Daniel asked for a review of other GitHub projects working on the same hardware family (Magene C606,
GEOID CC700 / CC700 Pro) for improvements we could make. Eleven repositories were read (clones only;
nothing from them was run, and none of their issues or PRs could be read from this session). This is a
findings list, not a plan: nothing here is scheduled, and anything out of v1 scope (START-HERE rule 4)
belongs in `IDEAS.md` until Daniel decides.

## Repositories and licences

| Repository | What it is | Licence | Reuse |
|---|---|---|---|
| HighwayStar/c606-oss | C firmware PoC for C606, with CC700 Pro support (Ghidra of vendor V1.711–1.723, JTAG on one CC700 Pro) | GPL-3.0+ | **Facts only.** No code into core, fw or app. |
| dhiwarya/C700-pro-oss | Thin fork of the above, UI redesign only | GPL-3.0+ | Facts only |
| patrikduksin/cycling | Rust firmware for the C606, extensive RE notes | MIT | Code reusable with notice |
| bariskayhan93/cc700-map | Web Bluetooth route sender + OSM map patch, plain CC700 V1.414/1.415 | MIT | Yes |
| zhangwk/cc700pro-music-bridge | Stock V1.905 patch + Android bridge for music control | MIT | Yes |
| Bright-codern/geoid-cc700pro-di2-page-turn | Stock V1.905 patch: Di2 button turns pages | none (disclaimer forbids redistribution) | Facts only |
| lyd420/power-bridge | Android bridge XDS AD350 power meter → C606 Pro | MIT | Yes |
| sponno/magene-l308, mchardysam/magene-l308-taillight | L308 smart tail light BLE protocol | MIT (spec CC BY 4.0) | Yes |
| jeromecornet/magpx | GPX → OnelapFit route upload | MIT | Yes |
| just-nobody/onelap-fit-export | Export rides from the Onelap cloud | MIT | Not for shipped code (embedded vendor signing key) |
| 1wpc/PowerMeter_Arduino | XDS → nRF52840 → Magene | none | Facts only |

Caution throughout: the C606 is a different SKU. It has 2 MiB quad PSRAM against our 8 MB octal, a
16-bit LCD bus wired differently from ours, and GNSS at 921600 baud. A C606 fact is not a CC700 fact.
c606-oss is the only one with CC700 Pro evidence.

## A. Where they disagree with us

1. **Boot reason code in the nRF power event.**
   - c606-oss says code 4 means switched on by hand and 5/6 mean the charger.
   - Ours (`NRF-PROTOCOL.md` about line 522) says the reverse: 4 is the charger, 5/6 are by hand.
   - The Rust project agrees with us (4 is charging, 5 is a top-left hold), so ours stands. Check this on the next capture with the charger plugged in.
2. **ST7789 init.** c606-oss gives the CC700's own vendor init sequence: porch, gate, VCOM, power and both gamma tables. The `E0` and `E1` bytes are in its `docs/HARDWARE.md`.
   - It reports visibly crisper text than with the generic init.
   - We use ESP-IDF's generic `esp_lcd_new_panel_st7789` plus invert. Confirm the bytes against our own V1.710 backup, then send them after `panel_init` and compare.
   - **Highest-value cheap change.**
3. **Touch part name.** c606-oss calls the 0x5A part a CST328; we say CST3240. The protocol is identical, so only the label differs.
   - The vendor probes FocalTech FT6336 at **0x38 first**, so another CC700 revision may have it. Have the boot I2C scan name 0x38 as an unsupported touch variant.
4. **LCD data pins.** The Rust project's C606 pin map differs from ours. Ours is verified on our unit, so keep it. The likely cause is that GPIO 33–37 are octal-PSRAM pins on our part.

## B. Hardware and protocol facts we lack

5. **ANT+ through the nRF** (c606-oss `docs/HARDWARE.md`, Rust `ant.md`; the two agree). This covers most of what I5, Q34 and Q39 lack. The nRF is only the radio: the ESP opens channels and decodes the 8-byte pages itself.
   - Open: type 2, id 1, `17 <devtype> <numLo> <numHi> <trans> 00 19 00`.
   - Close: `… 01 00 00`.
   - Scan: id 0x10, `E1 02 00 <Tlo> <Thi> FF 00 00`.
   - Results: `F3 03 …`.
   - Channel status: type 4, id 1. Status 3 is connected, 4 is not connected, 5 is search timeout.
   - Data: type 4, with id = device type (11, 17, 34, 35, 40, 120–123, 128).
   - Pitfalls reported on hardware:
     - The nRF re-broadcasts every channel's status every 5 s, so status 4 is not a disconnect.
     - A connect within about 6 s of power-on kills ANT until a three-button reset.
     - The nRF keeps channels across ESP resets.
     - The device-number high byte is truncated in link events.
     - Only one peer per device type.
     - TX acks are always positive, so FE-C control writes cannot be confirmed from the reply.
   - When ANT+ is scoped in, write it clean-room from these facts.
6. **Button timing (Q40).** Long-press event 4 fires about 0.5 s after press. It repeats about every 250 ms (we note 300 ms), and event 5 marks release.
   - Two projects agree, and the music bridge confirms the same 1/4/6 values in stock.
   - c606-oss says the vendor power-off is: long press, popup, confirm, `SendPowerOffCmd`. The nRF does not power off on the key alone.
   - Mirroring that flow would remove the race that `PWR_HOLD_HEAD_START_MS` works around (Q41).
7. **IMU and magnetometer.**
   - Gyro: sub-tag 0x02, ±2000 dps per 32768.
   - Accelerometer: 8 g per 32768, which matches our 1024 counts per g.
   - Magnetometer: sub-tag 0x00, with OTP calibration.
   - Baro ID register 0x0D = 0x10 or 0x11, so the part is probably SPL06-family.
   - None of these are in our `NRF-PROTOCOL.md` yet.
8. **GNSS.**
   - Chip: Airoha **AG3352Q**, firmware `AG3352Q_V3.0.2`. Baud on the CC700 is 115200, which matches ours.
   - `$PAIRSAT` lines exceed 512 bytes, about one per epoch. Our `FW_NMEA_MAX_LINE` is 128, so check that over-long lines are dropped cleanly and do not corrupt the next sentence.
   - Host EPO injection is documented in c606-oss `docs/AGNSS.md`:
     - Time: `$PAIR590`.
     - Ephemeris: `$PAIR471`, one record per ack.
     - Data: 72-byte records with an XOR check.
   - The data comes from a vendor endpoint. That is Daniel's call (Q39-adjacent), and it could only reach the unit through the phone link. It would give much faster first fixes.
9. **Stock BLE file transfer** (cc700-map, decoded from an OnelapFit capture).
   - Service `8ce5cc01-0a4d-11e9-ab14-d663bd873d93`. The same base is used by the Magene L308 light.
   - Frames:
     - Hello: `80 f1 01 01`.
     - Begin and end: `b0 f2 01 24`.
     - File info: `… 25`, with size, packet count and **CRC-16/XMODEM**.
     - Data: `… 26 <seq> <len>`.
     - Ack: every 10 packets.
     - List: `b0 f1 01 42 06`.
   - Limits: at most 255 bytes per write. A failed transfer leaves `TMP/TEMP_<name>`.
   - The route `.bin` is a 128-byte header followed by protobuf sections (zig-zag coordinates, distance in cm).
   - This fills the gap in `STOCK-APP-FINDINGS.md` finding 1 and gives the stock `route.proto` read against firmware.
10. **Di2 over BLE exists in stock.** Its handler is `BLE_Di2_Handler`, and it feeds the ANT shift-button path:
    - Single press becomes next page; double press becomes previous.
    - Event codes: 1 single, 2 double, 4 long, 0 release.
    - Still no GATT UUID or frame bytes, so Q34 is not closed.
11. **XDS AD350 power meter is not standard CPS.**
    - It uses service 0x1828, notifies on 2A63, and needs a write of `02 16 AA 10` to 2A55 to start.
    - That write returns ATT error 0x81, but data still arrives, so do not disconnect on the error.
    - Payload: 11 bytes, no flags field.
    - Left/right balance is derived, not measured.
    - Our `sensors.c` scans only for 0x1818, so an AD350 is invisible to us.
12. **L308 tail light.**
    - Control characteristic `8ce5cc05`.
    - Frame: `94 F2 23 E1 01 01 <slot u32>` shows a stored pattern.
    - Settings: `94 F2 23 F0 …`, which carries brake on/off.
    - No turn or brake command from the host, so the unit would pick patterns by rule: speed, power and battery thresholds with hysteresis.
13. **Partitions and versions.**
    - c606-oss's CC700 (V1.712) has the same partition layout as ours.
    - Vendor V1.712 (April 2026) and V1.905 exist; we hold V1.710. Its nRF is 1.8.17, ours 1.704.
    - Stock storage on the plain CC700 is LittleFS at 0x860000. That partition is not ours to use.

## C. Robustness ideas (no hardware access needed to build)

14. **eMMC wipe hazard on return to stock.** Stock mounts with `format_if_mount_failed = true`, which runs `f_fdisk` and `f_mkfs` over the whole card when FatFs finds no volume.
    - Never change the card's volume layout (single FAT, no partition table, about 7.73 M sectors).
    - Add this to the recovery gate in `BRINGUP.md`.
    - **Most important safety item.**
15. **Boot watchdog with strike count** (Rust `boot_watch.rs`).
    - RTC WDT for 10 s during boot, with a stage marker in RTC-fast memory.
    - After 3 strikes, the next boot runs unwatched, then a 15 s run-time WDT.
    - This makes a hung boot recover itself, which matters on a unit with no button route to download mode.
16. **Crash dump partition and RTC-retained crash and clock records** (Rust `crash_rtc.rs`, `clock_rtc.rs`).
17. **Storage write discipline** (Rust `sealed.rs`):
    - A version byte per stored format; on a mismatch the file is treated as foreign and never overwritten.
    - An intent journal before destructive operations.
    - Read-back verification after write.
    - Compare with our FIT recovery and `.part`/`.tmp` handling.
18. **Faster storage and PSRAM.**
    - eMMC at 40 MHz HS with a 20 MHz fallback: about 1.5× to 1.8× throughput on both C606 and CC700.
    - Use `read()` into sector-aligned internal buffers, not `fread` (172 ms down to 42 ms per tile).
    - Add `CONFIG_FATFS_USE_FASTSEEK` for big files (2.4 s down to 80 ms).
    - Add `CONFIG_SPIRAM_SPEED_80M`. Ours is unset, so 40 MHz.
    - Matters for DEM, routes and long FIT files.
19. **Tooling.**
    - A single hardware manifest that generates `board_pins.h` and the partition constants.
    - A build check that the board in the build matches the board in Kconfig.
    - The flash helper refuses an ambiguous image.
    - A TLA+ model of the cross-core handshake (overkill for us).
    - Replay of recorded ride traces through the core. We have scenarios, not trace replay.

## D. Feature ideas (for IDEAS.md, Daniel to decide)

- Music control on the unit over our phone link: a "now playing" message (title, artist, state) and a command opcode, from the music bridge. No BLE HID or AMS needed.
- XDS AD350 profile (item 11).
- Tail-light rules (item 12).
- Di2 or ANT+ shift buttons as page turns, once ANT+ or BLE Di2 is in.
- FIT gear-change events (types 42 and 43).
- Path ridden drawn on the Nav page.
- Speed-based map zoom.
- Sunrise and sunset fields.
- A daylight light theme (dhiwarya's palette, contrast at least 4.5:1).
  - Our mockups are dark-first on a transflective panel; worth a sunlight test.
- Phone-side reader and sender for stock `route_*.bin` (item 9), so the app can also talk to a stock unit.

## Suggested order

1. Add the eMMC wipe hazard (14) to the recovery gate. Documentation only.
2. ST7789 vendor init (2). Confirm it in our backup, then one flash to compare.
3. Boot watchdog with strikes (15).
4. Write the ANT+, IMU and GNSS facts into `NRF-PROTOCOL.md` and `RE-FINDINGS-2.md`, marked "from external project, unverified on our unit". Note partial answers on Q34, Q39 and Q40.
5. NMEA long-line check (8), 0x38 touch detection (3), SPIRAM 80 MHz and eMMC 40 MHz (18).
6. Power-off popup flow (6), if Daniel prefers it to the hold.
