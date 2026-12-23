#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"

#include "flora_board.h"
#include "flora_id.h"
#include "flora_store.h"

static const char *TAG = "flora_id";

#define PARTITION   "fctry"
#define NAMESPACE   "id"
#define PASS_MIN    16

static flora_id_t s_id = {
    .serial = FLORA_SERIAL_DEFAULT,
    .base   = "flora/" FLORA_SERIAL_DEFAULT,
};

/** Numer trafia do tematu MQTT i loginu: tylko a-z, 0-9 i "-". */
static bool serial_ok(const char *s)
{
    size_t n = strlen(s);
    return n >= 3 && strspn(s, "abcdefghijklmnopqrstuvwxyz0123456789-") == n;
}

static void set_serial(const char *serial)
{
    if (serial_ok(serial)) {
        snprintf(s_id.serial, sizeof s_id.serial, "%s", serial);
        snprintf(s_id.base, sizeof s_id.base, "flora/%s", s_id.serial);
    }
}

static esp_err_t read_factory(char *serial, size_t serial_cap, char *pass, size_t pass_cap,
                              char *pop, size_t pop_cap)
{
    esp_err_t err = nvs_flash_init_partition(PARTITION);
    if (err != ESP_OK) {
        return err;
    }
    nvs_handle_t h;
    err = nvs_open_from_partition(PARTITION, NAMESPACE, NVS_READONLY, &h);
    if (err == ESP_OK) {
        err = nvs_get_str(h, "serial", serial, &serial_cap);
        if (err == ESP_OK) {
            err = nvs_get_str(h, "pass", pass, &pass_cap);
        }
        if (nvs_get_str(h, "pop", pop, &pop_cap) != ESP_OK) {
            pop[0] = 0;      /* bez niego robot dziala, tylko nie sparuje sie przez BLE */
        }
        nvs_close(h);
    }
    nvs_flash_deinit_partition(PARTITION);
    return err;
}

/**
 * Login i haslo ustawione zdalnie naleza do konkretnego numeru. Gdy plytka
 * dostaje nowy, stare trzeba skasowac - inaczej przeslonilyby haslo
 * z produkcji i serwer odrzucalby robota.
 */
static void drop_foreign_login(void)
{
    flora_store_t h;
    if (flora_store_open(FLORA_NVS_NS_NET, &h) != ESP_OK) {
        return;
    }
    char owner[sizeof s_id.serial];
    flora_store_get_str(h, FLORA_NVS_LOGIN_OWNER, owner, sizeof owner, "");
    if (strcmp(owner, s_id.serial) != 0) {
        flora_store_erase_key(h, FLORA_NVS_MQTT_USER);
        flora_store_erase_key(h, FLORA_NVS_MQTT_PASS);
        /* Na koncu: po zaniku pradu w srodku kasowanie powtorzy sie. */
        flora_store_set_str(h, FLORA_NVS_LOGIN_OWNER, s_id.serial);
        ESP_LOGW(TAG, "nowy numer seryjny - skasowano poprzedni login do serwera");
    }
    flora_store_close(h);
}

void flora_id_init(void)
{
    char serial[sizeof s_id.serial] = "", pass[sizeof s_id.pass] = "", pop[sizeof s_id.pop] = "";
    esp_err_t err = read_factory(serial, sizeof serial, pass, sizeof pass, pop, sizeof pop);
    if (err == ESP_OK && serial_ok(serial) && strlen(pass) >= PASS_MIN) {
        strcpy(s_id.serial, serial);
        strcpy(s_id.pass, pass);
        strcpy(s_id.pop, pop);
        snprintf(s_id.base, sizeof s_id.base, "flora/%s", serial);
        s_id.factory = true;
        drop_foreign_login();
        ESP_LOGI(TAG, "robot %s", s_id.serial);
    } else {
        flora_store_t h;
        if (flora_store_open(FLORA_NVS_NS_NET, &h) == ESP_OK) {
            flora_store_get_str(h, FLORA_NVS_SERIAL, serial, sizeof serial, "");
            flora_store_close(h);
            set_serial(serial);
        }
        ESP_LOGW(TAG, "brak danych z produkcji (%s) - robot %s",
                 err == ESP_OK ? "nieprawidlowe" : esp_err_to_name(err), s_id.serial);
    }
}

void flora_id_adopt(const char *serial, const char *pass)
{
    flora_store_t h;
    if (s_id.factory || !serial_ok(serial) || !pass[0] ||
        flora_store_open(FLORA_NVS_NS_NET, &h) != ESP_OK) {
        return;
    }
    char cur[65];
    flora_store_get_str(h, FLORA_NVS_SERIAL, cur, sizeof cur, "");
    if (strcmp(cur, serial) != 0) {
        flora_store_set_str(h, FLORA_NVS_SERIAL, serial);
    }
    flora_store_get_str(h, FLORA_NVS_MQTT_PASS, cur, sizeof cur, "");
    if (strcmp(cur, pass) != 0) {
        flora_store_set_str(h, FLORA_NVS_MQTT_PASS, pass);
    }
    flora_store_close(h);
    set_serial(serial);
}

const flora_id_t *flora_id(void)
{
    return &s_id;
}

void flora_id_login(char *user, size_t user_cap, char *pass, size_t pass_cap)
{
    snprintf(user, user_cap, "%s", s_id.serial);
    snprintf(pass, pass_cap, "%s", s_id.pass);
    flora_store_t h;
    if (flora_store_open(FLORA_NVS_NS_NET, &h) == ESP_OK) {
        flora_store_get_str(h, FLORA_NVS_MQTT_USER, user, user_cap, s_id.serial);
        flora_store_get_str(h, FLORA_NVS_MQTT_PASS, pass, pass_cap, s_id.pass);
        flora_store_close(h);
    }
}

void flora_id_pop(char *out, size_t cap)
{
    snprintf(out, cap, "%s", s_id.pop);
    flora_store_t h;
    if (flora_store_open(FLORA_NVS_NS_NET, &h) == ESP_OK) {
        flora_store_get_str(h, FLORA_NVS_BLE_PASS, out, cap, s_id.pop);
        flora_store_close(h);
    }
}
