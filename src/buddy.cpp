#include "buddy.h"

#ifdef BOARD_TDISPLAY_S3

#include <Arduino.h>
#include <ArduinoJson.h>
#include <WiFi.h>
#include <time.h>
#include "app_state.h"
#include "config.h"
#include "hal.h"
#include "pace.h"

// ── PC link ─────────────────────────────────────────────
struct PcState {
    char     model[24] = "";
    char     project[40] = "";
    int      ctx = -1;          // context used, %
    int      cacheLeft = -1;    // seconds at rxMs; 0 = cold, -1 = unknown
    int      cacheTtl = 3600;
    int      open = 0, busy = 0, waiting = 0;
    uint32_t rxMs = 0;
    bool     seen = false;
};
static PcState s_pc;

static bool linked() { return s_pc.seen && millis() - s_pc.rxMs < 15000; }

static void parsePc(const char* line) {
    JsonDocument d;
    if (deserializeJson(d, line)) return;
    strlcpy(s_pc.model, d["model"] | "", sizeof(s_pc.model));
    strlcpy(s_pc.project, d["project"] | "", sizeof(s_pc.project));
    s_pc.ctx       = d["ctx"] | -1;
    s_pc.cacheLeft = d["cache_left"] | -1;
    s_pc.cacheTtl  = d["cache_ttl"] | 3600;
    s_pc.open      = d["open"] | 0;
    s_pc.busy      = d["busy"] | 0;
    s_pc.waiting   = d["waiting"] | 0;
    s_pc.rxMs      = millis();
    s_pc.seen      = true;
}

// ── What a frame shows ──────────────────────────────────
struct Scene {
    UsageData usage;
    PcState   pc;
    bool      link;
    uint32_t  now;
    int       cacheLeft;
    bool      party;
};

// ── Drawing ─────────────────────────────────────────────
static TFT_eSprite g = TFT_eSprite(&lcd);
static bool s_ready = false;

static uint16_t rgb(int r, int gr, int b) { return lcd.color565(r, gr, b); }

struct RGB { uint8_t r, g, b; };
static RGB mix(RGB a, RGB b, float t) {
    t = constrain(t, 0.0f, 1.0f);
    return { uint8_t(a.r + (b.r - a.r) * t), uint8_t(a.g + (b.g - a.g) * t), uint8_t(a.b + (b.b - a.b) * t) };
}
static uint16_t c565(RGB c) { return rgb(c.r, c.g, c.b); }

static const RGB GREEN = {40, 220, 130}, BLUE = {50, 140, 255}, PURPLE = {170, 90, 240}, RED = {255, 60, 70};
static const RGB CORAL = {232, 122, 84}, ICE = {140, 215, 255}, AMBER = {255, 190, 60};
#define COL_BG    rgb(10, 10, 18)
#define COL_PANEL rgb(28, 28, 44)
#define COL_DIM   rgb(130, 130, 160)
#define COL_TEXT  rgb(240, 240, 250)

// green → blue → purple → red along the bar
static RGB heat(float t) {
    if (t < 0.45f) return mix(GREEN, BLUE, t / 0.45f);
    if (t < 0.70f) return mix(BLUE, PURPLE, (t - 0.45f) / 0.25f);
    return mix(PURPLE, RED, (t - 0.70f) / 0.25f);
}

// The built-in 6x8 font is ASCII only: draw the base letter and add the accent
// (or the ñ tilde) by hand. Returns the width drawn.
static int text(int x, int y, const char* s, uint16_t color, int maxChars = 60) {
    g.setTextFont(1);
    g.setTextSize(1);
    g.setTextColor(color);
    int n = 0;
    for (const uint8_t* p = (const uint8_t*)s; *p && n < maxChars; p++, n++) {
        char c = *p;
        int mark = 0;   // 1 acute, 2 tilde
        if (*p == 0xC3 && p[1]) {
            uint8_t u = *++p;
            bool upper = u < 0xA0;
            switch (u | 0x20) {
                case 0xA1: c = 'a'; mark = 1; break;
                case 0xA9: c = 'e'; mark = 1; break;
                case 0xAD: c = 'i'; mark = 1; break;
                case 0xB3: c = 'o'; mark = 1; break;
                case 0xBA: c = 'u'; mark = 1; break;
                case 0xB1: c = 'n'; mark = 2; break;
                default:   c = '?'; break;
            }
            if (upper) c = toupper(c);
        } else if (*p >= 0x80) {
            while ((p[1] & 0xC0) == 0x80) p++;
            c = '?';
        }
        int cx = x + n * 6;
        g.drawChar(c, cx, y);
        if (mark == 1) g.drawLine(cx + 2, y - 1, cx + 3, y - 2, color);
        if (mark == 2) { g.drawFastHLine(cx + 1, y - 2, 2, color); g.drawFastHLine(cx + 3, y - 1, 2, color); }
    }
    return n * 6;
}

static int chars(const char* s) {
    int n = 0;
    for (; *s; s++) if ((*s & 0xC0) != 0x80) n++;
    return n;
}

static void countdown(uint32_t epoch, uint32_t now, char* out, size_t len) {
    if (!epoch || now < PACE_SANE_TIME) { strlcpy(out, "--", len); return; }
    long s = (long)epoch - (long)now;
    if (s <= 0) strlcpy(out, "ya mismo", len);
    else if (s >= 86400) snprintf(out, len, "%ldd %ldh", s / 86400, (s % 86400) / 3600);
    else if (s >= 3600) snprintf(out, len, "%ldh %02ldm", s / 3600, (s % 3600) / 60);
    else snprintf(out, len, "%ldm %02lds", s / 60, s % 60);
}

static void usageBlock(int y, const char* label, float pct, uint32_t reset, uint32_t window, uint32_t now) {
    const int x = 118, w = 196, h = 14;
    const float t = millis() / 1000.0f;

    text(x, y + 8, label, COL_DIM);
    char ps[12];
    if (pct >= 0) snprintf(ps, sizeof(ps), "%.0f%%", pct); else strlcpy(ps, "--", sizeof(ps));
    g.setTextDatum(TR_DATUM);
    g.setTextColor(pct >= 0 ? c565(heat(pct / 100.0f)) : COL_DIM);
    g.drawString(ps, x + w, y - 2, 4);
    g.setTextDatum(TL_DATUM);

    const int by = y + 22;
    g.fillSmoothRoundRect(x, by, w, h, h / 2, COL_PANEL, COL_BG);
    const int fw = pct > 0 ? max(h / 2, (int)(w * min(pct, 100.0f) / 100.0f)) : 0;
    const int sweep = (int)(t * 90) % (w + 60) - 30;   // travelling shine
    const float pulse = pct >= 85 ? (sinf(t * 7) + 1) / 2 : 0;
    for (int i = 0; i < fw; i++) {
        RGB c = heat((float)i / (w - 1));
        int d = abs(i - sweep);
        if (d < 14) c = mix(c, {255, 255, 255}, (14 - d) / 30.0f);
        if (pulse > 0 && i > fw - 12) c = mix(c, {255, 255, 255}, pulse * 0.7f);
        // rounded ends
        int edge = min(i, w - 1 - i), inset = 0;
        if (edge < h / 2) { int dx = h / 2 - edge; inset = h / 2 - (int)sqrtf((float)((h / 2) * (h / 2) - dx * dx)); }
        g.drawFastVLine(x + i, by + inset, h - 2 * inset, c565(c));
        g.drawPixel(x + i, by + inset + 1, c565(mix(c, {255, 255, 255}, 0.45f)));
    }

    char cd[16], line[40];
    countdown(reset, now, cd, sizeof(cd));
    snprintf(line, sizeof(line), "reinicia en %s", cd);
    text(x, by + h + 6, line, COL_DIM);

    // Ring that closes as the reset approaches
    float done = 0;
    if (reset > now && now >= PACE_SANE_TIME && window) done = constrain(1.0f - (float)(reset - now) / window, 0.0f, 1.0f);
    const int rx = x + w - 8, ry = by + h + 9;
    g.drawArc(rx, ry, 8, 5, 0, 360, COL_PANEL, COL_BG, false);
    int deg = (int)(done * 360);
    if (deg > 4) g.drawArc(rx, ry, 8, 5, 180, (180 + deg) % 360, c565(mix(BLUE, GREEN, done)), COL_BG, false);
}

// ── Chispa ──────────────────────────────────────────────
enum Mood { SLEEPING, IDLE, WORKING, WAITING };

static RGB bodyColor(const Scene& s) {
    if (!s.link || s.cacheLeft < 0) return CORAL;
    if (s.cacheLeft == 0) return ICE;
    float f = (float)s.cacheLeft / max(1, s.pc.cacheTtl);
    if (f > 0.5f) return CORAL;
    if (f > 0.2f) return mix(PURPLE, CORAL, (f - 0.2f) / 0.3f);
    return mix(BLUE, PURPLE, f / 0.2f);
}

static void star(int x, int y, int r, uint16_t c) {
    g.fillTriangle(x, y - r, x - r / 3, y, x + r / 3, y, c);
    g.fillTriangle(x, y + r, x - r / 3, y, x + r / 3, y, c);
    g.fillTriangle(x - r, y, x, y - r / 3, x, y + r / 3, c);
    g.fillTriangle(x + r, y, x, y - r / 3, x, y + r / 3, c);
}

static void snowflake(int x, int y, int r, uint16_t c) {
    g.drawLine(x - r, y, x + r, y, c);
    g.drawLine(x - r / 2, y - r, x + r / 2, y + r, c);
    g.drawLine(x + r / 2, y - r, x - r / 2, y + r, c);
}

static void mascot(const Scene& s, Mood mood, bool cold, bool stressed) {
    const float t = millis() / 1000.0f;
    const RGB body = bodyColor(s);
    const uint16_t fill = c565(body);
    const uint16_t dark = c565(mix(body, {0, 0, 0}, 0.75f));

    float bounce = 0;
    if (s.party)             bounce = fabsf(sinf(t * 6)) * 12;
    else if (mood == WORKING) bounce = fabsf(sinf(t * 5.2f)) * 5;
    else if (mood == WAITING) bounce = max(0.0f, sinf(t * 4)) * 9;
    else if (mood == IDLE)    bounce = (sinf(t * 1.6f) + 1) * 1.5f;
    const float breathe = sinf(t * (mood == SLEEPING ? 1.4f : 2.4f)) * (mood == SLEEPING ? 2.5f : 1.0f);

    const int cx = 56 + (cold ? (int)(sinf(t * 38) * 1.6f) : 0);
    const int cy = 92 - (int)bounce;
    const int rx = 34 - (int)breathe, ry = 29 + (int)breathe;

    g.fillEllipse(56, 125, 28 - (int)bounce, 4, rgb(2, 2, 6));

    // flame tuft: flickers faster while working, freezes into an icicle tip when cold
    const float sway = cold ? 0 : sinf(t * (mood == WORKING ? 9 : 2.2f)) * 5;
    const int tall = mood == WORKING ? 24 : mood == SLEEPING ? 13 : 19;
    g.fillTriangle(cx - 12, cy - ry + 6, cx + 13, cy - ry + 6, cx + (int)sway, cy - ry - tall, fill);
    if (!cold)
        g.fillTriangle(cx - 5, cy - ry + 4, cx + 7, cy - ry + 4, cx + (int)(sway * 0.6f), cy - ry - tall / 2,
                       c565(mix(body, AMBER, 0.7f)));

    g.fillEllipse(cx - 15, cy + ry - 2, 9, 5, fill);
    g.fillEllipse(cx + 15, cy + ry - 2, 9, 5, fill);
    g.fillEllipse(cx, cy, rx, ry, fill);
    g.fillEllipse(cx - 17, cy - 14, 7, 4, c565(mix(body, {255, 255, 255}, 0.4f)));   // shine

    // eyes
    const bool blink = fmodf(t, 3.4f) < 0.13f;
    const int ey = cy - 2;
    for (int side = -1; side <= 1; side += 2) {
        int ex = cx + side * 12;
        if (s.party) {                              // ^ ^
            g.drawWideLine(ex - 5, ey + 2, ex, ey - 4, 3, dark, fill);
            g.drawWideLine(ex, ey - 4, ex + 5, ey + 2, 3, dark, fill);
        } else if (mood == SLEEPING || blink) {
            g.drawWideLine(ex - 5, ey, ex + 5, ey, 3, dark, fill);
        } else {
            int look = mood == WORKING ? (int)(sinf(t * 2.5f) * 2) : 0;
            int r = mood == WAITING || cold ? 6 : 5;
            g.fillSmoothCircle(ex + look, ey, r, dark, fill);
            g.fillCircle(ex + look + 2, ey - 2, 1, TFT_WHITE);
        }
        g.fillEllipse(cx + side * 22, cy + 9, 5, 3, c565(mix(body, cold ? BLUE : RED, 0.45f)));
    }

    // mouth
    const int my = cy + 11;
    if (s.party) { g.fillEllipse(cx, my + 1, 7, 6, dark); g.fillRect(cx - 7, my - 5, 15, 5, fill); }
    else if (cold) { for (int i = -8; i < 8; i += 4) { g.drawLine(cx + i, my + 2, cx + i + 2, my - 1, dark); g.drawLine(cx + i + 2, my - 1, cx + i + 4, my + 2, dark); } }
    else if (mood == WAITING) g.fillSmoothCircle(cx, my + 1, 4, dark, fill);
    else if (mood == SLEEPING) g.fillSmoothCircle(cx, my + 1, 2, dark, fill);
    else if (stressed) g.drawWideLine(cx - 6, my + 2, cx + 6, my, 2, dark, fill);
    else { g.drawWideLine(cx - 6, my - 1, cx, my + 3, 2, dark, fill); g.drawWideLine(cx, my + 3, cx + 6, my - 1, 2, dark, fill); }

    // extras
    if (cold) for (int i = 0; i < 5; i++) {
        float f = fmodf(t * 0.35f + i * 0.2f, 1.0f);
        snowflake(10 + i * 23 + (int)(sinf(t * 2 + i) * 4), 28 + (int)(f * 96), 3, c565(ICE));
    }
    if (stressed) {
        float f = fmodf(t * 0.9f, 1.0f);
        int dx = cx + 33, dy = cy - 24 + (int)(f * 18);
        g.fillCircle(dx, dy + 5, 4, c565(ICE));
        g.fillTriangle(dx - 4, dy + 4, dx + 4, dy + 4, dx, dy - 4, c565(ICE));
    }
    if (mood == WORKING && !s.party) for (int i = 0; i < 3; i++) {
        float a = t * 2.2f + i * 2.094f;
        star(cx + (int)(cosf(a) * 46), cy - 28 + (int)(sinf(a) * 9), 4 + (int)(sinf(a) * 2), c565(AMBER));
    }
    if (mood == WAITING && !s.party) {
        int by = 36 + (int)(sinf(t * 5) * 3);
        g.fillSmoothCircle(98, by, 11, c565(AMBER), COL_BG);
        g.fillRect(96, by - 6, 4, 8, COL_BG);
        g.fillRect(96, by + 4, 4, 3, COL_BG);
    }
    if (mood == SLEEPING) for (int i = 0; i < 3; i++) {
        float f = fmodf(t * 0.4f + i / 3.0f, 1.0f);
        g.setTextSize(f > 0.5f ? 2 : 1);
        g.setTextColor(COL_DIM);
        g.drawChar('z', 84 + (int)(f * 18), 66 - (int)(f * 36));
        g.setTextSize(1);
    }
}

// ── Frame ───────────────────────────────────────────────
static void render(const Scene& s) {
    if (!s_ready) { g.setColorDepth(16); g.createSprite(SCREEN_W, SCREEN_H); s_ready = true; }
    g.fillSprite(COL_BG);
    const float t = millis() / 1000.0f;
    const UsageData& u = s.usage;

    Mood mood = IDLE;
    if (s.link) mood = s.pc.waiting ? WAITING : s.pc.busy ? WORKING : s.pc.open ? IDLE : SLEEPING;
    const bool cold = s.link && s.cacheLeft == 0;
    const float worst = u.ok ? max(u.h5, u.d7) : 0;

    // header: only the model in use
    g.fillRect(0, 0, SCREEN_W, 22, COL_PANEL);
    const char* model = s.link && s.pc.model[0] ? s.pc.model : "Claude";
    bool up = true;
    if (strstr(model, "Haiku"))       up = g_models.haikuUp;
    else if (strstr(model, "Sonnet")) up = g_models.sonnetUp;
    else if (strstr(model, "Opus"))   up = g_models.opusUp;
    else if (strstr(model, "Fable"))  up = g_models.fableUp;
    g.fillSmoothCircle(11, 11, 4, c565(up ? GREEN : RED), COL_PANEL);
    g.setTextDatum(TL_DATUM);
    g.setTextColor(COL_TEXT);
    int mw = g.drawString(model, 22, 3, 2);
    if (!up) text(28 + mw, 8, "incidencia", c565(RED));

    char right[40] = "";
    if (s.link) {
        if (s.pc.waiting)        snprintf(right, sizeof(right), "%d te espera%s", s.pc.waiting, s.pc.waiting > 1 ? "n" : "");
        else if (s.pc.busy)      snprintf(right, sizeof(right), "%d trabajando", s.pc.busy);
        else if (s.pc.open)      snprintf(right, sizeof(right), "%d %s", s.pc.open, s.pc.open > 1 ? "sesiones" : "sesión");
        else                     strlcpy(right, "sin sesiones", sizeof(right));
    }
    text(SCREEN_W - 8 - chars(right) * 6, 8, right, s.pc.waiting && s.link ? c565(AMBER) : COL_DIM);

    mascot(s, mood, cold, worst >= 85);

    // cache thermometer under the mascot
    if (s.link && s.cacheLeft >= 0) {
        char line[24];
        if (cold) strlcpy(line, "CACHÉ FRÍA", sizeof(line));
        else if (s.cacheLeft >= 120) snprintf(line, sizeof(line), "caché %d min", s.cacheLeft / 60);
        else snprintf(line, sizeof(line), "caché %d s", s.cacheLeft);
        uint16_t c = c565(bodyColor(s));
        text(56 - chars(line) * 3, 135, line, c);
        g.fillRect(20, 146, 72, 3, COL_PANEL);
        g.fillRect(20, 146, 72 * min(s.cacheLeft, s.pc.cacheTtl) / max(1, s.pc.cacheTtl), 3, c);
    }

    // usage
    if (!u.ok) {
        text(118, 50, "Sin datos de uso", c565(RED));
        text(118, 66, u.error, COL_DIM, 32);
        text(118, 82, "reintentando...", COL_DIM);
    } else if (u.h5 < 0 && u.d7 >= 0) {   // weekly-only account
        usageBlock(26, "SEMANA (uso)", u.d7, u.d7ResetEpoch, PACE_WEEK_SEC, s.now);
        float el = weekElapsedPct(u.d7ResetEpoch, s.now);
        usageBlock(88, "SEMANA (tiempo)", el, u.d7ResetEpoch, PACE_WEEK_SEC, s.now);
    } else {
        usageBlock(26, "5 HORAS", u.h5, u.h5ResetEpoch, 5 * 3600, s.now);
        usageBlock(88, "SEMANA", u.d7, u.d7ResetEpoch, PACE_WEEK_SEC, s.now);
    }

    // footer: project + context, or how to connect the PC
    g.drawFastHLine(0, 153, SCREEN_W, COL_PANEL);
    if (s.link) {
        text(8, 159, s.pc.project, COL_TEXT, 26);
        if (s.pc.ctx >= 0) {
            char line[16];
            snprintf(line, sizeof(line), "%d%%", s.pc.ctx);
            text(174, 159, "contexto", COL_DIM);
            g.fillRect(228, 160, 56, 6, COL_PANEL);
            g.fillRect(228, 160, 56 * constrain(s.pc.ctx, 0, 100) / 100, 6, c565(heat(s.pc.ctx / 100.0f)));
            text(290, 159, line, COL_TEXT);
        }
    } else {
        char line[52];
        snprintf(line, sizeof(line), "sin enlace con el PC   %s", WiFi.localIP().toString().c_str());
        text(8, 159, line, COL_DIM);
    }

    if (s.party) {   // confetti when a window resets
        const RGB colors[] = {GREEN, BLUE, PURPLE, RED, AMBER};
        for (int i = 0; i < 60; i++) {
            int x = (i * 53 + (int)(sinf(t * 2 + i) * 10)) % SCREEN_W;
            int y = (int)(t * (40 + i % 7 * 14) + i * 29) % SCREEN_H;
            g.fillRect(x, y, 3 + i % 3, 3, c565(colors[i % 5]));
        }
    }
}

static Scene liveScene() {
    Scene s;
    s.usage = g_usage;
    s.pc = s_pc;
    s.link = linked();
    s.now = (uint32_t)time(nullptr);
    s.cacheLeft = s_pc.cacheLeft;
    if (s.cacheLeft > 0) s.cacheLeft = max(0, s.cacheLeft - (int)((millis() - s_pc.rxMs) / 1000));

    // A window that drops and moves its reset forward has just reset.
    static float h5 = -1, d7 = -1;
    static uint32_t h5r = 0, d7r = 0, partyUntil = 0;
    if (g_usage.ok) {
        if ((h5r && g_usage.h5ResetEpoch != h5r && g_usage.h5 < h5 - 5) ||
            (d7r && g_usage.d7ResetEpoch != d7r && g_usage.d7 < d7 - 5))
            partyUntil = millis() + 10000;
        h5 = g_usage.h5; d7 = g_usage.d7;
        h5r = g_usage.h5ResetEpoch; d7r = g_usage.d7ResetEpoch;
    }
    s.party = (int32_t)(partyUntil - millis()) > 0;
    return s;
}

void buddyDraw() {
    render(liveScene());
    g.pushSprite(0, 0);
}

void buddyTick() {
    static uint32_t last = 0;
    if (millis() - last < 50) return;
    last = millis();
    buddyDraw();
}

#ifdef CHISPA_SHOT
// Debug only: render a made-up scene and dump the framebuffer over serial.
static void shot(const char* json) {
    JsonDocument d;
    if (deserializeJson(d, json)) return;
    PcState keep = s_pc;
    parsePc(json);
    Scene s = {};
    s.pc = s_pc;
    s_pc = keep;
    s.link = d["link"] | true;
    s.now = 1797060000;
    s.cacheLeft = s.pc.cacheLeft;
    s.party = d["party"] | false;
    s.usage.ok = true;
    s.usage.h5 = d["h5"] | 30.0f;
    s.usage.d7 = d["d7"] | 55.0f;
    s.usage.h5ResetEpoch = s.now + 8040;
    s.usage.d7ResetEpoch = s.now + 3 * 86400 + 7200;
    render(s);
    Serial.print("\nSHOT\n");
    const uint8_t* p = (const uint8_t*)g.getPointer();
    for (size_t left = SCREEN_W * SCREEN_H * 2; left;) {
        size_t n = Serial.write(p, left > 512 ? 512 : left);
        p += n; left -= n;
        if (!n) delay(2);
    }
    Serial.flush();
}
#endif

void buddyBegin() {
    Serial.setRxBufferSize(2048);
    Serial.begin(115200);
}

void buddyPoll() {
    static char line[384];
    static size_t len = 0;
    while (Serial.available()) {
        char c = Serial.read();
        if (c != '\n') {
            if (len < sizeof(line) - 1) line[len++] = c;
            continue;
        }
        line[len] = '\0';
        len = 0;
#ifdef CHISPA_SHOT
        if (!strncmp(line, "shot ", 5)) { shot(line + 5); continue; }
#endif
        parsePc(line);
    }
}

#endif // BOARD_TDISPLAY_S3
