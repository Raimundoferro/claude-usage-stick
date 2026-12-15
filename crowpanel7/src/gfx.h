#pragma once
// Anti-aliased shapes and fonts for 16-bit sprites.
#include "hw.h"
#include "fonts.h"

struct RGB { uint8_t r, g, b; };
static constexpr uint16_t rgb(int r, int g, int b) { return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3); }
static uint16_t c565(RGB c) { return rgb(c.r, c.g, c.b); }
static RGB mix(RGB a, RGB b, float t) {
    t = constrain(t, 0.0f, 1.0f);
    return { uint8_t(a.r + (b.r - a.r) * t), uint8_t(a.g + (b.g - a.g) * t), uint8_t(a.b + (b.b - a.b) * t) };
}

// Blend c over the sprite pixel. The sprite stores RGB565 byte-swapped.
static inline void blend(uint16_t* p, RGB c, float a) {
    if (a <= 0.004f) return;
    if (a >= 0.996f) { *p = __builtin_bswap16(c565(c)); return; }
    const uint16_t v = __builtin_bswap16(*p);
    const int r = (v >> 8) & 0xF8, g = (v >> 3) & 0xFC, b = (v << 3) & 0xF8;
    *p = __builtin_bswap16(rgb(r + (int)((c.r - r) * a), g + (int)((c.g - g) * a), b + (int)((c.b - b) * a)));
}

static void ellipse(LGFX_Sprite& s, float cx, float cy, float rx, float ry, RGB c, float alpha = 1) {
    if (rx < 0.5f || ry < 0.5f) return;
    uint16_t* buf = (uint16_t*)s.getBuffer();
    const int w = s.width(), h = s.height();
    const int x0 = max(0, (int)(cx - rx - 1)), x1 = min(w - 1, (int)(cx + rx + 1));
    const int y0 = max(0, (int)(cy - ry - 1)), y1 = min(h - 1, (int)(cy + ry + 1));
    const float inner = max(0.0f, 1 - 1.5f / min(rx, ry)), in2 = inner * inner;
    for (int y = y0; y <= y1; y++) {
        const float dy = y - cy, ny = dy / ry, ny2 = ny * ny;
        for (int x = x0; x <= x1; x++) {
            const float dx = x - cx, nx = dx / rx, k2 = nx * nx + ny2;
            float cov = 1;
            if (k2 > in2) {
                const float k0 = sqrtf(k2), k1 = sqrtf((nx / rx) * (nx / rx) + (ny / ry) * (ny / ry));
                cov = constrain(0.5f - (k1 > 0 ? k0 * (k0 - 1) / k1 : -1), 0.0f, 1.0f);
            }
            blend(&buf[y * w + x], c, cov * alpha);
        }
    }
}

static void disc(LGFX_Sprite& s, float cx, float cy, float r, RGB c, float alpha = 1) {
    ellipse(s, cx, cy, r, r, c, alpha);
}

// Convex polygon, up to 4 corners, any winding.
static void poly(LGFX_Sprite& s, const float* xs, const float* ys, int n, RGB c, float alpha = 1) {
    float nx[4], ny[4], area = 0, minx = 1e9, miny = 1e9, maxx = -1e9, maxy = -1e9;
    for (int i = 0; i < n; i++) {
        const int j = (i + 1) % n;
        area += xs[i] * ys[j] - xs[j] * ys[i];
        minx = min(minx, xs[i]); maxx = max(maxx, xs[i]);
        miny = min(miny, ys[i]); maxy = max(maxy, ys[i]);
    }
    const float sign = area > 0 ? 1 : -1;
    for (int i = 0; i < n; i++) {
        const int j = (i + 1) % n;
        const float ex = xs[j] - xs[i], ey = ys[j] - ys[i], len = sqrtf(ex * ex + ey * ey);
        nx[i] = len > 0 ? sign * ey / len : 0;
        ny[i] = len > 0 ? -sign * ex / len : 0;
    }
    uint16_t* buf = (uint16_t*)s.getBuffer();
    const int w = s.width(), h = s.height();
    for (int y = max(0, (int)miny - 1); y <= min(h - 1, (int)maxy + 1); y++)
        for (int x = max(0, (int)minx - 1); x <= min(w - 1, (int)maxx + 1); x++) {
            float d = -1e9;
            for (int i = 0; i < n; i++) d = max(d, (x - xs[i]) * nx[i] + (y - ys[i]) * ny[i]);
            blend(&buf[y * w + x], c, constrain(0.5f - d, 0.0f, 1.0f) * alpha);
        }
}

static void tri(LGFX_Sprite& s, float x0, float y0, float x1, float y1, float x2, float y2, RGB c, float a = 1) {
    const float xs[] = {x0, x1, x2}, ys[] = {y0, y1, y2};
    poly(s, xs, ys, 3, c, a);
}

// Thick line with round ends.
static void stroke(LGFX_Sprite& s, float x0, float y0, float x1, float y1, float width, RGB c, float alpha = 1) {
    uint16_t* buf = (uint16_t*)s.getBuffer();
    const int w = s.width(), h = s.height();
    const float r = width / 2, ex = x1 - x0, ey = y1 - y0, len2 = ex * ex + ey * ey;
    for (int y = max(0, (int)(min(y0, y1) - r - 1)); y <= min(h - 1, (int)(max(y0, y1) + r + 1)); y++)
        for (int x = max(0, (int)(min(x0, x1) - r - 1)); x <= min(w - 1, (int)(max(x0, x1) + r + 1)); x++) {
            const float t = len2 > 0 ? constrain(((x - x0) * ex + (y - y0) * ey) / len2, 0.0f, 1.0f) : 0;
            const float dx = x - x0 - ex * t, dy = y - y0 - ey * t;
            blend(&buf[y * w + x], c, constrain(r + 0.5f - sqrtf(dx * dx + dy * dy), 0.0f, 1.0f) * alpha);
        }
}

// ── Fonts ───────────────────────────────────────────────
struct Font {
    lgfx::VLWfont      face;
    lgfx::PointerWrapper data;
    void load(const uint8_t* src) { data.set(src); face.loadFont(&data); }
};
static Font F14, F18, B18, B26, B46, CLOCK_FONT;

static void loadFonts() {
    F14.load(VLW_F14); F18.load(VLW_F18); B18.load(VLW_B18);
    B26.load(VLW_B26); B46.load(VLW_B46); CLOCK_FONT.load(VLW_CLOCK);
}

// Rounded rectangle centred on (cx, cy), half sizes hw and hh.
static void rrect(LGFX_Sprite& s, float cx, float cy, float hw, float hh, float r, RGB c, float alpha = 1) {
    uint16_t* buf = (uint16_t*)s.getBuffer();
    const int w = s.width(), h = s.height();
    for (int y = max(0, (int)(cy - hh - 1)); y <= min(h - 1, (int)(cy + hh + 1)); y++)
        for (int x = max(0, (int)(cx - hw - 1)); x <= min(w - 1, (int)(cx + hw + 1)); x++) {
            const float dx = fabsf(x - cx) - (hw - r), dy = fabsf(y - cy) - (hh - r);
            const float d = sqrtf(max(dx, 0.0f) * max(dx, 0.0f) + max(dy, 0.0f) * max(dy, 0.0f)) + min(max(dx, dy), 0.0f) - r;
            blend(&buf[y * w + x], c, constrain(0.5f - d, 0.0f, 1.0f) * alpha);
        }
}
