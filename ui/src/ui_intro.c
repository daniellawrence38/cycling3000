/* ui_intro.c: the power-on intro (QUESTIONS Q60), about 3.9 s, skipped by any button or tap.
 *
 * An original, bike-themed title sequence, not a copy of any film's:
 *   A    0-900 ms   a spoked wheel rolls in along a road line and stops in the middle of the screen;
 *   B  900-1500 ms  it grows into a chainring that frames the screen like an aperture, spider arms spinning;
 *   C 1500-2600 ms  inside the aperture a rider sprints across while the light behind them climbs the
 *                   seven power zones, Z1 grey to Z7 purple, with speed streaks going past;
 *   D 2600-3500 ms  the chainring spins out past the screen edge (the aperture opens) onto the wordmark,
 *                   with the zone bar sweeping in under it;
 *   E 3500-3900 ms  it fades to the screen underneath.
 *
 * Everything is drawn from the elapsed time alone (draw_frame), so a frame is the same whatever the frame
 * rate, a slow unit only drops frames, and the screenshot tool can render any moment (ui_intro_frame).
 * Always drawn on black whatever the theme. It lives on lv_layer_top(), above the UI, which builds the
 * Ready screen underneath as usual; the overlay is clickable, so a tap reaches it rather than a button
 * below, and ui_app.c hands it every button press while it runs. */
#include <math.h>
#include <stdio.h>

#include "cc700/zones.h"
#include "ui.h"

#define T_A 900u
#define T_B 1500u
#define T_C 2600u
#define T_D 3500u
#define T_END 3900u

#define W 240
#define H 320
#define CX 120
#define CY 160
#define RING_R 128   /* chainring outer radius when it frames the screen */
#define RING_W 30    /* chainring band */
#define AP_R (RING_R - RING_W) /* the aperture */
#define PI_F 3.14159265f

static lv_obj_t *ov;
static uint32_t t0, t_now;
static int active;

static float clamp01(float x) { return x < 0.f ? 0.f : x > 1.f ? 1.f : x; }
static float phase(uint32_t t, uint32_t a, uint32_t b) { return clamp01((float)((int32_t)t - (int32_t)a) / (float)(b - a)); }
static float ease_out(float x) { return 1.f - (1.f - x) * (1.f - x) * (1.f - x); }
static float ease_in_out(float x) { return x < .5f ? 4.f * x * x * x : 1.f - powf(-2.f * x + 2.f, 3.f) / 2.f; }

static void line(lv_layer_t *l, float x1, float y1, float x2, float y2, int w, uint32_t c, lv_opa_t opa)
{
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.color = lv_color_hex(c);
    d.opa = opa;
    d.width = w;
    d.round_start = d.round_end = 1;
    d.p1.x = (lv_value_precise_t)x1; d.p1.y = (lv_value_precise_t)y1;
    d.p2.x = (lv_value_precise_t)x2; d.p2.y = (lv_value_precise_t)y2;
    lv_draw_line(l, &d);
}

static void ring(lv_layer_t *l, float cx, float cy, float r, int w, uint32_t c, lv_opa_t opa)
{
    if (r < 1.f) return;
    lv_draw_arc_dsc_t d;
    lv_draw_arc_dsc_init(&d);
    d.color = lv_color_hex(c);
    d.opa = opa;
    d.width = w;
    d.radius = (uint16_t)r;
    d.center.x = (int32_t)cx; d.center.y = (int32_t)cy;
    d.start_angle = 0; d.end_angle = 360;
    lv_draw_arc(l, &d);
}

static void disc(lv_layer_t *l, float cx, float cy, float r, uint32_t c, lv_opa_t opa)
{
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = lv_color_hex(c);
    d.bg_opa = opa;
    d.radius = LV_RADIUS_CIRCLE;
    lv_area_t a = {(int32_t)(cx - r), (int32_t)(cy - r), (int32_t)(cx + r), (int32_t)(cy + r)};
    lv_draw_rect(l, &d, &a);
}

static void text(lv_layer_t *l, int y, const lv_font_t *f, uint32_t c, lv_opa_t opa, int spacing, const char *s)
{
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.color = lv_color_hex(c);
    d.opa = opa;
    d.font = f;
    d.align = LV_TEXT_ALIGN_CENTER;
    d.letter_space = spacing;
    d.text = s;
    lv_area_t a = {0, y, W - 1, y + lv_font_get_line_height(f)};
    lv_draw_label(l, &d, &a);
}

/* A spoked road wheel: rim, tyre, hub and n spokes at angle rot (radians). */
static void wheel(lv_layer_t *l, float cx, float cy, float r, float rot, int spokes, uint32_t c, lv_opa_t opa)
{
    int rim = r > 40.f ? (int)(r / 14.f) : 3;
    ring(l, cx, cy, r, rim, c, opa);
    for (int i = 0; i < spokes; i++) {
        float a = rot + 2.f * PI_F * (float)i / (float)spokes;
        line(l, cx, cy, cx + cosf(a) * (r - (float)rim), cy + sinf(a) * (r - (float)rim), 1, c, opa);
    }
    disc(l, cx, cy, r > 40.f ? r / 10.f : 3.f, c, opa);
}

/* The chainring that frames the screen: band, teeth on the outside, five spider arms inside whose length
 * shrinks with arms (1 full, 0 gone). */
static void chainring(lv_layer_t *l, float r, float rot, float arms, uint32_t c)
{
    float band = r * (float)RING_W / (float)RING_R;
    ring(l, CX, CY, r - band / 2.f, (int)band, c, LV_OPA_COVER);
    /* 44 teeth: short thick stubs just outside the band */
    for (int i = 0; i < 44; i++) {
        float a = rot + 2.f * PI_F * (float)i / 44.f;
        float tw = r * 0.05f;
        line(l, CX + cosf(a) * (r - 1.f), CY + sinf(a) * (r - 1.f), CX + cosf(a) * (r + tw), CY + sinf(a) * (r + tw),
             (int)(r * 0.045f) + 2, c, LV_OPA_COVER);
    }
    /* bolt holes on the band */
    for (int i = 0; i < 5; i++) {
        float a = rot + 2.f * PI_F * (float)i / 5.f + 0.3f;
        disc(l, CX + cosf(a) * (r - band / 2.f), CY + sinf(a) * (r - band / 2.f), band * 0.16f, 0x000000, LV_OPA_COVER);
    }
    if (arms > 0.01f) {
        float inner = r - band;
        for (int i = 0; i < 5; i++) {
            float a = rot + 2.f * PI_F * (float)i / 5.f + 0.3f;
            float from = inner * (1.f - arms);
            line(l, CX + cosf(a) * inner, CY + sinf(a) * inner, CX + cosf(a) * from, CY + sinf(a) * from,
                 (int)(band * 0.5f), c, LV_OPA_COVER);
        }
        disc(l, CX, CY, inner * 0.22f * arms, c, LV_OPA_COVER);
    }
}

/* Side view of a rider on a road bike, facing right, drawn around the bottom bracket (bx, by) at scale s.
 * crank is the pedal angle in radians. Original line art: two wheels, a diamond frame, a rider in the
 * drops. */
static void leg(lv_layer_t *l, float px, float py, float bx, float by, float s, float a, uint32_t c, float k)
{
    float pdx = bx + cosf(a) * 7.f * s, pdy = by + sinf(a) * 7.f * s;
    float dx = pdx - px, dy = pdy - py, d = sqrtf(dx * dx + dy * dy);
    float L = 15.5f * s; /* thigh = shin */
    float h = d < 2.f * L ? sqrtf(L * L - d * d / 4.f) : 0.f;
    float mx = px + dx / 2.f, my = py + dy / 2.f;
    float kx = mx + h * dy / d, ky = my - h * dx / d; /* knee forward of the hip-pedal line */
    line(l, px, py, kx, ky, (int)(4.4f * s * k), c, LV_OPA_COVER);
    line(l, kx, ky, pdx, pdy, (int)(3.2f * s * k), c, LV_OPA_COVER);
    line(l, pdx - 2.5f * s, pdy, pdx + 3.5f * s, pdy, (int)(2.f * s * k), c, LV_OPA_COVER); /* shoe */
}

/* Side view of a rider on a road bike, facing right, drawn around the bottom bracket (bx, by) at scale s.
 * crank is the pedal angle in radians. Original line art: two wheels, a diamond frame, a rider low on
 * the drops. The far leg is drawn first, behind the bike. */
static void rider(lv_layer_t *l, float bx, float by, float s, float crank, float wheel_rot, uint32_t c)
{
    float sx = bx - 6.f * s, sy = by - 21.f * s;   /* seat cluster */
    float px = sx - 1.f * s, py = sy - 3.5f * s;   /* hip */
    leg(l, px, py, bx, by, s, crank + PI_F, c, 0.75f);
    float rw = 15.f * s;
    float rx = bx - 23.f * s, fx = bx + 25.f * s, wy = by - 1.f * s;
    wheel(l, rx, wy, rw, wheel_rot, 6, c, LV_OPA_COVER);
    wheel(l, fx, wy, rw, wheel_rot, 6, c, LV_OPA_COVER);
    float hx = bx + 17.f * s, hy = by - 19.f * s;  /* head tube top */
    int fw = (int)(2.4f * s);
    line(l, rx, wy, bx, by, fw, c, LV_OPA_COVER);
    line(l, rx, wy, sx, sy, fw, c, LV_OPA_COVER);
    line(l, bx, by, sx, sy, fw, c, LV_OPA_COVER);
    line(l, sx, sy, hx, hy, fw, c, LV_OPA_COVER);
    line(l, bx, by, hx, hy + 2.f * s, fw, c, LV_OPA_COVER);
    line(l, hx, hy, fx, wy, fw, c, LV_OPA_COVER);
    float bxh = hx + 5.f * s, byh = hy - 1.5f * s; /* bars: stem forward, drops curling down */
    line(l, hx, hy, bxh, byh, fw, c, LV_OPA_COVER);
    line(l, bxh, byh, bxh + 1.5f * s, byh + 5.f * s, fw, c, LV_OPA_COVER);
    line(l, sx - 4.f * s, sy - 1.f * s, sx + 4.f * s, sy - 1.f * s, (int)(2.f * s), c, LV_OPA_COVER); /* saddle */
    float shx = px + 20.f * s, shy = py - 5.5f * s; /* a flat back */
    line(l, px, py, shx, shy, (int)(6.f * s), c, LV_OPA_COVER);
    disc(l, shx + 5.5f * s, shy - 2.5f * s, 3.6f * s, c, LV_OPA_COVER); /* head, low and forward */
    line(l, shx, shy, bxh + 1.f * s, byh + 4.f * s, (int)(2.8f * s), c, LV_OPA_COVER); /* arm */
    leg(l, px, py, bx, by, s, crank, c, 1.f);
    line(l, bx, by, bx + cosf(crank) * 7.f * s, by + sinf(crank) * 7.f * s, (int)(2.f * s), c, LV_OPA_COVER);
}

static void draw_frame(lv_layer_t *l, uint32_t t)
{
    lv_area_t all = {0, 0, W - 1, H - 1};
    lv_draw_rect_dsc_t bg;
    lv_draw_rect_dsc_init(&bg);
    bg.bg_color = lv_color_hex(0x000000);
    lv_draw_rect(l, &bg, &all);

    if (t < T_A) {
        /* A: the wheel rolls in from the left on a road line and settles in the middle */
        float p = ease_out(phase(t, 0, T_A));
        float r = 22.f, x = -30.f + (float)(CX + 30) * p;
        float road = CY + r + 3.f;
        line(l, 0, road, x + r, road, 2, C_MUTED, LV_OPA_COVER);
        wheel(l, x, CY, r, x / r, 8, 0xFFFFFF, LV_OPA_COVER);
        return;
    }
    if (t < T_B) {
        /* B: the wheel grows into the chainring; the road fades, the spokes become spider arms */
        float p = ease_in_out(phase(t, T_A, T_B));
        float r = 22.f + (float)(RING_R - 22) * p;
        float road = CY + r + 3.f;
        lv_opa_t fade = (lv_opa_t)(255.f * (1.f - p));
        if (fade > 8) line(l, 0, road, W, road, 2, C_MUTED, fade);
        float rot = 5.48f + p * 2.6f; /* carries on from where the roll stopped */
        if (p < 0.5f) wheel(l, CX, CY, r, rot, 8, 0xFFFFFF, (lv_opa_t)(255.f * (1.f - 2.f * p)));
        if (p > 0.25f) chainring(l, r, rot, 1.f, (uint32_t)0xD9DEE4);
        return;
    }
    if (t < T_D) {
        float pc = phase(t, T_B, T_C);
        float pd = ease_in_out(phase(t, T_C, T_D));
        /* C: the light behind the rider climbs the zones (Z1..Z7) */
        int z = 1 + (int)(pc * 6.999f);
        if (t >= T_C) z = 7;
        float r = RING_R + pd * 140.f;                 /* D: the ring spins out past the corners */
        float ap = r * (float)AP_R / (float)RING_R;
        disc(l, CX, CY, ap + 2.f, cc_zone_rgb[z], LV_OPA_COVER);
        /* speed streaks, white, moving left; fewer as the aperture opens */
        for (int i = 0; i < 9; i++) {
            float y = (float)CY - 70.f + (float)i * 17.f;
            float x = fmodf((float)W + 40.f - ((float)(t - T_B) * (0.35f + 0.05f * (float)(i % 4))) + (float)(i * 53), (float)W + 80.f) - 40.f;
            line(l, x, y, x + 26.f + (float)(i % 3) * 10.f, y, 2, 0xFFFFFF, (lv_opa_t)(120.f * (1.f - pd)));
        }
        /* the rider sprints across the aperture; in D they hold the middle and the scene opens around them */
        float bx = (float)CX - 150.f + 150.f * ease_out(pc);
        float crank = (float)t * 0.016f;
        rider(l, bx, (float)CY + 22.f, 1.9f, crank, (float)t * -0.03f, 0x000000);
        /* outside the aperture: black, then the ring on top */
        ring(l, CX, CY, 330.f, (int)(330.f - ap), 0x000000, LV_OPA_COVER);
        chainring(l, r, 8.08f + pc * 3.0f + pd * 4.0f, 0.f, 0xD9DEE4);
        if (t >= T_C) {
            /* D: the wordmark comes up through the opening */
            lv_opa_t o = (lv_opa_t)(255.f * clamp01(pd * 2.2f));
            if (o > 4) {
                lv_area_t a = {0, 0, W - 1, H - 1};
                lv_draw_rect_dsc_t dim;
                lv_draw_rect_dsc_init(&dim);
                dim.bg_color = lv_color_hex(0x000000);
                dim.bg_opa = o;
                lv_draw_rect(l, &dim, &a);
            }
        }
        if (t < T_C) return;
    }
    /* D and E: the wordmark and the zone bar */
    float pw = phase(t, T_C + 300u, T_D);
    lv_opa_t o = (lv_opa_t)(255.f * clamp01(pw * 1.5f));
    text(l, 96, &font_c700_30, 0xFFFFFF, o, 6, "CYCLING");
    text(l, 128, &font_c700_76, 0xFFFFFF, o, 0, "3000");
    for (int i = 0; i < 7; i++) {
        float pi = clamp01(pw * 2.f - (float)i * 0.12f);
        if (pi <= 0.f) continue;
        float x = 36.f + (float)i * 24.f;
        lv_draw_rect_dsc_t seg;
        lv_draw_rect_dsc_init(&seg);
        seg.bg_color = lv_color_hex(cc_zone_rgb[i + 1]);
        seg.radius = 2;
        lv_area_t a = {(int32_t)x, 226, (int32_t)(x + 20.f), (int32_t)(226.f + 6.f * pi)};
        lv_draw_rect(l, &seg, &a);
    }
    text(l, 246, &font_b600_12, C_MUTED, o, 3, "CC700 PRO");
}

static void on_draw(lv_event_t *e)
{
    lv_obj_t *o = lv_event_get_target_obj(e);
    lv_layer_t *l = lv_event_get_layer(e);
    draw_frame(l, (uint32_t)(uintptr_t)lv_obj_get_user_data(o));
}

static lv_obj_t *make(lv_obj_t *parent, uint32_t t)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, 0, 0);
    lv_obj_set_size(o, W, H);
    lv_obj_set_clickable(o, true);
    lv_obj_set_scrollable(o, false);
    lv_obj_set_user_data(o, (void *)(uintptr_t)t);
    lv_obj_add_event_cb(o, on_draw, LV_EVENT_DRAW_MAIN, NULL);
    return o;
}

static void finish(void)
{
    if (ov) lv_obj_delete_async(ov); /* may be called from the overlay's own PRESSED event */
    ov = NULL;
    active = 0;
}

static void on_tap(lv_event_t *e)
{
    (void)e;
    ui_intro_skip();
}

void ui_intro_begin(uint32_t now_ms)
{
    finish();
    t0 = t_now = now_ms;
    active = 1;
    ov = make(lv_layer_top(), 0);
    lv_obj_add_event_cb(ov, on_tap, LV_EVENT_PRESSED, NULL);
}

int ui_intro_active(void) { return active; }

void ui_intro_skip(void)
{
    if (active) finish();
}

int ui_intro_step(uint32_t now_ms)
{
    if (!active) return 0;
    t_now = now_ms;
    uint32_t t = now_ms - t0;
    if (t >= T_END) {
        finish();
        return 0;
    }
    lv_obj_set_user_data(ov, (void *)(uintptr_t)t);
    if (t >= T_D)
        lv_obj_set_style_opa(ov, (lv_opa_t)(255u - 255u * (t - T_D) / (T_END - T_D)), 0);
    lv_obj_invalidate(ov);
    return 1;
}

lv_obj_t *ui_intro_frame(lv_obj_t *parent, uint32_t t_ms) { return make(parent, t_ms); }

uint32_t ui_intro_length_ms(void) { return T_END; }
