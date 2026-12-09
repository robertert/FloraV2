/**
 * @file flora_area.c
 * @brief Obszar roboczy, opis w flora_area.h.
 */
#include <math.h>

#include "flora_area.h"

#define EPS_MM 1.0f   /* cele przyciete do granicy (flora_seek) nie moga odpasc na zaokragleniu */

bool flora_area_from_points(const float *x, const float *y, int n, flora_area_t *out)
{
    if (!x || !y || !out || n < 2) {
        return false;
    }
    flora_area_t a = { x[0], y[0], x[0], y[0] };
    for (int i = 0; i < n; i++) {
        if (!isfinite(x[i]) || !isfinite(y[i])) {
            return false;
        }
        a.xmin = fminf(a.xmin, x[i]);
        a.xmax = fmaxf(a.xmax, x[i]);
        a.ymin = fminf(a.ymin, y[i]);
        a.ymax = fmaxf(a.ymax, y[i]);
    }
    if (a.xmax - a.xmin < FLORA_AREA_MIN_SIDE_MM || a.ymax - a.ymin < FLORA_AREA_MIN_SIDE_MM) {
        return false;
    }
    *out = a;
    return true;
}

bool flora_area_inner(const flora_area_t *a, float margin_mm, flora_area_t *out)
{
    flora_area_t r = { a->xmin + margin_mm, a->ymin + margin_mm,
                       a->xmax - margin_mm, a->ymax - margin_mm };
    if (!(r.xmax >= r.xmin) || !(r.ymax >= r.ymin)) {
        return false;
    }
    *out = r;
    return true;
}

bool flora_area_allows(const flora_area_t *a, float margin_mm, float x_mm, float y_mm)
{
    flora_area_t r;
    if (!a || !isfinite(x_mm) || !isfinite(y_mm) || !flora_area_inner(a, margin_mm, &r)) {
        return false;
    }
    return x_mm >= r.xmin - EPS_MM && x_mm <= r.xmax + EPS_MM &&
           y_mm >= r.ymin - EPS_MM && y_mm <= r.ymax + EPS_MM;
}
