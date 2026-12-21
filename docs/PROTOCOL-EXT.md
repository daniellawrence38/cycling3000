# Protocol and format extensions

Additions to `claude/cc700-ble-protocol.md` (read-only input) for the features Daniel asked for on 21 December
2026: his own climbs and segments, and the headwind field (QUESTIONS Q61, Q62). `HELLO.proto` stays 1. Nothing
in the original document changes: a unit without these answers the new opcodes with BAD_OPCODE and kind 3 with
BAD_ARG, and the phone then leaves both features alone. All integers are little-endian.

## 1. New messages

| Op | Name | Request payload | R: payload after status | Notes |
| --- | --- | --- | --- | --- |
| 0x05 | CAPS_GET | none | `caps u16, seg_max u8, seg_free u8` | `caps` bit 0: segments (kind 3), bit 1: WIND_SET. Allowed in any state. Receivers ignore trailing bytes. |
| 0x06 | WIND_SET | `t0 u32, step_min u16, n u8`, then n times `from_deg u16, speed_x10 u16, gust_x10 u16` | none | A wind forecast: entry i is for Unix time `t0 + i * step_min * 60`. `from_deg` 0 to 359 is where the wind comes FROM (true north 0, east 90); speeds are 0.1 km/h at 10 m height, at most 3000. `n` 0 to 24; 0 clears the forecast. `step_min` 10 to 180 (ignored when n is 0). BAD_ARG for anything else, leaving the stored forecast as it was. Allowed in any state, including while recording. Kept in RAM only. |

OBJ_LIST, OBJ_PUT_BEGIN, OBJ_PUT_DATA, OBJ_PUT_END and OBJ_DELETE also take **kind 3** (segment), with the same
rules as the other kinds (refused while recording, except OBJ_LIST). The limit is 40 segments, 4,096 bytes each.
In OBJ_LIST the kind-specific fields after the name are `length_m u32, ascent_m u16, best_ds u16` (`best_ds` is
the best time in 0.1 s, 0 if none). Files: `objects/<id hex>.cg1`.

## 2. Segment object, CG1

| Offset | Size | Field |
| --- | --- | --- |
| 0 | 2 | Magic `CG` |
| 2 | 1 | Format version: 1 |
| 3 | 1 | Flags: 0 |
| 4 | 8 | ID: as protocol 3.1 |
| 12 | 1 | `kind` u8: 1 climb, 2 segment |
| 13 | 1 | `has` u8: bit 0 elevations, bit 1 best times; other bits 0 |
| 14 | 2 | `npts` u16: 2 to 256 |
| 16 | 4 | `length_m` u32: 50 to 65535 |
| 20 | 2 | `ascent_m` u16 |
| 22 | 2 | `avg_x10` i16: average gradient, 0.1 % |
| 24 | 4 | `best_date` u32: Unix time of the best effort, 0 if none |
| 28 | 1 | `name_len` u8: 1 to 40 |
| 29 | n | `name`, ASCII 0x20 to 0x7E |
| then | 8 | First point: `lat_e7` i32, `lon_e7` i32 |
| then | var | `npts - 1` deltas, zigzag varints as CR1 |
| then, if bit 0 | `2*npts` | Elevation at each point, i16 decimetres |
| then, if bit 1 | `2*npts` | Best effort: time from the start at each point, u16 in 0.1 s; the first is 0 and they never decrease. The last is the best time and is more than 0 |

The unit validates every count and range above, that the lengths consume the object exactly, coordinates in
range, and the ID. The phone spaces points evenly, 20 m apart or `length / 255` if that is more. An effort longer
than 6,500 s is stored without best times.

The object never changes on the unit. When a ride brings a better time the phone builds a new object, sends it
and deletes the old one. Until then the unit keeps the better effort in RAM, so repeats within one ride compare
against the best so far.

## 3. Matching rules

The unit (live) and the phone (from the FIT file) use the same rules, so their times agree to about a second.
`core/tests/fixtures/segments/` holds tracks with expected results that both test suites read.

Coordinates are projected to metres about the segment's first point: `x = dlon * k * cos(lat0)`, `y = dlat * k`,
`k = 0.0111319491 m` per 1e-7 degree. `cum[i]` is the distance along the points and `L = cum[npts-1]`. Each step
has the previous usable fix P0 at t0 and this one P1 at t1. A gap `t1 - t0` over 3 s can neither start nor finish
an effort.

**Heading.** The first fix is the anchor. Whenever a fix is 15 m or more from the anchor, the heading becomes the
direction from the anchor to that fix, and that fix becomes the anchor. Until then there is no heading. This runs
all the time, before the steps below use the same fix.

**Gates.** The start gate passes through point 0 with direction `ds`, the unit vector from point 0 to the first
point at least 20 m along (or the last point). The end gate passes through the last point with direction `de`,
from the last point that is at least 20 m before the end (or point 0) to the last. A gate is crossed when
`(P0-G)·d < 0 <= (P1-G)·d`, the crossing point is within 25 m of G, and either the step P0 to P1 or the
heading is within 60 degrees of `d` (at walking pace one step is mostly noise; just after a corner the heading is
old). The crossing time is interpolated linearly between t0 and t1.

**Start.** An idle segment starts when its start gate is crossed. Elapsed time runs from the crossing and
includes stops.

**While active.** For each piece of the line, take its nearest point to the fix within
`[pos - 50, pos + 150 + 30*(t1-t0)]` metres along the line, and leave it out if that is more than 40 m away. The new
`pos` is the one with the lowest score, the earlier winning a tie:

    score = distance to it + |its position - pos| / 5 + 20 if the piece runs more than 90 degrees from the heading

With none left, the step is off the line. `pos_max` is the furthest `pos`. The score matters where a lap goes out and
back along one road and every fix has two places near it: the direction of travel tells them apart, and the cost of
jumping covers the first metres after a corner, when the heading is still the old one. It also means turning round
more than about 50 m short of the far end does not count.

**End.** With `pos_max >= L - 60`, crossing the end gate finishes the effort at the crossing time.

**Abandoned, with no result,** after 10 s in a row off the line or without a fix, when `pos < pos_max - 100`
(turned back), or after 600 s without `pos_max` growing by 20 m. An abandoned or finished segment is idle again and
can restart at once.

**Gap** is the elapsed time minus the best effort's time at `pos` (linear between points). Negative is ahead.

Several segments can be active at once. The unit shows the one that started last; a climb wins over a segment that
started in the same second.
