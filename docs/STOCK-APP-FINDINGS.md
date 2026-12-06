# What the vendor's phone app reveals

A first look, 17 November 2026. Read from a file only: the OnelapFit Android package, opened as a zip
and searched as text. **Nothing was installed or run, no account was used, no vendor server was
contacted, and the unit was not involved.** The tools are in `tools/re/`.

This is triage, not a decode. Everything below is what the package *contains*; none of it has been
seen working, and anything about the unit's behaviour stays Unverified (START-HERE rule 3).

## The file

| | |
| --- | --- |
| App | OnelapFit 1.9.4, package `com.onelap.fitness` |
| Size, SHA-256 | 125,281,026 bytes, `ee599f84f4a7dd0500bea18121aa55517edd17775f8e892aae3ccf31eb9909b6` |
| Source | APKPure mirror, downloaded 17 November 2026 |
| Signature | Google Play app signing (`META-INF/GOOGPLAY.RSA`), certificate SHA-256 `8ec9d708…b0f6e8`; the v2 scheme's digest of the file matches. So the bytes are what Google Play distributes, not a repack. Read with REA's `inspect-apk-signature`. |

It is kept at `/opt/re/work/apk/` in WSL, outside the repository (`*.apk` is git-ignored).

## Findings

**1. The app and the stock firmware share a BLE service.** The app holds a family of 128-bit UUIDs
`8ce5cc01` … `8ce5cc07-0a4d-11e9-ab14-d663bd873d93`. The first of them is in the stock firmware
image three times in the byte order a BLE stack stores (`tools/re/find_uuid.py`, flash offsets
`0x4328f8`, `0x714958`, `0x714dde`). So that is the service the stock firmware offers the phone, and
the app's code for it describes the stock phone protocol. None of the app's other custom UUIDs
(Nordic UART, Nordic DFU, TI OAD and others, which belong to other products) is in the image.

**2. The CC700 Pro is a Magene C606-family computer.** The app's bundled device pages
(`assets/ble_web_pack.zip`) select behaviour by a numeric product id:
`{262:"c606", 310:"c606", 355:"c606V2", 401:"c606Pro", 405:"c606Pro", 50:"c706", 390:"cc700Pro"}`,
with 389 for the plain CC700. The CC700 Pro is handled by the same pages and the same
`C606SystemConfig` structures as Magene's C606. This fits the `MAGENE_ERROR` strings in the stock
firmware. Practical consequence: anything published about the Magene C606 family's hardware or
protocol is likely to apply to this unit.

**3. "SPU" means the product, not the co-processor.** The app's name for that numeric id is
`spu_id`, and it sits beside `spu_version`. So the stock firmware's `SPUID=%d Not Match DevType=%d`
and the factory screen's `SPUVer 1.711` are about the product model and its firmware version.
`docs/NRF-PROTOCOL.md`, Q36 and `hal/hal_nrf.h` called the nRF co-processor "the SPU" on the strength
of that one string; that was a wrong inference and is corrected there. Nothing in the code depended
on it.

**4. Firmware updates come from the vendor's server, not from the package.** The package contains no
firmware image. It contains the request paths `api/v1/app/device/firmware/checkVersion` and
`api/v1/app/device/firmware/upgrade` on `api-fitness.rfsvr.com`, a Nordic DFU library (2.9.0), and
update code that speaks of "nodes" with their own versions. Whether the CC700 Pro's nRF image is
delivered this way, separately from the ESP32 image, is not established. **Not done, deliberately:**
calling that server. It would mean sending requests to the vendor in this project's name, and very
likely an account token, which rule 2 puts out of bounds for me. See Q39.

**5. The app's own formats are in the package as text.** `route.proto`, `workout.proto` and
`wanlu_v3.proto` are plain protobuf definitions. `wanlu_v3.proto` is the app's own ride-recording
format (chunks for start, record, lap, pause, device info), not the unit's protocol. `route.proto`
and `workout.proto` are small and may describe what the app sends to a computer; not yet read
against the firmware.

## The stock BLE file transfer, as decoded by another project (6 December 2026)

From `docs/EXTERNAL-REVIEW.md`, checked against bariskayhan93/cc700-map (MIT), `js/ble.js` and
`js/native_route.js`, with the route builder in `js/route.js` and the CRC in `js/pb.js`. **This is another
person's decode, not ours, and it is unverified on our unit.** It was worked out from an OnelapFit HCI
capture dated 11 November 2026 and tested on a **plain CC700 on V1.414 (the unit's menu shows V1.415)**,
not on a CC700 Pro and not on the V1.710 we hold. The service is the one finding 1 above found in our own
firmware image, so the characteristics below are the stock phone protocol that the app speaks. Our
`link_gatt.c` is a separate, custom protocol and is unaffected.

**Service and characteristics.** Service `8ce5cc01-0a4d-11e9-ab14-d663bd873d93`. The page probes
characteristics `8ce5cc04`, `8ce5cc05` and `8ce5cc06` (same base) and takes as the **command channel** the
writable one that answers the hello, and as the **data channel** another writable one. It does not fix
which is which, so which UUID is which is not recorded in the source. **The Magene L308 tail light uses the
same `8ce5cc01` base UUID** and the same frame shape (sponno/magene-l308 `PROTOCOL.md`, MIT; control on
`8ce5cc05`, file data on `8ce5cc06`), so the base looks like a vendor-wide one rather than a CC700
service.

**Frames.** Numbers are little-endian. Replies and notifications arrive on the same characteristics.

| Frame | Bytes | Notes |
| --- | --- | --- |
| Hello | `80 f1 01 01` then zero padding to 13 bytes | The unit answers with a frame starting `b0 f5`. |
| Begin | `b0 f2 01 24 01 00 00 00 00 01 00 <ts u32> 00 x6` | `<ts>` is a Unix time. Answered by `b0 f5`. |
| File info | `b0 f2 01 25 06 00 x6 <size u32> <packets u16> <crc u16> 00 00 00 00 <name>` | The `06` is the route file type. The **CRC is CRC-16/XMODEM** (polynomial `0x1021`, initial value 0) over the whole file. `<name>` is ASCII, such as `route_12022217.bin`. Answered by `b0 f5`. |
| Data | `b0 f2 01 26 <seq u16> <len u16> <data>`, sent on the data channel | `seq` counts from 1. |
| Ack | `b0 f4 01 26 <seq u16> <len u16> 00 00` | **Every 10 packets**, and after the last. An ack covers every packet before it; the unit has been seen to ack packet 270 after packet 260's ack was lost. |
| End | as Begin, with `02` in place of the first `01` and `01 02` in place of `01 00` | Answered by `b0 f5`. |
| Route list | `b0 f1 01 42 06` | Reply `b0 f5 01 42 06 <count> 00 01 01 <name> 00 <name> 00 ...`. Names matching `route_*.bin` are the stored routes. |

**Limits.**
- **At most 255 bytes per GATT write.** The stock code passes the write length as one byte (address
  `0x420d3e84`, a 0x101-byte buffer, from the project's reading of the V1.414 image), so a frame
  (8 bytes of header plus data) must be 255 bytes or fewer, which is **247 bytes of data**. A 400-byte
  packet got no ack. OnelapFit itself uses 200 bytes.
- **Failed transfers leave `TMP/TEMP_<name>`.** The unit CRC-checks that temporary file before it moves
  it into `NAVIGATION`, so a failed transfer never becomes a route. It keeps the partial file ("continue
  trans") and appends a restarted transfer to it under the same name, so the size check then fails. A
  retry therefore has to use a new name. The project adds one to the eight digits (`route_12022217` to
  `route_12022218`); the menu shows only `route_` followed by eight digits, and a name outside that form
  stayed out of it.
- **Throughput** measured from a Mac over BLE: one ack window of 10 packets in flight gave 3.6 KB/s (2.72
  MB in 738 s, 735 s of it waiting for acks); two windows gave 5.7 KB/s, and four windows gave the same
  5.7 KB/s. The unit kept each file (CRC checked). The project uses two windows.

**The route `.bin`.** `js/native_route.js` reads it and `js/route.js` writes it. This is the file that
`route.proto` (finding 5) should describe; it has **not** been compared with `route.proto`.
- A **128-byte (`0x80`) header**. Fields the source sets: a Unix time at 0, the planned duration in
  seconds at `0x24`, the length at `0x28`, the minimum and maximum elevation in centimetres at `0x34` and
  `0x36`, the section count minus one at `0x40`, and the **section count as a u16 at `0x46`**. A u32 at
  `0x5c` is the offset of an optional map section, which only a patched firmware reads; it is not part of
  the stock format.
- Then **sections**, each a `u32` byte length followed by a **protobuf** message: field 1 a summary (length
  in metres and time in seconds), field 2 the point count, field 3 repeated for each point.
- Each point message holds: field 1 latitude and field 2 longitude, **zig-zag encoded** in units of
  `180 / 2^31` degrees; field 3 (optional) elevation, zig-zag, in centimetres; field 4, a varint that the
  source always writes as 0; and field 5, the **distance along the route in centimetres**, which must not
  decrease.
- Section sizes are checked to 65,536 bytes and 100,000 points in the reader's bounds checks; these are
  the reader's limits, not necessarily the unit's.
- The file as built is the header, the section records, 16 `FF` bytes, name images, 16 `FF` bytes, a
  `u32 0x80` plus a 128-byte title, then the optional map section.

Why it is here: it is the first decode of the file transfer that Q39 and finding 5 lacked, and it is what
`IDEAS.md` I16 (reading and writing stock route files from our app) would be built on. It does not
reveal the ESP32-to-nRF link, and it says nothing about our own link protocol.

## What this is good for, and what it is not

- It does **not** reveal the ESP32-to-nRF serial protocol (`docs/NRF-PROTOCOL.md`). The phone never
  sees that link. The route to the missing nRF answers (Q38) through the app is the nRF's firmware
  image, which the package does not hold.
- It **does** give a second, independent description of the stock phone protocol, which the original
  plan wanted investigated before replacing the firmware (development plan, step 3), and it gives the
  product family.

## Not done yet

The app's code has not been decompiled. It is three things at once: Kotlin and Java (13 dex files,
about 88 MB), a Flutter part (`libapp.so`), and the bundled web pages. The bike-computer protocol
classes are under `com.onelap.lib_ble` (about 4,000 references), with `C606SystemConfig`,
`BikeComputerProUartMerge` and the `command_factory` packages the obvious places to start.
