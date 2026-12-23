/**
 * @file flora_net.h
 * @brief WiFi + MQTT z lancuchem prob: NVS -> poprzednia siec -> serwer z firmware -> broker na Macu.
 */
#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    /** Identyfikator klienta MQTT - rozny dla kazdej jednostki, bo broker
     *  rozlacza starszego klienta o tym samym identyfikatorze. Numer seryjny
     *  robota dopisuje sie sam. NULL = "flora-hub". */
    const char *client_id;
    /** Temat "online"/"offline" (retain + testament), wzgledny. NULL = "status". */
    const char *status_topic;
    /** Temat raportu o sieci (retain), wzgledny. NULL = "net". Tresc:
     *  {"id","ssid","want","src":"nvs|prev|default|local",
     *   "fail":"none|no_ap|auth|wifi|broker"}; id jest losowy po kazdym starcie. */
    const char *net_topic;
    /** Opcjonalnie: wolane przy kazdej zmianie stanu polaczenia z brokerem. */
    void (*on_mqtt)(bool connected);
} flora_net_cfg_t;

/**
 * Laczy z WiFi i brokerem. Blokuje do ~30 s na probe. Przy bledzie
 * ostatnia sprawdzona siec jest ponawiana w tle, wiec polaczenie moze dojsc
 * pozniej - brak sieci nie powinien blokowac reszty programu.
 */
esp_err_t flora_net_connect(const flora_net_cfg_t *cfg);

/**
 * @brief Szuka sieci WiFi w tle i publikuje wynik na "wifi_scan" (bez retain):
 *        {"aps":[{"ssid":"dom","rssi":-52,"ok":true}]} albo {"err":"..."}.
 *
 * @return ESP_ERR_INVALID_STATE, gdy poprzedni skan jeszcze trwa
 */
esp_err_t flora_net_scan(void);

#ifdef __cplusplus
}
#endif
