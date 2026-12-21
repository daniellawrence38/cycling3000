#!/usr/bin/env python3
"""Reference matcher for docs/PROTOCOL-EXT.md section 3, and the generator of its fixtures.

    python3 tools/segments/segref.py          rewrite core/tests/fixtures/segments/
    python3 tools/segments/segref.py --check  fail if the committed files differ

Written from the document alone, separately from the C and Kotlin matchers, so that it can catch a
misreading in either. Standard library only.

File format, one item per line, '#' starts a comment:
    P lat_e7 lon_e7          a point of the segment, in order
    F t_ms lat_e7 lon_e7     a GNSS fix
    N t_ms                   a second without a fix
    E start_ms duration_ms   an effort the matcher must report, in order (allow 200 ms on each)
A file without E lines must produce no effort.
"""
import math
import pathlib
import random
import sys

K = 0.0111319491
OUT = pathlib.Path(__file__).resolve().parents[2] / "core/tests/fixtures/segments"
LAT0, LON0 = -320000000, 1160000000


class Matcher:
    def __init__(self, pts):
        self.o = pts[0]
        self.cl = math.cos(math.radians(pts[0][0] / 1e7))
        self.p = [self.xy(q) for q in pts]
        self.cum = [0.0]
        for a, b in zip(self.p, self.p[1:]):
            self.cum.append(self.cum[-1] + math.dist(a, b))
        self.L = self.cum[-1]
        n = len(pts)
        i = next((i for i in range(1, n) if self.cum[i] >= 20), n - 1)
        j = next((j for j in range(n - 2, -1, -1) if self.L - self.cum[j] >= 20), 0)
        self.ds, self.de = self.unit(self.p[0], self.p[i]), self.unit(self.p[j], self.p[-1])
        self.prev, self.active, self.efforts = None, False, []
        self.anchor, self.head = None, None

    def xy(self, q):
        return ((q[1] - self.o[1]) * K * self.cl, (q[0] - self.o[0]) * K)

    @staticmethod
    def unit(a, b):
        d = math.dist(a, b)
        return ((b[0] - a[0]) / d, (b[1] - a[1]) / d)

    def cross(self, g, d, a, b):
        """Fraction of the step a to b at which gate (g, d) is crossed, or None."""
        sa = (a[0] - g[0]) * d[0] + (a[1] - g[1]) * d[1]
        sb = (b[0] - g[0]) * d[0] + (b[1] - g[1]) * d[1]
        if not sa < 0 <= sb:
            return None
        f = -sa / (sb - sa)
        c = (a[0] + f * (b[0] - a[0]), a[1] + f * (b[1] - a[1]))
        if math.dist(c, g) > 25:
            return None
        ways = [(b[0] - a[0], b[1] - a[1])] + ([self.head] if self.head else [])
        return f if any(w[0] * d[0] + w[1] * d[1] >= 0.5 * math.hypot(*w) for w in ways) else None  # cos 60

    def nearest(self, q, lo, hi):
        """The position along the line with the lowest score, or None if nothing is within 40 m."""
        best = None
        for i in range(len(self.p) - 1):
            a, b, ln = self.p[i], self.p[i + 1], self.cum[i + 1] - self.cum[i]
            if self.cum[i + 1] < lo or self.cum[i] > hi or ln == 0:
                continue
            t = ((q[0] - a[0]) * (b[0] - a[0]) + (q[1] - a[1]) * (b[1] - a[1])) / ln / ln
            t = min(max(t, 0, (lo - self.cum[i]) / ln), 1, (hi - self.cum[i]) / ln)
            c = (a[0] + t * (b[0] - a[0]), a[1] + t * (b[1] - a[1]))
            d, at = math.dist(q, c), self.cum[i] + t * ln
            if d > 40:
                continue
            wrong = self.head and (b[0] - a[0]) * self.head[0] + (b[1] - a[1]) * self.head[1] < 0
            score = d + abs(at - self.pos) / 5 + (20 if wrong else 0)
            if best is None or score < best[0]:
                best = (score, at)
        return best and best[1]

    def step(self, t, fix):
        if fix is None:
            if self.active and t - self.on_t >= 10000:
                self.active = False
            return
        q = self.xy(fix)
        if self.anchor is None:
            self.anchor = q
        elif math.dist(self.anchor, q) >= 15:
            self.head, self.anchor = (q[0] - self.anchor[0], q[1] - self.anchor[1]), q
        if self.prev is not None:
            t0, a = self.prev
            dt = t - t0
            if self.active:
                pos = self.nearest(q, self.pos - 50, self.pos + 150 + 30 * dt / 1000)
                if pos is not None:
                    self.pos, self.on_t = pos, t
                    if pos > self.pos_max:
                        self.pos_max = pos
                    if self.pos_max >= self.grow_pos + 20:
                        self.grow_pos, self.grow_t = self.pos_max, t
                f = self.cross(self.p[-1], self.de, a, q) if dt <= 3000 else None
                if f is not None and self.pos_max >= self.L - 60:
                    self.efforts.append((self.start, t0 + f * dt - self.start))
                    self.active = False
                elif t - self.on_t >= 10000 or self.pos < self.pos_max - 100 or t - self.grow_t >= 600000:
                    self.active = False
            if not self.active and dt <= 3000:
                f = self.cross(self.p[0], self.ds, a, q)
                if f is not None:
                    self.active, self.start = True, t0 + f * dt
                    self.pos = self.pos_max = self.grow_pos = 0.0
                    self.on_t = self.grow_t = t
        self.prev = (t, q)


# ---------------------------------------------------------------- tracks, in metres (x east, y north)
def geo(p):
    return (LAT0 + round(p[1] / K), LON0 + round(p[0] / K / math.cos(math.radians(LAT0 / 1e7))))


def walk(path, step):
    """Points every `step` metres along a polyline, with its end."""
    out, need = [path[0]], step
    for a, b in zip(path, path[1:]):
        d, at = math.dist(a, b), 0.0
        while d - at >= need:
            at += need
            out.append((a[0] + (b[0] - a[0]) * at / d, a[1] + (b[1] - a[1]) * at / d))
            need = step
        need -= d - at
    if math.dist(out[-1], path[-1]) > 1:
        out.append(path[-1])
    return out


def ride(path, v, t0=1000370, dt=1000, noise=0.0, seed=1):
    r = random.Random(seed)
    return [(t0 + i * dt, (x + r.gauss(0, noise), y + r.gauss(0, noise)) if noise else (x, y))
            for i, (x, y) in enumerate(walk(path, v * dt / 1000))]


def stop(fixes, after, secs):
    """Stands still for `secs` after fix number `after`."""
    t, p = fixes[after]
    return fixes[:after + 1] + [(t + 1000 * (i + 1), p) for i in range(secs)] + \
        [(u + 1000 * secs, q) for u, q in fixes[after + 1:]]


def lose(fixes, a, b):
    return [(t, None if a <= i < b else p) for i, (t, p) in enumerate(fixes)]


def cases():
    line = [(0, 0), (0, 1200)]
    s = walk(line, 20)
    thru = [(0, -200), (0, 1400)]
    bend = [(0, 0), (0, 400), (300, 700), (300, 760), (0, 1000), (-50, 1500)]
    yield "straight", "7.3 m/s, fixes off the second", s, ride(thru, 7.3)
    yield "bends", "bends, a hairpin and 3 m of noise", walk(bend, 20), \
        ride([(0, -200)] + bend + [(-80, 1800)], 8.1, noise=3)
    yield "repeats", "up, down and up again: two efforts, none on the way down", s, \
        ride(thru + [(0, -200), (0, 1400)], 9.0)
    yield "out-and-back", "the same road ridden only the other way", s, ride(thru[::-1], 9.0)
    yield "beside", "a parallel road 45 m away", s, ride([(45, -200), (45, 1400)], 8.0)
    yield "angle", "joins the start at 40 degrees", s, ride([(-129, -153), (0, 0), (0, 1400)], 8.0)
    yield "crossing", "crosses the start at 75 degrees, then leaves", s, ride([(-290, -78), (290, 78)], 8.0)
    yield "gap-at-start", "no fix for 8 s across the start", s, lose(ride(thru, 8.0), 21, 29)
    yield "gap-inside", "no fix for 6 s in the middle: still counts", s, lose(ride(thru, 8.0), 80, 86)
    yield "gap-long", "no fix for 20 s in the middle: abandoned", s, lose(ride(thru, 8.0), 80, 100)
    yield "stop", "stands still for 60 s: the time counts", s, stop(ride(thru, 8.0), 90, 60)
    yield "detour-short", "60 m off the line for about 5 s", s, \
        ride([(0, -200), (0, 500), (60, 520), (60, 545), (0, 565), (0, 1400)], 8.0)
    yield "detour-long", "120 m off the line for about 40 s", s, \
        ride([(0, -200), (0, 400), (120, 400), (120, 700), (0, 700), (0, 1400)], 8.0)
    yield "turned-back", "turns round at 700 m, then rides it properly", s, \
        ride([(0, -200), (0, 700), (0, -200), (0, 1400)], 8.0)
    yield "short-of-the-end", "turns off 150 m before the end", s, ride([(0, -200), (0, 1050), (400, 1050)], 8.0)
    loop = [(0, 250), (0, 500), (500, 500), (500, 0), (0, 0), (0, 250)]
    yield "loop", "a circuit, two laps: the second starts at the crossing that ends the first", walk(loop, 20), \
        ride([(0, -100)] + loop + loop[1:] + [(0, 420)], 9.3)
    out = [(0, 0), (0, 600), (300, 900)]
    back = out[::-1]
    there = [(0, -200)] + out + back[1:] + [(0, -200)]
    yield "out-and-back-lap", "a lap up a road and down it again, start and end 60 m apart, 3 m of noise", \
        walk(out + back[1:-1] + [(0, 60)], 20), ride(there, 5.3, noise=3)
    r = random.Random(7)
    saved = [(x + r.gauss(0, 2.5), y + r.gauss(0, 2.5)) for x, y in walk(out + back[1:-1] + [(0, 60)], 20)]
    yield "out-and-back-saved", "the same from a GPS track: the two legs a few metres apart", saved, \
        ride(there, 7.1, noise=3, seed=2)
    spur = [(0, 0), (0, 200), (103, 200), (0, 200), (0, 500)]
    yield "spur", "a side road ridden out and back in the middle", walk(spur, 20), \
        ride([(0, -100)] + spur + [(0, 700)], 3.3)
    yield "slow", "8 km/h with 2 m of noise: one step says little about the direction", s, \
        ride(thru, 2.2, noise=2, seed=2)
    yield "lap-cut-short", "the out-and-back lap, but turning round 100 m before the far end", \
        walk([(0, 0), (0, 900), (0, 60)], 20), ride([(0, -200), (0, 800), (0, -200)], 6.1)


def render():
    files = {}
    for name, what, seg, fixes in cases():
        m = Matcher([geo(p) for p in seg])
        out = [f"# {name}: {what}", "# Generated by tools/segments/segref.py; see docs/PROTOCOL-EXT.md 3"]
        out += ["P %d %d" % geo(p) for p in seg]
        for t, p in fixes:
            m.step(t, geo(p) if p else None)
            out.append("F %d %d %d" % (t, *geo(p)) if p else "N %d" % t)
        out += ["E %d %d" % (round(a), round(d)) for a, d in m.efforts]
        files[name + ".txt"] = "\n".join(out) + "\n"
    return files


if __name__ == "__main__":
    files = render()
    if "--check" in sys.argv:
        bad = [n for n, s in files.items() if not (OUT / n).exists() or (OUT / n).read_text() != s]
        sys.exit(f"differs: {bad}" if bad else 0)
    OUT.mkdir(parents=True, exist_ok=True)
    for n, s in files.items():
        (OUT / n).write_text(s)
        print(f"{n:24}", [l for l in s.splitlines() if l[0] == "E"])
