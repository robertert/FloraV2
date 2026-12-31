/**
 * @file cam_net.h
 * @brief WiFi modulu kamery przeszkod, wlaczane na zadanie: logi, podglad, OTA.
 *
 * Radio na stale zjadaloby cala oszczednosc z lekkiego snu, wiec zwykle jest
 * wylaczone. Rusza, gdy:
 *   - panel poprosi: headcmd/cam_wifi <sekundy> (glowica przekazuje po kablu),
 *   - nowa wersja po OTA czeka na potwierdzenie,
 *   - glowica nie odezwala sie przez minute od startu (np. zerwany przewod) -
 *     wtedy WiFi to jedyna droga do modulu bez rozkrecania masztu.
 *
 * Siec i login do serwera przysyla glowica (FLORA_MSG_WIFI, FLORA_MSG_ROBOT);
 * zostaja w NVS. Po uplywie czasu modul sie restartuje i wraca bez WiFi.
 *
 * Tematy: camstatus, camnet, head/camlog, head/camboot, head/camsys,
 * head/camota (head/#, bo to juz zbiera Telegraf). Komendy camcmd/<x>,
 * odpowiedz camack/<x>: log, reboot, ota, wifi <s>, config/cam_h_mm,
 * config/cam_fwd_deg.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "flora_ground.h"
#include "flora_link.h"

/** NVS, tozsamosc, diagnostyka, OTA. Raz, na samym poczatku app_main. */
void cam_net_early(void);

/** Zadanie sieci i odbior wiadomosci od glowicy. Po flora_link_init(). */
void cam_net_start(flora_link_handle_t link);

/** Glowica sie odezwala (jakakolwiek ramka) - awaryjne WiFi niepotrzebne. */
void cam_net_head_seen(void);

/** Czas pracy WiFi od teraz [s]; 0 konczy. Przycinane do godziny. */
void cam_net_request(uint32_t seconds);

/** WiFi dziala albo ma zaraz ruszyc - procesor nie moze wtedy zasypiac. */
bool cam_net_on(void);

/** Konfiguracja detektora: wysokosc i kierunek przodu z NVS (domyslne
 *  w flora_cam_board.h). Czytana raz, w cam_net_early() - zmiana po restarcie. */
const flora_ground_cfg_t *cam_net_ground_cfg(void);

/* --- strona do szukania bledow: http://<ip>/ (debug.html) ---
 * Tylko odczyt, bez hasla, w sieci lokalnej: obraz z nakladka detektora
 * (/raw), stan (/status) i logi od startu (/log). Ustawienia sa w panelu. */

/** true, gdy ktos wlasnie oglada obraz i kamera ma pracowac mimo postoju. */
bool cam_net_preview_wanted(void);

/** Oddaje klatke i wynik do podgladu. Kopiuje, nigdy nie czeka na siec. */
void cam_net_preview_put(const uint8_t *rgb565, uint32_t len, const flora_ground_result_t *res);

/* --- z main.c --- */

/** true, gdy bryla potrzebuje kamery (jazda) - wtedy bez OTA i restartu. */
bool cam_main_cams_wanted(void);

typedef struct {
    bool     camera_ok, active;
    uint32_t frames, errors;
    uint32_t grab_ms, proc_ms;      /**< ostatnia klatka: czekanie na kamere, liczenie */
} cam_main_stats_t;
void cam_main_stats(cam_main_stats_t *out);
