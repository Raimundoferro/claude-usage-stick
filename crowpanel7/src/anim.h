#pragma once
// Plays the mascot's animations, which live in the "anim" flash partition
// (packed by tools/mkanim.py). The partition is mapped into memory once, so a
// frame is read through the cache like any other data; reading the flash with
// the driver would freeze the cache and make the panel flicker.
#include <esp_partition.h>
#include "mascot.h"

struct __attribute__((packed)) AnimEntry { uint16_t frames; uint8_t fps, tint; uint32_t table; };

static const uint8_t* animBlob = nullptr;
static const AnimEntry* animTable = nullptr;
static int animCount = 0;
static uint16_t animBack = 0;
static bool animForce = false;   // the screen was repainted: draw the frame again

static bool animBegin() {
    const esp_partition_t* part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, (esp_partition_subtype_t)0x40, "anim");
    if (!part) return false;
    const void* ptr = nullptr;
    spi_flash_mmap_handle_t handle;
    if (esp_partition_mmap(part, 0, part->size, SPI_FLASH_MMAP_DATA, &ptr, &handle) != ESP_OK) return false;
    const uint8_t* b = (const uint8_t*)ptr;
    if (memcmp(b, "CHMY", 4)) return false;
    uint16_t head[4];
    memcpy(head, b + 4, 8);
    if (head[0] < ACT_COUNT || head[1] != 228 || head[2] != 224) return false;
    animCount = head[0];
    animBack = head[3];
    animBlob = b;
    animTable = (const AnimEntry*)(b + 12);
    return true;
}

// Rotation of the colours around the grey axis, in 1/256: turns the orange body
// into another hue while leaving eyes, mouth and props alone.
static void hueMatrix(float deg, int m[9]) {
    const float c = cosf(deg * 0.0174533f), s = sinf(deg * 0.0174533f);
    const float k[9] = {.213f + c * .787f - s * .213f, .715f - c * .715f - s * .715f, .072f - c * .072f + s * .928f,
                        .213f - c * .213f + s * .143f, .715f + c * .285f + s * .140f, .072f - c * .072f - s * .283f,
                        .213f - c * .213f - s * .787f, .715f - c * .715f + s * .715f, .072f + c * .928f + s * .072f};
    for (int i = 0; i < 9; i++) m[i] = lroundf(k[i] * 256);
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
    int m[9];
    const bool turn = tint && fabsf(deg) > 1.5f;
    if (turn) hueMatrix(deg, m);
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
                    int v = (f[2 * i] << 8) | f[2 * i + 1];
                    int r = (v >> 8) & 0xF8, gr = (v >> 3) & 0xFC, b = (v << 3) & 0xF8;
                    r |= r >> 5; gr |= gr >> 6; b |= b >> 5;
                    // body orange: reddish-yellow hue and strongly saturated
                    if (r > gr && gr > b && (r - b) * 10 > 7 * r && (gr - b) * 15 >= 2 * (r - b) && (gr - b) * 10 <= 7 * (r - b)) {
                        const int nr = constrain((m[0] * r + m[1] * gr + m[2] * b) >> 8, 0, 255);
                        const int ng = constrain((m[3] * r + m[4] * gr + m[5] * b) >> 8, 0, 255);
                        const int nb = constrain((m[6] * r + m[7] * gr + m[8] * b) >> 8, 0, 255);
                        v = rgb(nr, ng, nb);
                    }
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
        g.setFont(&F14.face); g.drawString("Carga anim/chamy.bin", g.width() / 2, 126);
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
