/**
 * @file hub_config.c
 * @brief Ustawienia bryly zapisywane do NVS przez MQTT.
 *
 * Te same klucze i przestrzenie co w flora_board.h, wiec reszta kodu
 * (bringup_net_connect, inicjalizacja gleby) czyta je bez zmian. Wartosci
 * wkompilowane zostaja domyslnymi, gdy klucza w NVS brak.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"

#include "hub_config.h"
#include "hub_autocfg.h"
#include "hub_drive.h"
#include "hub_nav.h"
#include "hub_params.h"
#include "hub_sensorcal.h"
#include "flora_pump.h"
#include "flora_board.h"
#include "flora_id.h"
#include "flora_mqtt.h"
#include "flora_soil.h"
#include "flora_store.h"

static const char *TAG = "config";

/** "-" kasuje klucz, czyli przywraca wartosc wkompilowana - tak wraca sie
 *  np. z brokera na serwerze (z loginem) do brokera na laptopie (bez). */
static esp_err_t set_str(const char *ns, const char *key, const char *value, size_t max)
{
    bool erase = strcmp(value, "-") == 0;
    if (!erase && (value[0] == 0 || strlen(value) > max)) {
        return ESP_ERR_INVALID_ARG;
    }
    flora_store_t h;
    esp_err_t err = flora_store_open(ns, &h);
    if (err == ESP_OK) {
        err = erase ? flora_store_erase_key(h, key) : flora_store_set_str(h, key, value);
        flora_store_close(h);
    }
    return err;
}

/** Zapis jednego punktu kalibracji gleby i natychmiastowe uzycie obu. */
static esp_err_t set_soil(const char *key, const char *value)
{
    char *end;
    long v = strtol(value, &end, 10);
    if (end == value || *end || v < 0 || v > 4095) {
        return ESP_ERR_INVALID_ARG;
    }
    flora_store_t h;
    esp_err_t err = flora_store_open(FLORA_NVS_NS_CALIB, &h);
    if (err != ESP_OK) {
        return err;
    }
    int32_t dry = FLORA_SOIL_RAW_DRY, wet = FLORA_SOIL_RAW_WET;
    err = flora_store_set_i32(h, key, (int32_t)v);
    flora_store_get_i32(h, FLORA_NVS_SOIL_DRY, &dry, FLORA_SOIL_RAW_DRY);
    flora_store_get_i32(h, FLORA_NVS_SOIL_WET, &wet, FLORA_SOIL_RAW_WET);
    flora_store_close(h);

    /* Czujnik moze byc niezainicjalizowany (gola plytka) - zapis w NVS
     * i tak sie liczy, zadziala przy nastepnym starcie. */
    if (err == ESP_OK && flora_soil_set_calibration(dry, wet) != ESP_OK) {
        ESP_LOGW(TAG, "kalibracja zapisana, czujnik gleby niedostepny - zadziala po restarcie");
    }
    return err;
}

/* Nastawy petli predkosci: klucz MQTT = klucz NVS, plus dozwolony zakres.
 * Zakresy szerokie, bo strojenie dopiero przed nami - maja tylko lapac
 * literowki typu "15" zamiast "0.15" w kp. */
static const struct {
    const char *key;
    float       lo, hi;
} PID_KEYS[] = {
    { FLORA_NVS_PID_KP,   0.0f,   10.0f },
    { FLORA_NVS_PID_KI,   0.0f,   20.0f },
    { FLORA_NVS_PID_KD,   0.0f,    1.0f },
    { FLORA_NVS_PID_KFF,  0.0f,    5.0f },
    { FLORA_NVS_PID_KS,   0.0f,   50.0f },
    { FLORA_NVS_PID_ACC,  0.0f, 5000.0f },
    { FLORA_NVS_PID_VMAX, 10.0f, FLORA_DRIVE_VMAX_LIMIT },
};

/** Zapis jednej nastawy PID i natychmiastowe uzycie. "-" wraca do domyslnej. */
static esp_err_t set_pid(int idx, const char *value)
{
    flora_store_t h;
    esp_err_t err;
    if (strcmp(value, "-") == 0) {
        err = flora_store_open(FLORA_NVS_NS_CALIB, &h);
        if (err == ESP_OK) {
            err = flora_store_erase_key(h, PID_KEYS[idx].key);
            flora_store_close(h);
        }
    } else {
        char *end;
        float v = strtof(value, &end);
        if (end == value || *end || !isfinite(v) ||
            v < PID_KEYS[idx].lo || v > PID_KEYS[idx].hi) {
            return ESP_ERR_INVALID_ARG;
        }
        err = flora_store_open(FLORA_NVS_NS_CALIB, &h);
        if (err == ESP_OK) {
            err = flora_store_set_float(h, PID_KEYS[idx].key, v);
            flora_store_close(h);
        }
    }
    if (err == ESP_OK) {
        hub_drive_reload();
    }
    return err;
}

/** Liczba w FLORA_NVS_NS_CALIB z zakresem; "-" kasuje klucz. */
static esp_err_t set_cal_float(const char *key, const char *value, float lo, float hi)
{
    flora_store_t h;
    esp_err_t err;
    if (strcmp(value, "-") == 0) {
        err = flora_store_open(FLORA_NVS_NS_CALIB, &h);
        if (err == ESP_OK) {
            err = flora_store_erase_key(h, key);
            flora_store_close(h);
        }
        return err;
    }
    char *end;
    float v = strtof(value, &end);
    if (end == value || *end || !isfinite(v) || v < lo || v > hi) {
        return ESP_ERR_INVALID_ARG;
    }
    err = flora_store_open(FLORA_NVS_NS_CALIB, &h);
    if (err == ESP_OK) {
        err = flora_store_set_float(h, key, v);
        flora_store_close(h);
    }
    return err;
}

static esp_err_t set_drive_mode(const char *value)
{
    if (strcmp(value, "pwm") != 0 && strcmp(value, "pid") != 0 && strcmp(value, "-") != 0) {
        return ESP_ERR_INVALID_ARG;
    }
    esp_err_t err = set_str(FLORA_NVS_NS_CALIB, FLORA_NVS_DRIVE_MODE, value, 3);
    if (err == ESP_OK) {
        hub_drive_reload();
    }
    return err;
}

esp_err_t hub_config_set(const char *key, const char *value)
{
    esp_err_t err;
    if (strcmp(key, "wifi_ssid") == 0) {
        err = set_str(FLORA_NVS_NS_NET, FLORA_NVS_WIFI_SSID, value, 32);
    } else if (strcmp(key, "wifi_pass") == 0) {
        err = set_str(FLORA_NVS_NS_NET, FLORA_NVS_WIFI_PASS, value, 64);
    } else if (strcmp(key, "mqtt_uri") == 0) {
        /* Tylko schematy, ktore ESP-MQTT naprawde obsluzy - literowka typu
         * "mqtt:/host" wychodzilaby dopiero po restarcie, jako brak brokera. */
        if (strcmp(value, "-") != 0 &&
            strncmp(value, "mqtt://", 7) != 0 && strncmp(value, "mqtts://", 8) != 0) {
            return ESP_ERR_INVALID_ARG;
        }
        err = set_str(FLORA_NVS_NS_NET, FLORA_NVS_MQTT_URI, value, 95);
    } else if (strcmp(key, "mqtt_user") == 0) {
        err = set_str(FLORA_NVS_NS_NET, FLORA_NVS_MQTT_USER, value, 32);
    } else if (strcmp(key, "mqtt_pass") == 0) {
        err = set_str(FLORA_NVS_NS_NET, FLORA_NVS_MQTT_PASS, value, 64);
    } else if (strcmp(key, "ble_pass") == 0) {
        /* Kod parowania dla robota bez danych z produkcji (hub_ble.h). */
        if (strcmp(value, "-") != 0 && strlen(value) < 8) {
            return ESP_ERR_INVALID_ARG;
        }
        err = set_str(FLORA_NVS_NS_NET, FLORA_NVS_BLE_PASS, value, 16);
    } else if (strcmp(key, "soil_dry") == 0) {
        err = set_soil(FLORA_NVS_SOIL_DRY, value);
    } else if (strcmp(key, "soil_wet") == 0) {
        err = set_soil(FLORA_NVS_SOIL_WET, value);
    } else if (strcmp(key, FLORA_NVS_DRIVE_MODE) == 0) {
        err = set_drive_mode(value);
    } else if (strcmp(key, FLORA_NVS_PUMP_ML_S) == 0) {
        err = set_cal_float(FLORA_NVS_PUMP_ML_S, value, 0.01f, 100.0f);
        if (err == ESP_OK) {
            /* Dziala od razu; "-" (kasowanie) zeruje = tylko dawki w ms. */
            flora_pump_set_ml_per_second(hub_sensorcal_pump_ml_s());
        }
    } else if (strcmp(key, FLORA_NVS_INA_SHUNT) == 0) {
        /* Po restarcie - patrz hub_sensorcal.h. */
        err = set_cal_float(FLORA_NVS_INA_SHUNT, value, 5.0f, 20.0f);
    } else {
        int idx = -1;
        for (size_t i = 0; i < sizeof PID_KEYS / sizeof PID_KEYS[0]; i++) {
            if (strcmp(key, PID_KEYS[i].key) == 0) {
                idx = (int)i;
                break;
            }
        }
        if (idx >= 0) {
            err = set_pid(idx, value);
        } else {
            /* Przelaczniki i progi autonomii: wlasna przestrzen NVS, wlasne
             * tematy config_*, publikuja sie same. */
            err = hub_autocfg_set(key, value);
            if (err != ESP_ERR_NOT_SUPPORTED) {
                return err;
            }
            /* Parametry nawigacji same sie publikuja (config_nav). */
            err = hub_params_set(key, value);
            if (err == ESP_OK) {
                ESP_LOGI(TAG, "zapisano %s = %s", key, value);
            }
            return err;
        }
    }

    if (err == ESP_OK) {
        /* Haslo nie trafia do logu, reszta tak. */
        ESP_LOGI(TAG, "zapisano %s = %s", key,
                 strstr(key, "_pass") ? "***" : value);
        hub_config_publish();
    }
    return err;
}

void hub_config_publish(void)
{
    char ssid[33], uri[96], muser[33];
    int32_t dry = FLORA_SOIL_RAW_DRY, wet = FLORA_SOIL_RAW_WET;

    strncpy(ssid, FLORA_WIFI_SSID_DEFAULT, sizeof ssid - 1); ssid[sizeof ssid - 1] = 0;
    strncpy(uri, FLORA_MQTT_URI_DEFAULT, sizeof uri - 1);    uri[sizeof uri - 1] = 0;
    snprintf(muser, sizeof muser, "%s", flora_id()->serial);

    flora_store_t h;
    if (flora_store_open(FLORA_NVS_NS_NET, &h) == ESP_OK) {
        flora_store_get_str(h, FLORA_NVS_WIFI_SSID, ssid, sizeof ssid, FLORA_WIFI_SSID_DEFAULT);
        flora_store_get_str(h, FLORA_NVS_MQTT_URI, uri, sizeof uri, FLORA_MQTT_URI_DEFAULT);
        flora_store_get_str(h, FLORA_NVS_MQTT_USER, muser, sizeof muser, flora_id()->serial);
        flora_store_close(h);
    }
    float kp = FLORA_PID_KP_DEFAULT, ki = FLORA_PID_KI_DEFAULT, kd = FLORA_PID_KD_DEFAULT;
    float kff = FLORA_PID_KFF_DEFAULT, ks = FLORA_PID_KS_DEFAULT;
    float acc = FLORA_PID_ACC_DEFAULT, vmax = FLORA_PID_VMAX_DEFAULT;
    char mode[8] = "pwm";
    float ina_saved = FLORA_SHUNT_MILLIOHM;
    if (flora_store_open(FLORA_NVS_NS_CALIB, &h) == ESP_OK) {
        flora_store_get_i32(h, FLORA_NVS_SOIL_DRY, &dry, FLORA_SOIL_RAW_DRY);
        flora_store_get_i32(h, FLORA_NVS_SOIL_WET, &wet, FLORA_SOIL_RAW_WET);
        flora_store_get_float(h, FLORA_NVS_PID_KP,   &kp,   FLORA_PID_KP_DEFAULT);
        flora_store_get_float(h, FLORA_NVS_PID_KI,   &ki,   FLORA_PID_KI_DEFAULT);
        flora_store_get_float(h, FLORA_NVS_PID_KD,   &kd,   FLORA_PID_KD_DEFAULT);
        flora_store_get_float(h, FLORA_NVS_PID_KFF,  &kff,  FLORA_PID_KFF_DEFAULT);
        flora_store_get_float(h, FLORA_NVS_PID_KS,   &ks,   FLORA_PID_KS_DEFAULT);
        flora_store_get_float(h, FLORA_NVS_PID_ACC,  &acc,  FLORA_PID_ACC_DEFAULT);
        flora_store_get_float(h, FLORA_NVS_PID_VMAX, &vmax, FLORA_PID_VMAX_DEFAULT);
        flora_store_get_str(h, FLORA_NVS_DRIVE_MODE, mode, sizeof mode, "pwm");
        flora_store_get_float(h, FLORA_NVS_INA_SHUNT, &ina_saved, FLORA_SHUNT_MILLIOHM);
        flora_store_close(h);
    }

    /* SSID moze zawierac cudzyslow - zwykly %s zepsulby JSON. Zamieniamy
     * na apostrof: to tylko podglad, wartosc w NVS zostaje nietknieta. */
    for (char *c = ssid; *c; c++) {
        if (*c == '"' || *c == '\\') { *c = '\''; }
    }
    for (char *c = muser; *c; c++) {
        if (*c == '"' || *c == '\\') { *c = '\''; }
    }
    for (char *c = uri; *c; c++) {
        if (*c == '"' || *c == '\\') { *c = '\''; }
    }
    /* Retain: panel otwarty pozniej od razu widzi ustawienia. */
    /* Trzy tematy zamiast jednego: razem przekraczaly 256 B bufora
     * flora_mqtt przy dluzszym adresie brokera i JSON wychodzil uciety. */
    flora_mqtt_publish_fmt("config", 1, true,
                           "{\"wifi_ssid\":\"%s\",\"mqtt_uri\":\"%s\",\"mqtt_user\":\"%s\","
                           "\"soil_dry\":%ld,\"soil_wet\":%ld}",
                           ssid, uri, muser, (long)dry, (long)wet);
    flora_mqtt_publish_fmt("config_drive", 1, true,
                           "{\"drive_mode\":\"%s\",\"pid_kp\":%g,\"pid_ki\":%g,\"pid_kd\":%g,"
                           "\"pid_kff\":%g,\"pid_ks\":%g,\"pid_acc\":%g,\"pid_vmax\":%g}",
                           mode, kp, ki, kd, kff, ks, acc, vmax);
    /* ina_shunt: zapisany w NVS; ina_shunt_active: uzywany teraz (rozne
     * do restartu po cmd/ina_cal). */
    flora_mqtt_publish_fmt("config_cal", 1, true,
                           "{\"pump_ml_s\":%g,\"ina_shunt\":%g,\"ina_shunt_active\":%g}",
                           hub_sensorcal_pump_ml_s(),
                           ina_saved, hub_sensorcal_ina_shunt_active());
    hub_params_publish();
    hub_nav_tags_publish();
    hub_autocfg_publish();
}
