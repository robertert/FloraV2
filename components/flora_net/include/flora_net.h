/**
 * @file flora_net.h
 * @brief WiFi + MQTT z lancuchem prob: siec i serwer z NVS -> serwer domyslny -> poprzednia siec.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "flora_wifi.h"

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
 * Laczy z WiFi i brokerem. Bez WiFi w NVS wraca od razu (ESP_ERR_NOT_FOUND),
 * a siec mozna podac przez flora_net_join. Blokuje do ~50 s na probe. Przy bledzie
 * ostatnia sprawdzona siec jest ponawiana w tle, wiec polaczenie moze dojsc
 * pozniej - brak sieci nie powinien blokowac reszty programu.
 */
esp_err_t flora_net_connect(const flora_net_cfg_t *cfg);

typedef struct {
    bool ready;         /**< start sieci zakonczony, mozna skanowac i zmieniac siec */
    bool configured;    /**< WiFi jest w NVS */
    bool wifi;
    bool server;
    uint32_t id;        /**< zmienia sie przy kazdym starcie i zmianie sieci */
    char ssid[33];      /**< siec biezaca, bezpieczna do wstawienia w JSON */
} flora_net_info_t;

void flora_net_get_info(flora_net_info_t *out);

/**
 * @brief Biezaca siec, jesli to ta zapisana w NVS.
 *
 * W obu przypadkach ssid i pass to zawartosc NVS (puste = nic nie ustawiono).
 *
 * @return false, gdy robot jest w sieci zapasowej albo ustawienia zmieniono,
 *         ale jeszcze nie sprawdzono (czekaja na restart)
 */
bool flora_net_saved(char ssid[33], char pass[65]);

/** Kasuje zapisane WiFi. Dziala po restarcie. @return false, gdy nie bylo czego */
bool flora_net_forget(void);

/**
 * @brief Przelacza na inna siec bez restartu. BLOKUJE do ok. 25 s.
 *
 * Zapisuje ja dopiero, gdy sie polaczy; w przeciwnym razie wraca do
 * poprzedniej. Polaczenie z serwerem przychodzi pozniej (flora_net_get_info).
 *
 * @param[out] fail  powod jak w raporcie "net": no_ap | auth | wifi
 */
esp_err_t flora_net_join(const char *ssid, const char *pass, const char **fail);

/** Skan z czekaniem na wynik, ok. 3 s. */
esp_err_t flora_net_scan_wait(flora_wifi_ap_t *aps, size_t cap, size_t *n);

/**
 * @brief Sieci od pozycji `from` jako elementy tablicy JSON, tyle, ile wejdzie.
 *
 * @param[out] next  od ktorej pozycji nastepna porcja; rowne n = koniec
 * @return dlugosc tekstu
 */
size_t flora_net_aps_json(char *buf, size_t cap, const flora_wifi_ap_t *aps, size_t n,
                          size_t from, size_t *next);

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
