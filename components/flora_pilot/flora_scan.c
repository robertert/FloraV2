/**
 * @file flora_scan.c
 * @brief Rozgladanie sie za palikami, opis w flora_scan.h.
 */
#include <math.h>
#include <string.h>

#include "flora_scan.h"

void flora_scan_start(flora_scan_t *s, float th0_deg, float step_deg, float dwell_s)
{
    memset(s, 0, sizeof *s);
    if (step_deg < 20.0f) step_deg = 20.0f;
    if (step_deg > 180.0f) step_deg = 180.0f;
    s->th0_deg  = th0_deg;
    s->step_deg = step_deg;
    s->dwell_s  = dwell_s > 0.0f ? dwell_s : 1.0f;
    s->n        = (int)ceilf(360.0f / step_deg - 0.01f);
    s->k        = 0;
    s->state    = FLORA_SCAN_DWELL;
}

bool flora_scan_active(const flora_scan_t *s)
{
    return s->state == FLORA_SCAN_DWELL || s->state == FLORA_SCAN_TURN ||
           s->state == FLORA_SCAN_RETURN;
}

flora_scan_out_t flora_scan_update(flora_scan_t *s, float dt_s, bool turn_finished)
{
    flora_scan_out_t o = { 0 };
    switch (s->state) {
    case FLORA_SCAN_DWELL:
        s->t += dt_s > 0.0f ? dt_s : 0.0f;
        if (s->t < s->dwell_s) {
            break;
        }
        if (s->k + 1 >= s->n) {
            /* Pelne kolo obejrzane - wracamy do kursu, z ktorym robot stanal. */
            s->state = FLORA_SCAN_RETURN;
            o.turn = true;
            o.th_deg = s->th0_deg;
        } else {
            s->k++;
            s->state = FLORA_SCAN_TURN;
            o.turn = true;
            o.th_deg = s->th0_deg + s->k * s->step_deg;
        }
        break;
    case FLORA_SCAN_TURN:
        if (turn_finished) {
            s->state = FLORA_SCAN_DWELL;
            s->t = 0.0f;
        }
        break;
    case FLORA_SCAN_RETURN:
        if (turn_finished) {
            s->state = FLORA_SCAN_DONE;
            o.done = true;
        }
        break;
    default:
        break;
    }
    /* Kat do pilota w (-180, 180] - pilot i tak liczy najkrotsza roznice. */
    if (o.turn) {
        float a = fmodf(o.th_deg + 180.0f, 360.0f);
        if (a < 0.0f) a += 360.0f;
        o.th_deg = a - 180.0f;
    }
    return o;
}
