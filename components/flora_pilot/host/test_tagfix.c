/* cc -Wall -I../include -o tagfix test_tagfix.c ../flora_tagfix.c -lm && ./tagfix */
#include <math.h>
#include <stdio.h>

#include "flora_tagfix.h"

static int fails;
static void check(bool ok, const char *what)
{
    printf("%s  %s\n", ok ? "OK   " : "FAIL ", what);
    fails += !ok;
}

static const float TX[] = { 2000, 2000 }, TY[] = { 0, 1500 };

typedef struct { int turns; float th[8]; float t; int seen; uint32_t tag; bool ended; } run_t;

/** Obrot trwa 3 s; palik i widoczny (vis), gdy robot patrzy na niego; odczyt co 2,5 s. */
static run_t sim(int want, int n, float x, float y, float th, const bool *vis, bool reject)
{
    run_t r = { 0 };
    flora_tagfix_t f;
    const flora_tagfix_cfg_t c = FLORA_TAGFIX_DEFAULT_CFG();
    if (!flora_tagfix_start(&f, &c, want, TX, TY, n, x, y, th)) {
        r.ended = true;
        return r;
    }
    uint32_t tag = 100, rej = 7;
    float turn_left = 0, still = 0;
    for (; r.t < 120.0f; r.t += 0.05f) {
        if (turn_left > 0) turn_left -= 0.05f; else still += 0.05f;
        if (turn_left <= 0 && still >= 2.5f) {
            still = 0;
            for (int i = 0; i < n; i++) {
                const float b = atan2f(TY[i] - y, TX[i] - x) * 57.29578f;
                if (vis[i] && fabsf(b - th) < 25.0f) { if (reject) rej++; else tag++; }
            }
        }
        const flora_tagfix_out_t o = flora_tagfix_update(&f, 0.05f, turn_left <= 0, x, y, th, tag, rej);
        if (o.turn) { r.th[r.turns++] = th = o.th_deg; turn_left = 3.0f; still = 0; }
        if (o.done) { r.ended = true; break; }
    }
    r.seen = f.seen;
    r.tag = tag - 100;
    return r;
}

int main(void)
{
    const bool both[] = { true, true }, only2[] = { false, true }, none[] = { false, false };

    run_t r = sim(1, 2, 0, 0, 90, both, false);
    check(r.ended && r.turns == 1 && fabsf(r.th[0] - 36.9f) < 0.1f && r.seen == 1 && r.tag == 3,
          "obrot na najblizszy katowo palik, koniec po 3 odczytach");
    check(r.t < 13.0f, "poprawka trwa ponizej 13 s");

    r = sim(1, 2, 0, 0, 0, only2, false);
    check(r.turns == 2 && fabsf(r.th[1] - 36.9f) < 0.1f && r.seen == 1, "zasloniety palik: probuje drugiego");

    r = sim(1, 2, 0, 0, 0, none, false);
    check(r.ended && r.turns == 2 && r.seen == 0 && r.t < 30.0f, "nic nie widac: koniec bez zawieszenia");

    r = sim(2, 2, 0, 0, 0, both, false);
    check(r.turns == 2 && r.seen == 2, "want 2: oglada dwa paliki");

    r = sim(1, 2, 1000, 0, 0, both, false);
    check(r.turns == 1 && fabsf(r.th[0] - 56.3f) < 0.1f, "palik 1 m od osi za blisko: bierze dalszy");

    r = sim(1, 1, 1000, 0, 0, both, false);
    check(r.ended && r.turns == 0, "jedyny palik za blisko: nie zaczyna");
    r = sim(1, 0, 0, 0, 0, both, false);
    check(r.ended && r.turns == 0, "pusta mapa: nie zaczyna");

    r = sim(1, 1, 0, 0, 0, both, true);
    check(r.ended && r.seen == 0 && r.t > 15.0f && r.t < 25.0f, "same odrzucenia: czeka max_s (filtr moze sie przekonac)");

    printf("WYNIK: %s\n", fails ? "BLEDY" : "OK");
    return fails != 0;
}
