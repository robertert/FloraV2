/**
 * @file flora_tagfix.c
 * @brief Poprawka pozycji z palika po dojezdzie, opis w flora_tagfix.h.
 */
#include <math.h>
#include <string.h>

#include "flora_tagfix.h"

#define R2D 57.29577951f

static float wrap180(float a)
{
    a = fmodf(a + 180.0f, 360.0f);
    if (a < 0.0f) a += 360.0f;
    return a - 180.0f;
}

/** Palik w zasiegu, do ktorego trzeba sie najmniej obrocic; -1 = brak. */
static int pick(const flora_tagfix_t *f, float px, float py, float pth, float *th)
{
    int best = -1;
    float best_turn = 0.0f;
    for (int i = 0; i < f->n; i++) {
        const float dx = f->x[i] - px, dy = f->y[i] - py;
        const float d = hypotf(dx, dy);
        if (f->used[i] || !(d >= f->cfg.min_mm && d <= f->cfg.max_mm)) {
            continue;
        }
        const float b = atan2f(dy, dx) * R2D;
        const float turn = fabsf(wrap180(b - pth));
        if (best < 0 || turn < best_turn) {
            best = i;
            best_turn = turn;
            *th = b;
        }
    }
    return best;
}

static bool next(flora_tagfix_t *f, float px, float py, float pth, flora_tagfix_out_t *o)
{
    const int i = f->seen < f->want && f->tries > 0 ? pick(f, px, py, pth, &o->th_deg) : -1;
    if (i < 0) {
        f->active = false;
        o->done = true;
        return false;
    }
    f->used[i] = true;
    f->tries--;
    f->turning = true;
    o->turn = true;
    return true;
}

bool flora_tagfix_start(flora_tagfix_t *f, const flora_tagfix_cfg_t *cfg, int want,
                        const float *x_mm, const float *y_mm, int n,
                        float px_mm, float py_mm, float pth_deg)
{
    memset(f, 0, sizeof *f);
    f->cfg = *cfg;
    f->n = n > FLORA_TAGFIX_MAX_TAGS ? FLORA_TAGFIX_MAX_TAGS : n;
    for (int i = 0; i < f->n; i++) {
        f->x[i] = x_mm[i];
        f->y[i] = y_mm[i];
    }
    f->want  = want;
    f->tries = want + 1;      /* jedna proba zapasowa, gdy palik jest zasloniety */
    float th;
    f->active = want > 0 && pick(f, px_mm, py_mm, pth_deg, &th) >= 0;
    return f->active;
}

flora_tagfix_out_t flora_tagfix_update(flora_tagfix_t *f, float dt_s, bool turn_finished,
                                       float px_mm, float py_mm, float pth_deg,
                                       uint32_t n_tag, uint32_t n_rej)
{
    flora_tagfix_out_t o = { 0 };
    if (!f->active) {
        return o;
    }
    if (f->tries == f->want + 1) {               /* pierwszy krok */
        next(f, px_mm, py_mm, pth_deg, &o);
        return o;
    }
    if (f->turning) {
        if (turn_finished) {
            f->turning = false;
            f->t = 0.0f;
            f->tag0 = n_tag;
            f->any0 = n_tag + n_rej;
        }
        return o;
    }
    f->t += dt_s > 0.0f ? dt_s : 0.0f;
    const uint32_t got = n_tag - f->tag0;
    const bool nothing = n_tag + n_rej == f->any0;
    if (got >= (uint32_t)f->cfg.need || f->t >= f->cfg.max_s || (nothing && f->t >= f->cfg.see_s)) {
        if (got > 0) {
            f->seen++;
        }
        next(f, px_mm, py_mm, pth_deg, &o);
    }
    return o;
}
