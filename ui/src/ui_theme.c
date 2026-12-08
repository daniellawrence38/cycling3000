/* ui_theme.c: the dark and light palettes, in one place (START-HERE rule 5).
 *
 * Every screen names colours by their dark value (the C_* macros in ui.h, and the zone colours in
 * core/zones.c) and draws them through ui_col(). In the dark theme ui_col is the identity; in the
 * light (daylight) theme it looks the dark value up in the table below. A value that is not in the
 * table (a mixed colour from ui_mix_bg, the 0xFFFFFFFF "no fill" marker) passes through unchanged.
 *
 * Contrast (WCAG 2.x), checked on the host by tools/tests/test_theme_contrast.py, which reads this
 * table: every text pair is at least 4.5:1, large numerals, icons and bars at least 3:1. The fills
 * that carry dark-theme text in C_BG (zone colours, buttons, alerts) carry white text here, so each
 * fill is at least 4.5:1 against white. Edit a light value here and run `make test-py`. */
#include "ui.h"

static int g_theme;

typedef struct { uint32_t dark, light; } pal_t;

/* dark value (the identifier), light value. Keep one entry per line: the contrast test parses them. */
static const pal_t PAL[] = {
    {C_BG, 0xFFFFFF},
    {C_BAR, 0xF1F4F7},
    {C_PANEL, 0xE8ECF1},
    {C_DIV, 0xD5DBE2},
    {C_MUTED, 0x4B5563},
    {C_TEXT, 0x0B0D10},
    {C_STATUS, 0x374151},
    {C_DOT, 0x6B7683},
    {C_BORDER, 0x7B8591},
    {C_ROUTE, 0x1D5FBF},
    {C_CYCLE, 0x0B7A70},
    {C_MAP, 0xEAF0F6},
    {C_GREEN, 0x0F7A3D},
    {C_YELLOW, 0x7A6A00},
    {C_ORANGE, 0xB85400},
    {C_RED, 0xC62828},
    {C_BLUE, 0x1D5FBF},
    {C_RED_TEXT, 0xB91C1C},
    {0x8E9AA6, 0x5B6673}, /* zone 1 grey (core/zones.c) */
    {0xB46BE8, 0x7E3FBF}, /* power zone 7 purple (core/zones.c) */
};
#define PAL_N ((int)(sizeof PAL / sizeof PAL[0]))

void ui_theme_set(int theme) { g_theme = theme == CC_THEME_LIGHT ? CC_THEME_LIGHT : CC_THEME_DARK; }
int ui_theme(void) { return g_theme; }

uint32_t ui_rgb(uint32_t dark_hex)
{
    if (g_theme != CC_THEME_LIGHT) return dark_hex;
    for (int i = 0; i < PAL_N; i++)
        if (PAL[i].dark == dark_hex) return PAL[i].light;
    return dark_hex;
}

lv_color_t ui_col(uint32_t dark_hex) { return lv_color_hex(ui_rgb(dark_hex)); }
