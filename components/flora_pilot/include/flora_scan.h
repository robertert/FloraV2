/**
 * @file flora_scan.h
 * @brief Rozgladanie sie za palikami: obrot w miejscu krokami z postojami.
 *
 * Znaczniki filtr pozycji bierze tylko na postoju (D-034), a kamera widzi
 * ok. 57 st - dlatego nie ciagly obrot, tylko kroki: postoj (kamera ma czas
 * na 2-3 klatki), obrot o step_deg, postoj, ... az do pelnego kola, na koniec
 * powrot do kursu poczatkowego.
 *
 * Czysty C, bez zegara: czas i stan obrotu przychodza z zewnatrz
 * (hub_pilot.c wykonuje obroty pilotem). Test w host/test_scan.c.
 */
#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    FLORA_SCAN_IDLE,
    FLORA_SCAN_DWELL,     /**< postoj, kamera szuka */
    FLORA_SCAN_TURN,      /**< obrot do nastepnego kierunku */
    FLORA_SCAN_RETURN,    /**< powrot do kursu poczatkowego */
    FLORA_SCAN_DONE,
} flora_scan_state_t;

typedef struct {
    flora_scan_state_t state;
    float th0_deg;        /**< kurs na starcie (uklad mapy, CCW) */
    float step_deg;
    float dwell_s;
    int   n;              /**< ile kierunkow na pelne kolo */
    int   k;              /**< biezacy kierunek 0..n-1 */
    float t;              /**< czas w biezacym postoju */
} flora_scan_t;

typedef struct {
    bool  turn;           /**< zlec obrot do th_deg (jednorazowo) */
    float th_deg;
    bool  done;           /**< skan skonczony w tym kroku */
} flora_scan_out_t;

/** step_deg 20-180, dwell_s > 0. Pierwszy postoj na kursie startowym. */
void flora_scan_start(flora_scan_t *s, float th0_deg, float step_deg, float dwell_s);

/**
 * @param turn_finished  obrot zlecony ostatnio sie skonczyl (pilot nie jest
 *                       juz zajety - takze gdy przerwal sie bez postepu)
 */
flora_scan_out_t flora_scan_update(flora_scan_t *s, float dt_s, bool turn_finished);

bool flora_scan_active(const flora_scan_t *s);

#ifdef __cplusplus
}
#endif
