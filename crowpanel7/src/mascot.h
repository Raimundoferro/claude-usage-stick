#pragma once
// Chamy. Body colour = prompt cache temperature (yellow and smoking when the
// context is nearly full); animation = what Claude is doing right now.
#include "gfx.h"

static const RGB GREEN = {40, 220, 130}, BLUE = {50, 140, 255}, PURPLE = {170, 90, 240}, RED = {255, 60, 70};
static const RGB CORAL = {232, 122, 84}, ICE = {140, 215, 255}, AMBER = {255, 190, 60}, YELLOW = {250, 212, 50};
static const RGB WHITE = {255, 255, 255}, BLACK = {0, 0, 0}, SMOKE = {150, 150, 165}, PAPER = {232, 232, 244};
static const RGB METAL = {98, 104, 130}, BACK = {10, 10, 18};

// green → blue → purple → red
static RGB heat(float t) {
    if (t < 0.45f) return mix(GREEN, BLUE, t / 0.45f);
    if (t < 0.70f) return mix(BLUE, PURPLE, (t - 0.45f) / 0.25f);
    return mix(PURPLE, RED, (t - 0.70f) / 0.25f);
}
static RGB cacheColor(int left, int ttl) {
    if (left < 0) return CORAL;
    if (left == 0) return ICE;
    float f = (float)left / max(1, ttl);
    if (f > 0.5f) return CORAL;
    if (f > 0.2f) return mix(PURPLE, CORAL, (f - 0.2f) / 0.3f);
    return mix(BLUE, PURPLE, f / 0.2f);
}

enum Act { SLEEP, IDLE, THINK, CODE, RUN, READ, WEB, AGENTS, TALK, TOOL, WAIT, DONE, OOPS, ACT_COUNT };
static const char* const ACT_NAME[] = {"Durmiendo", "Lista", "Pensando", "Programando", "Ejecutando",
                                       "Leyendo", "Buscando en la web", "Con agentes", "Respondiendo",
                                       "Trabajando", "Te espera", "¡Terminado!", "¡Uy!"};

static Act actFrom(const char* s) {
    static const struct { const char* key; Act act; } map[] = {
        {"think", THINK}, {"code", CODE}, {"run", RUN}, {"read", READ}, {"web", WEB}, {"agents", AGENTS},
        {"talk", TALK}, {"tool", TOOL}, {"wait", WAIT}, {"done", DONE}, {"oops", OOPS}, {"idle", IDLE}};
    for (auto& m : map) if (!strcmp(s, m.key)) return m.act;
    return IDLE;
}

struct Look {
    Act  act = IDLE;
    RGB  body = CORAL;
    bool cold = false;
    int  ctx = -1;        // context used, %
    bool stressed = false;
    bool party = false;   // achievement or limit reset
    bool poked = false;
};

static void star(LGFX_Sprite& g, float x, float y, float r, RGB c) {
    tri(g, x, y - r, x - r / 3, y, x + r / 3, y, c);
    tri(g, x, y + r, x - r / 3, y, x + r / 3, y, c);
    tri(g, x - r, y, x, y - r / 3, x, y + r / 3, c);
    tri(g, x + r, y, x, y - r / 3, x, y + r / 3, c);
}

static void heart(LGFX_Sprite& g, float x, float y, float r, RGB c) {
    disc(g, x - r * 0.5f, y, r * 0.62f, c);
    disc(g, x + r * 0.5f, y, r * 0.62f, c);
    tri(g, x - r * 1.08f, y + r * 0.2f, x + r * 1.08f, y + r * 0.2f, x, y + r * 1.35f, c);
}

static void word(LGFX_Sprite& g, Font& f, const char* s, int x, int y, RGB c) {
    g.setFont(&f.face);
    g.setTextDatum(textdatum_t::middle_center);
    g.setTextColor(c565(c));
    g.drawString(s, x, y);
}

static void gear(LGFX_Sprite& g, float x, float y, float r, float a, RGB c) {
    for (int i = 0; i < 8; i++) {
        const float b = a + i * 0.785f;
        stroke(g, x, y, x + cosf(b) * r * 1.35f, y + sinf(b) * r * 1.35f, r * 0.45f, c);
    }
    disc(g, x, y, r, c);
    disc(g, x, y, r * 0.42f, BACK);
}

static void mini(LGFX_Sprite& g, float x, float y, RGB body) {
    tri(g, x - 6, y - 8, x + 6, y - 8, x + 1, y - 22, body);
    ellipse(g, x, y, 14, 12, body);
    disc(g, x - 5, y - 1, 2.3f, BLACK);
    disc(g, x + 5, y - 1, 2.3f, BLACK);
}

// Draws into a sprite of about 228x224.
static void mascot(LGFX_Sprite& g, const Look& look) {
    const float t = millis() / 1000.0f;
    const Act act = look.act;
    const bool full = look.ctx >= 80, veryFull = look.ctx >= 92;
    RGB body = look.body;
    if (full) body = veryFull ? mix(YELLOW, {255, 120, 40}, (sinf(t * 7) + 1) / 2) : YELLOW;
    const bool cold = look.cold && !full;
    const RGB dark = mix(body, BLACK, 0.78f);

    g.fillSprite(c565(BACK));
    const float cx0 = g.width() / 2, cy0 = 138, k = 2.0f;

    float bounce = 0;
    if (look.party || act == DONE) bounce = fabsf(sinf(t * 6)) * 12;
    else if (act == WAIT)          bounce = max(0.0f, sinf(t * 4)) * 9;
    else if (act == TOOL || act == RUN || act == AGENTS) bounce = fabsf(sinf(t * 5.2f)) * 4;
    else if (act == IDLE)          bounce = (sinf(t * 1.6f) + 1) * 1.5f;
    if (look.poked) bounce += fabsf(sinf(t * 9)) * 9;
    const float breathe = sinf(t * (act == SLEEP ? 1.4f : 2.4f)) * (act == SLEEP ? 2.5f : 1.0f);

    ellipse(g, cx0, cy0 + 33 * k, (30 - bounce) * k, 4 * k, {0, 0, 4}, 0.9f);
    const float cx = cx0 + (cold ? sinf(t * 38) * 3 : act == OOPS ? sinf(t * 30) * 4 : 0);
    const float cy = cy0 - bounce * k;
    const float rx = (34 - breathe) * k, ry = (29 + breathe) * k;

    auto agent = [&](bool front) {
        for (int i = 0; i < 3; i++) {
            const float a = t * 1.3f + i * 2.094f;
            if ((sinf(a) > 0) == front) mini(g, cx0 + cosf(a) * 96, cy0 - 14 + sinf(a) * 38, mix(body, WHITE, 0.15f));
        }
    };
    if (act == AGENTS) agent(false);

    // flame tuft
    const bool busy = act == CODE || act == RUN || act == TOOL || act == THINK;
    const float sway = cold ? 0 : sinf(t * (busy ? 9 : 2.2f)) * 5 * k;
    const float tall = (busy ? 24 : act == SLEEP ? 13 : 19) * k;
    tri(g, cx - 12 * k, cy - ry + 6 * k, cx + 13 * k, cy - ry + 6 * k, cx + sway, cy - ry - tall, body);
    if (!cold)
        tri(g, cx - 5 * k, cy - ry + 5 * k, cx + 7 * k, cy - ry + 5 * k, cx + sway * 0.6f, cy - ry - tall / 2,
            mix(body, AMBER, 0.7f));

    ellipse(g, cx - 15 * k, cy + ry - 2 * k, 9 * k, 5 * k, mix(body, BLACK, 0.12f));
    ellipse(g, cx + 15 * k, cy + ry - 2 * k, 9 * k, 5 * k, mix(body, BLACK, 0.12f));
    ellipse(g, cx, cy, rx, ry, body);
    ellipse(g, cx, cy - 4 * k, rx * 0.86f, ry * 0.8f, mix(body, WHITE, 0.08f), 0.7f);   // volume
    ellipse(g, cx - 17 * k, cy - 14 * k, 7 * k, 4 * k, mix(body, WHITE, 0.5f), 0.85f);  // shine

    // ── eyes ──
    const bool blink = fmodf(t, 3.4f) < 0.13f;
    float lookX = 0, lookY = 0;
    if (act == THINK)      { lookX = 2.2f; lookY = -2.2f; }
    else if (act == CODE)  { lookX = sinf(t * 3) * 1.2f; lookY = 2.2f; }
    else if (act == READ)  { lookX = (fmodf(t, 1.6f) / 1.6f - 0.5f) * 5; lookY = 1.8f; }
    else if (act == IDLE && fmodf(t, 9) > 7) lookX = sinf(t * 2) * 3;
    const float ey = cy - 2 * k;
    for (int side = -1; side <= 1; side += 2) {
        const float ex = cx + side * 12 * k;
        if (look.party || act == DONE || look.poked) {
            stroke(g, ex - 5 * k, ey + 2 * k, ex, ey - 4 * k, 3 * k, dark);
            stroke(g, ex, ey - 4 * k, ex + 5 * k, ey + 2 * k, 3 * k, dark);
        } else if (act == OOPS) {
            stroke(g, ex - 4 * k, ey - 4 * k, ex + 4 * k, ey + 4 * k, 2.5f * k, dark);
            stroke(g, ex - 4 * k, ey + 4 * k, ex + 4 * k, ey - 4 * k, 2.5f * k, dark);
        } else if (act == SLEEP || blink) {
            stroke(g, ex - 5 * k, ey, ex + 5 * k, ey, 2.6f * k, dark);
        } else {
            const float r = (act == WAIT || cold ? 6.3f : 5.5f) * k;
            disc(g, ex + lookX * k, ey + lookY * k, r, dark);
            disc(g, ex + lookX * k + 2 * k, ey + lookY * k - 2 * k, 1.7f * k, WHITE);
            disc(g, ex + lookX * k - 2 * k, ey + lookY * k + 2 * k, 0.8f * k, WHITE, 0.8f);
        }
        ellipse(g, cx + side * 22 * k, cy + 9 * k, 5 * k, 3 * k, mix(body, cold ? BLUE : RED, 0.5f), 0.8f);
    }

    // ── mouth ──
    const float my = cy + 11 * k;
    if (cold) {
        for (int i = -8; i < 8; i += 4) {
            stroke(g, cx + i * k, my + 2 * k, cx + (i + 2) * k, my - k, 1.3f * k, dark);
            stroke(g, cx + (i + 2) * k, my - k, cx + (i + 4) * k, my + 2 * k, 1.3f * k, dark);
        }
    } else if (act == TALK) ellipse(g, cx, my + k, 5 * k, (1.2f + fabsf(sinf(t * 11)) * 4) * k, dark);
    else if (act == WAIT || veryFull) disc(g, cx, my + k, 4 * k, dark);
    else if (act == SLEEP) disc(g, cx, my + k, 2 * k, dark);
    else if (act == THINK) stroke(g, cx - 2 * k, my + k, cx + 6 * k, my, 2 * k, dark);
    else if (look.party || act == DONE) {
        ellipse(g, cx, my, 7 * k, 6 * k, dark);
        ellipse(g, cx, my - 5 * k, 9 * k, 5 * k, body);
    } else if (look.stressed || full || act == OOPS) stroke(g, cx - 6 * k, my + 2 * k, cx + 6 * k, my, 2 * k, dark);
    else {
        stroke(g, cx - 6 * k, my - k, cx - 2 * k, my + 2.5f * k, 2 * k, dark);
        stroke(g, cx - 2 * k, my + 2.5f * k, cx + 2 * k, my + 2.5f * k, 2 * k, dark);
        stroke(g, cx + 2 * k, my + 2.5f * k, cx + 6 * k, my - k, 2 * k, dark);
    }

    // ── what Claude is doing ──
    if (act == THINK) {
        disc(g, 166, 66, 5, PAPER);
        disc(g, 178, 52, 8, PAPER);
        ellipse(g, 188, 24, 34, 21, PAPER);
        for (int i = 0; i < 3; i++) disc(g, 172 + i * 16, 24, 3.5f + 2 * max(0.0f, sinf(t * 5 - i * 1.2f)), METAL);
    } else if (act == CODE) {
        const float top = cy0 + 34, base = cy0 + 76;
        const float lx[] = {cx0 - 50, cx0 + 50, cx0 + 58, cx0 - 58}, ly[] = {top, top, base, base};
        poly(g, lx, ly, 4, METAL);
        disc(g, cx0, (top + base) / 2, 6, body);
        stroke(g, cx0 - 66, base + 3, cx0 + 66, base + 3, 7, mix(METAL, WHITE, 0.25f));
        for (int side = -1; side <= 1; side += 2) {
            const float tap = max(0.0f, sinf(t * 17 + (side > 0 ? 3.14f : 0))) * 8;
            ellipse(g, cx0 + side * 70, base - 6 - tap, 13, 10, mix(body, WHITE, 0.12f));
        }
        static const char* const glyph[] = {"{ }", "</>", ";", "=>"};
        for (int i = 0; i < 4; i++) {
            const float f = fmodf(t * 0.45f + i * 0.25f, 1.0f);
            word(g, B18, glyph[i], (i % 2 ? 24 : 204) + (int)(sinf(t * 2 + i) * 6), 140 - (int)(f * 110),
                 mix(i % 2 ? GREEN : BLUE, BACK, f));
        }
    } else if (act == RUN) {
        gear(g, 188, 36, 17, t * 2.5f, mix(METAL, WHITE, 0.35f));
        gear(g, 206, 72, 10, -t * 4, METAL);
    } else if (act == READ) {
        for (int side = -1; side <= 1; side += 2) {
            const float ex = cx + side * 12 * k;
            for (int i = 0; i < 20; i++) {
                const float a = i * 0.314f, b = a + 0.314f;
                stroke(g, ex + cosf(a) * 18, ey + sinf(a) * 18, ex + cosf(b) * 18, ey + sinf(b) * 18, 3, PAPER);
            }
        }
        stroke(g, cx - 6, ey - 2, cx + 6, ey - 2, 3, PAPER);
        for (int side = -1; side <= 1; side += 2) {
            const float xs[] = {cx0, cx0 + side * 62, cx0 + side * 62, cx0},
                        ys[] = {cy0 + 46, cy0 + 36, cy0 + 74, cy0 + 82};
            poly(g, xs, ys, 4, PAPER);
            for (int i = 0; i < 3; i++)
                stroke(g, cx0 + side * 10, cy0 + 54 + i * 9, cx0 + side * 52, cy0 + 48 + i * 9, 2.5f, METAL);
        }
        stroke(g, cx0, cy0 + 46, cx0, cy0 + 82, 3, METAL);
    } else if (act == WEB) {
        const float x = cx0 + sinf(t * 1.8f) * 66, y = cy0 - 6 + cosf(t * 2.7f) * 16;
        stroke(g, x + 16, y + 16, x + 36, y + 38, 9, METAL);
        disc(g, x, y, 24, {150, 205, 255}, 0.28f);
        for (int i = 0; i < 24; i++) {
            const float a = i * 0.2618f, b = a + 0.2618f;
            stroke(g, x + cosf(a) * 24, y + sinf(a) * 24, x + cosf(b) * 24, y + sinf(b) * 24, 5, PAPER);
        }
    } else if (act == AGENTS) agent(true);
    else if (act == TALK) {
        ellipse(g, 188, 40, 32, 22, PAPER);
        tri(g, 166, 54, 182, 60, 160, 76, PAPER);
        for (int i = 0; i < 3; i++)
            stroke(g, 172, 31 + i * 9, 172 + 32 * fabsf(sinf(t * 3 + i * 1.7f)), 31 + i * 9, 3.5f, METAL);
    } else if (act == TOOL) {
        for (int i = 0; i < 3; i++) {
            const float a = t * 2.2f + i * 2.094f;
            star(g, cx + cosf(a) * 96, cy - 50 + sinf(a) * 16, 8 + sinf(a) * 3, AMBER);
        }
    } else if (act == WAIT) {
        const float y = 40 + sinf(t * 5) * 6;
        disc(g, 196, y, 24, AMBER);
        stroke(g, 196, y - 12, 196, y + 2, 7, BACK);
        disc(g, 196, y + 13, 4, BACK);
    } else if (act == DONE) {
        disc(g, 194, 40, 24, GREEN);
        stroke(g, 182, 41, 191, 50, 7, BACK);
        stroke(g, 191, 50, 207, 31, 7, BACK);
    } else if (act == OOPS) word(g, B46, "?", 196, 42, AMBER);
    else if (act == SLEEP) {
        for (int i = 0; i < 3; i++) {
            const float f = fmodf(t * 0.4f + i / 3.0f, 1.0f);
            word(g, f > 0.5f ? B26 : B18, "z", 170 + (int)(f * 36), 90 - (int)(f * 64), mix({166, 166, 196}, BACK, f * 0.7f));
        }
    }

    // ── mood overlays ──
    if (full) {                                  // nearly out of context: smoke
        const int puffs = veryFull ? 9 : 5;
        for (int i = 0; i < puffs; i++) {
            const float f = fmodf(t * (veryFull ? 0.8f : 0.5f) + (float)i / puffs, 1.0f);
            disc(g, cx + sway + sinf(f * 6 + i) * 14 + (i % 3 - 1) * 10, cy - ry - tall + 8 - f * 46, 6 + f * 13,
                 veryFull ? mix(SMOKE, BLACK, 0.35f) : SMOKE, 0.75f * (1 - f));
        }
    }
    if (cold) for (int i = 0; i < 6; i++) {
        const float f = fmodf(t * 0.3f + i / 6.0f, 1.0f);
        const float x = 14 + i * 40 + sinf(t * 2 + i) * 6, y = 10 + f * 190;
        for (int j = 0; j < 3; j++) {
            const float a = j * 1.047f + t;
            stroke(g, x - cosf(a) * 6, y - sinf(a) * 6, x + cosf(a) * 6, y + sinf(a) * 6, 1.8f, ICE);
        }
    }
    if (look.stressed || act == OOPS) {
        const float f = fmodf(t * 0.9f, 1.0f), x = cx + 33 * k, y = cy - (24 - f * 18) * k;
        disc(g, x, y + 10, 8, ICE);
        tri(g, x - 7.4f, y + 7, x + 7.4f, y + 7, x, y - 9, ICE);
    }
    if (look.poked) for (int i = 0; i < 3; i++) {
        const float f = fmodf(t * 0.9f + i / 3.0f, 1.0f);
        heart(g, 40 + i * 74 + sinf(t * 4 + i) * 6, 80 - f * 70, 9 * (1 - f * 0.5f), {255, 90, 130});
    }
    if (look.party) {
        const RGB colors[] = {GREEN, BLUE, PURPLE, RED, AMBER};
        for (int i = 0; i < 34; i++) {
            const float x = (i * 53 % 228) + sinf(t * 2 + i) * 8;
            const float y = fmodf(t * (40 + i % 7 * 14) + i * 29, 224.0f);
            const float a = t * 4 + i;
            stroke(g, x - cosf(a) * 4, y - sinf(a) * 4, x + cosf(a) * 4, y + sinf(a) * 4, 4, colors[i % 5]);
        }
        // trophy
        ellipse(g, 196, 30, 17, 14, AMBER);
        ellipse(g, 196, 20, 17, 5, mix(AMBER, WHITE, 0.4f));
        stroke(g, 196, 40, 196, 52, 6, AMBER);
        stroke(g, 184, 54, 208, 54, 7, AMBER);
    }
}
