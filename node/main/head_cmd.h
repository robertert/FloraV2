/**
 * @file head_cmd.h
 * @brief Komendy z bryly: rejestracja handlerow i flagi dla zadan.
 *
 * ZASADA: handler lacza NIE wykonuje komendy. Jest wolany z zadania
 * odbiorczego flora_link i blokuje odbior kolejnych ramek, a kalibracja
 * zyroskopu trwa dwie sekundy. Handler ustawia wiec tylko flage, a wykonuje
 * ja zadanie bedace wlascicielem danego zasobu.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "flora_link.h"

void head_cmd_register(flora_link_handle_t down);

/** Zabiera zadanie kalibracji zyroskopu; zwraca true raz na zgloszenie. */
bool head_cmd_take_gyro_cal(void);

/** Zabiera nowe tempo ATTITUDE w Hz; true gdy bylo zadanie. */
bool head_cmd_take_att_hz(uint8_t *hz);

/** Zabiera wymuszona czulosc kompasu; true gdy bylo zadanie. */
bool head_cmd_take_sun_gain(uint8_t *gain_index);

/** Przesuniecie zegara bryly wzgledem naszego, w mikrosekundach. */
int64_t head_cmd_clock_offset_us(void);

/** Czy przyszedl juz TIME_SYNC. */
bool head_cmd_time_synced(void);

/** Bryla mowi, ze robot stoi (enkodery), i flaga jest swieza (< 2 s). */
bool head_cmd_hub_still(void);

/**
 * Czy kamera `which` (FLORA_CAMS_*) ma pracowac: bryla tak mowi i maska
 * jest swieza (< FLORA_CAMS_TIMEOUT_MS). Bez bryly kamery spia.
 */
bool head_cmd_cams_wanted(uint32_t which);

/**
 * Znacznik czasu do wiadomosci: chwila `local_us` (nasz esp_timer)
 * w zegarze bryly, gdy jest synchronizacja; inaczej w naszym.
 * Zawijanie co ~71 min jak dotad - bryla odejmuje modulo 2^32.
 */
uint32_t head_cmd_stamp(int64_t local_us);

/** Zabiera zadanie kalibracji poziomu (krok 0, 1 albo 2). */
bool head_cmd_take_level_cal(uint8_t *step);

/** Zabiera zadanie kalibracji magnetometru (czas zbierania w s). */
bool head_cmd_take_mag_cal(uint32_t *seconds);
