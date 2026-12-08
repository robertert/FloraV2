/* Test hostowy flora_scan: kolejne kierunki, postoje, powrot. */
#include <math.h>
#include <stdio.h>

#include "flora_scan.h"

static int fails;
#define check(c, m) do { if (!(c)) { printf("BLAD: %s\n", m); fails++; } } while (0)

int main(void)
{
    flora_scan_t s;
    flora_scan_start(&s, 10.0f, 50.0f, 2.0f);
    check(s.n == 8, "50 st -> 8 kierunkow");
    float targets[16];
    int nt = 0, done = 0;
    float t = 0.0f;
    for (int i = 0; i < 10000 && !done; i++) {
        /* obrot "trwa" 1 s: konczy sie, gdy minie sekunda od zlecenia */
        static float turn_left = 0.0f;
        bool fin = turn_left <= 0.0f;
        flora_scan_out_t o = flora_scan_update(&s, 0.05f, fin);
        if (turn_left > 0.0f) turn_left -= 0.05f;
        if (o.turn) { if (nt < 16) targets[nt++] = o.th_deg; turn_left = 1.0f; }
        if (o.done) done = 1;
        t += 0.05f;
    }
    check(done, "skan sie konczy");
    check(nt == 8, "7 obrotow + powrot");
    check(fabsf(targets[0] - 60.0f) < 0.01f && fabsf(targets[6] - (10.0f + 350.0f - 360.0f)) < 0.01f,
          "kierunki co 50 st od kursu startowego, zawiniete");
    check(fabsf(targets[7] - 10.0f) < 0.01f, "na koniec powrot do kursu startowego");
    /* 8 postojow po 2 s + 8 obrotow po ~1 s */
    check(t > 23.0f && t < 26.0f, "czas skanu: postoje i obroty");
    printf("  skan 50 st: %d obrotow, %.1f s\n", nt, t);

    flora_scan_start(&s, 0.0f, 90.0f, 1.0f);
    check(s.n == 4, "90 st -> 4 kierunki");
    printf(fails ? "WYNIK: BLAD (%d)\n" : "WYNIK: OK\n", fails);
    return fails ? 1 : 0;
}
