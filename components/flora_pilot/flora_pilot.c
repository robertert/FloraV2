/**
 * @file flora_pilot.c
 * @brief Jazda do punktu, opis w flora_pilot.h.
 */
#include <math.h>
#include <string.h>

#include "flora_pilot.h"

#define DEG2RAD 0.017453292f
#define RAD2DEG 57.29578f

#define DETOUR_TOL_MM   100.0f   /**< punkt posredni nie musi byc trafiony co do cm */
#define SAME_PLACE_MM  200.0f   /**< objazd urwany blizej niz tyle = ta sama przeszkoda */
#define AVOID_PROGRESS_MM 200.0f /**< tyle blizej celu zeruje licznik prob */
#define GAP_STEP_DEG    5
#define GAP_MAX_DEG   120        /**< poza obrazem (80) liczy sie sama pamiec */
/* Stale dobrane w symulacji na 1000 losowych scen (25.12.2026). */
#define GAP_MIN_MM    400.0f     /**< najkrotszy odcinek objazdu */
#define GAP_LEN_STEP_MM 100.0f
#define GAP_SPARE_MM   80.0f     /**< zapas przed progiem straznika */
#define GAP_TRIED_DEG  15.0f     /**< tak blisko zablokowanego kursu nie probuje */
#define GAP_TURN_MM     3.0f     /**< stopien obrotu kosztuje tyle drogi */
#define GAP_HIT_MM    800.0f     /**< kara: po odcinku dalej cos stoi na drodze */
#define GAP_SWITCH_MM 500.0f
#define MEM_PERIOD_S    0.3f     /**< co ile dopisuje; kamera daje ok. 3 kl/s */
#define MEM_STILL_DEG   2.0f     /**< w obrocie obraz jest spozniony, wtedy nie pisze */
#define MEM_CELL_MM   100.0f     /**< blizej niz tyle = ta sama przeszkoda */
#define MEM_NEAR_MM   250.0f     /**< blizej kamera nie widzi, wiec nie kasuje */
/* Nagranie z pokoju 25.12.2026: odczyty do 61 cm potwierdzaly sie z bliska w
 * ok. 40-50 %, a 69-79 cm w ok. 11 %. Dalsze zasmiecaly mapke i zamykaly droge.
 * Powyzej ok. 1 m kamera zawsze mowi "wolne", wiec z daleka nie kasuje. */
#define MEM_FAR_MM    650.0f
#define MEM_CLEAR_MM  700.0f
#define MEM_KEEP_S    120.0f
#define MEM_MIN_HITS    2
#define MEM_MAX_HITS    5
/* Planowanie drogi na siatce wokol robota (robot w srodku). */
#define GRID_N         49
#define GRID_MM     100.0f
#define GRID_SIDE_MM   50.0f     /**< pamiec zna tylko srodek wycinka obrazu */
#define GRID_SPARE_MM  40.0f     /**< zapas przed progiem straznika */
#define GRID_NEAR_MM  420.0f     /**< blizej rog korpusu zahacza w obrocie: drozej */
#define GRID_NEAR_COST 30
#define VIEW_RANGE_MM  4000.0f   /**< "wolne do konca zasiegu" liczone jako tyle */
#define VIEW_TIE         0.2f    /**< strony rozne mniej niz o tyle = remis */

/** Najkrotsza roznica katow a - b, -180..180. */
static float diff180(float a, float b)
{
    float d = fmodf(a - b + 540.0f, 360.0f);
    if (d < 0.0f) d += 360.0f;
    return d - 180.0f;
}

static float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

void flora_pilot_init(flora_pilot_t *p, const flora_pilot_cfg_t *cfg)
{
    memset(p, 0, sizeof *p);
    p->cfg = *cfg;
    p->state = FLORA_PILOT_IDLE;
}

void flora_pilot_set_cfg(flora_pilot_t *p, const flora_pilot_cfg_t *cfg)
{
    p->cfg = *cfg;
}

static void begin(flora_pilot_t *p, flora_pilot_state_t st)
{
    p->state = st;
    p->fail = FLORA_PILOT_FAIL_NONE;
    p->t = 0.0f;
    p->t_progress = 0.0f;
    p->best = -1.0f;      /* pierwsza miara ustawi */
    p->t_blocked = 0.0f;
    p->detour = false;
    p->avoids = 0;
    p->stuck = 0;
    p->near_goal = -1.0f;
    p->side = 0;
    p->side_tries[0] = p->side_tries[1] = 0;
    memset(p->mem, 0, sizeof p->mem);
    p->mem_t = 0.0f;
    p->mem_th = 1e9f;     /* pierwszy krok tylko zapamietuje kurs */
}

void flora_pilot_sense(flora_pilot_t *p, bool fwd_blocked, const uint8_t *sectors,
                       float fov_deg)
{
    p->blocked = fwd_blocked;
    p->view_ok = sectors != NULL && fov_deg > 0.0f;
    if (p->view_ok) {
        memcpy(p->view, sectors, sizeof p->view);
        p->view_fov_deg = fov_deg;
    }
}

void flora_pilot_set_area(flora_pilot_t *p, const flora_area_t *a, float margin_mm)
{
    p->area_ok = a != NULL;
    if (a) {
        p->area = *a;
        p->area_margin_mm = margin_mm;
    }
}

/** Wolne miejsce w sektorze [mm]; "nie wiem" liczy sie jak zajete. */
static float clearance(uint8_t v)
{
    if (v == 0 || v == 255) return 0.0f;
    if (v == 254) return VIEW_RANGE_MM;
    return v * 10.0f;
}

/** Srednie wolne miejsce w lewej (side +1) albo prawej polowie wachlarza. */
static float side_score(const flora_pilot_t *p, int side)
{
    const int half = FLORA_PILOT_VIEW_SECTORS / 2;
    const int from = side > 0 ? 0 : half;   /* sektory od lewej */
    float sum = 0.0f;
    for (int i = from; i < from + half; i++) {
        sum += clearance(p->view[i]);
    }
    return sum / half;
}

static int side_idx(int side)
{
    return side > 0 ? 1 : 0;
}

/** Punkt posredni po stronie `side`; false gdy wypada poza obszarem. */
static bool detour_point(flora_pilot_t *p, int side, float x, float y, float th,
                         float *wx, float *wy)
{
    float a = p->cfg.avoid_deg + p->cfg.avoid_step_deg * p->side_tries[side_idx(side)];
    if (a > 90.0f) a = 90.0f;
    const float h = (th + side * a) * DEG2RAD;
    *wx = x + p->cfg.avoid_len_mm * cosf(h);
    *wy = y + p->cfg.avoid_len_mm * sinf(h);
    return !p->area_ok ||
           flora_area_allows(&p->area, p->area_margin_mm, *wx, *wy);
}

static void mem_add(flora_pilot_t *p, float x, float y)
{
    flora_pilot_mem_t *slot = &p->mem[0];
    for (int i = 0; i < FLORA_PILOT_MEM; i++) {
        flora_pilot_mem_t *m = &p->mem[i];
        if (m->hits > 0 && hypotf(m->x - x, m->y - y) < MEM_CELL_MM) {
            m->x += 0.3f * (x - m->x);
            m->y += 0.3f * (y - m->y);
            m->t = p->t;
            if (m->hits < MEM_MAX_HITS) m->hits++;
            return;
        }
        /* Wolne miejsce, a gdy go nie ma - najdawniej widziana. */
        if (slot->hits > 0 && (m->hits == 0 || m->t < slot->t)) {
            slot = m;
        }
    }
    *slot = (flora_pilot_mem_t){ .x = x, .y = y, .t = p->t, .hits = 1 };
}

/** Dopisuje biezacy obraz i zdejmuje to, czego kamera juz nie potwierdza. */
static void mem_update(flora_pilot_t *p, float x, float y, float th)
{
    if (p->t - p->mem_t < MEM_PERIOD_S) {
        return;
    }
    const bool still = p->mem_th < 1e8f && fabsf(diff180(th, p->mem_th)) <= MEM_STILL_DEG;
    p->mem_t = p->t;
    p->mem_th = th;
    if (!still || !p->view_ok) {
        return;
    }
    const float step = p->view_fov_deg / FLORA_PILOT_VIEW_SECTORS;
    const float cx = x + p->cfg.cam_x_mm * cosf(th * DEG2RAD);
    const float cy = y + p->cfg.cam_x_mm * sinf(th * DEG2RAD);

    for (int i = 0; i < FLORA_PILOT_MEM; i++) {
        flora_pilot_mem_t *m = &p->mem[i];
        if (m->hits == 0) {
            continue;
        }
        const float d = hypotf(m->x - cx, m->y - cy);
        const float a = diff180(atan2f(m->y - cy, m->x - cx) * RAD2DEG, th);
        const int s = (int)floorf((0.5f * p->view_fov_deg - a) / step);
        if (p->t - m->t > MEM_KEEP_S) {
            m->hits = 0;
        } else if (d > MEM_NEAR_MM && d < MEM_CLEAR_MM && s >= 0 &&
                   s < FLORA_PILOT_VIEW_SECTORS && clearance(p->view[s]) > d + MEM_CELL_MM) {
            m->hits--;                     /* widac za nia wolne */
        }
    }
    for (int i = 0; i < FLORA_PILOT_VIEW_SECTORS; i++) {
        const float d = p->view[i] * 10.0f;
        if (p->view[i] > 0 && p->view[i] < 254 && d < MEM_FAR_MM) {
            const float h = (th + 0.5f * p->view_fov_deg - (i + 0.5f) * step) * DEG2RAD;
            mem_add(p, cx + d * cosf(h), cy + d * sinf(h));
        }
    }
}

typedef struct { float x, y; } pt_t;

/**
 * Najdluzszy odcinek [mm] pod katem `a` (stopnie, + w lewo), zanim straznik
 * by go zatrzymal; < 0 = zablokowany od razu. Punkty w ukladzie robota.
 */
static float free_length(const flora_pilot_cfg_t *c, const pt_t *pt, int n, float a)
{
    const float cs = cosf(a * DEG2RAD), sn = sinf(a * DEG2RAD);
    float len = 1e9f;
    for (int i = 0; i < n; i++) {
        const float fx = pt[i].x * cs + pt[i].y * sn;
        const float ly = -pt[i].x * sn + pt[i].y * cs;
        if (fx > 0.0f && fabsf(ly) <= c->corridor_half_mm) {
            len = fminf(len, fx - c->cam_x_mm - c->stop_mm - GAP_SPARE_MM);
        }
    }
    return len;
}

/** Jak free_length, ale w kierunku punktu (x, y) i z ukladem mapy. */
static float free_length_at(const flora_pilot_cfg_t *c, const pt_t *pt, int n,
                            float x, float y)
{
    return free_length(c, pt, n, atan2f(y, x) * RAD2DEG);
}

/** Najlepsza luka w obrazie kamery i w pamieci przeszkod -> wx, wy, side. false = nie ma. */
static bool find_gap(flora_pilot_t *p, float x, float y, float th)
{
    const flora_pilot_cfg_t *c = &p->cfg;
    const float step = p->view_fov_deg / FLORA_PILOT_VIEW_SECTORS;
    pt_t pt[3 * FLORA_PILOT_VIEW_SECTORS + 1 + FLORA_PILOT_MEM];
    float unk[FLORA_PILOT_VIEW_SECTORS];
    int n = 0, nu = 0;

    for (int i = 0; i < FLORA_PILOT_VIEW_SECTORS; i++) {
        const float ang = 0.5f * p->view_fov_deg - (i + 0.5f) * step;   /* lewo dodatnie */
        const uint8_t v = p->view[i];
        if (v == 0) {
            unk[nu++] = ang;
        } else if (v < 254) {
            for (int k = -1; k <= 1; k++) {      /* srodek i brzegi wycinka */
                const float h = (ang + 0.5f * k * step) * DEG2RAD;
                pt[n++] = (pt_t){ c->cam_x_mm + v * 10.0f * cosf(h), v * 10.0f * sinf(h) };
            }
        }
    }
    /* Stoi, a kamera widzi czysto: zatrzymal dalmierz. Przeszkoda jest
     * gdzies na wprost, kamera jej nie pokaze. */
    if (nu == 0 && free_length(c, pt, n, 0.0f) > 0.0f) {
        pt[n++] = (pt_t){ c->cam_x_mm + c->stop_mm, 0.0f };
    }

    /* Dopiero po sprawdzeniu dalmierza: pamiec nie moze go zagluszyc. */
    for (int i = 0; i < FLORA_PILOT_MEM; i++) {
        if (p->mem[i].hits >= MEM_MIN_HITS) {
            const float dx = p->mem[i].x - x, dy = p->mem[i].y - y;
            const float cs = cosf(th * DEG2RAD), sn = sinf(th * DEG2RAD);
            pt[n++] = (pt_t){ dx * cs + dy * sn, -dx * sn + dy * cs };
        }
    }

    float best = 1e9f;
    for (int a = -GAP_MAX_DEG; a <= GAP_MAX_DEG; a += GAP_STEP_DEG) {
        const float h = th + a;
        bool ok = true;
        for (int i = 0; i < nu && ok; i++) {
            ok = fabsf(unk[i] - a) > c->unknown_cone_deg;
        }
        for (int i = 0; i < p->n_tried && ok; i++) {
            ok = fabsf(diff180(h, p->tried[i])) > GAP_TRIED_DEG;
        }
        if (!ok) {
            continue;
        }
        const float room = free_length(c, pt, n, (float)a);
        for (float len = GAP_MIN_MM; len <= fmaxf(c->avoid_len_mm, GAP_MIN_MM) + 1.0f && len <= room;
             len += GAP_LEN_STEP_MM) {
            const float lx = len * cosf(a * DEG2RAD), ly = len * sinf(a * DEG2RAD);
            const float wx = x + len * cosf(h * DEG2RAD), wy = y + len * sinf(h * DEG2RAD);
            if (p->area_ok && !flora_area_allows(&p->area, p->area_margin_mm, wx, wy)) {
                continue;
            }
            /* Drugi odcinek: czy z punktu posredniego widac wolna droge do celu. */
            const float left = hypotf(p->gx - wx, p->gy - wy);
            const float to_goal = diff180(atan2f(p->gy - wy, p->gx - wx) * RAD2DEG, th);
            const float cs = cosf(to_goal * DEG2RAD), sn = sinf(to_goal * DEG2RAD);
            float cost = len + left + GAP_TURN_MM * (fabsf((float)a) + fabsf(to_goal - a));
            for (int i = 0; i < n; i++) {
                const float dx = pt[i].x - lx, dy = pt[i].y - ly;
                const float fx = dx * cs + dy * sn;
                if (fx > 0.0f && fx < left + c->cam_x_mm &&
                    fabsf(-dx * sn + dy * cs) <= c->corridor_half_mm) {
                    cost += GAP_HIT_MM;
                    break;
                }
            }
            if (p->side != 0 && a * p->side < 0) {
                cost += GAP_SWITCH_MM;           /* nie skakac miedzy stronami */
            }
            if (cost < best) {
                best = cost;
                p->wx = wx;
                p->wy = wy;
                p->gap_side = a >= 0 ? 1 : -1;
            }
        }
    }
    return best < 1e9f;
}

typedef enum { PLAN_NONE, PLAN_VIA, PLAN_DIRECT } plan_t;

/**
 * Najkrotsza droga do celu miedzy zapamietanymi przeszkodami, z korytarzem i
 * progiem straznika. PLAN_VIA: p->wx, p->wy = najdalszy punkt drogi, do
 * ktorego mozna jechac prosto. PLAN_DIRECT: prosta do celu wolna.
 * Nieznane miejsca liczy jako wolne. Tablice statyczne: pilot jest jeden.
 */
static plan_t plan_with(flora_pilot_t *p, float x, float y, float side_mm, float spare_mm)
{
    static uint16_t cost[GRID_N * GRID_N], queue[GRID_N * GRID_N];
    static int8_t from[GRID_N * GRID_N];
    static uint8_t queued[GRID_N * GRID_N];
    static const int8_t DX[8] = { 1, 1, 0, -1, -1, -1, 0, 1 };
    static const int8_t DY[8] = { 0, 1, 1, 1, 0, -1, -1, -1 };
    flora_pilot_cfg_t wide = p->cfg;
    wide.corridor_half_mm += side_mm;
    const flora_pilot_cfg_t *c = &wide;
    const float ahead = c->cam_x_mm + c->stop_mm + spare_mm;
    const int mid = GRID_N / 2;
    pt_t pt[FLORA_PILOT_MEM];
    int n = 0;

    for (int i = 0; i < FLORA_PILOT_MEM; i++) {
        if (p->mem[i].hits >= MEM_MIN_HITS) {
            pt[n++] = (pt_t){ p->mem[i].x - x, p->mem[i].y - y };
        }
    }
    const float gx = p->gx - x, gy = p->gy - y;
    const float gd = hypotf(gx, gy);
    if (free_length_at(c, pt, n, gx, gy) >= gd) {
        return PLAN_DIRECT;
    }

    memset(cost, 0xff, sizeof cost);
    memset(queued, 0, sizeof queued);
    int head = 0, tail = 0, count = 1;
    const int start = mid * GRID_N + mid;
    cost[start] = 0;
    from[start] = -1;
    queue[tail++] = (uint16_t)start;
    int best = -1;
    float best_cost = 1e9f;
    while (count > 0) {
        const int k = queue[head];
        head = (head + 1) % (GRID_N * GRID_N);
        count--;
        queued[k] = 0;
        const int kx = k % GRID_N, ky = k / GRID_N;
        const float ax = (kx - mid) * GRID_MM, ay = (ky - mid) * GRID_MM;
        for (int d = 0; d < 8; d++) {
            const int nx = kx + DX[d], ny = ky + DY[d];
            if (nx < 0 || ny < 0 || nx >= GRID_N || ny >= GRID_N) {
                continue;
            }
            const int to = ny * GRID_N + nx;
            const float len = (d & 1) ? 1.4142f : 1.0f;
            int step = (d & 1) ? 14 : 10;
            if (cost[k] + step >= cost[to]) {
                continue;
            }
            const float bx = ax + DX[d] * GRID_MM, by = ay + DY[d] * GRID_MM;
            if (p->area_ok &&
                !flora_area_allows(&p->area, p->area_margin_mm, x + bx, y + by)) {
                continue;
            }
            const float ux = DX[d] / len, uy = DY[d] / len;
            bool ok = true;
            for (int i = 0; i < n; i++) {
                const float ox = pt[i].x - ax, oy = pt[i].y - ay;
                const float fx = ox * ux + oy * uy;
                if (fx > 0.0f && fx < ahead + len * GRID_MM &&
                    fabsf(oy * ux - ox * uy) <= c->corridor_half_mm) {
                    ok = false;
                    break;
                }
                const float qx = pt[i].x - bx, qy = pt[i].y - by;
                if (qx * qx + qy * qy < GRID_NEAR_MM * GRID_NEAR_MM) {
                    step = ((d & 1) ? 14 : 10) + GRID_NEAR_COST;
                }
            }
            if (!ok || cost[k] + step >= cost[to]) {
                continue;
            }
            cost[to] = (uint16_t)(cost[k] + step);
            from[to] = (int8_t)d;
            if (!queued[to]) {
                queued[to] = 1;
                queue[tail] = (uint16_t)to;
                tail = (tail + 1) % (GRID_N * GRID_N);
                count++;
            }
        }
    }
    /* Cel w siatce: jego kratka. Dalej: brzeg siatki najblizszy celowi. */
    const bool inside = fabsf(gx) < (mid - 1) * GRID_MM && fabsf(gy) < (mid - 1) * GRID_MM;
    for (int k = 0; k < GRID_N * GRID_N; k++) {
        const int kx = k % GRID_N, ky = k / GRID_N;
        if (cost[k] == 0xffff || k == start) {
            continue;
        }
        const float left = hypotf(gx - (kx - mid) * GRID_MM, gy - (ky - mid) * GRID_MM);
        const bool edge = kx == 0 || ky == 0 || kx == GRID_N - 1 || ky == GRID_N - 1;
        if (inside ? left > GRID_MM : !edge) {
            continue;
        }
        const float sum = cost[k] * 10.0f + left;
        if (sum < best_cost) {
            best_cost = sum;
            best = k;
        }
    }
    if (best < 0) {
        return PLAN_NONE;
    }
    /* Od konca drogi: pierwszy punkt, do ktorego da sie jechac prosto. */
    int k = best;
    while (k != start) {
        const float wx = (k % GRID_N - mid) * GRID_MM, wy = (k / GRID_N - mid) * GRID_MM;
        const int d = from[k];
        const int prev = k - DY[d] * GRID_N - DX[d];
        if (prev == start || free_length_at(c, pt, n, wx, wy) >= hypotf(wx, wy)) {
            p->wx = x + wx;
            p->wy = y + wy;
            break;
        }
        k = prev;
    }
    return PLAN_VIA;
}

/** Najpierw z zapasem; w ciasnym miejscu na styk z progami straznika. */
static plan_t plan_path(flora_pilot_t *p, float x, float y)
{
    const plan_t r = plan_with(p, x, y, GRID_SIDE_MM, GRID_SPARE_MM);
    return r != PLAN_NONE ? r : plan_with(p, x, y, 0.0f, 0.0f);
}

/** Wybiera strone i punkt objazdu. false = nie ma gdzie (poza obszarem). */
static bool plan_detour(flora_pilot_t *p, float x, float y, float th)
{
    /* Objazd zablokowany, zanim robot odjechal: to dalej ta sama
     * przeszkoda. Kat liczymy od kursu, przy ktorym stanal PIERWSZY raz -
     * od biezacego "w prawo" po probie w lewo wracaloby wprost na nia. */
    const float now_th = th;
    const bool same = p->detour &&
                      hypotf(x - p->base_x, y - p->base_y) < SAME_PLACE_MM;
    if (same) {
        th = p->base_th;
    } else {
        p->base_x = x;
        p->base_y = y;
        p->base_th = th;
        p->here[0] = p->here[1] = 0;
        p->n_tried = 0;
    }
    if (p->n_tried < FLORA_PILOT_TRIED) {
        p->tried[p->n_tried++] = now_th;
    }
    /* Najpierw cala droga na mapce; ten sam kurs, co zablokowany, znaczy, ze
     * mapka nie zna przeszkody (dalmierz) - wtedy luka z obrazu. */
    if (p->view_ok && plan_path(p, x, y) == PLAN_VIA) {
        const float a = diff180(atan2f(p->wy - y, p->wx - x) * RAD2DEG, now_th);
        if (fabsf(a) > GAP_TRIED_DEG) {
            p->side = a >= 0.0f ? 1 : -1;
            p->side_tries[side_idx(p->side)]++;
            p->here[side_idx(p->side)]++;
            p->detour = true;
            p->avoids++;
            return true;
        }
    }
    if (p->view_ok && p->view_fov_deg > 0.0f && find_gap(p, x, y, now_th)) {
        p->side = p->gap_side;
        p->side_tries[side_idx(p->side)]++;
        p->here[side_idx(p->side)]++;
        p->detour = true;
        p->avoids++;
        return true;
    }
    const float rel = diff180(atan2f(p->gy - y, p->gx - x) * RAD2DEG, th);
    const int goal_side = rel >= 0.0f ? 1 : -1;
    int side;
    if (same) {
        /* Na zmiane: lewo, prawo, potem obie mocniej. */
        side = p->here[side_idx(-p->side)] <= p->here[side_idx(p->side)]
               ? -p->side : p->side;
    } else if (p->view_ok) {
        const float l = side_score(p, 1), r = side_score(p, -1);
        const float m = fmaxf(l, r);
        if (fabsf(l - r) <= VIEW_TIE * m) {
            side = goal_side;
        } else {
            side = l > r ? 1 : -1;
        }
    } else if (p->side == 0) {
        side = goal_side;
    } else {
        /* Bez kamery: dwie proby po jednej stronie, potem druga. */
        side = p->side_tries[side_idx(p->side)] >= 2 ? -p->side : p->side;
    }
    float wx, wy;
    if (!detour_point(p, side, x, y, th, &wx, &wy)) {
        side = -side;
        if (!detour_point(p, side, x, y, th, &wx, &wy)) {
            return false;
        }
    }
    p->side = side;
    p->side_tries[side_idx(side)]++;
    p->here[side_idx(side)]++;
    p->wx = wx;
    p->wy = wy;
    p->detour = true;
    p->avoids++;
    return true;
}

void flora_pilot_goto(flora_pilot_t *p, float x_mm, float y_mm)
{
    p->gx = x_mm;
    p->gy = y_mm;
    p->has_point = true;
    p->has_final = false;
    begin(p, FLORA_PILOT_TURN);
}

void flora_pilot_goto_pose(flora_pilot_t *p, float x_mm, float y_mm, float th_deg)
{
    flora_pilot_goto(p, x_mm, y_mm);
    p->gth = th_deg;
    p->has_final = true;
}

void flora_pilot_turn(flora_pilot_t *p, float th_deg)
{
    p->gth = th_deg;
    p->has_point = false;
    p->has_final = true;
    begin(p, FLORA_PILOT_FINAL);
}

void flora_pilot_cancel(flora_pilot_t *p)
{
    if (flora_pilot_busy(p)) {
        p->state = FLORA_PILOT_FAILED;
        p->fail = FLORA_PILOT_FAIL_CANCELLED;
    }
}

bool flora_pilot_busy(const flora_pilot_t *p)
{
    return p->state == FLORA_PILOT_TURN || p->state == FLORA_PILOT_DRIVE ||
           p->state == FLORA_PILOT_FINAL;
}

/** Predkosc obrotu w miejscu dla bledu kursu, st/s ze znakiem. */
static float turn_rate(const flora_pilot_cfg_t *c, float err_deg)
{
    float w = c->k_heading * err_deg;
    const float a = fabsf(w);
    if (a > c->w_max_dps) {
        w = w > 0.0f ? c->w_max_dps : -c->w_max_dps;
    } else if (a < c->w_min_dps) {
        w = err_deg >= 0.0f ? c->w_min_dps : -c->w_min_dps;
    }
    return w;
}

/** Postep liczony jako spadek miary (odleglosc w mm albo blad w st x10). */
static void note_progress(flora_pilot_t *p, float measure)
{
    if (p->best < 0.0f || measure < p->best - p->cfg.progress_mm) {
        p->best = measure;
        p->t_progress = p->t;
    }
}

/** Nowy etap: licznik postepu od nowa, bo zmienia sie miara. */
static void next_stage(flora_pilot_t *p, flora_pilot_state_t st)
{
    p->state = st;
    p->best = -1.0f;
    p->t_progress = p->t;
}

flora_pilot_out_t flora_pilot_update(flora_pilot_t *p, float x_mm, float y_mm,
                                     float th_deg, float dt_s)
{
    const flora_pilot_cfg_t *c = &p->cfg;
    flora_pilot_out_t o = { .state = p->state, .fail = p->fail };

    if (!flora_pilot_busy(p)) {
        p->last = o;
        return o;
    }
    if (dt_s > 0.0f) {
        p->t += dt_s;
        mem_update(p, x_mm, y_mm, th_deg);
    }

    float v = 0.0f, w_dps = 0.0f;
    float dx = p->gx - x_mm, dy = p->gy - y_mm;
    float dist = p->has_point ? sqrtf(dx * dx + dy * dy) : 0.0f;

    /* Objazd: jedzie do punktu posredniego, po nim znowu na cel. */
    if (p->detour) {
        const float ex = p->wx - x_mm, ey = p->wy - y_mm;
        const float de = sqrtf(ex * ex + ey * ey);
        if (de <= fmaxf(c->pos_tol_mm, DETOUR_TOL_MM)) {
            /* Dalej wedlug mapki: prosto na cel dopiero, gdy droga wolna. */
            p->detour = plan_path(p, x_mm, y_mm) == PLAN_VIA;
            next_stage(p, FLORA_PILOT_TURN);
            if (p->detour) {
                dx = p->wx - x_mm; dy = p->wy - y_mm;
                dist = sqrtf(dx * dx + dy * dy);
            }
        } else if (dist > c->pos_tol_mm) {
            dx = ex; dy = ey; dist = de;
        }
    }

    /* Przeszkoda: straznik trzyma jazde w przod. Liczy sie tylko w DRIVE -
     * obrot w miejscu straznik puszcza. */
    if (p->state == FLORA_PILOT_DRIVE && p->blocked && dt_s > 0.0f) {
        p->t_blocked += dt_s;
    } else if (!p->blocked) {
        p->t_blocked = 0.0f;
    }
    if (c->avoid_n > 0 && p->has_point && p->t_blocked >= c->avoid_wait_s) {
        p->t_blocked = 0.0f;
        /* Limit liczy proby BEZ zblizenia do celu: krotkie objazdy, ktore
         * posuwaja robota naprzod, go nie zuzywaja. */
        const float goal = hypotf(p->gx - x_mm, p->gy - y_mm);
        if (p->near_goal < 0.0f || goal < p->near_goal - AVOID_PROGRESS_MM) {
            p->near_goal = goal;
            p->stuck = 0;
        }
        if (p->stuck++ >= c->avoid_n || !plan_detour(p, x_mm, y_mm, th_deg)) {
            p->state = FLORA_PILOT_FAILED;
            p->fail = FLORA_PILOT_FAIL_BLOCKED;
            o.state = p->state;
            o.fail = p->fail;
            o.avoids = p->avoids;
            p->last = o;
            return o;
        }
        next_stage(p, FLORA_PILOT_TURN);
        dx = p->wx - x_mm; dy = p->wy - y_mm;
        dist = sqrtf(dx * dx + dy * dy);
    }

    if (p->state == FLORA_PILOT_TURN || p->state == FLORA_PILOT_DRIVE) {
        o.dist_mm = dist;
        if (dist <= c->pos_tol_mm) {
            p->detour = false;
            if (p->has_final) {
                next_stage(p, FLORA_PILOT_FINAL);
            } else {
                p->state = FLORA_PILOT_DONE;
            }
        } else {
            const float err = diff180(atan2f(dy, dx) * RAD2DEG, th_deg);
            o.err_deg = err;
            if (p->state == FLORA_PILOT_TURN) {
                if (fabsf(err) <= c->turn_out_deg) {
                    next_stage(p, FLORA_PILOT_DRIVE);
                } else {
                    w_dps = turn_rate(c, err);
                    note_progress(p, fabsf(err) * 10.0f);
                }
            }
            if (p->state == FLORA_PILOT_DRIVE) {
                if (fabsf(err) > c->turn_in_deg) {
                    next_stage(p, FLORA_PILOT_TURN);
                    w_dps = turn_rate(c, err);
                } else {
                    v = c->v_max;
                    if (dist < c->slow_radius_mm && c->slow_radius_mm > 0.0f) {
                        v = c->v_min + (c->v_max - c->v_min) * dist / c->slow_radius_mm;
                    }
                    w_dps = clampf(c->k_heading * err, -c->w_max_dps, c->w_max_dps);
                    note_progress(p, dist);
                }
            }
        }
    }

    if (p->state == FLORA_PILOT_FINAL) {
        const float err = diff180(p->gth, th_deg);
        o.err_deg = err;
        o.dist_mm = dist;
        if (fabsf(err) <= c->th_tol_deg) {
            p->state = FLORA_PILOT_DONE;
        } else {
            v = 0.0f;
            w_dps = turn_rate(c, err);
            note_progress(p, fabsf(err) * 10.0f);
        }
    }

    if (flora_pilot_busy(p)) {
        if (p->t - p->t_progress > c->no_progress_s) {
            p->state = FLORA_PILOT_FAILED;
            p->fail = FLORA_PILOT_FAIL_NO_PROGRESS;
        } else if (c->timeout_s > 0.0f && p->t > c->timeout_s) {
            p->state = FLORA_PILOT_FAILED;
            p->fail = FLORA_PILOT_FAIL_TIMEOUT;
        }
    }

    if (flora_pilot_busy(p)) {
        /* w dodatnie = CCW = prawe kolo szybciej. */
        const float dv = w_dps * DEG2RAD * 0.5f * c->track_mm;
        o.v_l = v - dv;
        o.v_r = v + dv;
    }
    o.state = p->state;
    o.fail = p->fail;
    o.detour = p->detour;
    o.avoids = p->avoids;
    p->last = o;
    return o;
}
