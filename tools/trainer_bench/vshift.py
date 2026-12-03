"""Python port of core/src/vshift.c. Same maths, used by volt_bench.py and to
cross-check the C implementation (core/tests/test_vshift.c)."""
from __future__ import annotations

from dataclasses import dataclass, field

G = 9.80665

TABLE_24 = [
    0.75, 0.87, 0.99, 1.11, 1.23,
    1.38, 1.53, 1.68,
    1.86, 2.04, 2.22, 2.40,
    2.61, 2.82, 3.03, 3.24,
    3.49, 3.74, 3.99, 4.24,
    4.54, 4.84, 5.14,
    5.49,
]


@dataclass
class VShift:
    ratios: list[float] = field(default_factory=lambda: list(TABLE_24))
    chainring: int = 50
    cog: int = 17
    trim: float = 1.0
    gain: float = 1.0
    m_rider_kg: float = 80.0
    m_trainer_kg: float = 80.0
    crr_x10000: int = 40
    cw_x100: int = 51
    grade_min_pct: float = -10.0
    grade_max_pct: float = 16.0
    gear: int = -1  # -1: pick the gear nearest r_phys

    def __post_init__(self):
        if self.gear < 0:
            self.gear = min(range(len(self.ratios)),
                            key=lambda i: abs(self.ratios[i] * self.trim - self.r_phys))

    @property
    def r_phys(self) -> float:
        return self.chainring / self.cog

    def ratio(self) -> float:
        return self.ratios[self.gear] * self.trim

    def up(self) -> bool:
        if self.gear + 1 >= len(self.ratios):
            return False
        self.gear += 1
        return True

    def down(self) -> bool:
        if self.gear == 0:
            return False
        self.gear -= 1
        return True

    def compute(self, route_grade_pct: float, speed_kmh: float) -> dict:
        k_raw = self.ratio() / self.r_phys
        k = 1.0 + self.gain * (k_raw - 1.0)
        v = speed_kmh / 3.6
        crr = self.crr_x10000 / 10000.0
        cw = self.cw_x100 / 100.0
        g = route_grade_pct / 100.0
        f_virt = self.m_rider_kg * G * (crr + g) + cw * k * k * v * v
        f_t = k * f_virt
        g_eff = (f_t - cw * v * v) / (self.m_trainer_kg * G) - crr
        grade = g_eff * 100.0
        sat_high = grade > self.grade_max_pct
        sat_low = grade < self.grade_min_pct
        sent = min(max(grade, self.grade_min_pct), self.grade_max_pct)
        return dict(k=k, grade_pct=grade, grade_x100=int(round_half_away(sent * 100.0)),
                    sat_high=sat_high, sat_low=sat_low, virt_speed_kmh=speed_kmh * k)


def round_half_away(x: float) -> float:
    """Match C lroundf (half away from zero), not Python's banker's rounding."""
    import math
    return math.floor(x + 0.5) if x >= 0 else -math.floor(-x + 0.5)


if __name__ == "__main__":
    # Emit cross-check vectors for core/tests/test_vshift.c
    cases = [
        # (gear, chainring, cog, m_r, m_t, route_grade, speed_kmh)
        (9, 50, 17, 80, 80, 0.0, 30.0),
        (0, 50, 17, 80, 80, 0.0, 15.0),
        (23, 50, 17, 80, 80, 0.0, 45.0),
        (15, 50, 17, 75, 85, 3.0, 25.0),
        (5, 50, 17, 80, 80, 6.0, 12.0),
        (20, 34, 17, 90, 80, -2.0, 40.0),
    ]
    for gear, ch, cog, mr, mt, rg, spd in cases:
        vs = VShift(chainring=ch, cog=cog, m_rider_kg=mr, m_trainer_kg=mt, gear=gear)
        o = vs.compute(rg, spd)
        print(f"    {{{gear}, {ch}, {cog}, {mr}.0f, {mt}.0f, {rg}f, {spd}f, {o['grade_pct']:.4f}f, "
              f"{o['grade_x100']}, {int(o['sat_high'])}, {int(o['sat_low'])}}},")
