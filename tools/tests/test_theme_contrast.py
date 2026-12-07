"""WCAG contrast of the dark and light UI palettes (ui/src/ui.h, ui/src/ui_theme.c).

Reads the palette straight from the C sources so the test cannot drift from the screens. Text pairs
need 4.5:1; large numerals, icons, bars and borders need 3:1. Fills that carry C_BG-coloured text
(zone colours, buttons, alerts, chips) are checked as text on that fill.
"""
import re
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]


def _palette():
    ui_h = (ROOT / "ui/src/ui.h").read_text()
    c = {m.group(1): int(m.group(2), 16) for m in re.finditer(r"#define C_([A-Z_]+) (0x[0-9A-Fa-f]{6})\b", ui_h)}
    dark, light = {}, {}
    src = (ROOT / "ui/src/ui_theme.c").read_text()
    for m in re.finditer(r"\{(C_[A-Z_]+|0x[0-9A-Fa-f]{6}), (0x[0-9A-Fa-f]{6})\}", src):
        key, lv = m.group(1), int(m.group(2), 16)
        if key.startswith("C_"):
            name, dv = key[2:], c[key[2:]]
        else:
            name, dv = "Z" + key[2:], int(key, 16)
        dark[name], light[name] = dv, lv
    return dark, light, (ROOT / "core/src/zones.c").read_text()


def lum(h):
    ch = []
    for s in (16, 8, 0):
        v = ((h >> s) & 255) / 255
        ch.append(v / 12.92 if v <= 0.03928 else ((v + 0.055) / 1.055) ** 2.4)
    return 0.2126 * ch[0] + 0.7152 * ch[1] + 0.0722 * ch[2]


def contrast(a, b):
    la, lb = sorted((lum(a), lum(b)), reverse=True)
    return (la + 0.05) / (lb + 0.05)


DARK, LIGHT, ZONES_C = _palette()

# (foreground, background, minimum, what). Text is 4.5, graphics and large numerals 3.
PAIRS = [
    ("TEXT", "BG", 4.5, "primary text"),
    ("TEXT", "PANEL", 4.5, "text on panel"),
    ("TEXT", "BAR", 4.5, "text on bar"),
    ("MUTED", "BG", 4.5, "labels"),
    ("MUTED", "PANEL", 4.5, "labels on panel"),
    ("MUTED", "BAR", 4.5, "labels on bar"),
    ("STATUS", "BG", 4.5, "ride labels and units"),
    ("STATUS", "BAR", 4.5, "status bar text"),
    ("STATUS", "PANEL", 4.5, "labels on panel"),
    ("BG", "TEXT", 4.5, "primary button text"),
    ("BG", "GREEN", 4.5, "text on green fill"),
    ("BG", "YELLOW", 4.5, "text on yellow fill"),
    ("BG", "ORANGE", 4.5, "text on orange fill"),
    ("BG", "RED", 4.5, "text on red fill"),
    ("BG", "BLUE", 4.5, "text on blue fill"),
    ("BG", "Z8E9AA6", 4.5, "text on zone 1 fill"),
    ("BG", "ZB46BE8", 4.5, "text on zone 7 fill"),
    ("GREEN", "BG", 4.5, "ok text"),
    ("RED_TEXT", "BG", 4.5, "error text"),
    ("RED_TEXT", "PANEL", 4.5, "error text on panel"),
    ("YELLOW", "BG", 4.5, "warning text"),
    ("ORANGE", "BG", 4.5, "high-power numerals / warning"),
    ("ORANGE", "PANEL", 3.0, "orange graphics on panel"),
    ("RED", "BG", 4.5, "numerals"),
    ("BLUE", "BG", 4.5, "zone 2 numerals"),
    ("Z8E9AA6", "BG", 4.5, "zone 1 numerals"),
    ("ZB46BE8", "BG", 4.5, "zone 7 numerals"),
    ("ROUTE", "MAP", 3.0, "route line on map"),
    ("ROUTE", "BG", 3.0, "route on page"),
    ("TEXT", "MAP", 4.5, "map text"),
    ("MUTED", "MAP", 4.5, "map labels"),
    ("DOT", "BG", 3.0, "inactive dots and thin graphics"),
    ("DOT", "PANEL", 3.0, "inactive graphics on panel"),
    ("BORDER", "BG", 3.0, "borders"),
    ("BORDER", "PANEL", 3.0, "borders on panel"),
    ("CYCLE", "BG", 3.0, "accent"),
]

# Decorative or fill pairs the approved dark mockups do not meet; the light theme is held to them
LIGHT_ONLY = {("BG", "Z8E9AA6"), ("BG", "ZB46BE8"), ("DOT", "PANEL"), ("BORDER", "BG"), ("BORDER", "PANEL")}

ZONE_FILLS = ["Z8E9AA6", "BLUE", "GREEN", "YELLOW", "ORANGE", "RED", "ZB46BE8"]


@pytest.mark.parametrize("theme,pal", [("dark", DARK), ("light", LIGHT)])
@pytest.mark.parametrize("fg,bg,minimum,what", PAIRS)
def test_pair(theme, pal, fg, bg, minimum, what):
    if theme == "dark" and (fg, bg) in LIGHT_ONLY:
        pytest.skip("the dark theme is the approved mockup palette; only the light one is held to this")
    got = contrast(pal[fg], pal[bg])
    assert got >= minimum, f"{theme}: {what}: {fg} on {bg} is {got:.2f}:1, needs {minimum}"


def test_table_is_complete():
    for n in ("BG", "BAR", "PANEL", "DIV", "MUTED", "TEXT", "STATUS", "DOT", "BORDER", "ROUTE", "MAP", "GREEN",
              "YELLOW", "ORANGE", "RED", "BLUE", "RED_TEXT"):
        assert n in LIGHT, n
    # every colour core/zones.c hands the UI has a light value
    for h in re.findall(r"0x([0-9A-Fa-f]{6})", ZONES_C):
        h = int(h, 16)
        if h:
            assert h in DARK.values(), f"zone colour {h:06X} missing from ui_theme.c"


def test_light_zone_colours_are_distinguishable():
    """Neighbouring zone fills must differ in hue, not only lightness. Euclidean sRGB distance is a
    coarse but honest check."""
    def dist(a, b):
        return sum(((a >> s & 255) - (b >> s & 255)) ** 2 for s in (16, 8, 0)) ** 0.5
    for i, a in enumerate(ZONE_FILLS):
        for b in ZONE_FILLS[i + 1:]:
            assert dist(LIGHT[a], LIGHT[b]) >= 60, f"{a} and {b} are too close in the light theme"


def test_light_anchor_values():
    assert LIGHT["BG"] == 0xFFFFFF and LIGHT["TEXT"] == 0x0B0D10
    assert DARK["BG"] == 0x0B0D10
