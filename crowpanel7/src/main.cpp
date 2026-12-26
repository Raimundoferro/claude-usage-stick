#include <ArduinoJson.h>
#include <Preferences.h>
#include <time.h>
#include "hw.h"
#include "mascot.h"
#include "anim.h"

static Panel lcd;
static Preferences prefs;

// ── Data from the PC ────────────────────────────────────
struct Session {
    String id, name, model, why;
    char state = 'i';          // w waiting, b busy, i idle
    Act  act = IDLE;
    String branch, ask, task;
    int    dirty = 0, secs = -1, done = 0, total = 0, added = -1, removed = 0;
    float  usd = -1;
    int  ctx = -1, cacheLeft = -1, ttl = 3600, agents = 0;   // agents: how many are running for this session
};
// A sub-agent of one of the open sessions
struct Agent {
    String project, type, task, model, target;
    bool running = false;
    Act  act = THINK;
    int  secs = 0;
    long tok = 0;
    float usd = -1;
};
static const int MAX_SESSIONS = 4, MAX_AGENTS = 8, SLOTS = 84;   // 84 slots of 2 h = one week

static struct {
    uint32_t t = 0;            // local time, seconds since 1970
    float    h5 = -1, d7 = -1;
    int32_t  h5Left = -1, d7Left = -1;
    String   model, project, target, achievement;
    Act      act = IDLE;
    String   focus;
    int32_t  eta5 = -1;
    int      todayReplies = -1, todayProjects = 0, streak = 0;
    long     todayTokens = 0;
    int      cacheLeft = -1, ttl = 3600, ctx = -1;
    int      n = 0, total = 0, busy = 0, waiting = 0;
    Session  s[MAX_SESSIONS];
    Agent    ag[MAX_AGENTS];
    int      nag = 0, agRunning = 0, agFinished = 0;   // totals count every agent, also those not sent
    long     agTokens = 0;
    float    agCost = 0;
    int8_t   hist7[SLOTS], hist5[SLOTS];
    uint32_t rxMs = 0;
    bool     seen = false;
} pc;

static bool linked() { return pc.seen && millis() - pc.rxMs < 15000; }
static int32_t since() { return pc.seen ? (millis() - pc.rxMs) / 1000 : 0; }
static int32_t left(int32_t v) { return v < 0 ? v : max<int32_t>(0, v - since()); }

#ifdef CHISPA_SHOT
#include <soc/gdma_struct.h>
#include <soc/gdma_channel.h>
static uint32_t udfSeen = 0, udfL3 = 0, udfSince = 0;
static int gdmaCh = -1;
static void udfPoll() {
    if (gdmaCh < 0) {
        for (int c = 0; c < 5 && gdmaCh < 0; c++)
            if (GDMA.channel[c].out.peri_sel.sel == SOC_GDMA_TRIG_PERIPH_LCD0) gdmaCh = c;
        if (gdmaCh < 0) return;
    }
    auto& raw = GDMA.channel[gdmaCh].out.int_raw;
    if (raw.outfifo_udf_l1) { udfSeen++; GDMA.channel[gdmaCh].out.int_clr.outfifo_udf_l1 = 1; }
    if (raw.outfifo_udf_l3) { udfL3++;   GDMA.channel[gdmaCh].out.int_clr.outfifo_udf_l3 = 1; }
}
static int stripRows = 8, stripGap = 400, animMs = 40;
#else
static inline void udfPoll() {}
static const int stripRows = 8, stripGap = 400, animMs = 40;
#endif

#ifdef CHISPA_SHOT
static int wantPage = -1, forceAnim = -1;
#endif

static void parse(const String& line) {
#ifdef CHISPA_SHOT
    if (line.startsWith("udf")) {   // report and restart the underrun counter
        Serial.printf("\nUDF l1=%u l3=%u in %u ms rows=%d gap=%d\n", udfSeen, udfL3, (unsigned)(millis() - udfSince), stripRows, stripGap);
        udfSeen = udfL3 = 0; udfSince = millis();
        return;
    }
    if (line.startsWith("hog")) {   // positive control: saturate PSRAM for 3 s
        static uint8_t* a = (uint8_t*)ps_malloc(200000); static uint8_t* b = (uint8_t*)ps_malloc(200000);
        const uint32_t t0 = millis(); int n = 0;
        while (millis() - t0 < 3000) { memcpy(a, b, 200000); n++; if ((n & 3) == 0) udfPoll(); }
        udfPoll();
        return;
    }
    if (line.startsWith("cfg")) {   // cfg rows gap_us anim_ms beeps
        int beeps = 0;
        sscanf(line.c_str() + 3, "%d %d %d %d", &stripRows, &stripGap, &animMs, &beeps);
        for (int i = 0; i < beeps; i++) { stc(246); delay(120); stc(247); delay(200); }
        return;
    }
    if (line.startsWith("shot")) {
        static uint16_t row[800], out[800];
        int rx = 0, ry = 0, rw = 800, rh = 480, step = 2;
        if (sscanf(line.c_str() + 4, "%d %d %d %d", &rx, &ry, &rw, &rh) == 4) step = 1;
        Serial.print("\nSHOT\n");
        for (int y = ry; y < ry + rh; y += step) {
            lcd.readRect(rx, y, rw, 1, (lgfx::rgb565_t*)row);
            for (int x = 0; x < rw / step; x++) out[x] = row[step * x];
            Serial.write((const uint8_t*)out, rw / step * 2);
        }
        return;
    }
#endif
    JsonDocument d;
    if (deserializeJson(d, line)) return;
#ifdef CHISPA_SHOT
    if (d["page"].is<int>()) { wantPage = d["page"]; return; }
    if (d["anim"].is<int>()) { forceAnim = d["anim"]; return; }
    if (d["mascot"].is<int>()) { animSelect(d["mascot"]); return; }
#endif
    if (d["hw"].is<JsonArray>()) {
        for (int i = 0; i < SLOTS; i++) {
            pc.hist7[i] = d["hw"][i] | -1;
            pc.hist5[i] = d["hh"][i] | -1;
        }
        return;
    }
    if (!d["t"].is<uint32_t>()) return;
    pc.t = d["t"];
    pc.h5 = d["h5"] | -1.0f;          pc.d7 = d["d7"] | -1.0f;
    pc.h5Left = d["h5_left"] | -1;    pc.d7Left = d["d7_left"] | -1;
    pc.model = d["model"] | "";
    pc.project = d["pn"] | "";
    pc.target = d["actx"] | "";
    pc.achievement = d["ach"] | "";
    pc.act = actFrom(d["act"] | "idle");
    pc.ctx = d["ctx"] | -1;
    pc.focus = d["focus"] | "";
    pc.eta5 = d["eta5"] | -1;
    pc.todayReplies = d["today"]["tr"] | -1;
    pc.todayTokens = d["today"]["tk"] | 0L;
    pc.todayProjects = d["today"]["tp"] | 0;
    pc.streak = d["today"]["streak"] | 0;
    pc.cacheLeft = d["cache_left"] | -1;
    pc.ttl = d["cache_ttl"] | 3600;
    pc.total = d["open"] | 0;  pc.busy = d["busy"] | 0;  pc.waiting = d["waiting"] | 0;
    pc.n = 0;
    for (JsonObject o : d["s"].as<JsonArray>()) {
        if (pc.n == MAX_SESSIONS) break;
        Session& s = pc.s[pc.n++];
        s.id = o["id"] | "";   s.name = o["n"] | "";   s.model = o["m"] | "";  s.why = o["why"] | "";
        s.state = (o["st"] | "i")[0];
        s.act = actFrom(o["a"] | "idle");
        s.branch = o["br"] | "";  s.dirty = o["dirty"] | 0;  s.ask = o["ask"] | "";  s.secs = o["secs"] | -1;
        s.task = o["task"] | "";  s.done = o["done"] | 0;     s.total = o["total"] | 0;
        s.added = o["add"] | -1;  s.removed = o["del"] | 0;   s.usd = o["usd"] | -1.0f;
        s.ctx = o["ctx"] | -1; s.cacheLeft = o["cl"] | -1; s.ttl = o["ttl"] | 3600;
        s.agents = o["na"] | 0;
    }
    pc.nag = 0;
    for (JsonObject o : d["ag"].as<JsonArray>()) {
        if (pc.nag == MAX_AGENTS) break;
        Agent& a = pc.ag[pc.nag++];
        a.project = o["n"] | "";  a.type = o["t"] | "";  a.task = o["d"] | "";
        a.model = o["m"] | "";   a.target = o["x"] | "";  a.running = (o["r"] | 0) != 0;
        a.act = actFrom(o["a"] | "think");  a.secs = o["secs"] | 0;  a.tok = o["tok"] | 0L;  a.usd = o["usd"] | -1.0f;
    }
    pc.agRunning = d["agt"]["r"] | 0;  pc.agFinished = d["agt"]["f"] | 0;
    pc.agTokens = d["agt"]["tk"] | 0L;  pc.agCost = d["agt"]["usd"] | 0.0f;
    pc.rxMs = millis();
    pc.seen = true;
}

static void readPc() {
    static String line;
    while (Serial.available()) {
        char c = Serial.read();
        if (c == '\n') { if (line.length()) parse(line); line = ""; }
        else if (line.length() < 7600) line += c;
    }
}

// ── Drawing helpers ─────────────────────────────────────
// ── Pushing to the panel ──
// The frame buffer lives in PSRAM and the panel reads it by DMA over the same
// bus the CPU writes through. One long burst of writes starves that DMA and the
// image jumps, so sprites go out in thin strips with a short pause between them.

static void blitClipped(LGFX_Sprite& s, int x, int y, int rows) {
    const int w = s.width();
    for (int r = 0; r < rows; r += max(1, stripRows)) {
        lcd.setClipRect(x, y + r, w, min(max(1, stripRows), rows - r));
        s.pushSprite(x, y);
        if (stripGap) delayMicroseconds(stripGap);
        udfPoll();
    }
    lcd.clearClipRect();
}

static void blit(LGFX_Sprite& s, int x, int y) {
    if (stripRows <= 0) { s.pushSprite(x, y); udfPoll(); return; }
    const int w = s.width(), h = s.height();
    for (int r = 0; r < h; r += stripRows) {
        lcd.setClipRect(x, y + r, w, min(stripRows, h - r));
        s.pushSprite(x, y);
        if (stripGap) delayMicroseconds(stripGap);
        udfPoll();
    }
    lcd.clearClipRect();
}

// Animated sprite: send only the pixels that changed since the last frame.
// Most of Chamy's body does not move, so a frame costs a fraction of a full push.
static uint16_t* prevFrame = nullptr;
static bool prevValid = false;
static int prevX = -1, prevY = -1;

static void blitDiff(LGFX_Sprite& s, int x, int y) {
    const int w = s.width(), h = s.height();
    uint16_t* cur = (uint16_t*)s.getBuffer();
    if (!prevFrame) prevFrame = (uint16_t*)heap_caps_malloc(w * h * 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!prevFrame || !prevValid || x != prevX || y != prevY) {
        blit(s, x, y);
        if (prevFrame) { memcpy(prevFrame, cur, w * h * 2); prevValid = true; prevX = x; prevY = y; }
        return;
    }
    int sent = 0;
    for (int r = 0; r < h; r++) {
        uint16_t* a = cur + r * w; uint16_t* b = prevFrame + r * w;
        bool any = false;
        for (int c = 0; c < w;) {
            if (a[c] == b[c]) { c++; continue; }
            int start = c, end = c, gap = 0;
            for (; c < w && gap < 16; c++) { if (a[c] != b[c]) { end = c; gap = 0; } else gap++; }
            lcd.pushImage(x + start, y + r, end - start + 1, 1, (const lgfx::swap565_t*)(a + start));
            any = true;
        }
        if (any) { memcpy(b, a, w * 2); if ((++sent & 7) == 0) { delayMicroseconds(stripGap); udfPoll(); } }
    }
}

static LGFX_Sprite header(&lcd), side(&lcd), body(&lcd), full(&lcd), tabs(&lcd);

static const uint16_t BG = rgb(10, 10, 18), PANEL = rgb(28, 28, 44), ROW = rgb(21, 21, 34),
                      DIM = rgb(166, 166, 196), TEXT = rgb(240, 240, 250), AMBERC = rgb(255, 190, 60),
                      GOOD = rgb(40, 220, 130), INFO = rgb(143, 192, 255);

static void text(LGFX_Sprite& g, const String& s, int x, int y, uint16_t color, Font& font = F18,
                 textdatum_t datum = textdatum_t::top_left) {
    g.setFont(&font.face);
    g.setTextDatum(datum);
    g.setTextColor(color);
    g.drawString(s, x, y);
}

// Cut a UTF-8 string so that it fits in w pixels with the given font.
static String fit(LGFX_Sprite& g, String s, int w, Font& font) {
    g.setFont(&font.face);
    if (g.textWidth(s) <= w) return s;
    while (s.length() && g.textWidth(s + "…") > w) {
        int i = s.length() - 1;
        while (i > 0 && (s[i] & 0xC0) == 0x80) i--;
        s.remove(i);
    }
    return s + "…";
}

static String duration(int32_t s) {
    char b[24];
    if (s < 0) return "--";
    if (s == 0) return "ya mismo";
    if (s >= 86400) snprintf(b, sizeof b, "%ld d %ld h", (long)(s / 86400), (long)(s % 86400 / 3600));
    else if (s >= 3600) snprintf(b, sizeof b, "%ld h %02ld min", (long)(s / 3600), (long)(s % 3600 / 60));
    else snprintf(b, sizeof b, "%ld min", (long)(s / 60));
    return b;
}

static String cacheText(int s) {
    if (s < 0) return "--";
    if (s == 0) return "fría";
    return s >= 120 ? String(s / 60) + " min" : String(s) + " s";
}

// Rounded gradient bar with smooth ends, gloss and quarter marks. mark (0-100)
// draws a white tick: how much of the window has gone by, to compare with use.
static void bar(LGFX_Sprite& g, int x, int y, int w, int h, float pct, float mark = -1) {
    const float r = h / 2.0f;
    stroke(g, x + r, y + r - 0.5f, x + w - r, y + r - 0.5f, h, {34, 34, 54});
    for (int q = 1; q < 4; q++) stroke(g, x + w * q / 4.0f, y + 4, x + w * q / 4.0f, y + h - 5, 1.5f, {70, 70, 100});
    if (pct > 0) {
        const float fw = max((float)h, w * min(pct, 100.0f) / 100);
        uint16_t* buf = (uint16_t*)g.getBuffer();
        for (int i = 0; i < (int)ceilf(fw); i++) {
            const RGB c = heat((float)i / (w - 1));
            const float ex = i < r ? r - i - 0.5f : i > fw - r ? i + 0.5f - (fw - r) : 0;
            for (int j = 0; j < h; j++) {
                const float ey = j + 0.5f - r, d = sqrtf(ex * ex + ey * ey);
                const float cov = constrain(r + 0.5f - d, 0.0f, 1.0f);
                if (cov <= 0) continue;
                const float v = (j + 0.5f) / h;   // glossy top, darker bottom
                const RGB shade = v < 0.45f ? mix(c, WHITE, (0.45f - v) * 0.8f) : mix(c, BLACK, (v - 0.45f) * 0.45f);
                if (y + j >= 0 && y + j < g.height() && x + i < g.width())
                    blend(&buf[(y + j) * g.width() + x + i], shade, cov);
            }
        }
    }
    if (mark >= 0) {
        const float mx = x + w * constrain(mark, 0.0f, 100.0f) / 100;
        stroke(g, mx, y - 4, mx, y + h + 3, 3, WHITE);
    }
}

static void limit(LGFX_Sprite& g, int x, int y, const char* name, float pct, int32_t secs, int32_t window) {
    text(g, name, x, y + 4, TEXT, B18);
    g.setFont(&B18.face);
    const int nw = g.textWidth(name);
    text(g, "se reinicia en " + duration(secs), x + nw + 14, y + 4, DIM, F18);
    text(g, pct < 0 ? String("sin límite") : String((int)(pct + 0.5f)) + " %", x + 540, y - 4,
         pct < 0 ? DIM : c565(heat(pct / 100)), B26, textdatum_t::top_right);
    bar(g, x, y + 30, 540, 22, pct, secs >= 0 && pct >= 0 ? 100.0f * (window - secs) / window : -1);
}

// ── Screens ─────────────────────────────────────────────
enum Page { PANEL_PAGE, AGENTS_PAGE, WEEK_PAGE, CLOCK_PAGE };
static const int PAGES = 4, TAB_W = 800 / PAGES;
static Page page = PANEL_PAGE;
static bool sound = true;
static int  brightness = 0;
static const uint8_t LEVELS[] = {0, 80, 160, 225};

static uint32_t pokeUntil = 0, demoSince = 0, mascotToast = 0;   // demo: hold a finger on Chamy
static bool demo = false;

static Act currentAct() {
    if (!linked() || !pc.total) return SLEEP;
    return pc.act;
}

static Look currentLook() {
    Look look;
    look.act = currentAct();
    look.ctx = linked() ? pc.ctx : -1;
    look.cold = linked() && pc.cacheLeft >= 0 && left(pc.cacheLeft) == 0;
    look.stressed = linked() && max(pc.h5, pc.d7) >= 85;
    look.party = linked() && pc.achievement.length();
    look.poked = (int32_t)(pokeUntil - millis()) > 0;
    return look;
}

// The animation on screen: the demo steps through all of them.
static Act currentAnim() {
#ifdef CHISPA_SHOT
    if (forceAnim >= 0) return (Act)(forceAnim % ACT_COUNT);
#endif
    if (demo) return (Act)(((millis() - demoSince) / 3000) % ACT_COUNT);
    return pickAnim(currentLook());
}

static float currentTint() {
    return linked() && pc.cacheLeft >= 0 ? tintDegrees(left(pc.cacheLeft), pc.ttl) : 0;
}

static String sigHeader, sigState, sigBody, sigFull;

static bool changed(String& last, const String& now) {
    if (last == now) return false;
    last = now;
    return true;
}

static String limitsSig() {
    return String(pc.h5, 0) + '/' + left(pc.h5Left) / 60 + '/' + String(pc.d7, 0) + '/' + left(pc.d7Left) / 60;
}

static uint32_t minuteNow() { return linked() ? (pc.t + since()) / 60 : 0; }

static void drawHeader() {
    if (!changed(sigHeader, String(linked()) + pc.model + minuteNow() + '/' + pc.total + '/' + pc.waiting + sound + pc.achievement)) return;
    header.fillSprite(PANEL);
    disc(header, 22, 24, 6, linked() ? GREEN : METAL);
    text(header, pc.model.length() ? pc.model : String("Claude"), 38, 25, TEXT, B26, textdatum_t::middle_left);
    if (linked()) {
        time_t now = pc.t + since();
        struct tm tm; gmtime_r(&now, &tm);
        char clock[8]; snprintf(clock, sizeof clock, "%02d:%02d", tm.tm_hour, tm.tm_min);
        text(header, clock, 330, 25, TEXT, B26, textdatum_t::middle_center);
    }
    String right = !linked() ? String("sin enlace con el PC")
                 : pc.achievement.length() ? "Logro: " + pc.achievement
                 : String(pc.total) + (pc.total == 1 ? " sesión" : " sesiones")
                   + (pc.waiting ? " · " + String(pc.waiting) + " te espera" + (pc.waiting > 1 ? "n" : "") : "");
    text(header, fit(header, right, 270, F18), 640, 25,
         linked() && (pc.waiting || pc.achievement.length()) ? AMBERC : DIM, F18, textdatum_t::middle_right);
    header.drawRoundRect(656, 6, 136, 36, 10, rgb(90, 90, 130));
    text(header, sound ? "sonido: sí" : "sonido: no", 724, 25, sound ? TEXT : DIM, F18, textdatum_t::middle_center);
    blit(header, 0, 0);
}

static void drawMascot(int x, int y) {
    if (animFrame(side, currentAnim(), demo ? 0 : currentTint())) blitDiff(side, x, y);
}

static String tookText(int secs) {
    if (secs < 0) return "";
    return secs >= 3600 ? String(secs / 3600) + " h " + String(secs % 3600 / 60) + " min"
         : secs >= 60 ? String(secs / 60) + " min" : String(secs) + " s";
}

static const Session* focused() {
    for (int i = 0; i < pc.n; i++) if (pc.s[i].id == pc.focus) return &pc.s[i];
    return nullptr;
}

static void drawSide() {
    drawMascot(0, 52);
    const Look look = currentLook();
    const Act shown = currentAnim();
    const int cl = linked() && pc.cacheLeft >= 0 ? (int)left(pc.cacheLeft) : -1;
    String title = ACT_NAME[shown], detail = shown == SLEEP ? String() : pc.target.length() ? pc.target : pc.project;
    const Session* f = focused();
    if (f && f->secs >= 60 && linked()) detail = tookText(f->secs) + (detail.length() ? " · " + detail : String());
    if (shown == PARTY && !demo) detail = pc.achievement;
    if (demo) detail = "demostración · toca para salir";
    if ((int32_t)(mascotToast - millis()) > 0) detail = String(mascotName[mascotNow]) + " · toca para cambiar";
    const String cache = cl < 0 ? String() : cl == 0 ? String("Caché fría") : "Caché caliente · " + cacheText(cl);
    if (!changed(sigState, title + detail + cache + pc.ctx)) return;
    body.fillSprite(BG);   // borrowed as a scratch buffer for the captions
    text(body, fit(body, title, 220, B26), 114, 0, TEXT, B26, textdatum_t::top_center);
    text(body, fit(body, detail, 216, F14), 114, 34, DIM, F14, textdatum_t::top_center);
    if (cl >= 0) {
        const uint16_t c = c565(cacheColor(cl, pc.ttl));
        text(body, cache, 114, 58, c, F18, textdatum_t::top_center);
        bar(body, 34, 82, 160, 8, 0);
        stroke(body, 38, 85.5f, 38 + 152.0f * min(cl, pc.ttl) / max(1, pc.ttl), 85.5f, 8, cacheColor(cl, pc.ttl));
    }
    if (look.ctx >= 0 && !demo) {
        const uint16_t c = look.ctx >= 92 ? c565(RED) : look.ctx >= 80 ? c565(YELLOW) : DIM;
        text(body, "Contexto " + String(look.ctx) + " %", 114, 100, c, F18, textdatum_t::top_center);
        bar(body, 34, 126, 160, 8, look.ctx);
    }
    lcd.setClipRect(0, 278, 228, 146);
    blitClipped(body, 0, 278, 146);
    sigBody = "";          // the scratch buffer no longer holds the panel
}

static String pinned;   // session shown in the card; empty = the one Chamy follows
static String rowIds[3];

static const Session* cardSession() {
    for (int i = 0; i < pc.n; i++) if (pc.s[i].id == pinned) return &pc.s[i];
    pinned = "";
    const Session* f = focused();
    return f ? f : pc.n ? &pc.s[0] : nullptr;
}

static String thousands(long n) {
    if (n >= 1000000) return String(n / 1000000.0f, 1) + " M";
    if (n >= 1000) return String(n / 1000) + " k";
    return String(n);
}

// A compact usage bar: name, reset (and for 5 hours, when it would run out) and %.
static void compact(int y, const char* name, float pct, int32_t secs, int32_t window, int32_t eta) {
    text(body, name, 16, y, TEXT, B18);
    body.setFont(&B18.face);
    const int x = 16 + body.textWidth(name) + 12;
    text(body, "reinicio en " + duration(secs), x, y + 3, DIM, F14);
    body.setFont(&F14.face);
    if (eta >= 0)
        text(body, "· se agotará en " + duration(eta), x + body.textWidth("reinicio en " + duration(secs)) + 8,
             y + 3, AMBERC, F14);
    text(body, pct < 0 ? String("sin límite") : String((int)(pct + 0.5f)) + " %", 556, y - 2,
         pct < 0 ? DIM : c565(heat(pct / 100)), B26, textdatum_t::top_right);
    bar(body, 16, y + 28, 540, 16, pct, secs >= 0 && pct >= 0 ? 100.0f * (window - secs) / window : -1);
}

static void card(const Session& s) {
    const bool wait = s.state == 'w';
    const RGB dot = wait ? AMBER : s.state == 'b' ? GREEN : RGB{143, 192, 255};
    body.fillSmoothRoundRect(16, 112, 540, 108, 14, wait ? rgb(52, 40, 20) : PANEL);
    disc(body, 32, 128, 6, dot);
    text(body, fit(body, s.name, 270, B18), 46, 118, TEXT, B18);
    body.setFont(&B18.face);
    int x = 46 + min<int>(270, body.textWidth(s.name)) + 14;
    if (s.branch.length()) {
        const String br = fit(body, s.branch, 96, F14);
        text(body, br, x, 121, INFO, F14);
        body.setFont(&F14.face);
        x += body.textWidth(br) + 8;
        text(body, s.dirty ? String(s.dirty) + " sin commit" : String("al día"), x, 121, s.dirty ? AMBERC : c565(GREEN), F14);
    }
    if (pinned.length()) text(body, "fijada", 546, 121, DIM, F14, textdatum_t::top_right);
    if (s.total) {
        text(body, fit(body, "Tarea " + String(s.done + 1) + " de " + String(s.total) + ": " + s.task, 506, F18), 32, 144, TEXT);
        bar(body, 32, 170, 506, 9, 100.0f * s.done / s.total);
    } else {
        text(body, "Tu petición:", 32, 145, DIM, F14);
        // two lines, broken at the last space that fits
        String first = s.ask.length() ? s.ask : String("—"), rest;
        body.setFont(&F18.face);
        if (body.textWidth(first) > 420) {
            int cut = first.lastIndexOf(' ');
            while (cut > 0 && body.textWidth(first.substring(0, cut)) > 420) cut = first.lastIndexOf(' ', cut - 1);
            if (cut > 0) { rest = first.substring(cut + 1); first = first.substring(0, cut); }
        }
        text(body, fit(body, first, 420, F18), 118, 142, TEXT);
        if (rest.length() && !(wait && s.why.length())) text(body, fit(body, rest, 420, F18), 118, 166, TEXT);
        if (wait && s.why.length()) text(body, fit(body, s.why, 506, F18), 32, 166, AMBERC);
    }
    String facts = s.state == 'b' && s.secs >= 0 ? "Lleva " + tookText(s.secs) : String(wait ? "Te espera" : "En reposo");
    if (s.added >= 0) facts += "   ·   +" + String(s.added) + " / -" + String(s.removed) + " líneas";
    if (s.usd >= 0) facts += "   ·   " + String(s.usd, 2) + " $ equivalentes";
    if (s.agents) facts += "   ·   " + String(s.agents) + (s.agents == 1 ? " agente" : " agentes");
    text(body, fit(body, facts, 506, F14), 32, 196, DIM, F14);
}

static void drawPanel() {
    const Session* c = cardSession();
    String sig = String(linked()) + limitsSig() + '/' + pc.n + '/' + pc.total + '/' + pc.eta5 / 60 + '/' +
                 pc.todayReplies + '/' + pc.todayTokens / 1000 + '/' + pc.streak + pinned + (c ? c->id : String());
    for (int i = 0; i < pc.n; i++) {
        const Session& q = pc.s[i];
        sig += q.id + q.name + q.model + q.state + (int)q.act + q.ctx + cacheText(left(q.cacheLeft));
    }
    if (c) sig += c->branch + c->dirty + c->ask + c->task + c->done + c->total + c->added + c->removed +
                  String(c->usd, 2) + tookText(c->secs) + c->agents;
    if (!changed(sigBody, sig)) return;
    body.fillSprite(BG);
    compact(8, "5 horas", pc.h5, left(pc.h5Left), 18000, pc.eta5);
    compact(60, "Semana", pc.d7, left(pc.d7Left), 604800, -1);
    if (!c) text(body, linked() ? "No hay sesiones abiertas" : "Esperando al PC…", 286, 230, DIM, B26,
                 textdatum_t::middle_center);
    else card(*c);

    int row = 0;
    for (int i = 0; i < 3; i++) rowIds[i] = "";
    for (int i = 0; i < pc.n && row < 3; i++) {
        const Session& s = pc.s[i];
        if (c && s.id == c->id) continue;
        rowIds[row] = s.id;
        const int y = 226 + row++ * 44;
        const bool wait = s.state == 'w';
        const RGB dot = wait ? AMBER : s.state == 'b' ? GREEN : RGB{143, 192, 255};
        body.fillSmoothRoundRect(16, y, 540, 40, 10, wait ? rgb(52, 40, 20) : ROW);
        disc(body, 32, y + 20, 5, dot);
        const Act a = wait ? WAIT : s.state == 'b' ? s.act : IDLE;
        text(body, fit(body, a == WEB ? "Buscando" : a == DONE ? "Terminado" : ACT_NAME[a], 104, F14), 44, y + 20,
             c565(dot), F14, textdatum_t::middle_left);
        text(body, fit(body, s.name, 160, B18), 156, y + 20, TEXT, B18, textdatum_t::middle_left);
        text(body, fit(body, s.model, 80, F14), 326, y + 20, DIM, F14, textdatum_t::middle_left);
        if (s.ctx >= 0) {
            bar(body, 414, y + 16, 36, 8, s.ctx);
            text(body, String(s.ctx) + " %", 456, y + 20, s.ctx >= 80 ? c565(YELLOW) : TEXT, F14, textdatum_t::middle_left);
        }
        const int cl = left(s.cacheLeft);
        text(body, cacheText(cl), 548, y + 20, cl < 0 ? DIM : c565(cacheColor(cl, s.ttl)), F14,
             textdatum_t::middle_right);
    }
    if (pc.todayReplies >= 0 && linked()) {
        String day = "Hoy: " + String(pc.todayReplies) + " respuestas · " + thousands(pc.todayTokens) + " tokens · " +
                     String(pc.todayProjects) + (pc.todayProjects == 1 ? " proyecto" : " proyectos");
        if (pc.streak > 1) day += " · racha de " + String(pc.streak) + " días";
        if (pc.total > row + (c ? 1 : 0)) day += " · +" + String(pc.total - row - 1) + " sesiones";
        text(body, fit(body, day, 540, F14), 286, 361, DIM, F14, textdatum_t::top_center);
    }
    blit(body, 228, 48);
}

// ── Agents: what each sub-agent is for and what it has used ──
static void drawAgents() {
    String sig = String("g") + linked() + pc.nag + '/' + pc.agRunning + '/' + pc.agFinished + '/' + pc.agTokens / 1000 + '/' + (int)(pc.agCost * 100);
    for (int i = 0; i < pc.nag; i++) {
        const Agent& a = pc.ag[i];
        sig += a.project + a.type + a.task + a.target + a.running + (int)a.act + tookText(a.secs) + a.tok / 1000 +
               (int)(a.usd * 100);
    }
    if (!changed(sigFull, sig)) return;
    full.fillSprite(BG);
    text(full, "Agentes", 16, 8, TEXT, B26);
    if (!pc.nag || !linked()) {
        text(full, linked() ? "Sin agentes en marcha" : "Esperando al PC…", 400, 160, DIM, B26, textdatum_t::middle_center);
        if (linked())
            text(full, "Cuando una sesión lance agentes aparecerán aquí con su tarea y lo que consumen.", 400, 204, DIM, F18,
                 textdatum_t::middle_center);
        blit(full, 0, 48);
        return;
    }
    const int shown = min(pc.nag, 7), running = pc.agRunning, finished = pc.agFinished;
    String sum = String(running) + " en marcha";
    if (finished) sum += " · " + String(finished) + (finished == 1 ? " terminado" : " terminados");
    sum += " · " + thousands(pc.agTokens) + " tokens · " + String(pc.agCost, 2) + " $ en total";
    if (running + finished > shown) sum += " · +" + String(running + finished - shown) + " sin mostrar";
    text(full, fit(full, sum, 430, F14), 150, 18, DIM, F14);
    text(full, "tiempo", 636, 22, DIM, F14, textdatum_t::top_right);
    text(full, "tokens", 708, 22, DIM, F14, textdatum_t::top_right);
    text(full, "coste", 786, 22, DIM, F14, textdatum_t::top_right);
    for (int i = 0; i < shown; i++) {
        const Agent& a = pc.ag[i];
        const int y = 48 + i * 46;
        const uint16_t main = a.running ? TEXT : DIM;
        full.fillSmoothRoundRect(8, y, 784, 42, 10, ROW);
        if (a.running) {
            disc(full, 28, y + 21, 5, GREEN);
        } else {   // a tick
            stroke(full, 22, y + 21, 27, y + 26, 2.5f, RGB{143, 192, 255});
            stroke(full, 27, y + 26, 35, y + 15, 2.5f, RGB{143, 192, 255});
        }
        text(full, fit(full, a.type, 208, B18), 48, y + 3, main, B18);
        text(full, fit(full, a.task, 274, F18), 262, y + 5, main, F18);
        String info = a.model + " · " + a.project;
        if (a.running) {
            info += String(" · ") + (a.act == WEB ? "Buscando" : ACT_NAME[a.act]);
            if (a.target.length()) info += " " + a.target;
        } else {
            info += " · terminado";
        }
        text(full, fit(full, info, 480, F14), 48, y + 24, DIM, F14);
        text(full, tookText(a.secs), 636, y + 21, main, F18, textdatum_t::middle_right);
        text(full, thousands(a.tok), 708, y + 21, main, F18, textdatum_t::middle_right);
        text(full, a.usd >= 0 ? String(a.usd, 2) + " $" : String("—"), 786, y + 21, main, F18, textdatum_t::middle_right);
    }
    blit(full, 0, 48);
}

static void drawWeek() {
    uint32_t sum = 0;
    for (int i = 0; i < SLOTS; i++) sum = sum * 31 + (uint8_t)pc.hist7[i] * 251 + (uint8_t)pc.hist5[i];
    if (!changed(sigFull, String("w") + sum + '/' + String(pc.d7, 0) + '/' + left(pc.d7Left) / 3600)) return;
    full.fillSprite(BG);
    text(full, "Uso de los últimos 7 días", 24, 12, TEXT, B26);
    text(full, "— semana", 590, 18, INFO);
    text(full, "— 5 horas", 688, 18, rgb(170, 90, 240));
    const int x0 = 56, y0 = 56, w = 720, h = 230;
    for (int p = 0; p <= 100; p += 25) {
        const int y = y0 + h - h * p / 100;
        full.drawFastHLine(x0, y, w, PANEL);
        text(full, String(p), x0 - 8, y, DIM, F14, textdatum_t::middle_right);
    }
    int points = 0;
    for (int series = 0; series < 2; series++) {
        const int8_t* v = series ? pc.hist7 : pc.hist5;
        for (int i = 0; i < SLOTS; i++) {
            if (v[i] < 0) continue;
            points++;
            const int x = x0 + i * w / (SLOTS - 1), y = y0 + h - h * v[i] / 100;
            if (i && v[i - 1] >= 0)
                stroke(full, x0 + (i - 1) * w / (SLOTS - 1), y0 + h - h * v[i - 1] / 100, x, y, series ? 4 : 2.5f,
                       series ? RGB{143, 192, 255} : PURPLE);
            disc(full, x, y, series ? 3.5f : 2.5f, series ? RGB{143, 192, 255} : PURPLE);
        }
    }
    if (points < 3) text(full, "El histórico se irá llenando: una muestra cada 2 horas", x0 + w / 2, y0 + h / 2,
                         DIM, F18, textdatum_t::middle_center);
    text(full, "hace 7 días", x0, y0 + h + 8, DIM, F14);
    text(full, "ahora", x0 + w, y0 + h + 8, DIM, F14, textdatum_t::top_right);

    // Pace: where the weekly limit lands if the current rate holds
    const int32_t d7left = left(pc.d7Left);
    const float elapsed = d7left < 0 ? -1 : 100.0f * (604800 - d7left) / 604800;
    String pace = "Previsión: todavía es pronto para calcularla";
    uint16_t c = DIM;
    if (pc.d7 >= 0 && elapsed >= 100.0f / 7) {
        const int f = (int)(pc.d7 * 100 / elapsed + 0.5f);
        pace = "A este ritmo llegarás al reinicio con un " + String(f) + " % gastado";
        c = f >= 100 ? rgb(255, 80, 90) : f >= 80 ? AMBERC : GOOD;
    }
    text(full, pace, 400, 332, c, B26, textdatum_t::top_center);
    blit(full, 0, 48);
}

static void drawClock() {
    if (!changed(sigFull, String("c") + linked() + minuteNow() + limitsSig())) return;
    full.fillSprite(BG);
    if (linked()) {
        time_t now = pc.t + since();
        struct tm tm; gmtime_r(&now, &tm);
        char clock[8]; snprintf(clock, sizeof clock, "%02d:%02d", tm.tm_hour, tm.tm_min);
        text(full, clock, 400, 24, TEXT, CLOCK_FONT, textdatum_t::top_center);
        static const char* days[] = {"domingo", "lunes", "martes", "miércoles", "jueves", "viernes", "sábado"};
        static const char* months[] = {"enero", "febrero", "marzo", "abril", "mayo", "junio", "julio", "agosto",
                                       "septiembre", "octubre", "noviembre", "diciembre"};
        text(full, String(days[tm.tm_wday]) + ", " + tm.tm_mday + " de " + months[tm.tm_mon], 400, 188, DIM,
             B26, textdatum_t::top_center);
    } else text(full, "Sin enlace con el PC", 400, 90, DIM, B26, textdatum_t::top_center);
    limit(full, 130, 236, "5 horas", pc.h5, left(pc.h5Left), 18000);
    limit(full, 130, 306, "Semana", pc.d7, left(pc.d7Left), 604800);
    blit(full, 0, 48);
}

static int agentsRunning() { return linked() ? pc.agRunning : 0; }

static void drawTabs() {
    tabs.fillSprite(rgb(20, 20, 31));
    static const char* names[] = {"Panel", "Agentes", "Semana", "Reloj"};
    for (int i = 0; i < PAGES; i++) {
        if (i == page) tabs.fillRect(i * TAB_W, 0, TAB_W - 1, 3, c565(CORAL));
        String name = names[i];
        if (i == AGENTS_PAGE && agentsRunning()) name += " · " + String(agentsRunning());
        text(tabs, name, i * TAB_W + TAB_W / 2, 28, i == page ? TEXT : DIM, B26, textdatum_t::middle_center);
    }
    blit(tabs, 0, 428);
}

// ── Alert: a session is waiting for you ─────────────────
static String alertId, acked[8];
static int    ackNext = 0;

static bool isAcked(const String& id) { for (auto& a : acked) if (a == id) return true; return false; }

static const Session* alertSession() {
    for (int i = 0; i < pc.n; i++) if (pc.s[i].id == alertId && pc.s[i].state == 'w') return &pc.s[i];
    return nullptr;
}

static void drawAlert(const Session& s, bool whole) {
    prevValid = false;
    if (whole) {
        lcd.fillScreen(BG);
        full.fillSprite(BG);
        text(full, "TE ESPERA", 8, 8, AMBERC, B26);
        text(full, fit(full, s.name, 440, B46), 8, 44, TEXT, B46);
        text(full, fit(full, s.why.length() ? s.why : String("Claude espera tu respuesta."), 440, B26), 8, 112, DIM, B26);
        text(full, s.model + (s.cacheLeft >= 0 ? " · caché " + cacheText(left(s.cacheLeft)) : String()), 8, 160, DIM, F18);
        text(full, "Toca la pantalla para cerrar el aviso", 8, 214, TEXT, F18);
        blit(full, 330, 100);
        for (int i = 0; i < 6; i++) lcd.drawRect(i, i, 800 - 2 * i, 480 - 2 * i, AMBERC);
    }
    if (whole) { prevValid = false; animForce = true; }
    if (animFrame(side, WAIT, 0) || whole) blit(side, 60, 120);
}

static void beep() {
    if (!sound) return;
    stc(246); delay(90); stc(247); delay(70); stc(246); delay(90); stc(247);
}

static void redraw() {
    sigHeader = sigState = sigBody = sigFull = "";
    prevValid = false;
    animForce = true;
    drawHeader();
    drawTabs();
    if (page == PANEL_PAGE) { drawSide(); drawPanel(); }
    else if (page == AGENTS_PAGE) drawAgents();
    else if (page == WEEK_PAGE) drawWeek();
    else drawClock();
}

// ── Main ────────────────────────────────────────────────
static void sprite(LGFX_Sprite& s, int w, int h) {
    s.setPsram(true);
    s.setColorDepth(16);
    s.createSprite(w, h);
}

void setup() {
    Serial.setRxBufferSize(8192);
    Serial.begin(115200);
    memset(pc.hist7, -1, sizeof pc.hist7);
    memset(pc.hist5, -1, sizeof pc.hist5);
    hwBegin(lcd);
    loadFonts();
    prefs.begin("chispa");
    sound = prefs.getBool("sound", true);
    animBegin(prefs.getInt("mascot", 0));
    brightness = prefs.getInt("bright", 0) % 4;
    stc(LEVELS[brightness]);
    sprite(header, 800, 48);
    side.setColorDepth(16);        // internal RAM: animating it must not
    side.createSprite(228, 224);   // compete with the panel for PSRAM
    sprite(body, 572, 380);
    sprite(full, 800, 380);
    sprite(tabs, 800, 52);
    lcd.fillScreen(BG);
    redraw();
}

void loop() {
    static uint32_t beat = 0, anim = 0, lastLink = 0;
    static bool alerting = false, was = false, off = false;
    const uint32_t now = millis();
    readPc();
    udfPoll();
#ifdef CHISPA_SHOT
    if (wantPage >= 0) { page = (Page)wantPage; wantPage = -1; redraw(); }
#endif
    if (linked()) lastLink = now;

    // Screen off after 10 minutes without the PC
    const bool dark = now - lastLink > 600000UL;
    if (dark != off) { off = dark; stc(off ? 245 : LEVELS[brightness]); }

    // Forget acknowledgements once that session stops waiting
    for (auto& a : acked) {
        if (!a.length()) continue;
        bool still = false;
        for (int i = 0; i < pc.n; i++) if (pc.s[i].id == a && pc.s[i].state == 'w') still = true;
        if (!still) a = "";
    }

    if (!alerting && linked()) {
        for (int i = 0; i < pc.n; i++) {
            if (pc.s[i].state != 'w' || isAcked(pc.s[i].id)) continue;
            alertId = pc.s[i].id;
            alerting = true;
            drawAlert(pc.s[i], true);
            beep();
            break;
        }
    } else if (alerting && (!linked() || !alertSession())) {
        alerting = false;
        lcd.fillScreen(BG);
        redraw();
    }

    static String lastAchievement;
    if (pc.achievement != lastAchievement) {
        lastAchievement = pc.achievement;
        if (lastAchievement.length()) beep();
    }

    static uint32_t downAt = 0;
    static bool onChamy = false;
    int32_t x, y;
    const bool touching = lcd.getTouch(&x, &y);
    if (touching && !was) {
        onChamy = false;
        if (off) { lastLink = now; }
        else if (alerting) {
            acked[ackNext++ % 8] = alertId;
            alerting = false;
            lcd.fillScreen(BG);
            redraw();
        } else if (page == PANEL_PAGE && x < 228 && y >= 52 && y < 278) {
            if (demo) { demo = false; sigState = ""; }
            else { onChamy = true; downAt = now; pokeUntil = now + 2500; }
        } else if (page == PANEL_PAGE && x >= 228 && y >= 160 && y < 268) {
            pinned = "";
            drawPanel();
        } else if (page == PANEL_PAGE && x >= 228 && y >= 274 && y < 406) {
            const int row = (y - 274) / 44;
            if (rowIds[row].length()) { pinned = rowIds[row]; drawPanel(); }
        } else if (page == PANEL_PAGE && x < 228 && y >= 278 && y < 420) {   // tap the captions: next mascot
            if (mascotCount > 1 && animSelect((mascotNow + 1) % mascotCount)) {
                prefs.putInt("mascot", mascotNow);
                mascotToast = now + 2500;
                prevValid = false;
                sigState = "";
                beep();
            }
        } else if (y >= 420) {
            page = (Page)min<int>(PAGES - 1, x / TAB_W);
            redraw();
        } else if (y < 56 && x > 640) {
            sound = !sound;
            prefs.putBool("sound", sound);
            drawHeader();
            beep();
        } else if (y < 56 && x < 240) {   // tap the model name: brightness
            brightness = (brightness + 1) % 4;
            prefs.putInt("bright", brightness);
            stc(LEVELS[brightness]);
        }
    }
    if (onChamy && touching && now - downAt > 1200) {   // long press: show everything Chamy does
        onChamy = false; demo = true; demoSince = now; pokeUntil = 0;
    }
    was = touching;

    if (now - anim >= (uint32_t)animMs) {
        anim = now;
        if (alerting) { if (const Session* s = alertSession()) drawAlert(*s, false); }
        else if (page == PANEL_PAGE) drawSide();
    }
    if (!alerting && now - beat >= 1000) {
        beat = now;
        drawHeader();
        static int tabAgents = -1;
        if (agentsRunning() != tabAgents) { tabAgents = agentsRunning(); drawTabs(); }
        if (page == PANEL_PAGE) drawPanel();
        else if (page == AGENTS_PAGE) drawAgents();
        else if (page == WEEK_PAGE) drawWeek();
        else drawClock();
    }
    delay(5);
}
