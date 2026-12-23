/**
 * @file hub_ble.h
 * @brief Konfiguracja WiFi przez Bluetooth, gdy robot nie ma sieci.
 *
 * Kiedy dziala: robot bez ustawionego WiFi, 2 min bez polaczenia z serwerem
 * albo cmd/ble on lub przycisk BOOT (10 min). Poza tym Bluetooth jest wylaczony i nie zajmuje RAM.
 *
 * Protokol: protocomm z ESP-IDF, Security 2 (SRP6a + AES-GCM), uzytkownik
 * "flora", haslo = kod z naklejki (flora_id_pop). Nazwa urzadzenia = numer
 * seryjny. Bez kodu parowania Bluetooth sie nie wlacza. Punkty koncowe:
 *
 *   flora-info  cokolwiek  -> {"serial","fw","ssid","wifi","server","join","fail"}
 *                             join: idle | busy | ok | failed; fail jak w "net"
 *   flora-scan  "start"    -> {"state":"busy"}
 *               "<n>"      -> {"state":"busy|ok|err","next":n,"aps":[...]}, porcja
 *                             od pozycji n; next = -1 na koncu
 *   flora-wifi  "<ssid>\n<haslo>" -> {"ok":true} | {"err":"arg|busy"},
 *                             wynik w flora-info
 *   flora-login cokolwiek  -> "<login>\n<haslo>" do serwera, dla apki
 *                             wlasciciela. Kod parowania dowodzi, ze ma robota.
 *
 * Klient do prob z komputera: tools/ble/flora_ble.py.
 */
#pragma once

#include <stdbool.h>

#include "esp_err.h"

/** Zaczyna pilnowac polaczenia. Po hub_diag i flora_net_connect. */
esp_err_t hub_ble_start(void);

/** Bluetooth wlaczony, robot czeka na telefon. */
bool hub_ble_active(void);

/** cmd/ble: "on" wlacza na 10 min, "off" wylacza. */
esp_err_t hub_ble_cmd(const char *arg);
