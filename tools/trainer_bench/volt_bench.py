#!/usr/bin/env python3
"""JetBlack Volt (V1) FTMS bench tests, run from a laptop.

Each step is its own command; run them in order and stop after each to read
the summary. `all` runs them in order, pausing between steps.

  python volt_bench.py scan
  python volt_bench.py info    --address <addr>
  python volt_bench.py data    --address <addr>
  python volt_bench.py control --address <addr>
  python volt_bench.py erg     --address <addr>
  python volt_bench.py sim     --address <addr>
  python volt_bench.py shift   --address <addr> --m-trainer <from sim> --ring 50 --cog 17
  python volt_bench.py all     --address <addr>

Add --mock to any command to run against a simulated trainer (no hardware).
Close Zwift, the JetBlack app and anything else that might connect: the Volt
takes one Bluetooth connection at a time.

Output: runs/<date>_<time>_<step>.csv and .json next to this script.
"""
from __future__ import annotations

import argparse
import asyncio
import csv
import json
import math
import statistics
import struct
import sys
import time
from dataclasses import dataclass, field
from pathlib import Path

from vshift import VShift

HERE = Path(__file__).resolve().parent
RUNS = HERE / "runs"


def u16(x: int) -> str:
    return f"0000{x:04x}-0000-1000-8000-00805f9b34fb"


FTMS = u16(0x1826)
FEATURE, IBD, RES_RANGE, PWR_RANGE, CP, STATUS = (u16(x) for x in (0x2ACC, 0x2AD2, 0x2AD6, 0x2AD8, 0x2AD9, 0x2ADA))
CPS_MEAS = u16(0x2A63)
ZWIFT_FC82 = u16(0xFC82)
ZWIFT_19CA = "00000001-19ca-4651-86e5-fa29dcdd09d1"

RESULTS = {1: "success", 2: "not supported", 3: "invalid parameter", 4: "failed", 5: "control not permitted"}
TS_BITS = {0: "speed target", 1: "inclination", 2: "resistance", 3: "power (ERG)", 4: "heart rate",
           13: "indoor bike simulation", 14: "wheel circumference", 15: "spin down", 16: "cadence"}
FM_BITS = {0: "avg speed", 1: "cadence", 2: "total distance", 3: "inclination", 7: "resistance level",
           10: "heart rate", 14: "power measurement", 15: "elapsed time"}


# ---------------------------------------------------------------- codec
def parse_ibd(b: bytes) -> dict:
    f = struct.unpack_from("<H", b, 0)[0]
    i, o = 2, {}
    if not f & 1:
        o["speed_kmh"] = struct.unpack_from("<H", b, i)[0] / 100; i += 2
    if f & (1 << 1): i += 2
    if f & (1 << 2): o["cadence"] = struct.unpack_from("<H", b, i)[0] / 2; i += 2
    if f & (1 << 3): i += 2
    if f & (1 << 4): o["distance_m"] = int.from_bytes(b[i:i + 3], "little"); i += 3
    if f & (1 << 5): o["resistance"] = struct.unpack_from("<h", b, i)[0]; i += 2
    if f & (1 << 6): o["power"] = struct.unpack_from("<h", b, i)[0]; i += 2
    if f & (1 << 7): i += 2
    if f & (1 << 8): i += 5
    if f & (1 << 9): o["hr"] = b[i]; i += 1
    return o


def enc_power(w: int) -> bytes: return struct.pack("<Bh", 0x05, int(w))
def enc_sim(grade_x100: int, crr_x10000=40, cw_x100=51, wind_mm_s=0) -> bytes:
    return struct.pack("<BhhBB", 0x11, wind_mm_s, max(-32768, min(32767, grade_x100)), crr_x10000, cw_x100)


def bits(v: int, names: dict) -> list[str]:
    return [names.get(i, f"bit{i}") for i in range(32) if v >> i & 1]


# ---------------------------------------------------------------- clock
class Clock:
    def __init__(self, scale: float = 1.0):
        self.scale, self.t0 = scale, time.monotonic()

    def now(self) -> float:
        return (time.monotonic() - self.t0) * self.scale

    async def sleep(self, s: float):
        await asyncio.sleep(s / self.scale)


# ---------------------------------------------------------------- links
class BleLink:
    def __init__(self, address: str):
        self.address = address.strip()
        self.client = None

    async def connect(self, search_s: float = 45.0):
        # Find the trainer by scanning first, then connect to the device that was heard. Passing a bare
        # address to BleakClient gives up after its own short scan with "device not found" whenever the
        # Volt is asleep (not pedalled) or still connected to another app, which is easy to hit on Linux.
        from bleak import BleakClient, BleakScanner
        want = self.address.upper()
        seen: dict[str, str] = {}

        def match(dev, adv):
            uuids = [u.lower() for u in adv.service_uuids]
            if FTMS in uuids:
                seen[dev.address] = adv.local_name or dev.name or ""
            return dev.address.upper() == want

        print(f"  Looking for {self.address} for up to {search_s:.0f} s: keep pedalling so the Volt stays awake.")
        dev = await BleakScanner.find_device_by_filter(match, timeout=search_s)
        if dev is None:
            msg = [f"Trainer {self.address} was not heard in {search_s:.0f} s."]
            if seen:
                msg.append("FTMS trainers that were heard: " + ", ".join(f"{a} {n!r}" for a, n in seen.items()))
                msg.append("If one of those is the Volt, use its address exactly as shown.")
            else:
                msg.append("No FTMS trainer was heard at all.")
            msg.append("Check: pedal while it searches; close Zwift and the JetBlack app; turn off Bluetooth on the "
                       "phone (the Volt takes one connection); 'bluetoothctl show' says Powered: yes; then run 'scan' again.")
            raise SystemExit("\n  ".join(msg))
        self.client = BleakClient(dev, timeout=20.0)
        for attempt in (1, 2, 3):
            try:
                await self.client.connect()
                print(f"  Connected to {dev.address} {dev.name or ''}")
                return
            except Exception as e:  # BlueZ often fails the first connect to a device that just woke up
                if attempt == 3:
                    raise SystemExit(f"Found {dev.address} but could not connect after 3 tries: {e}")
                print(f"  Connect try {attempt} failed ({e}); retrying in 2 s")
                await asyncio.sleep(2.0)
    async def disconnect(self):
        if self.client is not None and self.client.is_connected:
            await self.client.disconnect()

    def services_dump(self) -> list[dict]:
        out = []
        for s in self.client.services:
            out.append({"service": s.uuid, "description": s.description,
                        "chars": [{"uuid": c.uuid, "props": c.properties, "description": c.description}
                                  for c in s.characteristics]})
        return out

    def has_char(self, uuid: str) -> bool:
        return self.client.services.get_characteristic(uuid) is not None

    async def read(self, uuid: str) -> bytes: return bytes(await self.client.read_gatt_char(uuid))
    async def notify(self, uuid: str, cb): await self.client.start_notify(uuid, lambda _s, d: cb(bytes(d)))
    async def write(self, uuid: str, data: bytes): await self.client.write_gatt_char(uuid, data, response=True)


@dataclass
class MockTrainer:
    """Simulated Volt: FTMS ERG + SIM, brake lag, grade floor/ceiling, a hidden
    internal mass. The simulated rider holds a fixed cadence in a fixed gear."""
    clock: Clock
    mass_kg: float = 78.0          # what the trainer assumes: the sim test should recover this
    grade_floor: float = -2.0      # pretend negative grades bottom out here
    grade_ceiling: float = 16.0
    rider_speed_kmh: float = 12.0
    cadence: float = 85.0
    tau_s: float = 0.6             # brake response
    erg_tau_s: float = 1.5
    _cbs: dict = field(default_factory=dict)
    _in_control: bool = False
    _mode: str = "none"
    _target_w: float = 0.0
    _grade: float = 0.0
    _crr: float = 0.004
    _cw: float = 0.51
    _power: float = 30.0
    _task: object = None

    async def connect(self):
        self._task = asyncio.create_task(self._run())

    async def disconnect(self):
        if self._task: self._task.cancel()

    def services_dump(self):
        return [{"service": FTMS, "description": "Fitness Machine (mock)", "chars": [
            {"uuid": u, "props": p, "description": ""} for u, p in
            ((FEATURE, ["read"]), (IBD, ["notify"]), (RES_RANGE, ["read"]), (PWR_RANGE, ["read"]),
             (CP, ["write", "indicate"]), (STATUS, ["notify"]))]}]

    def has_char(self, uuid): return uuid in (FEATURE, IBD, RES_RANGE, PWR_RANGE, CP, STATUS)

    async def read(self, uuid):
        if uuid == FEATURE: return struct.pack("<II", 0x4486, (1 << 3) | (1 << 2) | (1 << 13))
        if uuid == PWR_RANGE: return struct.pack("<hhH", 0, 1500, 1)
        if uuid == RES_RANGE: return struct.pack("<hhH", 0, 1000, 10)
        raise KeyError(uuid)

    async def notify(self, uuid, cb): self._cbs[uuid] = cb

    def _indicate(self, op, res):
        if CP in self._cbs: self._cbs[CP](bytes([0x80, op, res]))

    async def write(self, uuid, data):
        op = data[0]
        await asyncio.sleep(0.01)
        if op == 0x00:
            self._in_control = True; self._indicate(op, 1); return
        if not self._in_control:
            self._indicate(op, 5); return
        if op in (0x01, 0x07, 0x08):
            self._indicate(op, 1)
        elif op == 0x05:
            self._mode, self._target_w = "erg", struct.unpack_from("<h", data, 1)[0]; self._indicate(op, 1)
        elif op == 0x11:
            _, _w, g, crr, cw = struct.unpack("<BhhBB", data)
            self._mode, self._grade, self._crr, self._cw = "sim", g / 100, crr / 10000, cw / 100
            self._indicate(op, 1)
        else:
            self._indicate(op, 2)

    def _load(self) -> float:
        v = self.rider_speed_kmh / 3.6
        g = min(max(self._grade, self.grade_floor), self.grade_ceiling) / 100
        return max(0.0, (self.mass_kg * 9.80665 * (self._crr + g) + self._cw * v * v) * v)

    async def _run(self):
        dt, last = 0.25, self.clock.now()
        while True:
            await self.clock.sleep(dt)
            now = self.clock.now(); step = now - last; last = now
            if self._mode == "erg":
                target, tau = float(self._target_w), self.erg_tau_s
            elif self._mode == "sim":
                target, tau = self._load(), self.tau_s
            else:
                target, tau = 30.0, 1.0
            self._power += (target - self._power) * (1 - math.exp(-step / tau))
            if IBD in self._cbs:
                self._cbs[IBD](struct.pack("<HHHh", 0x0044, int(self.rider_speed_kmh * 100),
                                           int(self.cadence * 2), int(round(self._power))))


# ---------------------------------------------------------------- session
class Session:
    def __init__(self, link, clock: Clock, step: str):
        self.link, self.clock, self.step = link, clock, step
        self.latest: dict = {}
        self.rows: list[dict] = []
        self.pending: dict[int, asyncio.Future] = {}
        self.status_log: list = []
        self.marker = ""
        self.controlled = False
        RUNS.mkdir(exist_ok=True)
        self.stem = RUNS / f"{time.strftime('%Y%m%d_%H%M%S')}_{step}"

    def _on_ibd(self, b: bytes):
        d = parse_ibd(b)
        self.latest.update(d)
        self.rows.append({"t": round(self.clock.now(), 3), "marker": self.marker, **d})

    def _on_cp(self, b: bytes):
        if len(b) >= 3 and b[0] == 0x80 and b[1] in self.pending:
            fut = self.pending.pop(b[1])
            if not fut.done(): fut.set_result(b[2])

    def _on_status(self, b: bytes):
        self.status_log.append({"t": round(self.clock.now(), 3), "status": b.hex()})
        if b and b[0] == 0xFF: print("  ! trainer reports Control Permission Lost")

    async def open(self, control: bool):
        await self.link.connect()
        await self.link.notify(IBD, self._on_ibd)
        if self.link.has_char(STATUS): await self.link.notify(STATUS, self._on_status)
        if control: await self.link.notify(CP, self._on_cp)

    async def cp(self, data: bytes, timeout=3.0) -> int | None:
        op = data[0]
        fut = asyncio.get_running_loop().create_future()
        self.pending[op] = fut
        t0 = time.monotonic()
        await self.link.write(CP, data)
        try:
            res = await asyncio.wait_for(fut, timeout)
        except asyncio.TimeoutError:
            self.pending.pop(op, None)
            print(f"  ! no response to opcode 0x{op:02X} within {timeout}s")
            return None
        self.status_log.append({"t": round(self.clock.now(), 3), "op": f"0x{op:02X}", "result": res,
                                "rtt_ms": round((time.monotonic() - t0) * 1000)})
        return res

    async def take_control(self) -> bool:
        r = await self.cp(b"\x00")
        print(f"  Request Control: {RESULTS.get(r, r)}")
        if r != 1: return False
        self.controlled = True
        r = await self.cp(b"\x07")
        print(f"  Start: {RESULTS.get(r, r)}  (not supported is fine)")
        return True

    async def close(self):
        try:
            if self.controlled:
                await self.cp(b"\x08\x01", timeout=2.0)   # Stop: release the brake
        except Exception:
            pass
        await self.link.disconnect()

    def save(self, summary: dict):
        if self.rows:
            keys = sorted({k for r in self.rows for k in r}, key=lambda k: (k != "t", k != "marker", k))
            with open(self.stem.with_suffix(".csv"), "w", newline="") as f:
                w = csv.DictWriter(f, fieldnames=keys); w.writeheader(); w.writerows(self.rows)
        summary["control_log"] = self.status_log
        self.stem.with_suffix(".json").write_text(json.dumps(summary, indent=2))
        print(f"\n  saved {self.stem.name}.csv/.json in {RUNS}")

    async def live(self, seconds: float, label: str = ""):
        end = self.clock.now() + seconds
        while self.clock.now() < end:
            await self.clock.sleep(1.0)
            d = self.latest
            print(f"\r  {label}{self.clock.now():6.0f}s  P {d.get('power', '--'):>4} W  "
                  f"cad {d.get('cadence', '--'):>5}  v {d.get('speed_kmh', '--'):>6} km/h   ", end="", flush=True)
        print()


def window(rows, marker, last_s):
    rs = [r for r in rows if r["marker"] == marker]
    if not rs: return []
    t_end = rs[-1]["t"]
    return [r for r in rs if r["t"] >= t_end - last_s]


def med(rs, key):
    xs = [r[key] for r in rs if key in r]
    return statistics.median(xs) if xs else None


# ---------------------------------------------------------------- steps
async def step_scan(args):
    from bleak import BleakScanner
    print("Scanning 20 s. Wake the Volt by pedalling.\n")
    found = await BleakScanner.discover(timeout=20.0, return_adv=True)
    rows = []
    for addr, (dev, adv) in found.items():
        uuids = [u.lower() for u in adv.service_uuids]
        name = adv.local_name or dev.name or ""
        if FTMS in uuids or any(k in name.upper() for k in ("VOLT", "JETBLACK", "JB")):
            rows.append((adv.rssi, addr, name, FTMS in uuids, ZWIFT_FC82 in uuids))
    if not rows:
        print("No FTMS trainer found. Is another app connected to it?"); return
    for rssi, addr, name, ftms, zw in sorted(rows, reverse=True):
        print(f"  {addr}  {name!r:24} RSSI {rssi:>4}  FTMS {'yes' if ftms else 'no'}  Zwift FC82 {'yes' if zw else 'no'}")
    print("\nNext: python volt_bench.py info --address <address above>")


async def step_info(s: Session, args):
    dump = s.link.services_dump()
    feat = struct.unpack("<II", await s.link.read(FEATURE)) if s.link.has_char(FEATURE) else (0, 0)
    out = {"services": dump, "feature_raw": [f"0x{feat[0]:08X}", f"0x{feat[1]:08X}"],
           "machine_features": bits(feat[0], FM_BITS), "target_features": bits(feat[1], TS_BITS)}
    for name, u in (("power_range", PWR_RANGE), ("resistance_range", RES_RANGE)):
        if s.link.has_char(u):
            mn, mx, inc = struct.unpack("<hhH", (await s.link.read(u))[:6]); out[name] = [mn, mx, inc]
    uu = json.dumps(dump).lower()
    out["has_cps"] = CPS_MEAS in uu
    out["has_zwift_19ca"] = "19ca-4651" in uu
    print("  Services:")
    for sv in dump:
        print(f"    {sv['service']}  {sv['description']}")
    print(f"  Machine features: {', '.join(out['machine_features']) or 'none'}")
    print(f"  Target features:  {', '.join(out['target_features']) or 'none'}")
    print(f"  Power range: {out.get('power_range')}   Resistance range: {out.get('resistance_range')}")
    ok_erg = bool(feat[1] >> 3 & 1); ok_sim = bool(feat[1] >> 13 & 1)
    print(f"\n  ERG supported: {'YES' if ok_erg else 'NO'}   SIM supported: {'YES' if ok_sim else 'NO'}"
          f"   Zwift 19ca service: {'present' if out['has_zwift_19ca'] else 'absent'}")
    out.update(erg=ok_erg, sim=ok_sim)
    s.save(out)
    print("\nNext: python volt_bench.py data --address ...")


async def step_data(s: Session, args):
    print(f"  Pedal normally for {args.seconds:.0f} s. No control commands are sent.")
    s.marker = "free"
    await s.live(args.seconds)
    n = len(s.rows)
    dur = (s.rows[-1]["t"] - s.rows[0]["t"]) if n > 1 else 0
    fields = sorted({k for r in s.rows for k in r} - {"t", "marker"})
    out = {"notifications": n, "rate_hz": round(n / dur, 2) if dur else None, "fields_seen": fields,
           "median_power": med(s.rows, "power"), "median_cadence": med(s.rows, "cadence"),
           "median_speed": med(s.rows, "speed_kmh")}
    print(f"  {n} notifications, {out['rate_hz']} Hz, fields: {', '.join(fields)}")
    s.save(out)


async def step_control(s: Session, args):
    ok = await s.take_control()
    out = {"control": ok}
    if ok:
        r = await s.cp(enc_power(100)); out["erg_100"] = RESULTS.get(r, r)
        print(f"  Set 100 W: {out['erg_100']}  (pedal: it should feel like ~100 W)")
        s.marker = "erg100"; await s.live(15)
        r = await s.cp(enc_sim(0)); out["sim_0"] = RESULTS.get(r, r)
        print(f"  Set SIM 0 %: {out['sim_0']}")
        s.marker = "sim0"; await s.live(10)
    s.save(out)


async def step_erg(s: Session, args):
    if not await s.take_control(): return
    targets = [int(x) for x in args.targets.split(",")]
    print(f"  ERG steps {targets} W, {args.dwell:.0f} s each. Mid gear (e.g. 50x17), steady ~85-90 rpm.")
    summary = []
    for i, w in enumerate(targets):
        s.marker = f"erg{i}_{w}"
        t0 = s.clock.now()
        await s.cp(enc_power(w))
        await s.live(args.dwell, f"{w:>4} W ")
        rs = [r for r in s.rows if r["marker"] == s.marker and "power" in r]
        settle = None
        for i, r in enumerate(rs):   # first time within 5 % and staying there 3 s
            if abs(r["power"] - w) <= 0.05 * w:
                hold = [q for q in rs[i:] if q["t"] <= r["t"] + 3]
                if hold and all(abs(q["power"] - w) <= 0.05 * w for q in hold) and hold[-1]["t"] >= r["t"] + 2.5:
                    settle = round(r["t"] - t0, 1); break
        tail = window(s.rows, s.marker, 10)
        mp = med(tail, "power")
        summary.append({"target": w, "settle_s": settle, "steady_median_w": mp,
                        "steady_error_w": None if mp is None else round(mp - w, 1)})
        print(f"    settle {settle} s, steady {mp} W")
    s.save({"steps": summary})


async def step_sim(s: Session, args):
    if not await s.take_control(): return
    pos = [float(x) for x in args.grades.split(",")]
    neg = [float(x) for x in args.neg_grades.split(",")]
    print("  Hold ONE gear and ONE cadence the whole test (e.g. 34x25 at ~70 rpm, ~12 km/h).")
    print("  Steep steps (>8 %) are held 15 s. Expect ~400 W briefly at 16 % / 12 km/h.")
    print("  Power rises with grade. Stop pedalling to abort if it gets too hard.")

    async def sweep(grades, crr, cw, tag):
        pts = []
        for i, g in enumerate(grades):
            s.marker = f"{tag}{i}_{g:+.1f}"
            await s.cp(enc_sim(int(round(g * 100)), crr, cw))
            dwell = min(args.dwell, 15) if g > 8 else args.dwell
            await s.live(dwell, f"{tag} {g:+5.1f}% ")
            tail = window(s.rows, s.marker, min(10, dwell / 2))
            p, v = med(tail, "power"), med(tail, "speed_kmh")
            f = (p / (v / 3.6)) if (p is not None and v) else None
            pts.append({"grade": g, "power": p, "speed_kmh": v, "force_n": None if f is None else round(f, 1)})
            print(f"    P {p} W  v {v} km/h  F {pts[-1]['force_n']} N")
        return pts

    print(f"\n  Phase A: {pos} %, Crr 0.0040, aero off (mass and ceiling)")
    pa = await sweep(pos, 40, 0, "A")
    print(f"\n  Phase B: {neg} %, Crr 0.0255, Cw 1.00 (raised baseline so negative grade has load to remove)")
    pb = await sweep(neg, 255, 100, "B")
    out = {"phase_a": pa, "phase_b": pb}
    out.update(analyse_sweep(pa, pb))
    print(f"\n  Trainer mass (fit over the rising part of 0..8 %): {out.get('m_trainer_kg')} kg  ->  use --m-trainer in 'shift'")
    print(f"  Ceiling: {out.get('ceiling_note')}")
    print(f"  Negative grade: {out.get('negative_note')}")
    await s.cp(enc_sim(0))
    s.save(out)


def analyse_sweep(pa: list[dict], pb: list[dict]) -> dict:
    out: dict = {}
    ok = [p for p in pa if p["force_n"] is not None]
    # Fit only the rising part: stop at the first grade whose force does not climb by 3 N, which is where
    # the brake saturates (Volt 6 Dec 2026: 0..6 % rose ~12 N a step, 8 % fell back, so a 0..8 % fit read
    # 51 kg and a 2 % ceiling instead of ~65 kg and 6 %).
    lin = []
    for p in sorted((p for p in ok if 0 <= p["grade"] <= 8), key=lambda p: p["grade"]):
        if lin and p["force_n"] < lin[-1]["force_n"] + 3.0:
            break
        lin.append(p)
    if len(lin) < 3:
        return {"ceiling_note": "not enough points", "negative_note": "not enough points"}
    xs = [p["grade"] / 100 for p in lin]; ys = [p["force_n"] for p in lin]
    mx, my = statistics.mean(xs), statistics.mean(ys)
    b = sum((x - mx) * (y - my) for x, y in zip(xs, ys)) / sum((x - mx) ** 2 for x in xs)
    a = my - b * mx
    out["m_trainer_kg"] = round(b / 9.80665, 1)
    out["fit_intercept_n"] = round(a, 1)
    out["implied_crr"] = round(a / b, 4) if b else None

    def on_line(p):
        pred = a + b * p["grade"] / 100
        return abs(p["force_n"] - pred) <= max(3.0, 0.1 * abs(pred))
    top = max(p["grade"] for p in ok)
    good = [p["grade"] for p in ok if p["grade"] > 0 and on_line(p)]
    fit_top = lin[-1]["grade"]
    first_bad = next((p["grade"] for p in sorted(ok, key=lambda p: p["grade"]) if p["grade"] > fit_top and not on_line(p)), None)
    out["ceiling_pct"] = max(good) if good and first_bad is None else (max([g for g in good if g < first_bad], default=None) if first_bad else None)
    out["ceiling_note"] = (f"tracks to {top:.1f} % (highest tested); set --grade-max {top:.0f}" if first_bad is None
                           else f"stops tracking above {out['ceiling_pct']} % (first off-line at {first_bad} %); set --grade-max {out['ceiling_pct']}")

    zb = next((p for p in pb if p["grade"] == 0 and p["force_n"] is not None), None)
    negs = sorted([p for p in pb if p["grade"] < 0 and p["force_n"] is not None], key=lambda p: -p["grade"])
    if zb and negs:
        rows, floor = [], None
        for p in negs:
            expected = b * (-p["grade"]) / 100
            got = zb["force_n"] - p["force_n"]
            ratio = got / expected if expected else 0
            rows.append({"grade": p["grade"], "drop_n": round(got, 1), "expected_n": round(expected, 1), "ratio": round(ratio, 2)})
            if ratio >= 0.8: floor = p["grade"]
        out["negative"] = rows
        out["grade_floor_pct"] = floor
        if floor is None:
            out["negative_note"] = "NOT honoured: easy gears below k~1 will all feel the same. Set --grade-min 0 and pick a smaller real gear."
        elif floor == negs[-1]["grade"]:
            out["negative_note"] = f"honoured to {floor} % (lowest tested); set --grade-min {floor:.0f}"
        else:
            out["negative_note"] = f"honoured to {floor} %, flattens below; set --grade-min {floor:.0f}"
    else:
        out["negative_note"] = "no data"
    return out


async def step_shift(s: Session, args):
    if not await s.take_control(): return
    vs = VShift(chainring=args.ring, cog=args.cog, m_rider_kg=args.m_rider,
                m_trainer_kg=args.m_trainer or args.m_rider, gain=args.gain,
                grade_min_pct=args.grade_min, grade_max_pct=args.grade_max)
    print(f"  Real gear {args.ring}x{args.cog} (r={vs.r_phys:.2f}). Start gear {vs.gear + 1}/24 (r={vs.ratio():.2f}).")
    print("  Type + (harder) or - (easier) then Enter. q to finish. Keep cadence steady after each shift.")
    shifts = []
    s.marker = f"G{vs.gear + 1}"

    async def send(urgent: bool):
        o = vs.compute(args.route_grade, s.latest.get("speed_kmh", 0.0))
        await s.cp(enc_sim(o["grade_x100"], vs.crr_x10000, vs.cw_x100))
        return o

    stop = asyncio.Event()

    async def ticker():
        while not stop.is_set():
            await s.clock.sleep(0.5)
            o = await send(False)
            d = s.latest
            sat = " MAX" if o["sat_high"] else " MIN" if o["sat_low"] else ""
            print(f"\r  gear {vs.gear + 1:>2}/24  r {vs.ratio():.2f}  k {o['k']:.2f}  grade {o['grade_pct']:+6.1f}%{sat:4}  "
                  f"P {d.get('power', '--'):>4} W  cad {d.get('cadence', '--'):>5}  vvirt {o['virt_speed_kmh']:5.1f}   ",
                  end="", flush=True)

    async def commands():
        if args.script:   # mock/automation: "t:cmd,t:cmd"
            for item in args.script.split(","):
                t, c = item.split(":")
                while s.clock.now() < float(t): await s.clock.sleep(0.2)
                yield c
        else:
            loop = asyncio.get_running_loop()
            while True:
                yield (await loop.run_in_executor(None, sys.stdin.readline)).strip()

    tk = asyncio.create_task(ticker())
    async for c in commands():
        if c == "q": break
        moved = vs.up() if c == "+" else vs.down() if c == "-" else False
        if moved:
            p_before = s.latest.get("power")
            s.marker = f"G{vs.gear + 1}"
            shifts.append({"t": round(s.clock.now(), 2), "to_gear": vs.gear + 1, "dir": c, "p_before": p_before})
            await send(True)
    stop.set(); await tk
    print()
    # latency: time from shift to 63 % of the power change (next shift or +6 s)
    for i, sh in enumerate(shifts):
        t_end = shifts[i + 1]["t"] if i + 1 < len(shifts) else sh["t"] + 6
        seg = [r for r in s.rows if sh["t"] <= r["t"] <= t_end and "power" in r]
        if len(seg) < 4 or sh["p_before"] is None: continue
        p_new = statistics.median(r["power"] for r in seg[-max(2, len(seg) // 4):])
        delta = p_new - sh["p_before"]
        sh["p_after"] = p_new
        if abs(delta) >= max(5.0, 0.05 * abs(sh["p_before"])):
            hit = next((r for r in seg if (r["power"] - sh["p_before"]) / delta >= 0.63), None)
            sh["t63_s"] = round(hit["t"] - sh["t"], 2) if hit else None
    lat = [sh["t63_s"] for sh in shifts if sh.get("t63_s") is not None]
    out = {"ring": args.ring, "cog": args.cog, "m_trainer": vs.m_trainer_kg, "gain": vs.gain,
           "shifts": shifts, "median_t63_s": statistics.median(lat) if lat else None}
    print(f"  {len(shifts)} shifts, median response (63 %) {out['median_t63_s']} s")
    await s.cp(enc_sim(0))
    s.save(out)


STEPS = {"info": (step_info, False), "data": (step_data, False), "control": (step_control, True),
         "erg": (step_erg, True), "sim": (step_sim, True), "shift": (step_shift, True)}


async def run_step(name, args, clock):
    fn, control = STEPS[name]
    link = MockTrainer(clock) if args.mock else BleLink(args.address)
    s = Session(link, clock, name)
    print(f"\n== {name} ==")
    await s.open(control)
    try:
        await fn(s, args)
    finally:
        await s.close()


async def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("step", choices=["scan", "all", *STEPS])
    ap.add_argument("--address", help="trainer address from 'scan' (macOS shows a UUID)")
    ap.add_argument("--mock", action="store_true", help="simulated trainer, no hardware")
    ap.add_argument("--time-scale", type=float, default=1.0, help="mock only: run faster than real time")
    ap.add_argument("--seconds", type=float, default=30)
    ap.add_argument("--targets", default="100,150,200,150,250")
    ap.add_argument("--dwell", type=float, default=30)
    ap.add_argument("--grades", default="0,2,4,6,8,10,12,14,16")
    ap.add_argument("--neg-grades", default="0,-1,-2,-3,-4")
    ap.add_argument("--ring", type=int, default=50)
    ap.add_argument("--cog", type=int, default=17)
    ap.add_argument("--m-rider", type=float, default=80.0, help="rider + bike, kg")
    ap.add_argument("--m-trainer", type=float, default=None, help="from the 'sim' step")
    ap.add_argument("--gain", type=float, default=1.0)
    ap.add_argument("--grade-min", type=float, default=-10.0)
    ap.add_argument("--grade-max", type=float, default=16.0)
    ap.add_argument("--route-grade", type=float, default=0.0)
    ap.add_argument("--script", help="shift step without a keyboard: '10:+,20:+,30:-,40:q'")
    args = ap.parse_args()

    if args.step == "scan":
        await step_scan(args); return
    if not args.mock and not args.address:
        ap.error("--address is required (run 'scan' first) unless --mock")
    clock = Clock(args.time_scale if args.mock else 1.0)
    if args.step == "all":
        for name in ("info", "data", "control", "erg", "sim"):
            await run_step(name, args, clock)
            if not args.mock:
                input("\nPress Enter for the next step (Ctrl+C to stop)... ")
        print("\nNow run 'shift' with --m-trainer from the sim summary.")
        return
    await run_step(args.step, args, clock)


if __name__ == "__main__":
    try:
        asyncio.run(main())
    except KeyboardInterrupt:
        print("\nStopped.")
