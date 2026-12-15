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

enum Who { CHAMY, MIMO, BIT, LUNA, WHO_COUNT };
static const char* const WHO_NAME[] = {"Chamy", "Mimo", "Bit", "Luna"};
static const char* const WHO_KIND[] = {"una llama", "un gato", "un robot", "una astronauta"};

struct Look {
    Act  act = IDLE;
    Who  who = CHAMY;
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


struct Ctx { LGFX_Sprite* g; float t, cx, cy, k, breathe; Act act; RGB body; bool cold, busy, full, veryFull; };
struct Pose {
    float ey = 0, ex = 0, my = 0, top = 0, topx = 0;
    bool  blush = false;
    float cheekX = 0, cheekY = 0;
    RGB   ink = BLACK, glint = WHITE, mouthBg = BLACK;
};

static void drawChamy(Ctx& c, Pose& p) {
    LGFX_Sprite& g = *c.g; const float k = c.k, cx = c.cx, cy = c.cy;
    const float rx = (34 - c.breathe) * k, ry = (29 + c.breathe) * k;
    const float sway = c.cold ? 0 : sinf(c.t * (c.busy ? 9 : 2.2f)) * 5 * k;
    const float tall = (c.busy ? 24 : c.act == SLEEP ? 13 : 19) * k;
    tri(g, cx - 12 * k, cy - ry + 6 * k, cx + 13 * k, cy - ry + 6 * k, cx + sway, cy - ry - tall, c.body);
    if (!c.cold)
        tri(g, cx - 5 * k, cy - ry + 5 * k, cx + 7 * k, cy - ry + 5 * k, cx + sway * 0.6f, cy - ry - tall / 2,
            mix(c.body, AMBER, 0.7f));
    ellipse(g, cx - 15 * k, cy + ry - 2 * k, 9 * k, 5 * k, mix(c.body, BLACK, 0.12f));
    ellipse(g, cx + 15 * k, cy + ry - 2 * k, 9 * k, 5 * k, mix(c.body, BLACK, 0.12f));
    ellipse(g, cx, cy, rx, ry, c.body);
    ellipse(g, cx, cy - 4 * k, rx * 0.86f, ry * 0.8f, mix(c.body, WHITE, 0.08f), 0.7f);
    ellipse(g, cx - 17 * k, cy - 14 * k, 7 * k, 4 * k, mix(c.body, WHITE, 0.5f), 0.85f);
    p.ey = cy - 2 * k; p.ex = 12 * k; p.my = cy + 11 * k;
    p.top = cy - ry - tall; p.topx = cx + sway;
    p.blush = true; p.cheekX = 22 * k; p.cheekY = cy + 9 * k;
    p.ink = mix(c.body, BLACK, 0.78f); p.glint = WHITE; p.mouthBg = c.body;
}

static void drawMimo(Ctx& c, Pose& p) {
    LGFX_Sprite& g = *c.g; const float k = c.k, cx = c.cx, cy = c.cy, t = c.t;
    const float rx = (33 - c.breathe) * k, ry = (28 + c.breathe) * k;
    const RGB fur = c.body, dark = mix(fur, BLACK, 0.8f), pink = {255, 150, 175};
    const float wag = c.cold ? 0 : sinf(t * (c.busy ? 6 : 2.4f));
    for (int i = 0; i <= 10; i++) {   // tail
        const float s = i / 10.0f;
        disc(g, cx + rx * 0.7f + sinf(s * 2.4f) * 24 * k + wag * s * 6 * k, cy + ry * 0.6f - s * 36 * k, (5.2f - s * 1.2f) * k,
             i == 10 ? mix(fur, WHITE, 0.55f) : mix(fur, BLACK, 0.08f));
    }
    const float tw = fmodf(t, 5.0f) < 0.35f ? sinf(t * 45) * 2.5f * k : 0;
    for (int side = -1; side <= 1; side += 2) {   // ears
        const float tipx = cx + side * 28 * k + (side > 0 ? tw : 0), tipy = cy - ry - 13 * k;
        tri(g, cx + side * 8 * k, cy - ry + 3 * k, cx + side * 33 * k, cy - ry + 14 * k, tipx, tipy, fur);
        tri(g, cx + side * 14 * k, cy - ry + 4 * k, cx + side * 28 * k, cy - ry + 11 * k, cx + side * 26 * k + tw * 0.6f * (side > 0),
            cy - ry - 7 * k, pink, 0.8f);
    }
    ellipse(g, cx - 15 * k, cy + ry - 2 * k, 9 * k, 5 * k, mix(fur, BLACK, 0.12f));
    ellipse(g, cx + 15 * k, cy + ry - 2 * k, 9 * k, 5 * k, mix(fur, BLACK, 0.12f));
    ellipse(g, cx, cy, rx, ry, fur);
    ellipse(g, cx, cy - 4 * k, rx * 0.86f, ry * 0.8f, mix(fur, WHITE, 0.08f), 0.7f);
    for (int i = -1; i <= 1; i++)   // forehead stripes
        stroke(g, cx + i * 6 * k, cy - ry + 3 * k, cx + i * 6 * k, cy - ry + (i ? 9 : 13) * k, 2.4f * k, dark, 0.55f);
    ellipse(g, cx, cy + 9 * k, 13 * k, 8.5f * k, mix(fur, WHITE, 0.6f), 0.9f);   // muzzle
    tri(g, cx - 3 * k, cy + 4 * k, cx + 3 * k, cy + 4 * k, cx, cy + 7.5f * k, pink);
    for (int side = -1; side <= 1; side += 2)   // whiskers
        for (int j = -1; j <= 1; j++)
            stroke(g, cx + side * 14 * k, cy + (9 + j * 2) * k, cx + side * 37 * k, cy + (5 + j * 6) * k + wag * k, 1.3f * k,
                   mix(fur, WHITE, 0.8f), 0.85f);
    ellipse(g, cx - 17 * k, cy - 14 * k, 7 * k, 4 * k, mix(fur, WHITE, 0.5f), 0.7f);
    p.ey = cy - 4 * k; p.ex = 13 * k; p.my = cy + 11.5f * k;
    p.top = cy - ry - 4 * k; p.topx = cx;
    p.ink = dark; p.glint = WHITE; p.mouthBg = mix(fur, WHITE, 0.6f);
}

static void drawBit(Ctx& c, Pose& p) {
    LGFX_Sprite& g = *c.g; const float k = c.k, cx = c.cx, cy = c.cy, t = c.t;
    const float hw = 32 * k, hh = (27 - c.breathe * 0.4f) * k;
    const RGB glass = {12, 14, 24}, metal = mix(METAL, c.body, 0.25f);
    const float ax = cx + (c.cold ? 0 : sinf(t * (c.busy ? 9 : 2)) * 4 * k), ay = cy - hh - 16 * k;
    RGB lamp = GREEN;
    if (c.act == SLEEP)                   lamp = {60, 64, 84};
    else if (c.veryFull || c.act == OOPS) lamp = sinf(t * 12) > 0 ? RED : mix(RED, BLACK, 0.7f);
    else if (c.full)                      lamp = YELLOW;
    else if (c.act == WAIT)               lamp = mix(AMBER, BLACK, 0.5f * (1 - fabsf(sinf(t * 5))));
    else if (c.busy)                      lamp = sinf(t * 10) > 0 ? ICE : BLUE;
    stroke(g, cx, cy - hh + 2 * k, ax, ay, 2.6f * k, metal);
    disc(g, ax, ay, 5.5f * k, lamp);
    disc(g, ax - 1.5f * k, ay - 1.5f * k, 1.8f * k, WHITE, 0.6f);
    rrect(g, cx - hw - 3 * k, cy - 2 * k, 5 * k, 10 * k, 2.5f * k, metal);
    rrect(g, cx + hw + 3 * k, cy - 2 * k, 5 * k, 10 * k, 2.5f * k, metal);
    rrect(g, cx - 14 * k, cy + hh + 2 * k, 10 * k, 4.5f * k, 2.5f * k, metal);
    rrect(g, cx + 14 * k, cy + hh + 2 * k, 10 * k, 4.5f * k, 2.5f * k, metal);
    rrect(g, cx, cy, hw, hh, 11 * k, c.body);
    rrect(g, cx, cy - 4 * k, hw * 0.88f, hh * 0.78f, 9 * k, mix(c.body, WHITE, 0.08f), 0.7f);
    ellipse(g, cx - 22 * k, cy - hh + 7 * k, 7 * k, 2.6f * k, mix(c.body, WHITE, 0.55f), 0.85f);
    rrect(g, cx, cy - 4 * k, 25 * k, 13 * k, 6.5f * k, glass);
    rrect(g, cx, cy + 16 * k, 14 * k, 5.5f * k, 3 * k, glass);
    for (int i = -2; i <= 2; i++) stroke(g, cx + i * 8 * k, cy + 25 * k, cx + i * 8 * k, cy + 27 * k, 1.4f * k, mix(c.body, BLACK, 0.4f));
    p.ey = cy - 4 * k; p.ex = 12 * k; p.my = cy + 15.8f * k;
    p.top = ay - 6 * k; p.topx = ax;
    RGB led = {110, 255, 200};
    if (c.act == OOPS) led = RED; else if (c.act == WAIT) led = AMBER; else if (c.full) led = YELLOW;
    else if (c.cold) led = ICE;
    p.ink = led; p.glint = mix(led, WHITE, 0.75f); p.mouthBg = glass;
}

static void drawLuna(Ctx& c, Pose& p) {
    LGFX_Sprite& g = *c.g; const float k = c.k, cx = c.cx, cy = c.cy, t = c.t;
    const float rx = (33 - c.breathe) * k, ry = (30 + c.breathe) * k;
    const RGB suit = mix(c.body, WHITE, 0.42f), visor = {16, 18, 36};
    rrect(g, cx, cy + 8 * k, 38 * k, 21 * k, 7 * k, mix(c.body, BLACK, 0.4f));   // backpack
    ellipse(g, cx - 15 * k, cy + ry - 2 * k, 9 * k, 5 * k, mix(suit, BLACK, 0.2f));
    ellipse(g, cx + 15 * k, cy + ry - 2 * k, 9 * k, 5 * k, mix(suit, BLACK, 0.2f));
    ellipse(g, cx, cy + ry - 3 * k, 25 * k, 11 * k, mix(suit, BLACK, 0.08f));
    stroke(g, cx + 14 * k, cy - ry + 3 * k, cx + 20 * k, cy - ry - 9 * k, 2.2f * k, METAL);
    disc(g, cx + 20 * k, cy - ry - 10 * k, 3.4f * k, c.busy && sinf(t * 10) > 0 ? ICE : RED);
    ellipse(g, cx, cy, rx, ry, suit);
    ellipse(g, cx, cy - 4 * k, rx * 0.88f, ry * 0.82f, mix(suit, WHITE, 0.12f), 0.7f);
    disc(g, cx - rx + 1 * k, cy + 3 * k, 5 * k, c.body);
    disc(g, cx + rx - 1 * k, cy + 3 * k, 5 * k, c.body);
    ellipse(g, cx, cy - k, 26 * k, 20.5f * k, visor);
    ellipse(g, cx - 2 * k, cy - 4 * k, 22 * k, 15 * k, {30, 36, 74}, 0.8f);
    ellipse(g, cx - 14 * k, cy - 11 * k, 7 * k, 3 * k, WHITE, 0.38f);
    ellipse(g, cx - 6 * k, cy - 14.5f * k, 3 * k, 1.2f * k, WHITE, 0.3f);
    p.ey = cy - 3 * k; p.ex = 11 * k; p.my = cy + 9 * k;
    p.top = cy - ry - 14 * k; p.topx = cx + 20 * k;
    RGB ink = {235, 245, 255};
    if (c.full) ink = YELLOW; else if (c.cold) ink = ICE;
    p.ink = ink; p.glint = visor; p.mouthBg = visor;
}

// Draws into a sprite of about 228x224.
static void mascot(LGFX_Sprite& g, const Look& look) {
    const float t = millis() / 1000.0f;
    const Act act = look.act;
    const bool full = look.ctx >= 80, veryFull = look.ctx >= 92;
    RGB body = look.body;
    if (full) body = veryFull ? mix(YELLOW, {255, 120, 40}, (sinf(t * 7) + 1) / 2) : YELLOW;
    const bool cold = look.cold && !full;

    g.fillSprite(c565(BACK));
    const float cx0 = g.width() / 2, cy0 = 138, k = 2.0f;

    float bounce = 0;
    if (look.party || act == DONE) bounce = fabsf(sinf(t * 6)) * 12;
    else if (act == WAIT)          bounce = max(0.0f, sinf(t * 4)) * 9;
    else if (act == TOOL || act == RUN || act == AGENTS) bounce = fabsf(sinf(t * 5.2f)) * 4;
    else if (act == IDLE)          bounce = (sinf(t * 1.6f) + 1) * (look.who == LUNA ? 3.5f : 1.5f);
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

    const bool busy = act == CODE || act == RUN || act == TOOL || act == THINK;
    Ctx c{&g, t, cx, cy, k, breathe, act, body, cold, busy, full, veryFull};
    Pose p;
    switch (look.who) {
        case MIMO: drawMimo(c, p); break;
        case BIT:  drawBit(c, p);  break;
        case LUNA: drawLuna(c, p); break;
        default:   drawChamy(c, p);
    }
    const RGB dark = p.ink;
    const float ey = p.ey;

    // ── eyes ──
    const bool blink = fmodf(t, 3.4f) < 0.13f;
    float lookX = 0, lookY = 0;
    if (act == THINK)      { lookX = 2.2f; lookY = -2.2f; }
    else if (act == CODE)  { lookX = sinf(t * 3) * 1.2f; lookY = 2.2f; }
    else if (act == READ)  { lookX = (fmodf(t, 1.6f) / 1.6f - 0.5f) * 5; lookY = 1.8f; }
    else if (act == IDLE && fmodf(t, 9) > 7) lookX = sinf(t * 2) * 3;
    for (int side = -1; side <= 1; side += 2) {
        const float ex = cx + side * p.ex;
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
            disc(g, ex + lookX * k + 2 * k, ey + lookY * k - 2 * k, 1.7f * k, p.glint);
            disc(g, ex + lookX * k - 2 * k, ey + lookY * k + 2 * k, 0.8f * k, p.glint, 0.8f);
        }
        if (p.blush) ellipse(g, cx + side * p.cheekX, p.cheekY, 5 * k, 3 * k, mix(body, cold ? BLUE : RED, 0.5f), 0.8f);
    }

    // ── mouth ──
    const float my = p.my;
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
        ellipse(g, cx, my - 5 * k, 9 * k, 5 * k, p.mouthBg);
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
            const float ex = cx + side * p.ex;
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
            disc(g, p.topx + sinf(f * 6 + i) * 14 + (i % 3 - 1) * 10, p.top + 8 - f * 46, 6 + f * 13,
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
