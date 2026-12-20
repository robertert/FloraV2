/**
 * @file hub_cams.c
 * @brief Wlaczanie kamer tylko na czas jazdy i ustalania pozycji (hub_cams.h).
 */
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"

#include "hub_cams.h"
#include "hub_links.h"
#include "hub_pilot.h"
#include "flora_msgs.h"

static const char *TAG = "kamery";

#define SEND_EVERY_US 1000000          /**< odswiezenie maski dla glowicy */
#define CMD_DEFAULT_S 600
#define CMD_MAX_S     7200

/* Czasy w ms od startu, 32 bity: zapis jednego slowa jest niepodzielny,
 * a hub_cams_note_motion wolaja rozne zadania (pilot, MQTT, naped). */
static volatile uint32_t s_motion_ms;
static volatile uint32_t s_manual_until_ms;
static volatile bool     s_manual;
static volatile uint32_t s_mask;

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

void hub_cams_note_motion(void)
{
    s_motion_ms = now_ms();
}

static bool pilot_busy(void)
{
    const flora_pilot_state_t st = hub_pilot_state(NULL);
    return st == FLORA_PILOT_TURN || st == FLORA_PILOT_DRIVE || st == FLORA_PILOT_FINAL;
}

void hub_cams_tick(bool still, int64_t now_us)
{
    static bool    sent_once;
    static int64_t sent_us;
    static uint32_t sent_mask;

    const uint32_t t = (uint32_t)(now_us / 1000);
    if (!still || pilot_busy()) {
        s_motion_ms = t;
    }
    const bool recent  = (uint32_t)(t - s_motion_ms) < HUB_CAMS_HOLD_S * 1000u;
    const bool manual  = s_manual && (int32_t)(s_manual_until_ms - t) > 0;
    if (s_manual && !manual) {
        s_manual = false;
        ESP_LOGI(TAG, "reczne wlaczenie minelo - tryb automatyczny");
    }
    const uint32_t mask = (recent || manual) ? (FLORA_CAMS_OBSTACLES | FLORA_CAMS_TAGS) : 0;

    if (sent_once && mask == sent_mask && now_us - sent_us < SEND_EVERY_US) {
        return;
    }
    if (!sent_once || mask != sent_mask) {
        ESP_LOGI(TAG, "%s", mask ? "kamery wlaczone" : "kamery uspione (brak ruchu)");
    }
    s_mask = mask;
    flora_link_handle_t h = hub_links_handle();
    if (!h) {
        return;
    }
    flora_cmd_t c = { .code = FLORA_CMD_SET_CAMERAS, .arg = mask };
    /* Bez potwierdzenia: odswiezenie co sekunde, a glowica i modul same
     * usypiaja kamery po FLORA_CAMS_TIMEOUT_MS ciszy. */
    flora_link_send(h, FLORA_MSG_CMD, &c, sizeof c);
    sent_once = true;
    sent_us   = now_us;
    sent_mask = mask;
}

uint32_t hub_cams_mask(void)
{
    return s_mask;
}

esp_err_t hub_cams_cmd(const char *arg)
{
    if (strcmp(arg, "auto") == 0 || strcmp(arg, "0") == 0 || strcmp(arg, "off") == 0) {
        s_manual = false;
        return ESP_OK;
    }
    long sec = CMD_DEFAULT_S;
    if (arg[0] != 0 && strcmp(arg, "on") != 0) {
        char *end;
        sec = strtol(arg, &end, 10);
        if (end == arg || *end != 0 || sec <= 0 || sec > CMD_MAX_S) {
            return ESP_ERR_INVALID_ARG;
        }
    }
    s_manual_until_ms = now_ms() + (uint32_t)sec * 1000u;
    s_manual = true;
    ESP_LOGI(TAG, "kamery wlaczone recznie na %ld s", sec);
    return ESP_OK;
}
