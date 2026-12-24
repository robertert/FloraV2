/**
 * @file hub_remote.c
 * @brief Komendy z brokera (cmd/...): naped, pompka, zasilanie masztu.
 *
 * DEAD-MAN NAPEDU: kierunek jazdy obowiazuje tylko DRIVE_HOLD_MS od
 * ostatniej komendy. Panel, dopoki kierunek jest wlaczony, powtarza ja
 * co kilkaset ms. Bez tego zerwanie WiFi w trakcie jazdy oznaczaloby
 * robota jadacego przed siebie az do utyku - a straznik utyku reaguje
 * dopiero na zablokowane kolo, nie na zjazd z trawnika.
 *
 * Pompka nie potrzebuje wlasnego dead-mana: flora_pump sam ucina dawke
 * po max_run_ms i pilnuje limitu dobowego oraz poziomu wody.
 */
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"

#include "hub_ble.h"
#include "hub_cams.h"
#include "hub_config.h"
#include "hub_diag.h"
#include "hub_drive.h"
#include "hub_sensorcal.h"
#include "hub_headcal.h"
#include "hub_autocfg.h"
#include "hub_mission.h"
#include "hub_pilot.h"
#include "hub_power.h"
#include "hub_water.h"
#include "hub_nav.h"
#include "hub_rec.h"
#include "hub_ota.h"
#include "hub_remote.h"
#include "hub_telemetry.h"
#include "flora_board.h"
#include "flora_id.h"
#include "flora_motors.h"
#include "flora_mqtt.h"
#include "flora_net.h"
#include "flora_pump.h"
#include "flora_pwrsw.h"

static const char *TAG = "zdalne";

#define DRIVE_HOLD_MS      1500
#define DRIVE_POWER_DEFAULT  30
#define DEADMAN_CHECK_MS    100

/* Zapis z zadania MQTT, odczyt z timera - pojedyncze slowa, bez blokady. */
static volatile int     s_drive_power = DRIVE_POWER_DEFAULT;
static volatile int64_t s_drive_last_us;
static volatile bool    s_driving;

static esp_timer_handle_t s_deadman;
static esp_timer_handle_t s_reboot;

static void ack(const char *cmd, esp_err_t err)
{
    char topic[48];
    snprintf(topic, sizeof topic, "ack/%s", cmd);
    flora_mqtt_publish_str(topic, err == ESP_OK ? "ok" : esp_err_to_name(err), 0, false);
}

static void deadman_check(void *arg)
{
    if (s_driving && esp_timer_get_time() - s_drive_last_us > DRIVE_HOLD_MS * 1000LL) {
        s_driving = false;
        hub_drive_stop();
        ESP_LOGW(TAG, "brak odswiezenia cmd/drive przez %d ms - stop", DRIVE_HOLD_MS);
    }
}

/** "<lewe> <prawe>", calkowite -100..100: procent biezacej mocy na kolo. */
static bool parse_wheels(const char *arg, float *l, float *r)
{
    char *end;
    long a = strtol(arg, &end, 10);
    if (end == arg || *end != ' ') {
        return false;
    }
    const char *second = end + 1;
    long b = strtol(second, &end, 10);
    if (end == second || *end || a < -100 || a > 100 || b < -100 || b > 100) {
        return false;
    }
    *l = (float)a / 100.0f;
    *r = (float)b / 100.0f;
    return true;
}

static esp_err_t cmd_drive(const char *arg)
{
    /* W trakcie aktualizacji (konczy sie restartem) nie ruszamy. Stop
     * przechodzi zawsze - zatrzymanie nigdy nie moze byc odrzucone. */
    if (hub_ota_in_progress() && strcmp(arg, "stop") != 0) {
        return ESP_ERR_INVALID_STATE;
    }
    /* Reczna komenda ma pierwszenstwo przed autonomia: pilot konczy zadanie,
     * misja ustepuje na minute. Bez wlaczonych modulow oba wywolania sa puste. */
    hub_pilot_cancel();
    hub_mission_note_manual();
    float p = (float)s_drive_power;
    float l, r;
    if      (strcmp(arg, "fwd")   == 0) { l =  p; r =  p; }
    else if (strcmp(arg, "back")  == 0) { l = -p; r = -p; }
    else if (strcmp(arg, "left")  == 0) { l = -p; r =  p; }
    else if (strcmp(arg, "right") == 0) { l =  p; r = -p; }
    else if (strcmp(arg, "stop")  == 0) {
        s_driving = false;
        return hub_drive_stop();
    } else if (parse_wheels(arg, &l, &r)) {   /* joystick i skos w apce */
        if (l == 0.0f && r == 0.0f) {
            s_driving = false;
            return hub_drive_stop();
        }
        l *= p;
        r *= p;
    } else {
        return ESP_ERR_INVALID_ARG;
    }

    /* Znacznik przed zadaniem mocy, zeby timer nie zatrzymal swiezej komendy. */
    s_drive_last_us = esp_timer_get_time();
    esp_err_t err;
    if (hub_drive_ready() && hub_drive_mode() == HUB_DRIVE_MODE_PID) {
        /* Suwak mocy w panelu zostaje 0..100, w trybie pid to procent pid_vmax. */
        float k = hub_drive_vmax() / 100.0f;
        err = hub_drive_set_speed(l * k, r * k);
    } else {
        err = hub_drive_set_power(l, r);
    }
    s_driving = (err == ESP_OK);
    return err;
}

static esp_err_t cmd_drive_power(const char *arg)
{
    char *end;
    long v = strtol(arg, &end, 10);
    if (end == arg || *end || v < 0 || v > 100) {
        return ESP_ERR_INVALID_ARG;
    }
    s_drive_power = (int)v;
    return ESP_OK;
}

static esp_err_t cmd_pump(const char *arg)
{
    if (strcmp(arg, "off") == 0) {
        return flora_pump_stop();
    }
    if (hub_ota_in_progress()) {
        return ESP_ERR_INVALID_STATE;
    }
    if (strcmp(arg, "on") == 0) {
        /* Dokladnie max_run_ms, nie "nieskonczonosc" do przyciecia: limit
         * dobowy flora_pump liczy zadany czas przed przycieciem, wiec za
         * duza wartosc zostalaby odrzucona jako przekroczenie limitu. */
        return flora_pump_run_ms(HUB_PUMP_MAX_RUN_MS);
    }
    char *end;
    if (strncmp(arg, "ml ", 3) == 0) {
        /* Dawka objetosciowa - wymaga kalibracji cmd/pump_cal. */
        float ml = strtof(arg + 3, &end);
        if (end == arg + 3 || *end || ml <= 0.0f) {
            return ESP_ERR_INVALID_ARG;
        }
        return flora_pump_dose_ml(ml);
    }
    unsigned long ms = strtoul(arg, &end, 10);
    if (end == arg || *end || ms == 0 || ms > HUB_PUMP_MAX_RUN_MS) {
        return ESP_ERR_INVALID_ARG;
    }
    return flora_pump_run_ms((uint32_t)ms);
}

static esp_err_t cmd_mast(const char *arg)
{
    flora_pwrsw_handle_t h = hub_telemetry_mast();
    if (!h) {
        return ESP_ERR_INVALID_STATE;
    }
    if (strcmp(arg, "on") == 0)  { return flora_pwrsw_on(h); }
    if (strcmp(arg, "off") == 0) { return flora_pwrsw_off(h); }
    return ESP_ERR_INVALID_ARG;
}

/** Test skoku do strojenia: "<mm_s> <ms>", np. "150 2000". */
static esp_err_t cmd_pid_step(const char *arg)
{
    if (hub_ota_in_progress()) {
        return ESP_ERR_INVALID_STATE;
    }
    char *end;
    float v = strtof(arg, &end);
    if (end == arg || *end != ' ') {
        return ESP_ERR_INVALID_ARG;
    }
    const char *p = end;
    unsigned long ms = strtoul(p, &end, 10);
    if (end == p || *end) {
        return ESP_ERR_INVALID_ARG;
    }
    /* Skok konczy sie sam, wiec dead-man nie dotyczy - ale zwykla jazda
     * z panelu, ktora trwala, przestaje byc pilnowana jako "jazda". */
    s_driving = false;
    return hub_drive_step(v, (uint32_t)ms);
}

/** "x_mm y_mm th_deg"; pusty payload = (0, 0, 0). */
static esp_err_t cmd_pose_reset(const char *arg)
{
    float x = 0.0f, y = 0.0f, th = 0.0f;
    if (arg[0]) {
        char *end;
        x = strtof(arg, &end);
        if (end == arg || *end != ' ') return ESP_ERR_INVALID_ARG;
        const char *p = end;
        y = strtof(p, &end);
        if (end == p || *end != ' ') return ESP_ERR_INVALID_ARG;
        p = end;
        th = strtof(p, &end);
        if (end == p || *end) return ESP_ERR_INVALID_ARG;
    }
    return hub_nav_reset_pose(x, y, th);
}

static void reboot_now(void *arg)
{
    esp_restart();
}

/** Restart z opoznieniem, zeby ack zdazyl wyjsc do brokera. */
static esp_err_t cmd_reboot(void)
{
    const esp_timer_create_args_t args = { .callback = reboot_now, .name = "reboot" };
    if (!s_reboot) {
        esp_err_t err = esp_timer_create(&args, &s_reboot);
        if (err != ESP_OK) {
            return err;
        }
    }
    hub_pilot_cancel();
    hub_drive_stop();
    flora_pump_stop();
    ESP_LOGW(TAG, "restart na zadanie z brokera");
    esp_timer_stop(s_reboot);   /* powtorzona komenda nie przesuwa restartu w nieskonczonosc */
    return esp_timer_start_once(s_reboot, 500 * 1000);
}

static void on_cmd(const char *topic, size_t topic_len,
                   const char *data, size_t data_len, void *ctx)
{
    /* Temat jest pelny, z prefiksem: <base>/cmd/<nazwa>. */
    const size_t prefix = strlen(flora_id()->base) + strlen("/cmd/");
    if (topic_len <= prefix || topic_len - prefix >= 32) {
        return;
    }
    char cmd[32];
    memcpy(cmd, topic + prefix, topic_len - prefix);
    cmd[topic_len - prefix] = 0;

    /* Dane nie sa zakonczone zerem; przycinamy tez biale znaki z konca,
     * bo mosquitto_pub -m z echo latwo dokleja znak nowej linii.
     * Bufor miesci najdluzsza wartosc ustawien (mqtt_uri, 95 znakow);
     * dluzsza zostanie przycieta i odrzucona przez walidacje. */
    char arg[100];
    size_t n = data_len < sizeof arg - 1 ? data_len : sizeof arg - 1;
    memcpy(arg, data, n);
    while (n > 0 && (arg[n - 1] == '\n' || arg[n - 1] == '\r' || arg[n - 1] == ' ')) {
        n--;
    }
    arg[n] = 0;

    hub_power_note_activity();

    esp_err_t err;
    if      (strcmp(cmd, "drive") == 0)       { err = cmd_drive(arg); }
    else if (strcmp(cmd, "goto") == 0)        { err = hub_pilot_cmd_goto(arg); }
    else if (strcmp(cmd, "scan") == 0)        { err = hub_pilot_scan(); }
    else if (strcmp(cmd, "cams") == 0)        { err = hub_cams_cmd(arg); }
    else if (strcmp(cmd, "turn") == 0)        { err = hub_pilot_cmd_turn(arg); }
    else if (strcmp(cmd, "area") == 0)        { err = hub_autocfg_area_cmd(arg); }
    else if (strcmp(cmd, "mission") == 0)     { err = hub_mission_cmd(arg); }
    else if (strcmp(cmd, "water") == 0)       { err = hub_water_cmd(arg); }
    else if (strcmp(cmd, "drive_power") == 0) { err = cmd_drive_power(arg); }
    else if (strcmp(cmd, "pump") == 0)        { err = cmd_pump(arg); }
    else if (strcmp(cmd, "mast") == 0)        { err = cmd_mast(arg); }
    else if (strcmp(cmd, "sonar") == 0)       { err = hub_telemetry_sonar_select(arg); }
    else if (strcmp(cmd, "log") == 0)         { err = hub_diag_set_level(arg); }
    else if (strcmp(cmd, "pid_step") == 0)    { err = cmd_pid_step(arg); }
    else if (strcmp(cmd, "pose_reset") == 0)  { err = cmd_pose_reset(arg); }
    else if (strcmp(cmd, "mag_cal") == 0)     { err = hub_ota_in_progress() ? ESP_ERR_INVALID_STATE
                                                                            : hub_headcal_mag(arg); }
    else if (strcmp(cmd, "head_gyro_cal") == 0) { err = hub_headcal_gyro(); }
    else if (strcmp(cmd, "track_cal") == 0)   { err = hub_ota_in_progress() ? ESP_ERR_INVALID_STATE
                                                                            : hub_headcal_track(arg); }
    else if (strcmp(cmd, "wheel_cal") == 0)   { err = hub_ota_in_progress() ? ESP_ERR_INVALID_STATE
                                                                            : hub_headcal_wheel(arg); }
    else if (strcmp(cmd, "tag") == 0)         { err = hub_nav_tag_cmd(arg); }
    else if (strcmp(cmd, "rec") == 0)         { err = hub_rec_cmd(arg); }
    else if (strcmp(cmd, "pump_cal") == 0)    { err = hub_sensorcal_pump(arg); }
    else if (strcmp(cmd, "ina_cal") == 0)     { err = hub_sensorcal_ina(arg); }
    else if (strcmp(cmd, "level_cal") == 0)   { err = hub_ota_in_progress() ? ESP_ERR_INVALID_STATE
                                                                            : hub_headcal_level(arg); }
    else if (strcmp(cmd, "stall_clear") == 0) { err = flora_motors_clear_stall(); }
    /* Skan wycisza lacze na chwile - w jezdzie recznej zadzialalby dead-man. */
    else if (strcmp(cmd, "wifi_scan") == 0)   { err = hub_ota_in_progress() || s_driving ? ESP_ERR_INVALID_STATE
                                                                                         : flora_net_scan(); }
    else if (strcmp(cmd, "ble") == 0)         { err = hub_ble_cmd(arg); }
    else if (strcmp(cmd, "reboot") == 0)      { err = cmd_reboot(); }
    else if (strcmp(cmd, "ota") == 0)         { err = hub_ota_start(arg); }
    else if (strncmp(cmd, "config/", 7) == 0) { err = hub_config_set(cmd + 7, arg); }
    else                                      { err = ESP_ERR_NOT_SUPPORTED; }

    /* Powtarzane co 300 ms cmd/drive nie zasmieca logu, a ustawienia
     * loguje hub_config bez hasla. */
    bool quiet = strcmp(cmd, "drive") == 0 || strncmp(cmd, "config/", 7) == 0;
    if (err != ESP_OK || !quiet) {
        ESP_LOGI(TAG, "%s = \"%s\" -> %s", cmd,
                 strstr(cmd, "_pass") ? "***" : arg, esp_err_to_name(err));
    }
    ack(cmd, err);
}

esp_err_t hub_remote_start(void)
{
    const esp_timer_create_args_t args = {
        .callback = deadman_check,
        .name     = "deadman",
    };
    esp_err_t err = esp_timer_create(&args, &s_deadman);
    if (err == ESP_OK) {
        err = esp_timer_start_periodic(s_deadman, DEADMAN_CHECK_MS * 1000);
    }
    if (err != ESP_OK) {
        /* Bez dead-mana nie przyjmujemy komend - naped bez niego jest
         * niebezpieczny, a reszta komend nie jest warta tego ryzyka. */
        ESP_LOGE(TAG, "timer dead-man: %s - sterowanie wylaczone", esp_err_to_name(err));
        return err;
    }
    return flora_mqtt_subscribe("cmd/#", 1, on_cmd, NULL);
}
