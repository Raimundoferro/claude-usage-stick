#pragma once
// Plays the mascot's animations, which live in the "anim" flash partition
// (packed by tools/mkanim.py). The partition is mapped into memory once, so a
// frame is read through the cache like any other data; reading the flash with
// the driver would freeze the cache and make the panel flicker.
#include <esp_partition.h>
#include "mascot.h"

struct __attribute__((packed)) AnimEntry { uint16_t frames; uint8_t fps, tint; uint32_t table; };

// The partition starts with a directory ("MSCT", count, then name[12] + offset per
// mascot); each mascot is a block ("CHMY") whose offsets count from its own start.
static const uint8_t* animBlob = nullptr;
static const AnimEntry* animTable = nullptr;
static int animCount = 0;
static uint16_t animBack = 0;
static bool animForce = false;   // the screen was repainted: draw the frame again

static const uint8_t* mascotBase = nullptr;
static int mascotCount = 0, mascotNow = 0;
static char mascotName[4][13];
static uint32_t mascotAt[4];

static bool animSelect(int i) {
    if (i < 0 || i >= mascotCount) return false;
    const uint8_t* b = mascotBase + mascotAt[i];
    if (memcmp(b, "CHMY", 4)) return false;
    uint16_t head[4];
    memcpy(head, b + 4, 8);
    if (head[0] < ACT_COUNT || head[1] != 228 || head[2] != 224) return false;
    animCount = head[0];
    animBack = head[3];
    animBlob = b;
    animTable = (const AnimEntry*)(b + 12);
    mascotNow = i;
    animForce = true;
    return true;
}

static bool animBegin(int wanted) {
    const esp_partition_t* part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, (esp_partition_subtype_t)0x40, "anim");
    if (!part) return false;
    const void* ptr = nullptr;
    spi_flash_mmap_handle_t handle;
    if (esp_partition_mmap(part, 0, part->size, SPI_FLASH_MMAP_DATA, &ptr, &handle) != ESP_OK) return false;
    const uint8_t* b = (const uint8_t*)ptr;
    if (memcmp(b, "MSCT", 4)) return false;
    uint16_t n;
    memcpy(&n, b + 4, 2);
    if (n < 1 || n > 4) return false;
    mascotBase = b;
    mascotCount = n;
    for (int i = 0; i < n; i++) {
        memcpy(mascotName[i], b + 8 + 16 * i, 12);
        mascotName[i][12] = 0;
        memcpy(&mascotAt[i], b + 8 + 16 * i + 12, 4);
    }
    return animSelect(wanted >= 0 && wanted < n ? wanted : 0);
}

// Recolours a body pixel for a cooling cache: its hue moves along the path
// orange -> red -> violet -> blue (25 degrees + deg) and it becomes more saturated,
// keeping its brightness, so any base colour (even grey or ivory) takes the tint.
static uint16_t recolor(uint16_t v, float k, float hueTarget) {
    const float r = ((v >> 8) & 0xF8 | (v >> 13)) * (1 / 255.0f);
    const float g = ((v >> 3) & 0xFC | ((v >> 9) & 3)) * (1 / 255.0f);
    const float b = ((v << 3) & 0xF8 | ((v >> 2) & 7)) * (1 / 255.0f);
    const float mx = fmaxf(r, fmaxf(g, b)), d = mx - fminf(r, fminf(g, b));
    const float s0 = mx > 0 ? d / mx : 0;
    float h;
    if (d < 1e-4f) {
        h = hueTarget;
    } else {
        float h0 = mx == r ? (g - b) / d : mx == g ? 2 + (b - r) / d : 4 + (r - g) / d;
        h0 *= 60;
        if (h0 < 0) h0 += 360;
        const float dh = fmodf(hueTarget - h0 + 540, 360) - 180;
        h = h0 + dh * k;
    }
    const float s = s0 + (fmaxf(s0, 0.85f) - s0) * k;
    h = fmodf(h + 360, 360) / 60;
    const int i = (int)h;
    const float f = h - i, p = mx * (1 - s), q = mx * (1 - s * f), t = mx * (1 - s * (1 - f));
    float nr, ng, nb;
    switch (i) {
        case 0: nr = mx; ng = t; nb = p; break;
        case 1: nr = q; ng = mx; nb = p; break;
        case 2: nr = p; ng = mx; nb = t; break;
        case 3: nr = p; ng = q; nb = mx; break;
        case 4: nr = t; ng = p; nb = mx; break;
        default: nr = mx; ng = p; nb = q; break;
    }
    return rgb((int)(nr * 255 + .5f), (int)(ng * 255 + .5f), (int)(nb * 255 + .5f));
}

// How far to turn the body's hue for a cache with `left` seconds of a `ttl`:
// orange while hot, through violet to blue as it cools. Cold has its own animation.
static float tintDegrees(int left, int ttl) {
    if (left <= 0 || ttl <= 0) return 0;
    const float f = (float)left / ttl;
    if (f > 0.5f) return 0;
    if (f > 0.2f) return -111.0f * (0.5f - f) / 0.3f;
    return -111.0f - 60.0f * (0.2f - f) / 0.2f;
}

static void decodeFrame(LGFX_Sprite& g, const uint8_t* f, bool tint, float deg) {
    uint16_t* buf = (uint16_t*)g.getBuffer();
    const int w = g.width(), h = g.height();
    g.fillSprite(animBack);
    const bool turn = tint && fabsf(deg) > 1.5f;
    const float k = fminf(1.0f, fabsf(deg) / 40.0f), hueTarget = fmodf(25.0f + deg + 360, 360);
    for (int y = 0; y < h; y++) {
        int runs = *f++;
        while (runs--) {
            const int x = f[0], len = f[1];
            f += 2;
            uint16_t* dst = buf + y * w + x;
            if (!turn) {
                memcpy(dst, f, len * 2);
            } else {
                for (int i = 0; i < len; i++) {
                    uint16_t v = (f[2 * i] << 8) | f[2 * i + 1];
                    if (v & 0x20) v = recolor(v, k, hueTarget);   // lowest bit of green: part of the body
                    dst[i] = __builtin_bswap16(v);
                }
            }
            f += len * 2;
        }
    }
}

// Draws the right frame of animation `a` into the sprite. Returns false when
// nothing changed since the last call, so the caller can skip the push.
static bool animFrame(LGFX_Sprite& g, Act a, float deg) {
    static Act shown = ACT_COUNT;
    static uint32_t started = 0;
    static int lastFrame = -1, lastDeg = 9999;
    static bool warned = false;
    if (!animBlob) {
        if (warned) return false;
        warned = true;
        g.fillSprite(rgb(10, 10, 18));
        g.setTextDatum(textdatum_t::middle_center);
        g.setTextColor(rgb(160, 160, 190));
        g.setFont(&F18.face); g.drawString("Faltan las animaciones", g.width() / 2, 100);
        g.setFont(&F14.face); g.drawString("Carga anim/mascotas.bin", g.width() / 2, 126);
        return true;
    }
    const AnimEntry& e = animTable[a];
    if (animForce) { lastFrame = -1; animForce = false; }
    if (a != shown) { shown = a; started = millis(); lastFrame = -1; }
    const int frame = ((millis() - started) * e.fps / 1000) % e.frames;
    const int d = (int)lroundf(deg);
    if (frame == lastFrame && (!e.tint || d == lastDeg)) return false;
    lastFrame = frame; lastDeg = d;
    uint32_t at;
    memcpy(&at, animBlob + e.table + 4 * frame, 4);
    decodeFrame(g, animBlob + at, e.tint, deg);
    return true;
}
