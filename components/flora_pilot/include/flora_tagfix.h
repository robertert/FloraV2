/**
 * @file flora_tagfix.h
 * @brief Poprawka pozycji po dojezdzie: obrot przodem do palika i postoj.
 *
 * Robot zna swoja (przyblizona) poze i mape palikow, wiec nie rozglada sie
 * dookola jak flora_scan, tylko obraca sie wprost na palik, stoi, az filtr
 * przyjmie kilka odczytow, i oddaje sterowanie. Gdy palika nie widac
 * (zasloniety, zly kurs), probuje nastepnego.
 *
 * Czysty C, bez zegara, jak flora_scan. Test w host/test_tagfix.c.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FLORA_TAGFIX_MAX_TAGS 16

typedef struct {
    float min_mm, max_mm;   /**< odleglosc palika od osi kol; blizej znacznik
                             *   nie miesci sie w kadrze (kamera 355 mm przed osia) */
    int   need;             /**< tyle przyjetych odczytow konczy postoj */
    float see_s;            /**< bez zadnego odczytu: rezygnacja z palika */
    float max_s;            /**< najdluzszy postoj przy jednym paliku */
} flora_tagfix_cfg_t;

#define FLORA_TAGFIX_DEFAULT_CFG() \
    { .min_mm = 1200.0f, .max_mm = 5000.0f, .need = 3, .see_s = 9.0f, .max_s = 15.0f }

typedef struct {
    flora_tagfix_cfg_t cfg;
    int      n;
    float    x[FLORA_TAGFIX_MAX_TAGS], y[FLORA_TAGFIX_MAX_TAGS];
    bool     used[FLORA_TAGFIX_MAX_TAGS];
    int      want;          /**< ile palikow obejrzec */
    int      tries;         /**< ile prob zostalo */
    int      seen;          /**< palikow, ktore poprawily poze */
    bool     active, turning;
    float    t;
    uint32_t tag0, any0;    /**< liczniki na poczatku postoju */
} flora_tagfix_t;

typedef struct {
    bool  turn;             /**< zlec obrot do th_deg (jednorazowo) */
    float th_deg;
    bool  done;             /**< koniec; `seen` mowi, czy cos poprawilo poze */
} flora_tagfix_out_t;

/** @return false, gdy zaden palik nie nadaje sie z tego miejsca. */
bool flora_tagfix_start(flora_tagfix_t *f, const flora_tagfix_cfg_t *cfg, int want,
                        const float *x_mm, const float *y_mm, int n,
                        float px_mm, float py_mm, float pth_deg);

/**
 * @param turn_finished  zlecony obrot sie skonczyl (takze przerwany)
 * @param n_tag, n_rej   liczniki odczytow przyjetych i odrzuconych przez filtr
 */
flora_tagfix_out_t flora_tagfix_update(flora_tagfix_t *f, float dt_s, bool turn_finished,
                                       float px_mm, float py_mm, float pth_deg,
                                       uint32_t n_tag, uint32_t n_rej);

#ifdef __cplusplus
}
#endif
