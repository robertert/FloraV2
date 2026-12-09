/*
 * Sprawdzenie flora_area na komputerze.
 *
 *   cc -O2 -Wall -I../include -o test_area test_area.c ../flora_area.c -lm
 *   ./test_area       # kod wyjscia 0 = OK
 */
#include <math.h>
#include <stdio.h>

#include "flora_area.h"

static int s_fail;

static void check(int ok, const char *what)
{
    printf("%s  %s\n", ok ? "OK  " : "FAIL", what);
    if (!ok) s_fail++;
}

int main(void)
{
    /* Cztery paliki w naroznikach 6 x 4 m, plus jeden w srodku boku. */
    const float x[] = { 0, 6000, 6000, 0, 3000 };
    const float y[] = { 0, 0, 4000, 4000, 0 };
    flora_area_t a;
    check(flora_area_from_points(x, y, 5, &a), "obszar z palikow");
    check(a.xmin == 0 && a.xmax == 6000 && a.ymin == 0 && a.ymax == 4000, "prostokat rozpiety na palikach");

    const float m = 400.0f;
    check(flora_area_allows(&a, m, 3000, 2000), "srodek dozwolony");
    check(flora_area_allows(&a, m, 400, 400), "na granicy marginesu dozwolony");
    check(flora_area_allows(&a, m, 399.5f, 3600.5f), "tolerancja zaokraglenia");
    check(!flora_area_allows(&a, m, 300, 2000), "za blisko granicy x");
    check(!flora_area_allows(&a, m, 3000, 3700), "za blisko granicy y");
    check(!flora_area_allows(&a, m, -500, 2000), "poza obszarem");
    check(!flora_area_allows(&a, m, NAN, 2000), "NaN odrzucony");

    flora_area_t r;
    check(flora_area_inner(&a, m, &r) && r.xmin == 400 && r.ymax == 3600, "obszar wewnetrzny");
    flora_area_t small = { 0, 0, 700, 5000 };
    check(!flora_area_inner(&small, m, &r), "za waski na margines");
    check(!flora_area_allows(&small, m, 350, 2500), "w za waskim nic nie wolno");

    /* Paliki w innej kolejnosci i z ujemnymi wspolrzednymi. */
    const float x2[] = { 2500, -2500 };
    const float y2[] = { -1500, 1500 };
    check(flora_area_from_points(x2, y2, 2, &a) && a.xmin == -2500 && a.ymax == 1500,
          "dwa paliki po przekatnej");

    const float x3[] = { 0, 5000, 2000 };
    const float y3[] = { 0, 300, 100 };
    check(!flora_area_from_points(x3, y3, 3, &a), "paliki w linii: brak obszaru");
    check(!flora_area_from_points(x, y, 1, &a), "jeden palik: brak obszaru");

    printf("WYNIK: %s\n", s_fail ? "BLEDY" : "OK");
    return s_fail ? 1 : 0;
}
