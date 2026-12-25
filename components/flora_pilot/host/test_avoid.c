/*
 * Wymijanie w flora_pilot na komputerze: idealny robot rozniczkowy,
 * przeszkody jako kola, straznik i kamera przeszkod uproszczone.
 *
 *   cc -O2 -Wall -I../include -o test_avoid test_avoid.c ../flora_pilot.c ../flora_area.c -lm
 *   ./test_avoid           # kod wyjscia 0 = OK
 *   ./test_avoid --csv     # tor t,x,y,th,detour pierwszego przejazdu
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "flora_pilot.h"

#define DT       0.05f
#define TRACK  410.0f
#define RAD2DEG 57.29578f
#define CAM_X  295.0f     /* kamera przeszkod przed srodkiem robota */
#define STOP   350.0f     /* straznik: przeszkoda blizej kamery = stop w przod */
#define CORR   290.0f     /* polowa korytarza jazdy */
#define FOV    160.0f
#define BODY   240.0f     /* od srodka robota do boku z kolem */

static int s_fail;

static void check(int ok, const char *what)
{
    printf("%s  %s\n", ok ? "OK  " : "FAIL", what);
    if (!ok) s_fail++;
}

typedef struct { float x, y, r; } disc_t;
typedef struct { float x, y, th; } sim_t;   /* th w radianach */

typedef struct {
    const disc_t *d;
    int n;
    int use_cam;
    int ghosts;           /* falszywe odczyty 90 cm, jak w prawdziwej kamerze */
} world_t;

/** Straznik: przeszkoda w korytarzu przed kamera blizej niz STOP. */
static int blocked(const world_t *w, const sim_t *s)
{
    const float c = cosf(s->th), sn = sinf(s->th);
    for (int i = 0; i < w->n; i++) {
        const float dx = w->d[i].x - s->x, dy = w->d[i].y - s->y;
        const float fx = dx * c + dy * sn;      /* do przodu */
        const float ly = -dx * sn + dy * c;     /* w lewo */
        if (fabsf(ly) < CORR + w->d[i].r && fx > -w->d[i].r &&
            fx - w->d[i].r < CAM_X + STOP) {
            return 1;
        }
    }
    return 0;
}

/** Sektory kamery od lewej: odleglosc do najblizszego kola w cm. */
static void sectors(const world_t *w, const sim_t *s, uint8_t *out)
{
    const float cx = s->x + CAM_X * cosf(s->th), cy = s->y + CAM_X * sinf(s->th);
    const float step = FOV / FLORA_PILOT_VIEW_SECTORS;
    for (int i = 0; i < FLORA_PILOT_VIEW_SECTORS; i++) {
        const float ang = (i + 0.5f) * step - 0.5f * FOV;      /* lewo ujemne */
        const float h = s->th - ang / RAD2DEG;
        const float ux = cosf(h), uy = sinf(h);
        float best = 1e9f;
        for (int k = 0; k < w->n; k++) {
            const float ox = w->d[k].x - cx, oy = w->d[k].y - cy;
            const float b = ox * ux + oy * uy;
            const float q = ox * ox + oy * oy - w->d[k].r * w->d[k].r;
            const float disc = b * b - q;
            if (disc >= 0.0f) {
                const float t = b - sqrtf(disc);
                if (t > 0.0f && t < best) best = t;
            }
        }
        out[i] = best >= 2530.0f ? 254 : (uint8_t)fmaxf(1.0f, best / 10.0f);
    }
}

static void sim_step(sim_t *s, float vl, float vr)
{
    const float v = 0.5f * (vl + vr);
    const float w = (vr - vl) / TRACK;
    s->x += v * cosf(s->th) * DT;
    s->y += v * sinf(s->th) * DT;
    s->th += w * DT;
}

typedef struct {
    flora_pilot_out_t o;
    float min_gap;        /* najmniejszy odstep bok robota - przeszkoda */
    float first_wy;       /* y pierwszego punktu objazdu */
    float min_wy;         /* najbardziej prawy punkt objazdu */
    int   had_detour;
} result_t;

static result_t run(flora_pilot_t *p, sim_t *s, const world_t *w, float max_s, int csv)
{
    result_t r = { .min_gap = 1e9f };
    for (float t = 0.0f; t < max_s; t += DT) {
        uint8_t sec[FLORA_PILOT_VIEW_SECTORS];
        sectors(w, s, sec);
        const int blk = blocked(w, s);
        for (int i = 0; w->ghosts && i < FLORA_PILOT_VIEW_SECTORS; i++) {
            if (sec[i] > 102) sec[i] = 254;             /* zasieg ok. 1 m */
            if (sec[i] == 254 && ((int)(t / 1.5f) * 7 + i) % 6 == 0) sec[i] = 90;
        }
        flora_pilot_sense(p, blk, w->use_cam ? sec : NULL, FOV);
        r.o = flora_pilot_update(p, s->x, s->y, s->th * RAD2DEG, DT);
        if (p->detour && !r.had_detour) {
            r.had_detour = 1;
            r.first_wy = p->wy;
        }
        if (p->detour && p->wy < r.min_wy) r.min_wy = p->wy;
        if (!flora_pilot_busy(p)) break;
        /* Straznik egzekwuje: do przodu nie, obrot w miejscu tak. */
        float vl = r.o.v_l, vr = r.o.v_r;
        if (blk && vl + vr > 0.0f) {
            const float m = 0.5f * (vl + vr);
            vl -= m; vr -= m;
        }
        sim_step(s, vl, vr);
        for (int i = 0; i < w->n; i++) {
            const float g = hypotf(w->d[i].x - s->x, w->d[i].y - s->y) - w->d[i].r - BODY;
            if (g < r.min_gap) r.min_gap = g;
        }
        if (csv) printf("%.2f,%.0f,%.0f,%.1f,%d\n", t, s->x, s->y, s->th * RAD2DEG, p->detour);
    }
    return r;
}

static void start(flora_pilot_t *p, const flora_pilot_cfg_t *cfg, sim_t *s, float gx, float gy)
{
    flora_pilot_init(p, cfg);
    *s = (sim_t){ 0, 0, 0 };
    flora_pilot_goto(p, gx, gy);
}

int main(int argc, char **argv)
{
    flora_pilot_cfg_t cfg = FLORA_PILOT_DEFAULT_CFG();
    cfg.track_mm = TRACK;
    flora_pilot_t p;
    sim_t s;
    result_t r;

    /* --- donica na drodze, kamera widzi --- */
    const disc_t pot[] = { { 1500, 0, 300 } };
    world_t w = { pot, 1, 1 };
    start(&p, &cfg, &s, 3500, 0);
    if (argc > 1 && strcmp(argv[1], "--csv") == 0) {
        run(&p, &s, &w, 180, 1);
        return 0;
    }
    r = run(&p, &s, &w, 180, 0);
    check(r.o.state == FLORA_PILOT_DONE, "przeszkoda na wprost: dojechal");
    check(r.had_detour && r.o.avoids >= 1, "przeszkoda na wprost: objazd");
    check(r.min_gap > 0.0f, "przeszkoda na wprost: bez kontaktu"); if (getenv("GAP")) printf("gap %.0f t %.0f\n", r.min_gap, p.t);
    check(hypotf(s.x - 3500, s.y) <= cfg.pos_tol_mm, "przeszkoda na wprost: w celu");

    /* --- bez kamery (same dalmierze): objazd strona celu --- */
    w.use_cam = 0;
    start(&p, &cfg, &s, 3500, 0);
    r = run(&p, &s, &w, 180, 0);
    check(r.o.state == FLORA_PILOT_DONE && r.min_gap > 0.0f, "bez kamery: dojechal bez kontaktu");

    /* --- przeszkoda przesunieta w lewo: kamera wybiera prawa strone --- */
    const disc_t left[] = { { 1500, 200, 300 } };
    w = (world_t){ left, 1, 1 };
    start(&p, &cfg, &s, 3500, 0);
    r = run(&p, &s, &w, 180, 0);
    check(r.had_detour && r.first_wy < 0.0f, "przeszkoda z lewej: objazd prawa strona");
    check(r.o.state == FLORA_PILOT_DONE && r.min_gap > 0.0f, "przeszkoda z lewej: dojechal");

    /* --- dwie przeszkody po kolei --- */
    const disc_t two[] = { { 1200, 0, 250 }, { 2600, -300, 250 } };
    w = (world_t){ two, 2, 1 };
    start(&p, &cfg, &s, 4000, 0);
    r = run(&p, &s, &w, 240, 0);
    check(r.o.state == FLORA_PILOT_DONE && r.min_gap > 0.0f, "dwie przeszkody: dojechal");

    /* --- plot w poprzek: objazdy wyczerpane, BLOCKED --- */
    disc_t fence[31];
    for (int i = 0; i < 31; i++) fence[i] = (disc_t){ 1500, -3000 + 200 * i, 120 };
    w = (world_t){ fence, 31, 1 };
    start(&p, &cfg, &s, 3500, 0);
    const flora_area_t yard = { -1000, -1500, 5000, 1500 };   /* plot na cala szerokosc */
    flora_pilot_set_area(&p, &yard, 400);
    r = run(&p, &s, &w, 300, 0);
    check(r.o.state == FLORA_PILOT_FAILED && r.o.fail == FLORA_PILOT_FAIL_BLOCKED,
          "plot: FAILED / BLOCKED");
    check(r.o.avoids <= 2 * cfg.avoid_n, "plot: poddaje sie po kilku objazdach");
    check(r.min_gap > 0.0f, "plot: bez kontaktu");

    /* --- obszar roboczy: lewy objazd wypada za granica, wiec prawy --- */
    w = (world_t){ pot, 1, 1 };
    const flora_area_t area = { -1000, -3000, 5000, 600 };   /* srodek do y 200 */
    start(&p, &cfg, &s, 3500, 0);
    flora_pilot_set_area(&p, &area, 400);
    r = run(&p, &s, &w, 180, 0);
    check(r.had_detour && r.first_wy < 0.0f, "obszar: objazd strona w obszarze");
    check(r.o.state == FLORA_PILOT_DONE, "obszar: dojechal");

    /* --- obszar waski z obu stron: nie ma gdzie objechac --- */
    const flora_area_t narrow = { -1000, -500, 5000, 500 };   /* srodek y -100..100 */
    start(&p, &cfg, &s, 3500, 0);
    flora_pilot_set_area(&p, &narrow, 400);
    r = run(&p, &s, &w, 180, 0);
    check(r.o.state == FLORA_PILOT_FAILED && r.o.fail == FLORA_PILOT_FAIL_BLOCKED &&
          r.o.avoids == 0, "waski obszar: BLOCKED bez objazdu");

    /* --- lewa strona tez zajeta (24.12.2026 w pokoju): po nieudanej
     * probie w lewo ma sprawdzic prawa, a nie wrocic na te sama --- */
    const disc_t corner[] = { { 700, 120, 60 }, { 450, 560, 60 } };
    w = (world_t){ corner, 2, 0 };
    const flora_area_t room = { -450, -950, 2400, 1350 };
    start(&p, &cfg, &s, 1900, 100);
    flora_pilot_set_area(&p, &room, 400);
    r = run(&p, &s, &w, 180, 0);
    check(r.had_detour && r.first_wy > 0.0f, "zajeta lewa: najpierw lewo");
    check(r.min_wy < -300.0f, "zajeta lewa: potem prawdziwa prawa strona");
    check(r.o.state == FLORA_PILOT_DONE && r.min_gap > 0.0f, "zajeta lewa: dojechal");

    /* --- pamiec przeszkod (25.12.2026 w pokoju): po obrocie kamera nie
     * widzi pierwszej z dwoch, bez pamieci pilot wracal na nia i sie poddawal --- */
    const disc_t pair[] = { { 233, 505, 100 }, { 1142, 681, 124 } };
    w = (world_t){ pair, 2, 1 };
    const flora_area_t room2 = { -450, -450, 1750, 2250 };
    start(&p, &cfg, &s, 945, 1670);
    flora_pilot_set_area(&p, &room2, 400);
    r = run(&p, &s, &w, 180, 0);
    check(r.o.state == FLORA_PILOT_DONE && r.min_gap > 0.0f, "pamiec: dojechal miedzy dwiema");

    /* --- wymijanie wylaczone: jak dawniej, brak postepu --- */
    /* --- planowanie (25.12.2026): rzad przeszkod w poprzek pokoju, trzeba
     * objechac caly z prawej; bez planu pilot wracal prosto na cel --- */
    const disc_t row[] = { { 430, 1010, 90 }, { 560, 1030, 90 }, { 700, 1050, 90 },
                           { -30, 1020, 50 } };
    w = (world_t){ row, 4, 1 };
    start(&p, &cfg, &s, 0, 1800);
    s = (sim_t){ 654, 307, 80 / RAD2DEG };
    flora_pilot_set_area(&p, &room2, 400);
    r = run(&p, &s, &w, 180, 0);
    check(r.o.state == FLORA_PILOT_DONE && r.min_gap > 0.0f, "rzad: objechal caly i dojechal");

    /* To samo z kamera, ktora widzi do 1 m i miewa falszywe odczyty 90 cm. */
    w.ghosts = 1;
    start(&p, &cfg, &s, 0, 1800);
    flora_pilot_set_area(&p, &room2, 400);
    r = run(&p, &s, &w, 180, 0);
    check(r.o.state == FLORA_PILOT_DONE && r.min_gap > 0.0f, "rzad, falszywe odczyty: dojechal");

    w = (world_t){ corner, 2, 0 };
    cfg.avoid_n = 0;
    start(&p, &cfg, &s, 3500, 0);
    r = run(&p, &s, &w, 180, 0);
    check(r.o.state == FLORA_PILOT_FAILED && r.o.fail == FLORA_PILOT_FAIL_NO_PROGRESS &&
          r.o.avoids == 0, "avoid_n 0: FAILED / NO_PROGRESS");

    printf("WYNIK: %s\n", s_fail ? "BLEDY" : "OK");
    return s_fail ? 1 : 0;
}
