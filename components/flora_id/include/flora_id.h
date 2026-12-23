/**
 * @file flora_id.h
 * @brief Kim jest ten robot: numer seryjny i haslo do serwera.
 *
 * Dane sa w osobnej partycji NVS "fctry", wgrywanej raz na produkcji
 * (tools/factory/new_robot.py) - ten sam obraz do bryly i do glowicy.
 * OTA ani reset ustawien jej nie ruszaja, a firmware jest wspolny dla
 * wszystkich robotow i zadnego hasla nie zawiera.
 *
 * Numer seryjny jest zarazem loginem do brokera i do /ota/ oraz czescia
 * tematu: flora/<numer>. Plytka bez tej partycji (wgrana, zanim powstala)
 * zostaje "robot1" z haslem z NVS, jak dotad.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char serial[21];    /**< np. "fl-k7m3xq"; login i czesc tematu */
    char pass[65];      /**< haslo z produkcji, "" bez partycji */
    char pop[17];       /**< kod parowania Bluetooth z naklejki, "" = brak */
    char base[32];      /**< baza tematow, "flora/<serial>" */
    bool factory;       /**< dane z partycji, nie domyslne */
} flora_id_t;

/**
 * Wczytuje dane. Wolac raz, zaraz po flora_store_init(), przed siecia.
 * Nie zwraca bledu: przy braku albo uszkodzeniu partycji zostaje "robot1".
 */
void flora_id_init(void);

const flora_id_t *flora_id(void);

/**
 * Numer i haslo otrzymane od innej plytki robota (modul kamery nie ma partycji
 * z produkcji). Zapis do NVS tylko przy zmianie. Baza tematow zmienia sie od
 * razu, wiec wolac przed startem sieci. Plytka z partycja je ignoruje.
 */
void flora_id_adopt(const char *serial, const char *pass);

/**
 * Login i haslo do serwera, ktorych robot ma uzyc: ustawione zdalnie
 * (config/mqtt_user, mqtt_pass), a bez nich te z produkcji.
 */
void flora_id_login(char *user, size_t user_cap, char *pass, size_t pass_cap);

/**
 * Kod parowania Bluetooth: ustawiony zdalnie (config/ble_pass) albo z produkcji.
 * Pusty = robota nie da sie skonfigurowac przez Bluetooth.
 */
void flora_id_pop(char *out, size_t cap);

#ifdef __cplusplus
}
#endif
