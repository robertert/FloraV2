/*
 * Sprawdzenie flora_magcal, flora_hkf i flora_magdist na komputerze.
 *
 *   cc -O2 -Wall -I../include -I../../../node/main -o test test.c ../flora_magcal.c ../flora_hkf.c ../flora_magdist.c -lm
 *   ./test            # sprawdzenia, kod wyjscia 0 = OK
 *   ./test --csv      # chmura punktow przed i po kalibracji: x,y,x_kal,y_kal (wykres do pracy)
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "flora_hkf.h"
#include "flora_magcal.h"
#include "flora_magdist.h"
#include "head_math.h"   /* node/main - czyste funkcje kursu glowicy */

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#define D2R(d) ((d) * (float)M_PI / 180.0f)
#define R2D(r) ((r) * 180.0f / (float)M_PI)

typedef struct { uint64_t s; } rng_t;

static double rnd_u(rng_t *r)
{
    r->s = r->s * 6364136223846793005ULL + 1442695040888963407ULL;
    return ((r->s >> 11) + 0.5) / 9007199254740992.0;
}

static float rnd_n(rng_t *r, float sigma)
{
    double u1 = rnd_u(r), u2 = rnd_u(r);
    return (float)(sqrt(-2.0 * log(u1)) * cos(2.0 * M_PI * u2)) * sigma;
}

static int s_fail;

static void check(int ok, const char *what)
{
    printf("%s  %s\n", ok ? "OK  " : "FAIL", what);
    if (!ok) s_fail++;
}

static float diff180(float a, float b)
{
    float d = fmodf(a - b + 540.0f, 360.0f);
    if (d < 0.0f) d += 360.0f;
    return d - 180.0f;
}

/**
 * Pole i akcelerometr w osiach plytki (X przod, Y lewo, Z gora) dla robota
 * o kursie kompasowym psi (CW od polnocy), pochyleniu q (obrot wokol Y)
 * i przechyle r (obrot wokol X). Swiat: N, W, gora; pole 19 uT poziomo
 * na polnoc i 43 uT w dol. Akcelerometr w spoczynku mierzy +1 g w gore.
 */
static void rot(float v[3], int axis, float ang_deg)
{
    float c = cosf(D2R(ang_deg)), s = sinf(D2R(ang_deg));
    int i = (axis + 1) % 3, j = (axis + 2) % 3;
    float vi = v[i], vj = v[j];
    v[i] = c * vi - s * vj;
    v[j] = s * vi + c * vj;
}

static void body_vectors(float psi, float q, float r, float m[3], float a[3])
{
    float mw[3] = { 19.0f, 0.0f, -43.0f }, aw[3] = { 0.0f, 0.0f, 1.0f };
    memcpy(m, mw, sizeof mw);
    memcpy(a, aw, sizeof aw);
    /* swiat -> plytka: odwrotne obroty w odwrotnej kolejnosci;
     * kurs CW psi to obrot o -psi wokol pionu (CCW dodatni) */
    float *v[2] = { m, a };
    for (int k = 0; k < 2; k++) {
        rot(v[k], 2, psi);    /* -(-psi) */
        rot(v[k], 1, -q);
        rot(v[k], 0, -r);
    }
}

/* ---- model znieksztalcen ----
 * Pole Ziemi z body_vectors: 19 uT poziomo, 43 uT w dol (inklinacja 66,2 st).
 * Hard iron w osiach plytki (12, -7, -40) uT - Z jak zmierzone na glowicy
 * 15.11.2026 (zero AK09916), soft iron w poziomie: splaszczenie 1,25 pod
 * katem 30 st. */
#define H_TRUE   19.0f
#define V_TRUE   43.0f
#define HI_X     12.0f
#define HI_Y     -7.0f
#define HI_Z    -40.0f
#define DIP_SITE R2D(atan2f(V_TRUE, H_TRUE))

/** Pomiar magnetometru i przechyl plytki przy kursie psi i przechylu (q, r). */
static void measure(float psi, float q, float r, rng_t *rng, float noise,
                    float m[3], float *pitch, float *roll)
{
    float e[3], a[3];
    body_vectors(psi, q, r, e, a);
    const float k = 1.25f, ang = D2R(30.0f);
    float c = cosf(ang), s = sinf(ang);
    float s00 = k * c * c + s * s / k, s01 = (k - 1.0f / k) * c * s, s11 = k * s * s + c * c / k;
    m[0] = s00 * e[0] + s01 * e[1] + HI_X + (rng ? rnd_n(rng, noise) : 0.0f);
    m[1] = s01 * e[0] + s11 * e[1] + HI_Y + (rng ? rnd_n(rng, noise) : 0.0f);
    m[2] = e[2] + HI_Z + (rng ? rnd_n(rng, noise) : 0.0f);
    head_attitude_t at = head_attitude_from_accel(a);
    *pitch = at.pitch_deg;
    *roll  = at.roll_deg;
}

/** Obrot w miejscu: plytka przechylona o 5,7 st, kolysanie +-1,5 st. */
static void collect(flora_magcal_collector_t *col, float turns, int n, rng_t *rng)
{
    flora_magcal_begin(col);
    for (int i = 0; i < n; i++) {
        float psi = 360.0f * turns * i / n;
        float q = 0.5f + 1.5f * sinf(D2R(psi * 3.0f));
        float r = 5.7f + 1.5f * cosf(D2R(psi * 2.0f));
        float m[3], p, rr;
        measure(psi, q, r, rng, 0.3f, m, &p, &rr);
        flora_magcal_add(col, m, p, rr);
    }
}

/** Najwiekszy blad kursu przy przechylu (q, r) wzgledem kursu na plasko przy psi=0
 *  (staly kat od soft iron przechodzi do b w EKF bryly i nie szkodzi). */
static float worst_heading(const flora_magcal_t *cal, float q, float r)
{
    float m[3], p, rr;
    flora_magcal_out_t o0, o;
    measure(0.0f, 0.0f, 0.0f, NULL, 0, m, &p, &rr);
    flora_magcal_apply(cal, m, p, rr, &o0);
    float worst = 0.0f;
    for (int i = 0; i < 360; i += 15) {
        measure((float)i, q, r, NULL, 0, m, &p, &rr);
        flora_magcal_apply(cal, m, p, rr, &o);
        float e = fabsf(diff180(o.heading_deg - o0.heading_deg, (float)i));
        if (e > worst) worst = e;
    }
    return worst;
}

static flora_magcal_collector_t s_col;

int main(int argc, char **argv)
{
    int csv = argc > 1 && strcmp(argv[1], "--csv") == 0;
    rng_t rng = { 4242 };

    /* ================= KALIBRACJA ================= */
    collect(&s_col, 2.0f, 400, &rng);
    flora_magcal_t cal;
    flora_magcal_identity(&cal);
    flora_magcal_report_t rep = flora_magcal_fit(&s_col, DIP_SITE, &cal);

    if (csv) {
        printf("x,y,x_kal,y_kal\n");
        for (int i = 0; i < s_col.n; i++) {
            float m[3] = { s_col.x[i], s_col.y[i], s_col.z[i] };
            flora_magcal_out_t o;
            flora_magcal_apply(&cal, m, s_col.pitch[i], s_col.roll[i], &o);
            printf("%.2f,%.2f,%.2f,%.2f\n", m[0], m[1], o.h_ut * cosf(D2R(o.heading_deg)),
                   o.h_ut * sinf(D2R(o.heading_deg)));
        }
        return 0;
    }

    printf("Kalibracja (plytka przechylona 5,7 st, kolysanie +-1,5 st):\n");
    printf("  %s, %u probek, %u/12 sektorow, osie %.2f, rozrzut %.2f%%\n",
           flora_magcal_status_name(rep.status), rep.n, rep.sectors, rep.axis_ratio, rep.rms_pct);
    printf("  hard iron (%.2f, %.2f, %.2f) uT [prawda (%.0f, %.0f, %.0f)], pole %.2f uT, inklinacja %.1f st\n",
           cal.ox, cal.oy, cal.oz, HI_X, HI_Y, HI_Z, cal.h_ref_ut, cal.dip_ref_deg);
    check(rep.status == FLORA_MAGCAL_OK, "dwa obroty z szumem: kalibracja udana");
    check(fabsf(cal.ox - HI_X) < 0.5f && fabsf(cal.oy - HI_Y) < 0.5f, "hard iron x, y odzyskany (< 0,5 uT)");
    check(fabsf(cal.oz - HI_Z) < 2.0f, "hard iron z z inklinacji miejsca (< 2 uT)");
    check(fabsf(rep.axis_ratio - 1.5625f) < 0.05f, "splaszczenie odzyskane (1,25^2 = 1,56)");
    check(fabsf(cal.dip_ref_deg + DIP_SITE) < 1.0f, "inklinacja odniesienia ~ -inklinacja miejsca");

    /* Pole poziome po kalibracji przy tym samym przechyle (blad z 15.11:
     * 7-9 uT zamiast 15,4, bo przeciek z Z byl odejmowany dwa razy). */
    float h_worst = 0.0f;
    for (int i = 0; i < 360; i += 30) {
        float m[3], p, rr;
        flora_magcal_out_t o;
        measure((float)i, 0.5f, 5.7f, NULL, 0, m, &p, &rr);
        flora_magcal_apply(&cal, m, p, rr, &o);
        float d = fabsf(o.h_ut / cal.h_ref_ut - 1.0f);
        if (d > h_worst) h_worst = d;
    }
    printf("  pole poziome po kalibracji, ten sam przechyl: odchylka do %.1f%% (magdist: 15%%)\n",
           100.0f * h_worst);
    check(h_worst < 0.05f, "pole poziome po kalibracji zgodne z odniesieniem (< 5%)");

    flora_magcal_t no_cal;
    flora_magcal_identity(&no_cal);
    flora_magcal_t no_oz = cal;
    no_oz.oz = 0.0f;   /* jak stary model: Z nieskorygowane */
    float flat_raw = worst_heading(&no_cal, 0, 0), flat = worst_heading(&cal, 0, 0);
    float slope = 0.0f, slope_no_oz = 0.0f;
    const float slopes[][2] = { { 10, 0 }, { -10, 0 }, { 0, 10 }, { 0, -10 }, { 7, -7 } };
    for (size_t i = 0; i < sizeof slopes / sizeof slopes[0]; i++) {
        float a = worst_heading(&cal, slopes[i][0], slopes[i][1]);
        float b = worst_heading(&no_oz, slopes[i][0], slopes[i][1]);
        if (a > slope) slope = a;
        if (b > slope_no_oz) slope_no_oz = b;
    }
    printf("  blad kursu na plasko: bez kalibracji %.1f st, po kalibracji %.2f st\n", flat_raw, flat);
    printf("  na pochylosci 10 st: po kalibracji %.2f st, bez oz (stary model) %.1f st\n",
           slope, slope_no_oz);
    check(flat_raw > 20.0f && flat < 1.0f, "kalibracja zbija blad kursu z kilkudziesieciu st do < 1 st");
    check(slope < 1.5f, "pochylosc 10 st: blad kursu < 1,5 st");
    check(slope_no_oz > 10.0f, "bez oz na tej samej pochylosci > 10 st (sprawdzenie testu)");

    /* Inklinacja miejsca wpisana nie tak: jak bardzo to szkodzi. */
    const float dip_err[] = { 0.5f, 2.0f };
    float slope_err[2];
    for (int k = 0; k < 2; k++) {
        flora_magcal_t cal2;
        flora_magcal_identity(&cal2);
        flora_magcal_fit(&s_col, DIP_SITE + dip_err[k], &cal2);
        slope_err[k] = 0.0f;
        for (size_t i = 0; i < sizeof slopes / sizeof slopes[0]; i++) {
            float a = worst_heading(&cal2, slopes[i][0], slopes[i][1]);
            if (a > slope_err[k]) slope_err[k] = a;
        }
        printf("  inklinacja miejsca o %.1f st obok: oz %.1f uT, na pochylosci 10 st %.2f st\n",
               dip_err[k], cal2.oz, slope_err[k]);
    }
    check(slope_err[0] < 1.5f, "inklinacja o 0,5 st obok: pochylosc 10 st < 1,5 st");
    check(slope_err[1] < 6.0f && slope_err[1] < slope_no_oz / 3.0f,
          "inklinacja o 2 st obok: nadal kilka razy lepiej niz bez oz");

    /* Pol obrotu - za malo, zeby wyznaczyc elipse. */
    collect(&s_col, 0.5f, 300, &rng);
    flora_magcal_t untouched = cal;
    rep = flora_magcal_fit(&s_col, DIP_SITE, &untouched);
    check(rep.status != FLORA_MAGCAL_OK && memcmp(&untouched, &cal, sizeof cal) == 0,
          "pol obrotu: odrzucone, poprzednia kalibracja nietknieta");

    collect(&s_col, 2.0f, 50, &rng);
    check(flora_magcal_fit(&s_col, DIP_SITE, &untouched).status == FLORA_MAGCAL_TOO_FEW,
          "za malo probek: odrzucone");

    /* ================= KALMAN KURSU ================= */
    printf("\nKalman kursu:\n");
    flora_hkf_cfg_t kcfg = FLORA_HKF_DEFAULT_CFG();
    flora_hkf_t kf;
    const float dt = 1.0f / 60.0f, bias_true = 0.5f;
    float psi_true = 350.0f;
    flora_hkf_init(&kf, &kcfg, psi_true, 4.0f);
    for (int i = 0; i < 60 * 120; i++) {   /* 2 min, obrot 10 st/s w kolko */
        float omega = 10.0f;
        psi_true = fmodf(psi_true + omega * dt, 360.0f);
        flora_hkf_predict(&kf, omega + bias_true + rnd_n(&rng, 0.2f), dt);
        if (i % 6 == 0) flora_hkf_update(&kf, psi_true + rnd_n(&rng, 3.0f), 4.0f);
    }
    printf("  dryf: oszacowany %.3f st/s (prawda %.2f), sigma kursu %.2f st, blad %.2f st\n",
           kf.bz, bias_true, flora_hkf_sigma(&kf), fabsf(diff180(kf.psi, psi_true)));
    check(fabsf(kf.bz - bias_true) < 0.05f, "dryf zyroskopu zbiega (0,5 st/s, blad < 0,05)");
    check(fabsf(diff180(kf.psi, psi_true)) < 3.0f, "kurs przez 0/360 bez skokow, blad < 3 st");
    check(flora_hkf_sigma(&kf) < 3.0f && flora_hkf_sigma(&kf) >= kcfg.sigma_floor,
          "z magnetometrem sigma kursu 2-3 st (nie ponizej progu)");

    /* Bez magnetometru sigma rosnie. */
    float s0 = flora_hkf_sigma(&kf);
    for (int i = 0; i < 60 * 60; i++) flora_hkf_predict(&kf, 0.0f, dt);
    float s1 = flora_hkf_sigma(&kf);
    printf("  bez magnetometru przez 60 s: sigma %.2f -> %.2f st\n", s0, s1);
    check(s1 > 1.5f * s0, "bez magnetometru sigma kursu rosnie");

    /* Skok magnetometru o 40 st (stal obok trasy) - odrzucony. */
    flora_hkf_init(&kf, &kcfg, 100.0f, 2.0f);
    for (int i = 0; i < 100; i++) {
        flora_hkf_predict(&kf, 0.0f, dt);
        if (i % 6 == 0) flora_hkf_update(&kf, 100.0f + rnd_n(&rng, 2.0f), 4.0f);
    }
    uint32_t rej0 = kf.n_rejected;
    bool took = flora_hkf_update(&kf, 140.0f, 4.0f);
    check(!took && kf.n_rejected == rej0 + 1 && fabsf(diff180(kf.psi, 100.0f)) < 2.0f,
          "skok magnetometru o 40 st: odrzucony, kurs nietkniety");

    /* Przestawienie kursu (po kalibracji / dlugiej niezgodnosci): kurs nowy,
     * dryf zostaje, kolejny pomiar zgodny z nowym kursem przechodzi bramke. */
    {
        flora_hkf_t k;
        flora_hkf_init(&k, &kcfg, 341.0f, 2.0f);
        k.bz = 0.42f;
        for (int i = 0; i < 600; i++) flora_hkf_predict(&k, 0.42f, dt);
        bool before = flora_hkf_would_accept(&k, 60.0f, 4.0f);
        flora_hkf_reset_heading(&k, 60.0f, 4.0f);
        check(!before && fabsf(diff180(k.psi, 60.0f)) < 0.01f && fabsf(k.bz - 0.42f) < 1e-6f &&
              flora_hkf_would_accept(&k, 61.0f, 4.0f),
              "przestawienie kursu: nowy kurs, dryf zachowany, bramka znow przepuszcza");
    }

    /* ================= ZAKLOCENIA ================= */
    printf("\nWykrywanie zaklocen:\n");
    flora_magdist_cfg_t dcfg = FLORA_MAGDIST_DEFAULT_CFG();
    flora_magdist_t md;
    flora_magdist_init(&md, &dcfg);
    flora_magdist_set_ref(&md, true, 19.0f, 66.0f);
    bool dist = false;
    for (int i = 0; i < 10; i++) dist = flora_magdist_step(&md, 100, 19.2f, 66.3f, 47.0f, true);
    check(!dist, "pole jak przy kalibracji: czysto");
    dist = flora_magdist_step(&md, 100, 19.0f * 1.2f, 66.0f, 47.0f, true);
    check(dist && md.cause == FLORA_MAGDIST_CAUSE_FIELD, "pole poziome +20%: zaklocenie");
    dist = flora_magdist_step(&md, 100, 19.0f, 66.0f, 47.0f, true);
    check(dist, "zaraz po powrocie: flaga trzyma (histereza)");
    for (int i = 0; i < 20; i++) dist = flora_magdist_step(&md, 100, 19.0f, 66.0f, 47.0f, true);
    check(!dist, "po 2 s spokoju: czysto");
    dist = flora_magdist_step(&md, 100, 19.0f, 75.0f, 47.0f, true);
    check(dist && md.cause == FLORA_MAGDIST_CAUSE_DIP, "inklinacja +9 st: zaklocenie");

    flora_magdist_init(&md, &dcfg);
    flora_magdist_set_ref(&md, true, 19.0f, 66.0f);
    for (int i = 0; i < 15; i++) dist = flora_magdist_step(&md, 100, 19.0f, 66.0f, 47.0f, false);
    check(!dist, "1,5 s niezgodnosci z zyro: jeszcze nie");
    for (int i = 0; i < 6; i++) dist = flora_magdist_step(&md, 100, 19.0f, 66.0f, 47.0f, false);
    check(dist && md.cause == FLORA_MAGDIST_CAUSE_GYRO,
          "ponad 2 s niezgodnosci z zyro (pole w normie, ale obrocone): zaklocenie");

    flora_magdist_clear(&md);
    check(!md.disturbed && md.reject_ms_run == 0, "wyczyszczenie detektora: flaga i licznik od zera");

    flora_magdist_init(&md, &dcfg);
    dist = flora_magdist_step(&md, 100, 0, 0, 120.0f, true);
    check(dist && md.cause == FLORA_MAGDIST_CAUSE_RANGE, "bez kalibracji: 120 uT (magnes) wykryte");

    /* ================= KIERUNEK KURSU I PRZECHYL ================= */
    printf("\nKurs z magnetometru (head_math.h), osie X przod, Y lewo, Z gora:\n");
    float worst = 0.0f, worst_untilted = 0.0f;
    const float psis[] = { 0.0f, 45.0f, 90.0f, 200.0f, 315.0f };
    const float tilts[][2] = { { 0, 0 }, { 10, 0 }, { -10, 0 }, { 0, 10 }, { 0, -10 }, { 8, -6 } };
    for (size_t i = 0; i < sizeof psis / sizeof psis[0]; i++) {
        for (size_t j = 0; j < sizeof tilts / sizeof tilts[0]; j++) {
            float m[3], a[3];
            body_vectors(psis[i], tilts[j][0], tilts[j][1], m, a);
            head_attitude_t at = head_attitude_from_accel(a);
            float err_c = fabsf(diff180(head_heading_tilt_compensated(m, at), psis[i]));
            /* bez korekty: te same osie, przechyl uznany za zero */
            head_attitude_t flat = { 0 };
            float err_u = fabsf(diff180(head_heading_tilt_compensated(m, flat), psis[i]));
            if (err_c > worst) worst = err_c;
            if (err_u > worst_untilted) worst_untilted = err_u;
        }
    }
    printf("  przechyl do 10 st: blad bez korekty %.1f st, z korekta %.3f st\n", worst_untilted, worst);
    check(worst < 0.1f, "kurs kompasowy CW (w prawo rosnie) i korekta przechylu znosi blad");

    /* ================= OSIE ROBOTA (pomiar N-04, 26.12.2026) ================= */
    {
        head_attitude_t fwd   = head_robot_tilt((head_attitude_t){ .pitch_deg = -3.68f,  .roll_deg = -26.33f });
        head_attitude_t left  = head_robot_tilt((head_attitude_t){ .pitch_deg = -28.67f, .roll_deg = 8.46f });
        head_attitude_t right = head_robot_tilt((head_attitude_t){ .pitch_deg = 21.66f,  .roll_deg = 1.7f });
        printf("  przod %.1f/%.1f, lewy %.1f/%.1f, prawy %.1f/%.1f (pitch/roll)\n",
               fwd.pitch_deg, fwd.roll_deg, left.pitch_deg, left.roll_deg, right.pitch_deg, right.roll_deg);
        check(fwd.pitch_deg > 25.0f && fabsf(fwd.roll_deg) < 6.0f, "przechyl do przodu: pitch dodatni");
        check(left.roll_deg < -25.0f && fabsf(left.pitch_deg) < 10.0f, "na lewy bok: roll ujemny");
        check(right.roll_deg > 20.0f && fabsf(right.pitch_deg) < 6.0f, "na prawy bok: roll dodatni");
        check(fabsf(head_robot_heading(90.0f)) < 0.01f && fabsf(head_robot_heading(10.0f) - 280.0f) < 0.01f,
              "przod robota na polnoc: kurs 0");
    }

    /* ================= KRZYZ SLONECZNY ================= */
    printf("\nKierunek slonca z krzyza (head_sun_azimuth):\n");
    {
        float worst_inv = 0.0f, worst_axis = 0.0f;
        for (int t = 0; t < 360; t++) {
            float m = t + HEAD_SUN_CROSS_DEG * sinf(4.0f * t * HEAD_DEG2RAD);
            float e = fabsf(diff180(head_sun_uncross(m), (float)t));
            if (e > worst_inv) worst_inv = e;
        }
        check(worst_inv < 0.1f, "poprawka odwraca t + A sin(4t) w calym obrocie");
        for (int k = 0; k < 4; k++) {
            float lux[4] = { 1000, 1000, 1000, 1000 };
            lux[k] = 3000;
            float e = fabsf(diff180(head_sun_azimuth(lux, 50, 0.1f).azimuth_deg, 90.0f * k));
            if (e > worst_axis) worst_axis = e;
        }
        check(worst_axis < 0.1f, "slonce na wprost czujnika: kierunek bez zmian");

        /* Proba F-01 z 28.12.2026: mediany lux i oczekiwany kat z dokladnoscia do
         * stalej (azymut sciany nieznany), wiec liczy sie rozrzut wokol sredniej. */
        static const float L[8][4] = {
            { 2564, 1524, 1144, 2624 }, { 2056, 1448, 1072, 2584 },
            { 1960, 1410, 2638, 2904 }, { 1796, 1030, 2956, 2188 },
            { 1232, 2280, 2946, 1896 }, { 1056, 2764, 2376, 1426 },
            { 2654, 2704, 1960, 1112 }, { 2832, 2232, 1608, 1216 } };
        static const float want[8] = { 155.31f - 359.9f, 155.57f - 41.9f, 155.83f - 87.4f,
            156.09f - 134.1f, 156.37f - 176.4f, 156.63f - 221.9f, 156.89f - 266.6f, 157.15f - 312.0f };
        float d[8], sx = 0, sy = 0, worst_f01 = 0.0f;
        for (int i = 0; i < 8; i++) {
            d[i] = head_sun_azimuth(L[i], 50, 0.1f).azimuth_deg - want[i];
            sx += cosf(d[i] * HEAD_DEG2RAD);
            sy += sinf(d[i] * HEAD_DEG2RAD);
        }
        float axis = atan2f(sy, sx) * HEAD_RAD2DEG;
        for (int i = 0; i < 8; i++) {
            float e = fabsf(diff180(d[i], axis));
            if (e > worst_f01) worst_f01 = e;
        }
        printf("  dane F-01 28.12: najwiekszy blad %.1f st (bez poprawki 21.1)\n", worst_f01);
        check(worst_f01 < 15.0f, "dane F-01 z 28.12: najwiekszy blad < 15 st");
    }

    /* ================= FILTR POCHYLENIA ================= */
    printf("\nPochylenie i przechyl (head_tilt_fuse, tau 1 s):\n");
    {
        /* 1. Pochylanie 20 st/s od 0 do 20 st - zyroskop prowadzi bez opoznienia. */
        head_attitude_t f = { 0 };
        float q = 0.0f, worst_track = 0.0f;
        for (int i = 0; i < 60; i++) {
            q += 20.0f * dt;
            float m[3], a[3], g[3] = { 0.0f, 20.0f, 0.0f };
            body_vectors(0.0f, q, 0.0f, m, a);
            f = head_tilt_fuse(f, g, a, dt, 1.0f, 0.08f);
            float e = fabsf(f.pitch_deg - head_attitude_from_accel(a).pitch_deg);
            if (e > worst_track) worst_track = e;
        }
        printf("  pochylanie 20 st/s: najwiekszy blad %.2f st\n", worst_track);
        check(worst_track < 0.5f, "pochylanie: zyroskop i akcelerometr zgodne co do znaku");

        /* 2. Przechylanie 15 st/s do 15 st - to samo dla osi X. */
        head_attitude_t fr = { 0 };
        float r = 0.0f;
        worst_track = 0.0f;
        for (int i = 0; i < 60; i++) {
            r += 15.0f * dt;
            float m[3], a[3], g[3] = { 15.0f, 0.0f, 0.0f };
            body_vectors(0.0f, 0.0f, r, m, a);
            fr = head_tilt_fuse(fr, g, a, dt, 1.0f, 0.08f);
            float e = fabsf(fr.roll_deg - r);
            if (e > worst_track) worst_track = e;
        }
        check(worst_track < 0.5f, "przechylanie: zyroskop i akcelerometr zgodne co do znaku");

        /* 3. Drgania masztu: +-0,3 g w bok przy 8 Hz, plytka pozioma.
         *    Sam akcelerometr skacze o kilkanascie stopni. */
        head_attitude_t fv = { 0 };
        float worst_acc = 0.0f, worst_fused = 0.0f;
        for (int i = 0; i < 60 * 5; i++) {
            float side = 0.3f * sinf(2.0f * (float)M_PI * 8.0f * i * dt);
            float a[3] = { 0.0f, side, 1.0f }, g[3] = { 0, 0, 0 };
            fv = head_tilt_fuse(fv, g, a, dt, 1.0f, 0.08f);
            float ea = fabsf(head_attitude_from_accel(a).roll_deg);
            if (ea > worst_acc) worst_acc = ea;
            if (fabsf(fv.roll_deg) > worst_fused) worst_fused = fabsf(fv.roll_deg);
        }
        printf("  drgania 0,3 g / 8 Hz: sam akcelerometr %.1f st, filtr %.2f st\n", worst_acc, worst_fused);
        check(worst_fused < 1.0f, "drgania masztu: przechyl z filtra < 1 st");

        /* 4. Start z zera przy przekrzywieniu 5 st - dochodzi do akcelerometru. */
        head_attitude_t fs = { 0 };
        for (int i = 0; i < 60 * 5; i++) {
            float m[3], a[3], g[3] = { 0, 0, 0 };
            body_vectors(0.0f, 5.0f, 0.0f, m, a);
            fs = head_tilt_fuse(fs, g, a, dt, 1.0f, 0.08f);
        }
        check(fabsf(fs.pitch_deg - 5.0f) < 0.1f, "bez ruchu: po 5 s filtr = akcelerometr");
    }

    /* ================= ZUPT ================= */
    printf("\nZUPT (dryf zyroskopu na postoju, bez magnetometru):\n");
    {
        flora_hkf_t z, nz;
        flora_hkf_init(&z, &kcfg, 0.0f, 180.0f);
        nz = z;
        const float bias = 0.4f;
        float psi = 0.0f;
        /* 10 x: 20 s jazdy z obrotem 10 st/s, potem 5 s postoju */
        for (int cyc = 0; cyc < 10; cyc++) {
            for (int i = 0; i < 60 * 25; i++) {
                bool still = i >= 60 * 20;
                float w = still ? 0.0f : 10.0f;
                psi += w * dt;
                float meas = w + bias + rnd_n(&rng, 0.1f);
                flora_hkf_predict(&z, meas, dt);
                flora_hkf_predict(&nz, meas, dt);
                /* sredniowanie 1 s, jak w head_fusion */
                static double sum; static int n;
                if (still) {
                    sum += meas;
                    if (++n == 60) { flora_hkf_update_bias(&z, (float)(sum / n), 0.05f); sum = 0; n = 0; }
                } else { sum = 0; n = 0; }
            }
        }
        float drift_z  = fabsf(diff180(z.psi, fmodf(psi, 360.0f)));
        float drift_nz = fabsf(diff180(nz.psi, fmodf(psi, 360.0f)));
        printf("  dryf 0,4 st/s przez 250 s: bez ZUPT blad %.1f st, z ZUPT %.1f st (b_z %.3f)\n",
               drift_nz, drift_z, z.bz);
        check(fabsf(z.bz - bias) < 0.03f, "ZUPT: dryf zbiega do prawdy (< 0,03 st/s)");
        check(drift_z < 0.2f * drift_nz, "ZUPT: blad kursu co najmniej 5 x mniejszy");
        check(z.P[0][0] >= 0.0f && z.P[1][1] > 0.0f &&
              z.P[0][1] * z.P[0][1] <= z.P[0][0] * z.P[1][1] * 1.001f, "ZUPT: P poprawna");
    }

    printf("%s\n", s_fail ? "WYNIK: BLEDY" : "WYNIK: OK");
    return s_fail ? 1 : 0;
}
