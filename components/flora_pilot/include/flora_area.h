/**
 * @file flora_area.h
 * @brief Obszar roboczy: prostokat w ukladzie mapy i sprawdzanie celu jazdy.
 *
 * Czysty C, test hostowy w host/test_area.c.
 *
 * Obszar to prostokat osiowy. Wyznaczaja go paliki w naroznikach (prostokat
 * rozpiety na mapie palikow) albo reczny cmd/area. Prostokat jest wypukly,
 * wiec gdy start i cel leza w srodku, cala prosta jazda miedzy nimi tez -
 * wystarczy sprawdzac sam cel.
 *
 * Margines: srodek robota trzyma sie tyle od granicy, zeby korpus
 * (ok. 660 x 360 mm) ani kolo nie wyjechaly za linie palikow i nie
 * zahaczyly o same paliki w naroznikach.
 */
#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FLORA_AREA_MIN_SIDE_MM 1000.0f   /**< krotszy bok = obszar niewazny */

typedef struct {
    float xmin, ymin, xmax, ymax;   /**< mm, uklad mapy */
} flora_area_t;

/**
 * Prostokat rozpiety na punktach (palikach).
 * @return false gdy punktow < 2 albo ktorys bok < FLORA_AREA_MIN_SIDE_MM
 */
bool flora_area_from_points(const float *x, const float *y, int n, flora_area_t *out);

/** Prostokat pomniejszony o margines; false, gdy nic nie zostaje. */
bool flora_area_inner(const flora_area_t *a, float margin_mm, flora_area_t *out);

/** Czy punkt (cel) lezy w obszarze pomniejszonym o margines (z tolerancja 1 mm). */
bool flora_area_allows(const flora_area_t *a, float margin_mm, float x_mm, float y_mm);

#ifdef __cplusplus
}
#endif
