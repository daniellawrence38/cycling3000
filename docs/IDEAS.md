# Enhancement ideas

A running log of ideas noticed while building and testing, kept so they are not lost and not
silently acted on. **Nothing here is scheduled, agreed or implemented.** Anything in scope for v1
belongs in the spec and the work packages instead; anything out of scope for v1 (START-HERE rule 4)
stays here until Daniel decides.

Each entry records what was noticed, why it might matter, and what it would cost. Entries are
numbered from I1 and never renumbered. Add new ones at the end.

Started 3 November 2026.

---

### I1 · Make `simunit` build on Windows
Noticed while running the test suite on a Windows PC for the first time (Q33). `simunit` includes
`<arpa/inet.h>` and `<sys/statvfs.h>`, so it does not build with MinGW-w64, which silently removes
the 3 Python and 9 JVM simunit-backed tests and the whole WP6 manual flow on a Windows-only machine.
WSL solves it completely, so this is convenience rather than need. Cost: a small shim for the two
headers (Winsock2 for the socket calls, `GetDiskFreeSpaceEx` for the free-space query) and a CMake
branch. Worth it only if a Windows-native workflow is ever wanted.

### I2 · Keep the sanitizer gate honest about where it ran
`make test-c-asan` cannot link on Windows at all: neither MinGW's GCC nor its Clang ships a
sanitizer runtime. The target currently just fails there, which reads like a code fault. It could
detect the missing runtime and skip with a clear message naming WSL/Linux/macOS, the way the Python
and JVM simunit tests already self-skip with `assumeTrue`. Cost: a few lines in the Makefile or a
CMake check. Keeps "green" meaning the same thing on every machine.

### I3 · Pin the ESP-IDF submodule set, or check it before building
The first `make fw-build` failed twice in a row because a `git clone --depth 1 --recursive` of
ESP-IDF v5.5.6 leaves some submodules registered but with an empty working tree (`unity`, `spiffs`
and `protobuf-c` here, 3 of 23). The failure surfaces as a confusing CMake error about an include
directory not being a directory, a long way from the cause. `tools/fw_build.sh` already checks the
IDF *version*; it could also check that the submodules a build needs are populated and say plainly
what to run (`git submodule update --init --recursive`). Cost: a handful of lines. Would have saved
two full rebuild cycles tonight.

### I4 · Record elevation provenance per route, not just per sample
`docs/DEM-FINDINGS.md` now shows the GA 5 m LiDAR has no coverage in the Perth Hills, so a hills
route silently comes from SRTM 30 m while a river-flat route comes from 5 m LiDAR. The app already
labels file-sourced elevations "from file", but a route built from a mix of GA and Open Topo Data
samples does not say so. Showing which source a route's profile actually came from would make a
surprising climb gradient explainable rather than mysterious. Cost: one field on the stored route
and a line in the route detail screen. Related to Q32.

### I5 · Learn the nRF UART protocol during bring-up
The stock firmware shows an nRF co-processor on a UART and a full ANT+ stack on the ESP32 side
(`docs/STOCK-FIRMWARE-FINDINGS.md`, Q34). Everything ANT — speed and cadence, heart rate, FE-C, radar,
tail light, shifting and Di2 — arrives through that link, and the custom firmware currently cannot use
any of it. Bring-up step 3 already probes GPIO read-only; the two configured UART pin pairs are the
obvious thing to watch at the same time, which costs nothing extra and no additional risk. Knowing the
framing would unlock ANT+ sensors and the Di2 gear display in one go. Out of scope for v1 (rule 4).

### I6 · `backup_report.py` should find the bootloader version by string, not only by struct
It reports `bootloader_desc_idf: None` for this unit, which reads as "the version is unknown" and sent
WP7 off to search 117,349 public commits. In fact `423e6536` is sitting in the bootloader region as a
plain string; the report misses it because it only looks for `esp_bootloader_desc_t`, which is IDF 5.2
and later. A fallback that scans the region for an IDF-version-shaped string would have answered Q31
immediately. Cost: a few lines next to the existing check.

### I7 · The `-Werror=format` class of bug needs a host-side guard
`make fw-build` failed on 11 `%u`-for-`uint32_t` errors in `core/src/alerts.c` and `core/src/core.c`.
They are invisible on the host because `uint32_t` *is* `unsigned int` on x86_64, and only appear on
xtensa where it is `long unsigned int`. The whole shared `core/` is exposed to this, and today it was
caught only because the firmware was finally built. A cheap guard: build the host tests once with
`-D__INT32_TYPE__=long` or, more practically, add a CI/Make target that compiles `core/` with the
xtensa toolchain even if it never links. Cost: moderate; value: this class of bug otherwise waits
until someone builds firmware.

### I8 · The unit has Wi-Fi and offline maps already
`AppWifiManage.c`, `WifiList.c`, `wpa_supplicant`, and a set of offline-map pages by province and city
are in the stock firmware. v1 rules Wi-Fi and base maps out of scope (rule 4) and nothing here argues
with that. Worth recording only because "the map storage format" is listed as unknown in rule 3, and
the stock firmware plainly has one: if maps are ever wanted, there is a format on the SD card to read
rather than invent.

### I9 · One shared object buffer instead of two
`core.c` and `link.c` each hold their own 128 KB object buffer: one to read a workout or route out of
the file system to open it, the other to read a just-received object back to check its CRC and decode
it. They are never both in use at the same moment in any flow today, so one shared buffer would save
128 KB. It is not done because the two run on different tasks on the unit (BLE for the transfer, the
ride/UI path for the load) and sharing them needs a lock and a clear owner; 128 KB of 8 MB PSRAM is
not worth that risk yet. Worth revisiting if PSRAM ever gets tight. The same argument applies to the
two decoded-route allocations (204 KB each): `link.c` decodes only to validate and throws the result
away.

### I10 · LVGL's examples and demos are compiled into the firmware build
The build compiles `lv_example_*.c` from the managed LVGL component — about 60 files, several holding
large static canvas buffers (`lv_example_canvas_windstorm_text.c` alone has a 240 KB `.bss` array).
Nothing references them, so the linker's dead-code elimination drops them from the image, but they
still cost build time on every clean build and they make a `.bss` listing hard to read: the biggest
static objects in the whole archive are examples that are not in the firmware. `CONFIG_LV_BUILD_EXAMPLES=n`
(and the `CONFIG_LV_USE_DEMO_*` switches) in `fw/sdkconfig.defaults` would leave them out. Not done
tonight only because changing `sdkconfig.defaults` forces a full reconfigure and rebuild, and the DRAM
fix needed the quick path first.

### I11 · Keep `make fw-check` honest as the build grows
`make fw-check` (added tonight, I7's answer) re-compiles the project's own sources with the xtensa
compiler using the flags `build/fw/compile_commands.json` recorded, so it catches the whole class of
target-dependent warnings in seconds rather than one file per forty-minute build. Two limits worth
knowing: it is only as current as the last `idf.py reconfigure` (a brand-new source file is invisible
to it until the build directory is reconfigured), and it checks warnings only, never linking, so it
cannot see a section overflow like the one that followed. Making `fw-build` run `fw-check` first, and
having `fw-check` warn when a source file in `core/`, `ui/` or `fw/main/` is absent from the compile
database, would close both gaps cheaply.

### I12 · Tell the FIT file where its altitude came from
Q19's fix stops a lap or session claiming an ascent that was computed from GNSS altitude, by carrying
an `alt_baro` flag on each record into the accumulator. The flag lives only in RAM, so the one case it
cannot cover is **recovery**: a ride rebuilt from a truncated `.part` is re-totalled by re-reading its
records, and a FIT record does not say where its altitude came from, so a recovered barometric ride
loses its session `total_ascent` (every altitude is still in the file, so any platform can recompute
it). Closing that would mean one byte of provenance beside the ride — the `.part` already has a
`.time` sidecar for provisional-time rides, so the mechanism exists. Cost: a sidecar write per ride
and a read in the recovery path. Value: only the recovered-ride case, which is already a damaged ride,
so this is recorded rather than done.

### I13 · A FIT `device_info` message would let platforms decide for themselves
Strava reportedly keeps a file's elevation for a barometric device and substitutes its own for one
without. It can only do that because it knows the device. This firmware writes six message types — file_id, event, record, lap, session, activity — and no
`device_info` at all, and its `file_id` says manufacturer 255 ("development") with product 0, so no
platform can recognise the device even in principle. A `device_info` message naming the
product and its sensors would let a platform apply the right rule by itself instead of inferring, and
would also make the files identifiable in a library full of other devices' rides. Cost: one more
message definition and a handful of fields. Worth doing before the first upload if it is cheap; the
decision in Q19 does not depend on it.

### I14 · ANT+ sensors through the nRF, written clean-room from other projects' facts
I5 asked for the nRF link to be learned so that ANT+ could come later. Two other projects have now
documented the ANT+ side of that link on a Magene C606: HighwayStar/c606-oss (GPL, so facts only) and
patrikduksin/cycling (MIT). The nRF is only the radio. The ESP32 opens and closes channels, scans, and
decodes the 8-byte pages itself, and the exact frames and the traps (a connect within about 6 s of
power-on kills ANT until a three-button reset, the 5 s status rebroadcast, and so on) are written down in
`NRF-PROTOCOL.md`, "ANT+ through the nRF (external findings)". Why it might matter: it is the route to
speed and cadence, heart rate, power meters that speak ANT+ only, radar and shifting, none of which our
BLE-only `sensors.c` can reach. What it would cost: a channel manager in the HAL, page decoders in
`core/`, a pairing UI, and a capture session to check every frame on our unit first, since none of it has
been seen here, and the sources' ANT+ work was on a C606 (c606-oss's CC700 Pro section says ANT+ was not
yet checked). **Built 7 December 2026** (Daniel approved it behind a setting that defaults to Off; see Q61): heart
rate and bicycle power over ANT+, with pairing from Add sensor, written from the documented facts and the
public device profiles, never from c606-oss's source. Still to do from this idea: speed and cadence
sensors (no core input for them), radar, shifting and lights, and the bench check on the unit. Relates to Q34.

### I15 · Host A-GNSS assistance, delivered by the phone
The receiver is slow to a first fix from cold. c606-oss documents a host route that avoids the stock
firmware's own file injection: send the reference time with `$PAIR590`, then one `$PAIR471` ephemeris
record per acknowledgement, 72-byte records with an XOR check word, into the receiver's RAM only
(`RE-FINDINGS-2.md` section 8.2). We use no Wi-Fi path on the unit, so the data could reach it only
through the phone link, as a new message in our own protocol. The assistance data itself comes from a
vendor (Onelap) service; **whether we use it at all is Daniel's decision**, and nothing here assumes it.
Why it might matter: a much shorter wait for a first fix on a ride that starts outdoors after a cold
start. What it would cost: a link message and a chunked transfer, `$PAIR` command handling and
acknowledgement matching in `hal_gnss_esp.c` (we send no `$PAIR` today), the checksum and validity-window
checks, and an app-side download, plus an outdoor comparison, since c606-oss itself declines to claim a
faster fix without one. Out of scope for v1 until Daniel decides. Relates to Q39.

### I16 · Read and write the stock route `.bin` in our app
cc700-map (MIT) has decoded the stock phone file transfer and the route file's layout: the 128-byte
header, protobuf sections, zig-zag coordinates and distance in centimetres (`STOCK-APP-FINDINGS.md`, "The
stock BLE file transfer, as decoded by another project"). Our app talks only to our own firmware. A phone
reader and sender for stock `route_*.bin` would let the same app also put a GPX route on a stock unit and
list its routes, which is useful for anyone who owns one, and it exercises our GPX import against a second
consumer. What it would cost: a route encoder and decoder in Kotlin (the JavaScript is a reference, MIT),
a second BLE transfer client with its own 247-byte packet limit and retry-under-a-new-name rule for
`TMP/TEMP_<name>`, and a stock unit to test on. cc700-map was tested on a plain CC700 on V1.414 or V1.415
only, so none of it is verified on a CC700 Pro. Out of scope for v1 (rule 4).

### I17 · Switch the theme at sunrise and sunset
Our mockups are dark first on a transflective panel. c606-oss reports that with the backlight forced off,
a light theme stayed readable under a phone light at a steep angle while the dark theme looked black, on
a CC700 Pro, judged by eye and not in daylight. Once there is a fix and a date, sunrise and sunset can be
computed on the unit without any data, which would let the unit switch to a light theme by day and back by
night, with a daylight palette whose text contrast is at least 4.5:1 (the review suggests another
project's palette as a starting point). Why it might matter: a transflective panel is at its best in
sunlight, and a dark theme gives that up. What it would cost: a second set of design tokens (spec
section 12) and a sunlight test on the unit, a small sunrise and sunset calculation in `core/`, and a rule
for the cases with no fix (use the last known position). Q55 in `QUESTIONS.md` lists "a light theme for
daylight" among its options. Out of scope for v1.

### I18 · Gear-change events in the FIT file
The FIT format has events for front and rear gear changes (the review gives event types 42 and 43;
confirm against the FIT profile before using them). With electronic shifting data from ANT+ (I14) or Di2,
each shift could be written as an event, so analysis tools show gear use over a ride. We write no events
beyond start, stop and laps today. What it would cost: the event message additions in `core/fit.c`, a
shifting source, and a check on how Strava and Intervals.icu treat the events. It depends on I14 and is
out of scope for v1.

### I19 · Draw the path actually ridden on the Navigation page
The Navigation page shows the planned route and dims the part already ridden (spec section 8.3). It does
not show where the rider really went, so a detour or a wrong turn leaves no mark on the screen, and the
reroute banner gives only a distance back to the route. Drawing the recorded track as a second thin line
would show the detour, and the way back to the route, at a glance. What it would cost: the map layer
would need a bounded ring of recent points (a few hundred, decimated), a draw call per frame on the
Navigation page, and a decision on its colour and opacity against the route line. Out of scope for v1.

### I20 · Map zoom that follows speed
The Navigation map uses an automatic scale chosen to fit the route (brief section 6.3). `EXTERNAL-REVIEW.md` lists speed-based zoom
as a feature, without detail. The obvious design is to zoom out when fast, so the next turns are visible sooner, and in when slow, so a junction
is readable (the direction is my assumption, not the review's). Why it might matter: a fixed scale is too tight at 40 km/h and too loose at 8. What it would
cost: a mapping from speed to scale with hysteresis, so the scale does not flutter at a threshold, and a
rule for how it interacts with the automatic fit. Out of scope for v1.
