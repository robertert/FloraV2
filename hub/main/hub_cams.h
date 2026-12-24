/**
 * @file hub_cams.h
 * @brief Kiedy kamery maja pracowac: tylko w jezdzie i przy ustalaniu pozycji.
 *
 * Obie kamery (znacznikow w glowicy i przeszkod w maszcie) sa potrzebne
 * tylko, gdy robot jedzie, obraca sie albo skanuje paliki, oraz chwile po
 * zatrzymaniu: filtr bierze znaczniki z klatek zrobionych PO postoju,
 * a pilot staje miedzy odcinkami. Poza tym spia (XCLK wylaczony) - nie
 * grzeja modulow i nie ciagna pradu z akumulatora przez cala dobe.
 *
 * Potrzeba = ktorekolwiek z:
 *   - zadanie ruchu kol rozne od zera (hub_drive, takze odrzucone przez
 *     straznika - inaczej kamera przeszkod nigdy by sie nie obudzila,
 *     a straznik bez swiezej klatki nie puszcza jazdy w przod),
 *   - pilot zajety (goto, obrot, skan z postojami),
 *   - enkodery: robot sie toczy,
 * i trwa jeszcze HUB_CAMS_HOLD_S po ostatnim z nich.
 *
 * cmd/cams "<s>"  obie kamery wlaczone na s sekund (domyslnie 600), np. do
 *                 kalibracji kamery i mapy palikow na postoju;
 * cmd/cams "auto" (albo "0") powrot do trybu automatycznego.
 *
 * Pierwsza jazda po uspieniu: kamera przeszkod budzi sie ok. 4 s, przez ten
 * czas straznik (bit CAM) nie puszcza jazdy W PRZOD; obrot i tyl dzialaja.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

/** Po tylu sekundach bez ruchu kamery ida spac. */
#define HUB_CAMS_HOLD_S 15

/** Zadanie ruchu (dowolne wejscie hub_drive z niezerowa wartoscia). */
void hub_cams_note_motion(void);

/** Wolane z petli nawigacji co takt: liczy maske i wysyla do glowicy. */
void hub_cams_tick(bool still, int64_t now_us);

/** Biezaca maska FLORA_CAMS_* (do telemetrii). */
uint32_t hub_cams_mask(void);

esp_err_t hub_cams_cmd(const char *arg);
