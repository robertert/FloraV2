/*
 * Symulacje Monte Carlo do rozdzialu 6 pracy: F-02 S, F-03, N-02 S.
 *
 * Decyzje podejmuje PRAWDZIWY kod robota (flora_mission, flora_seek,
 * flora_pilot, flora_area, flora_sun). Symulowane sa: ruch robota, slonce,
 * cienie, chmury, przeszkody, kamera ze straznikiem i blad pozycji.
 *
 *   sh tools/analysis/sim_mc.sh            # kompiluje i liczy wszystko
 *   ./sim_mc f02|f03|n02 [ziarno] [-v]
 *
 * ZALOZENIA (ustalone przed pierwszym uruchomieniem):
 *  - blad pozycji: proces losowy, 40 mm RMS i 2 st, stala czasowa 30 s
 *    (N-01 na robocie: 31-44 mm);
 *  - predkosc 65 mm/s: tyle zostaje pilotowi przy pid_vmax 150 i p_wmax 25;
 *  - F-02: ogrod 4-8 x 4-8 m, 1-4 walce (promien 0,2-0,8 m, wysokosc
 *    1,5-4 m) w ogrodzie albo do 1 m za granica, slonce 20-60 st nad
 *    horyzontem z losowej strony, nieruchome w trakcie proby; cien liczony
 *    na wysokosci kopuly 0,84 m; start w cieniu; slonce na 20-90%
 *    dostepnej powierzchni (inaczej nie ma czego szukac);
 *    udana proba = po PIERWSZYM szukaniu srodek robota stoi w sloncu;
 *  - F-03: pelne zachmurzenie 24 h, jasnosc zalezna od wysokosci slonca
 *    i od losowo zmiennej grubosci chmur (30%, stala czasowa 20 min);
 *  - N-02: obszar 1,5-6 x 1,5-6 m, 0-2 przeszkody, po 10 celow: 5 w srodku,
 *    2 na samej granicy dozwolonej strefy, 3 poza nia.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "flora_area.h"
#include "flora_mission.h"
#include "flora_pilot.h"
#include "flora_sun.h"

#define N_SCEN   100
#define DT       0.05f
#define TRACK    390.0f
#define V_MAX    65.0f
#define MARGIN   500.0f      /* HUB_AREA_MARGIN_MM */
#define CAM_X    295.0f
#define STOP     350.0f
#define CORR     290.0f
#define FOV      160.0f
#define DOME_X   355.0f      /* kopula przed osia kol */
#define DOME_H   840.0f
#define BODY     240.0f
#define R2D      57.29578f
#define MAX_OBJ  4

/* --- losowanie: wlasny generator, zeby wynik byl ten sam na kazdym komputerze --- */
static uint64_t s_rng;
static double u01(void)
{
    s_rng += 0x9E3779B97F4A7C15ull;
    uint64_t z = s_rng;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return (double)((z ^ (z >> 31)) >> 11) / 9007199254740992.0;
}
static float uni(float a, float b) { return a + (b - a) * (float)u01(); }
static float gauss(void)
{
    return (float)(sqrt(-2.0 * log(1.0 - u01())) * cos(6.283185307 * u01()));
}

typedef struct { float x, y, r, h; } obj_t;

typedef struct {
    flora_area_t area;
    obj_t obj[MAX_OBJ];
    int   n;
    float sun_deg, elev;             /* kierunek NA slonce w ukladzie mapy */
    float x, y, th;                  /* prawdziwa poza, th w radianach */
    float ex, ey, eth, loc;          /* blad pozycji; loc = 0 wylacza */
    float clear_area, clear_obj;     /* najmniejsze zapasy obrysu */
    float path;
    flora_pilot_t pilot;
} world_t;

/** Prawda, gdy punkt na wysokosci kopuly jest w sloncu. */
static bool in_sun(const world_t *w, float px, float py)
{
    const float a = (w->sun_deg + 180.0f) / R2D, ux = cosf(a), uy = sinf(a);
    for (int i = 0; i < w->n; i++) {
        const obj_t *o = &w->obj[i];
        const float len = (o->h - DOME_H) / tanf(w->elev / R2D);
        const float dx = px - o->x, dy = py - o->y;
        const float t = fmaxf(0.0f, fminf(len, dx * ux + dy * uy));
        if (hypotf(dx - t * ux, dy - t * uy) < o->r) return false;
    }
    return true;
}

static float obj_gap(const world_t *w, float x, float y)
{
    float g = 1e9f;
    for (int i = 0; i < w->n; i++) {
        g = fminf(g, hypotf(w->obj[i].x - x, w->obj[i].y - y) - w->obj[i].r);
    }
    return g;
}

/** Najmniejszy zapas obrysu do granicy obszaru; ujemny = wyjechal. */
static float outline_clear(const world_t *w)
{
    static const float P[][2] = { { 345, 180 }, { 345, -180 }, { -345, 180 }, { -345, -180 },
                                  { 0, 240 }, { 0, -240 }, { 360, 0 } };
    const float c = cosf(w->th), s = sinf(w->th);
    float m = 1e9f;
    for (unsigned i = 0; i < sizeof P / sizeof P[0]; i++) {
        const float x = w->x + P[i][0] * c - P[i][1] * s, y = w->y + P[i][0] * s + P[i][1] * c;
        m = fminf(m, fminf(fminf(x - w->area.xmin, w->area.xmax - x),
                           fminf(y - w->area.ymin, w->area.ymax - y)));
    }
    return m;
}

static void loc_step(world_t *w, float dt)
{
    const float a = dt / 30.0f, k = sqrtf(2.0f * a) * w->loc;
    w->ex  += -a * w->ex  + k * 28.3f * gauss();
    w->ey  += -a * w->ey  + k * 28.3f * gauss();
    w->eth += -a * w->eth + k * 2.0f * gauss();
}

static bool cam_blocked(const world_t *w)
{
    const float c = cosf(w->th), s = sinf(w->th);
    for (int i = 0; i < w->n; i++) {
        const float dx = w->obj[i].x - w->x, dy = w->obj[i].y - w->y, r = w->obj[i].r;
        const float fx = dx * c + dy * s, ly = -dx * s + dy * c;
        if (fabsf(ly) < CORR + r && fx > -r && fx - r < CAM_X + STOP) return true;
    }
    return false;
}

static void cam_sectors(const world_t *w, uint8_t *out)
{
    const float cx = w->x + CAM_X * cosf(w->th), cy = w->y + CAM_X * sinf(w->th);
    for (int i = 0; i < FLORA_PILOT_VIEW_SECTORS; i++) {
        const float h = w->th - ((i + 0.5f) * FOV / FLORA_PILOT_VIEW_SECTORS - 0.5f * FOV) / R2D;
        const float ux = cosf(h), uy = sinf(h);
        float best = 1e9f;
        for (int k = 0; k < w->n; k++) {
            const float ox = w->obj[k].x - cx, oy = w->obj[k].y - cy, r = w->obj[k].r;
            const float b = ox * ux + oy * uy, d = b * b - (ox * ox + oy * oy - r * r);
            if (d >= 0.0f && b - sqrtf(d) > 0.0f) best = fminf(best, b - sqrtf(d));
        }
        out[i] = best >= 2530.0f ? 254 : (uint8_t)fmaxf(1.0f, best / 10.0f);
    }
}

static void drive_start(world_t *w, float gx, float gy)
{
    flora_pilot_cfg_t c = FLORA_PILOT_DEFAULT_CFG();
    c.track_mm = TRACK;
    c.v_max = V_MAX;
    flora_pilot_set_cfg(&w->pilot, &c);
    flora_pilot_set_area(&w->pilot, &w->area, MARGIN);
    flora_pilot_goto(&w->pilot, gx, gy);
}

static void drive_step(world_t *w)
{
    uint8_t sec[FLORA_PILOT_VIEW_SECTORS];
    const bool blk = cam_blocked(w);
    cam_sectors(w, sec);
    loc_step(w, DT);
    flora_pilot_sense(&w->pilot, blk, sec, FOV);
    const flora_pilot_out_t o = flora_pilot_update(&w->pilot, w->x + w->ex, w->y + w->ey,
                                                   w->th * R2D + w->eth, DT);
    if (!flora_pilot_busy(&w->pilot)) return;
    float vl = o.v_l, vr = o.v_r;
    if (blk && vl + vr > 0.0f) {             /* straznik: w przod nie, obrot tak */
        const float m = 0.5f * (vl + vr);
        vl -= m; vr -= m;
    }
    const float v = 0.5f * (vl + vr);
    w->x += v * cosf(w->th) * DT;
    w->y += v * sinf(w->th) * DT;
    w->th += (vr - vl) / TRACK * DT;
    w->path += fabsf(v) * DT;
    w->clear_area = fminf(w->clear_area, outline_clear(w));
    w->clear_obj = fminf(w->clear_obj, obj_gap(w, w->x, w->y) - BODY);
}

static void world_init(world_t *w, float sx, float sy, float loc)
{
    memset(w, 0, sizeof *w);
    w->area = (flora_area_t){ 0, 0, sx, sy };
    w->loc = loc;
    w->ex = 28.3f * loc * gauss(); w->ey = 28.3f * loc * gauss(); w->eth = 2.0f * loc * gauss();
    w->clear_area = w->clear_obj = 1e9f;
    flora_pilot_cfg_t c = FLORA_PILOT_DEFAULT_CFG();
    flora_pilot_init(&w->pilot, &c);
}

/* --- misja + pilot, krok 1 s --- */
typedef struct {
    flora_mission_t m;
    world_t *w;
    uint32_t now;
    int gotos, searches, res[5];
    flora_seek_result_t last;
} run_t;

static void run_init(run_t *r, world_t *w)
{
    memset(r, 0, sizeof *r);
    r->w = w;
    flora_seek_cfg_t sc = FLORA_SEEK_DEFAULT_CFG();
    sc.area_valid = true;
    sc.margin_mm = MARGIN;
    sc.xmin = w->area.xmin; sc.ymin = w->area.ymin;
    sc.xmax = w->area.xmax; sc.ymax = w->area.ymax;
    flora_mission_cfg_t mc = FLORA_MISSION_DEFAULT_CFG();
    flora_mission_init(&r->m, &mc, &sc);
}

static flora_mission_out_t run_tick(run_t *r, float lux, float con, float elev, float sun_deg)
{
    world_t *w = r->w;
    if (flora_pilot_busy(&w->pilot)) {
        for (int i = 0; i < 20 && flora_pilot_busy(&w->pilot); i++) drive_step(w);
    } else {
        loc_step(w, 1.0f);
    }
    flora_seek_nav_t nav = flora_pilot_busy(&w->pilot) ? FLORA_SEEK_NAV_BUSY
        : w->pilot.state == FLORA_PILOT_DONE   ? FLORA_SEEK_NAV_ARRIVED
        : w->pilot.state == FLORA_PILOT_FAILED ? FLORA_SEEK_NAV_FAILED : FLORA_SEEK_NAV_IDLE;
    flora_mission_in_t in = {
        .enabled = true, .pose_ok = true, .drive_allowed = true, .autonomy_ok = true,
        .seek = { .now_s = r->now, .lux_valid = true, .lux = lux, .contrast = con,
                  .lux_max = lux * 4 * (1 + con) / (4 - 2 * con),
                  .elev_known = true, .sun_elev_deg = elev, .sun_dir_valid = true,
                  .sun_map_deg = sun_deg, .x_mm = w->x + w->ex, .y_mm = w->y + w->ey, .nav = nav },
    };
    const flora_mission_out_t o = flora_mission_update(&r->m, &in);
    if (o.cmd == FLORA_SEEK_CMD_GOTO) {
        if (o.seek.probe == 1 && o.state == FLORA_MISSION_SEEK_MOVE &&
            o.seek.state == FLORA_SEEK_MOVING) r->searches++;
        r->gotos++;
        drive_start(w, o.gx, o.gy);
    } else if (o.cmd == FLORA_SEEK_CMD_STOP) {
        flora_pilot_cancel(&w->pilot);
    }
    if (o.seek.result != FLORA_SEEK_RES_NONE) { r->res[o.seek.result]++; r->last = o.seek.result; }
    r->now++;
    return o;
}

static const char *RES[] = { "-", "jasniej", "bez zysku", "przerwane", "zablokowane" };

/* --- F-02 S --- */
static bool garden(world_t *w)
{
    world_init(w, uni(4000, 8000), uni(4000, 8000), 1.0f);
    w->n = 1 + (int)(u01() * 4.0);
    w->sun_deg = uni(0, 360);
    w->elev = uni(20, 60);
    for (int i = 0; i < w->n; i++) {
        w->obj[i] = (obj_t){ uni(-1000, w->area.xmax + 1000), uni(-1000, w->area.ymax + 1000),
                             uni(200, 800), uni(1500, 4000) };
    }
    int sun = 0, all = 0;
    for (float x = MARGIN; x <= w->area.xmax - MARGIN; x += 100) {
        for (float y = MARGIN; y <= w->area.ymax - MARGIN; y += 100) {
            if (obj_gap(w, x, y) < BODY + 100) continue;
            all++;
            sun += in_sun(w, x, y);
        }
    }
    if (all == 0 || sun < 0.2f * all || sun > 0.9f * all) return false;
    w->x = uni(MARGIN, w->area.xmax - MARGIN);
    w->y = uni(MARGIN, w->area.ymax - MARGIN);
    w->th = uni(-3.14159f, 3.14159f);
    return obj_gap(w, w->x, w->y) > 450.0f && !in_sun(w, w->x, w->y) &&
           !in_sun(w, w->x + DOME_X * cosf(w->th), w->y + DOME_X * sinf(w->th));
}

static int f02(int verbose)
{
    int ok = 0, dome = 0, res[5] = { 0 }, gotos = 0, contact = 0;
    for (int k = 0; k < N_SCEN; k++) {
        world_t w;
        while (!garden(&w)) { }
        const float x0 = w.x, y0 = w.y;
        const float direct = uni(40000, 80000), diffuse = direct * uni(0.08f, 0.20f);
        const float cd = uni(0.6f, 0.8f), cs = uni(0.02f, 0.10f);
        run_t r;
        run_init(&r, &w);
        while (r.last == FLORA_SEEK_RES_NONE && r.now < 4 * 3600) {
            const bool s = in_sun(&w, w.x + DOME_X * cosf(w.th), w.y + DOME_X * sinf(w.th));
            run_tick(&r, (s ? direct : diffuse) * (1.0f + 0.03f * gauss()), s ? cd : cs,
                     w.elev, w.sun_deg);
        }
        const bool good = r.last != FLORA_SEEK_RES_NONE && in_sun(&w, w.x, w.y);
        const bool dg = in_sun(&w, w.x + DOME_X * cosf(w.th), w.y + DOME_X * sinf(w.th));
        ok += good; dome += dg; res[r.last]++; gotos += r.gotos; contact += w.clear_obj < 0;
        if (verbose || !good) {
            printf("  %3d %s ogrod %.1fx%.1f m, obiektow %d, slonce %2.0f st: (%.0f,%.0f) -> (%.0f,%.0f), "
                   "%s, przejazdow %d, kopula %s\n", k + 1, good ? "slonce" : "CIEN  ",
                   w.area.xmax / 1000, w.area.ymax / 1000, w.n, w.elev, x0, y0, w.x, w.y,
                   RES[r.last], r.gotos, dg ? "w sloncu" : "w cieniu");
        }
    }
    printf("F-02 S: srodek robota w sloncu %d / %d (wymagane >= 90), kopula w sloncu %d\n",
           ok, N_SCEN, dome);
    printf("  wyniki szukania: jasniej %d, bez zysku %d, zablokowane %d, brak %d; "
           "srednio %.1f przejazdu; prob z kontaktem %d\n",
           res[1], res[2], res[4], res[0], (float)gotos / N_SCEN, contact);
    return ok >= 90;
}

/* --- F-03 --- */
static run_t cloudy_day(world_t *w, int64_t t0, float sigma, float *peak)
{
    world_init(w, 6000, 6000, 1.0f);
    w->x = w->y = 3000;
    run_t r;
    run_init(&r, w);
    float c = sigma * gauss();
    *peak = 0;
    flora_sun_pos_t p = { 0, 0 };
    for (int s = 0; s < 86400; s++) {
        if (s % 60 == 0) p = flora_sun_position(t0 + s, 50.0, 19.0);
        c += -c / 1200.0f + sigma * sqrtf(2.0f / 1200.0f) * gauss();
        const float e = (float)p.elevation_deg;
        const float lux = e > 0 ? 15000.0f * sinf(e / R2D) * expf(c) + 5.0f : 1.0f;
        *peak = fmaxf(*peak, lux);
        run_tick(&r, lux * (1.0f + 0.03f * gauss()), 0.06f + 0.01f * gauss(), e,
                 -(float)p.azimuth_deg);
    }
    return r;
}

static int f03(int verbose)
{
    static const struct { const char *name; int64_t t; } D[] = {
        { "21 czerwca", 1782000000 }, { "21 wrzesnia", 1789948800 }, { "21 grudnia", 1797811200 } };
    int ok = 1;
    for (int d = 0; d < 3; d++) {
        for (int v = 0; v < 2; v++) {
            const int n = v ? N_SCEN : 1;
            int smin = 999, smax = 0, gmin = 999, gmax = 0, over = 0, sp = 0;
            float path = 0, pk = 0;
            for (int k = 0; k < n; k++) {
                world_t w;
                float peak;
                const run_t r = cloudy_day(&w, D[d].t - D[d].t % 86400, v ? 0.3f : 0.0f, &peak);
                smin = r.searches < smin ? r.searches : smin; smax = r.searches > smax ? r.searches : smax;
                gmin = r.gotos < gmin ? r.gotos : gmin;       gmax = r.gotos > gmax ? r.gotos : gmax;
                over += r.searches > 5; sp += r.res[FLORA_SEEK_RES_IMPROVED];
                path += w.path / 1000; pk = fmaxf(pk, peak);
                if (verbose) printf("    szukan %d, przejazdow %d, jasniej %d\n", r.searches, r.gotos,
                                    r.res[FLORA_SEEK_RES_IMPROVED]);
            }
            printf("F-03 %-12s %-15s dob %3d: szukan %d-%d (dob z > 5: %d), przejazdow miedzy punktami "
                   "%d-%d, srednio %.0f m, falszywe \"jasniej\" %d, maks %.0f lx\n", D[d].name,
                   v ? "chmury zmienne" : "chmury stale", n, smin, smax, over, gmin, gmax, path / n, sp, pk);
            ok &= smax <= 5;
        }
    }
    return ok;
}

/* --- N-02 S --- */
static int n02(int verbose)
{
    int ok = 1;
    for (int pass = 0; pass < 2; pass++) {
        int in_n = 0, edge_n = 0, out_n = 0, bad_accept = 0, bad_refuse = 0, done = 0, scen_out = 0;
        int wp_out = 0, contact = 0;
        float worst = 1e9f, worst_axle = 0;
        for (int k = 0; k < N_SCEN; k++) {
            world_t w;
            world_init(&w, uni(1500, 6000), uni(1500, 6000), pass ? 1.0f : 0.0f);
            flora_area_t in;
            flora_area_inner(&w.area, MARGIN, &in);
            w.x = uni(in.xmin, in.xmax); w.y = uni(in.ymin, in.ymax); w.th = uni(-3.14f, 3.14f);
            const int want = (int)(u01() * 3.0);
            for (int t = 0; t < 50 && w.n < want; t++) {
                obj_t o = { uni(0, w.area.xmax), uni(0, w.area.ymax), uni(100, 300), 1000 };
                if (hypotf(o.x - w.x, o.y - w.y) > o.r + 500) w.obj[w.n++] = o;
            }
            for (int g = 0; g < 10; g++) {
                float gx = uni(in.xmin, in.xmax), gy = uni(in.ymin, in.ymax);
                const int kind = g < 5 ? 0 : g < 7 ? 1 : 2;
                if (kind) {
                    const float d = kind == 1 ? 0.0f : uni(2.0f, 2400.0f);
                    switch ((int)(u01() * 4.0)) {
                    case 0: gx = in.xmin - d; break;
                    case 1: gx = in.xmax + d; break;
                    case 2: gy = in.ymin - d; break;
                    default: gy = in.ymax + d; break;
                    }
                }
                const bool acc = flora_area_allows(&w.area, MARGIN, gx, gy);
                in_n += kind == 0; edge_n += kind == 1; out_n += kind == 2;
                bad_accept += kind == 2 && acc;
                bad_refuse += kind != 2 && !acc;
                if (!acc) continue;
                drive_start(&w, gx, gy);
                while (flora_pilot_busy(&w.pilot)) {
                    drive_step(&w);
                    if (w.pilot.detour && !flora_area_allows(&w.area, MARGIN, w.pilot.wx, w.pilot.wy)) wp_out++;
                    worst_axle = fmaxf(worst_axle, fmaxf(fmaxf(in.xmin - w.x, w.x - in.xmax),
                                                         fmaxf(in.ymin - w.y, w.y - in.ymax)));
                }
                done += w.pilot.state == FLORA_PILOT_DONE;
            }
            worst = fminf(worst, w.clear_area);
            scen_out += w.clear_area < 0;
            contact += w.clear_obj < 0;
            if (w.clear_area < 0 && verbose) printf("  %3d obrys %.0f mm za granica\n", k + 1, -w.clear_area);
        }
        printf("N-02 S, %s: cele w srodku %d, na granicy %d, poza %d; przyjete spoza strefy %d, "
               "niepotrzebnie odrzucone %d; dojazdow %d z %d\n",
               pass ? "blad pozycji 40 mm / 2 st" : "pozycja dokladna", in_n, edge_n, out_n,
               bad_accept, bad_refuse, done, in_n + edge_n);
        printf("  punkty objazdu poza strefa %d, prob z kontaktem %d; os kol najdalej %.0f mm za strefa; "
               "obrys: najmniejszy zapas %.0f mm, scenariuszy z wyjazdem %d / %d\n",
               wp_out, contact, worst_axle, worst, scen_out, N_SCEN);
        ok &= bad_accept == 0 && wp_out == 0 && scen_out == 0;
    }
    return ok;
}

int main(int argc, char **argv)
{
    const char *what = argc > 1 ? argv[1] : "all";
    const int verbose = argc > 2 && strcmp(argv[argc - 1], "-v") == 0;
    s_rng = argc > 2 && argv[2][0] != '-' ? strtoull(argv[2], NULL, 10) : 1;
    if (strcmp(what, "f02") == 0) return !f02(verbose);
    if (strcmp(what, "f03") == 0) return !f03(verbose);
    if (strcmp(what, "n02") == 0) return !n02(verbose);
    fprintf(stderr, "uzycie: sim_mc f02|f03|n02 [ziarno] [-v]\n");
    return 2;
}
