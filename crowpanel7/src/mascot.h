#pragma once
// What the mascot shows: colours shared with the interface, and the list of
// animations. The order of `Act` must match ANIMS in tools/mkanim.py.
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

enum Act { SLEEP, IDLE, THINK, CODE, RUN, READ, WEB, AGENTS, TALK, TOOL, WAIT, DONE, OOPS,
           COLD, FULL, CRITICAL, STRESSED, PARTY, POKE, ACT_COUNT };
static const char* const ACT_NAME[] = {"Durmiendo", "Lista", "Pensando", "Programando", "Ejecutando",
                                       "Leyendo", "Buscando en la web", "Con agentes", "Respondiendo",
                                       "Trabajando", "Te espera", "¡Terminado!", "¡Uy!",
                                       "Caché fría", "Contexto casi lleno", "Contexto al límite",
                                       "Cerca del límite", "¡Logro!", "¡Hola!"};

// Activity of a session, as the PC reports it.
static Act actFrom(const char* s) {
    static const struct { const char* key; Act act; } map[] = {
        {"think", THINK}, {"code", CODE}, {"run", RUN}, {"read", READ}, {"web", WEB}, {"agents", AGENTS},
        {"talk", TALK}, {"tool", TOOL}, {"wait", WAIT}, {"done", DONE}, {"oops", OOPS}, {"idle", IDLE}};
    for (auto& m : map) if (!strcmp(s, m.key)) return m.act;
    return IDLE;
}

// What is going on; pickAnim() chooses the one animation to show.
struct Look {
    Act  act = IDLE;      // what Claude is doing
    int  ctx = -1;        // context used, %
    bool cold = false;    // cache gone cold
    bool stressed = false;
    bool party = false;   // achievement
    bool poked = false;   // touched
};

// One animation at a time. Higher in this list wins.
static Act pickAnim(const Look& l) {
    if (l.poked)          return POKE;
    if (l.act == SLEEP)   return SLEEP;
    if (l.party)          return PARTY;
    if (l.act == WAIT)    return WAIT;
    if (l.ctx >= 92)      return CRITICAL;
    if (l.ctx >= 80)      return FULL;
    if (l.cold)           return COLD;
    if (l.act == OOPS)    return OOPS;
    if (l.stressed)       return STRESSED;
    return l.act;
}
