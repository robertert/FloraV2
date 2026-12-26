/**
 * @file flora_pilot.h
 * @brief Jazda do punktu i obrot do kursu dla napedu rozniczkowego.
 *
 * Czysty C bez zaleznosci od ESP-IDF (host/test.c z symulacja).
 *
 * Wejscie: poza z EKF (x, y w mm, theta w stopniach CCW od osi X mapy).
 * Wyjscie: zadane predkosci kol w mm/s dla petli PID.
 *
 * SPOSOB JAZDY: obrot w miejscu do kierunku na cel, potem jazda prosto
 * z poprawka kursu. Na trawie obrot w miejscu jest drozszy niz luk, ale
 * daje przewidywalny tor (wazne przy przeszkodach i granicy obszaru)
 * i prosta diagnostyke: kazdy etap ma jeden cel.
 *
 *   TURN   blad kursu > turn_in_deg: stoi i obraca, az spadnie ponizej
 *          turn_out_deg (histereza - inaczej na granicy by szarpal)
 *   DRIVE  jedzie z predkoscia malejaca w slow_radius_mm od celu,
 *          poprawka kursu proporcjonalna (k_heading)
 *   FINAL  opcjonalny obrot do zadanego kursu koncowego
 *
 * WYMIJANIE (flora_pilot_sense, avoid_n > 0): gdy straznik trzyma jazde
 * w przod dluzej niz avoid_wait_s, pilot robi objazd przez punkt
 * posredni: odcinek avoid_len_mm pod katem do biezacego kursu, potem
 * znowu obrot i jazda na cel. Strone wybiera z sektorow kamery (wiecej
 * wolnego miejsca; przy remisie ta blizej celu), bez kamery najpierw
 * strona celu, potem druga. Kolejne proby skrecaja mocniej (kat rosnie
 * o avoid_step_deg do 90). Objazd zablokowany od razu = proba po drugiej
 * stronie, liczona od pierwotnego kursu. Punkt posredni musi lezec w obszarze roboczym
 * (flora_pilot_set_area), inaczej druga strona. Po avoid_n objazdach
 * bez dojazdu - FAILED / BLOCKED. Poza tym pilot nie pamieta przeszkod:
 * kazda proba patrzy na to, co widac teraz.
 *
 * Objazd nie omija straznika: kazdy odcinek dalej jedzie tylko za jego
 * zgoda, a obrot w miejscu straznik puszcza zawsze.
 *
 * LUKA: gdy jest swiezy obraz, zamiast stalych katow pilot ocenia kierunki
 * co 5 st od -80 do 80 i kilka dlugosci odcinka (do avoid_len_mm). Odpada
 * kierunek, w ktorym korytarz robota zahacza o sektor z przeszkoda, "nie
 * wiem" albo kurs juz tu zablokowany. Z reszty bierze najkrotsza droge
 * do celu. Bez obrazu albo bez luki - stale katy, jak wyzej.
 *
 * ZAKONCZENIE BEZ CELU: brak postepu przez no_progress_s (poslizg, pod
 * gorke, straznik przy wylaczonym wymijaniu), przekroczony timeout_s albo
 * wyczerpane objazdy. Decyzje, co dalej, podejmuje warstwa wyzej.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "flora_area.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    FLORA_PILOT_IDLE,
    FLORA_PILOT_TURN,
    FLORA_PILOT_DRIVE,
    FLORA_PILOT_FINAL,
    FLORA_PILOT_DONE,
    FLORA_PILOT_FAILED,
} flora_pilot_state_t;

typedef enum {
    FLORA_PILOT_FAIL_NONE,
    FLORA_PILOT_FAIL_NO_PROGRESS,
    FLORA_PILOT_FAIL_TIMEOUT,
    FLORA_PILOT_FAIL_CANCELLED,
    FLORA_PILOT_FAIL_BLOCKED,      /**< przeszkoda, objazdy wyczerpane */
    FLORA_PILOT_FAIL_SAFETY,       /**< przechyl, napiecie albo brak danych z glowicy */
} flora_pilot_fail_t;

#define FLORA_PILOT_VIEW_SECTORS 16
#define FLORA_PILOT_TRIED 8
#define FLORA_PILOT_MEM  64

typedef struct {
    float track_mm;        /**< rozstaw kol */
    float v_max;           /**< mm/s w jezdzie */
    float v_min;           /**< mm/s tuz przed celem (ponizej naped nie rusza) */
    float w_max_dps;       /**< st/s w obrocie */
    float w_min_dps;       /**< st/s, najwolniejszy obrot w miejscu */
    float k_heading;       /**< 1/s: st/s obrotu na stopien bledu kursu */
    float turn_in_deg;     /**< blad kursu, od ktorego obraca w miejscu */
    float turn_out_deg;    /**< blad kursu, przy ktorym rusza */
    float pos_tol_mm;      /**< dojechal */
    float th_tol_deg;      /**< obrocil */
    float slow_radius_mm;
    float no_progress_s;
    float progress_mm;     /**< tyle zblizenia (albo st obrotu x10) liczy sie jako postep */
    float timeout_s;       /**< 0 = bez limitu */
    int   avoid_n;         /**< najwiecej objazdow bez zblizenia do celu; 0 = bez wymijania */
    float avoid_wait_s;    /**< tyle stania przed przeszkoda, zanim objazd */
    float avoid_len_mm;    /**< dlugosc odcinka objazdu */
    float avoid_deg;       /**< kat pierwszego objazdu od biezacego kursu */
    float avoid_step_deg;  /**< o tyle mocniej przy kazdej kolejnej probie */
    /* Szukanie luki: te same progi, co w strazniku. */
    float corridor_half_mm;
    float stop_mm;         /**< od kamery wzdluz jazdy */
    float unknown_cone_deg;
    float cam_x_mm;        /**< kamera przed osia kol */
} flora_pilot_cfg_t;

#define FLORA_PILOT_DEFAULT_CFG()   \
    {                               \
        .track_mm       = 390.0f,   \
        .v_max          = 120.0f,   \
        .v_min          = 40.0f,    \
        .w_max_dps      = 25.0f,    \
        .w_min_dps      = 8.0f,     \
        .k_heading      = 1.5f,     \
        .turn_in_deg    = 25.0f,    \
        .turn_out_deg   = 6.0f,     \
        .pos_tol_mm     = 60.0f,    \
        .th_tol_deg     = 4.0f,     \
        .slow_radius_mm = 300.0f,   \
        .no_progress_s  = 8.0f,     \
        .progress_mm    = 30.0f,    \
        .timeout_s      = 180.0f,   \
        .avoid_n        = 4,        \
        .avoid_wait_s   = 1.5f,     \
        .avoid_len_mm   = 700.0f,   \
        .avoid_deg      = 45.0f,    \
        .avoid_step_deg = 25.0f,    \
        .corridor_half_mm = 290.0f, \
        .stop_mm        = 350.0f,   \
        .unknown_cone_deg = 30.0f,  \
        .cam_x_mm       = 295.0f,   \
    }

typedef struct {
    flora_pilot_state_t state;
    flora_pilot_fail_t  fail;
    float v_l, v_r;        /**< zadane predkosci kol, mm/s */
    float dist_mm;         /**< do celu; 0 przy samym obrocie */
    float err_deg;         /**< blad kursu wzgledem biezacego celu etapu */
    bool  detour;          /**< jedzie objazdem (do punktu posredniego) */
    int   avoids;          /**< objazdy w tym zadaniu */
} flora_pilot_out_t;

/** Zapamietana przeszkoda, uklad mapy. */
typedef struct {
    float x, y;
    float t;               /**< kiedy ostatnio widziana (flora_pilot_t.t) */
    int   hits;            /**< 0 = wolne miejsce w tablicy */
} flora_pilot_mem_t;

typedef struct {
    flora_pilot_cfg_t cfg;
    flora_pilot_state_t state;
    flora_pilot_fail_t  fail;
    bool  has_point;       /**< cel ma punkt (goto), nie tylko kurs */
    bool  has_final;       /**< cel ma kurs koncowy */
    float gx, gy, gth;
    float t;               /**< czas od startu zadania, s */
    float t_progress;      /**< czas ostatniego postepu */
    float best;            /**< najlepsza dotad miara (odleglosc albo blad kursu) */
    /* Wymijanie. */
    bool  blocked;         /**< straznik trzyma jazde w przod (flora_pilot_sense) */
    bool  view_ok;
    float view_fov_deg;
    uint8_t view[FLORA_PILOT_VIEW_SECTORS];  /**< jak FLORA_OBSTACLE_*, od lewej */
    bool  area_ok;
    flora_area_t area;
    float area_margin_mm;
    float t_blocked;       /**< jak dlugo stoi przed przeszkoda w DRIVE */
    bool  detour;
    float wx, wy;          /**< punkt posredni objazdu */
    int   avoids;          /**< wszystkie objazdy w zadaniu */
    int   stuck;           /**< objazdy bez zblizenia do celu, limit avoid_n */
    float near_goal;       /**< najblizej celu przy zatrzymaniu; < 0 = brak */
    int   side;            /**< +1 lewo, -1 prawo; 0 = jeszcze nie wybrana */
    int   side_tries[2];   /**< proby po prawej [0] i lewej [1] */
    float base_x, base_y, base_th;  /**< gdzie i pod jakim kursem stanal pierwszy raz */
    int   here[2];         /**< proby w tym miejscu, jak side_tries */
    float tried[FLORA_PILOT_TRIED];  /**< kursy zablokowane w tym miejscu */
    int   n_tried;
    int   gap_side;
    /* Pamiec przeszkod: po obrocie kamera nie widzi juz tego, co z boku. */
    flora_pilot_mem_t mem[FLORA_PILOT_MEM];
    float mem_t;           /**< kiedy ostatnio dopisywal */
    float mem_th;          /**< kurs przy poprzednim sprawdzeniu */
    flora_pilot_out_t last;
} flora_pilot_t;

void flora_pilot_init(flora_pilot_t *p, const flora_pilot_cfg_t *cfg);
void flora_pilot_set_cfg(flora_pilot_t *p, const flora_pilot_cfg_t *cfg);

/** Jazda do punktu; kurs koncowy dowolny. */
void flora_pilot_goto(flora_pilot_t *p, float x_mm, float y_mm);

/** Jazda do punktu i obrot do kursu koncowego. */
void flora_pilot_goto_pose(flora_pilot_t *p, float x_mm, float y_mm, float th_deg);

/** Sam obrot w miejscu do kursu (stopnie CCW od osi X mapy). */
void flora_pilot_turn(flora_pilot_t *p, float th_deg);

/** Przerywa zadanie: stan FAILED / CANCELLED. Bez zadania nic nie robi. */
void flora_pilot_cancel(flora_pilot_t *p);

/**
 * Stan otoczenia przed flora_pilot_update.
 * @param fwd_blocked straznik nie pozwala jechac w przod
 * @param sectors     sektory kamery od lewej (FLORA_OBSTACLE_*), NULL = brak
 *                    swiezego obrazu
 * @param fov_deg     szerokosc wachlarza sektorow
 */
void flora_pilot_sense(flora_pilot_t *p, bool fwd_blocked, const uint8_t *sectors,
                       float fov_deg);

/** Obszar roboczy dla punktow objazdu; NULL = bez ograniczen. */
void flora_pilot_set_area(flora_pilot_t *p, const flora_area_t *a, float margin_mm);

/** true w stanach TURN, DRIVE, FINAL. */
bool flora_pilot_busy(const flora_pilot_t *p);

/**
 * Jeden krok. Poza stanami pracy zwraca zerowe predkosci.
 * @param dt_s czas od poprzedniego kroku
 */
flora_pilot_out_t flora_pilot_update(flora_pilot_t *p, float x_mm, float y_mm,
                                     float th_deg, float dt_s);

#ifdef __cplusplus
}
#endif
