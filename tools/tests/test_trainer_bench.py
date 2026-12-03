"""Bench tool analysis against its mock trainer (no BLE, no bleak import)."""
import asyncio
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..', 'trainer_bench'))

import volt_bench as vb  # noqa: E402
from vshift import VShift  # noqa: E402


def test_codec_roundtrip():
    assert vb.enc_power(250) == bytes([0x05, 0xFA, 0x00])
    assert vb.enc_sim(350, 40, 51) == bytes([0x11, 0, 0, 0x5E, 0x01, 0x28, 0x33])
    d = vb.parse_ibd(bytes([0x44, 0x02, 0xB8, 0x0B, 0xB4, 0x00, 0xFA, 0x00, 0x8C]))
    assert d == {"speed_kmh": 30.0, "cadence": 90.0, "power": 250, "hr": 140}


def test_sweep_analysis_recovers_mock_trainer(tmp_path, monkeypatch):
    monkeypatch.setattr(vb, "RUNS", tmp_path)
    args = type("A", (), dict(grades="0,2,4,6,8,10,12,14,16", neg_grades="0,-1,-2,-3,-4", dwell=10))()
    clock = vb.Clock(200.0)

    async def run():
        link = vb.MockTrainer(clock, mass_kg=72.0, grade_floor=-2.0, grade_ceiling=12.0)
        s = vb.Session(link, clock, "sim")
        await s.open(True)
        try:
            await vb.step_sim(s, args)
        finally:
            await s.close()

    asyncio.run(run())
    import json
    out = json.loads(next(tmp_path.glob("*_sim.json")).read_text())
    assert abs(out["m_trainer_kg"] - 72.0) < 1.0
    assert out["ceiling_pct"] == 12.0
    assert out["grade_floor_pct"] == -2.0


def test_vshift_neutral_gear():
    v = VShift(chainring=50, cog=17)
    assert v.gear == 14
    o = v.compute(0.0, 30.0)
    assert abs(o["k"] - 3.03 / (50 / 17)) < 1e-9
