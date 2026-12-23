/**
 * @file head_camnet.c
 * @brief Patrz head_camnet.h.
 */
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_timer.h"

#include "head_camnet.h"
#include "head_links.h"
#include "flora_id.h"
#include "flora_msgs.h"
#include "flora_net.h"

static const char *TAG = "siec_kam";

#define TICK_MS     500
#define CHECK_TICKS 10          /* co 5 s: czy siec albo login sie zmienily */
#define TRIES_MAX   5           /* starszy modul nie zna tych wiadomosci */

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static int64_t s_until_us;      /* do kiedy modul ma miec WiFi */
static bool    s_req;           /* komenda czeka na wyslanie */

esp_err_t head_camnet_cmd(const char *arg)
{
    char *end;
    const long s = strtol(arg, &end, 10);
    if (end == arg || *end || (s != 0 && (s < 60 || s > 3600))) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!flora_link_is_up(head_link_up())) {
        return ESP_ERR_INVALID_STATE;
    }
    portENTER_CRITICAL(&s_lock);
    s_until_us = s ? esp_timer_get_time() + s * 1000000LL : 0;
    s_req      = true;
    portEXIT_CRITICAL(&s_lock);
    return ESP_OK;
}

/** Z potwierdzeniem. Pierwsza ramka tylko budzi modul z lekkiego snu i przepada. */
static esp_err_t send_awake(uint8_t type, const void *msg, uint8_t len)
{
    const flora_cmd_t nop = { .code = FLORA_CMD_NOP };
    flora_link_handle_t up = head_link_up();
    flora_link_send(up, FLORA_MSG_CMD, &nop, sizeof nop);
    vTaskDelay(pdMS_TO_TICKS(20));
    return flora_link_send_reliable(up, type, msg, len, 200);
}

/** Aktualna siec i login; false, gdy jeszcze nie ma czego wyslac. */
static bool current(flora_wifi_msg_t *w, flora_robot_msg_t *r)
{
    flora_net_info_t n;
    flora_net_get_info(&n);
    char ssid[33], pass[65], user[33], mpass[65];
    const bool saved = flora_net_saved(ssid, pass);
    if (!n.ready || (n.configured ? !saved : ssid[0] != 0)) {
        return false;
    }
    memset(w, 0, sizeof *w);
    memset(r, 0, sizeof *r);
    memcpy(w->ssid, ssid, strlen(ssid));
    memcpy(w->pass, pass, strlen(pass));

    flora_id_login(user, sizeof user, mpass, sizeof mpass);
    if (strcmp(user, flora_id()->serial) != 0) {
        static bool warned;
        if (!warned) {
            warned = true;
            ESP_LOGW(TAG, "login \"%s\" inny niz numer robota - modul kamery go nie dostanie", user);
        }
        return false;
    }
    memcpy(r->serial, user, strnlen(user, sizeof r->serial));
    memcpy(r->pass, mpass, strlen(mpass));
    return true;
}

static void task(void *arg)
{
    static flora_wifi_msg_t  sent_w, w;
    static flora_robot_msg_t sent_r, r;
    bool sent = false, was_up = false;
    int  tries = 0;
    for (uint32_t tick = 0;; tick++) {
        vTaskDelay(pdMS_TO_TICKS(TICK_MS));
        if (!flora_link_is_up(head_link_up())) {
            sent = was_up = false;       /* po powrocie moze to byc swiezy modul */
            tries = 0;
            continue;
        }
        if (!was_up) {
            was_up = true;
            tick   = 0;
            portENTER_CRITICAL(&s_lock);
            s_req |= s_until_us > esp_timer_get_time();   /* modul sie zrestartowal */
            portEXIT_CRITICAL(&s_lock);
        }
        if ((!sent || tick % CHECK_TICKS == 0) && tries < TRIES_MAX && current(&w, &r) &&
            (!sent || memcmp(&w, &sent_w, sizeof w) != 0 || memcmp(&r, &sent_r, sizeof r) != 0)) {
            sent = send_awake(FLORA_MSG_ROBOT, &r, sizeof r) == ESP_OK &&
                   send_awake(FLORA_MSG_WIFI, &w, sizeof w) == ESP_OK;
            if (sent) {
                sent_w = w;
                sent_r = r;
                tries  = 0;
                ESP_LOGI(TAG, "modul kamery dostal siec i login");
            } else if (++tries == TRIES_MAX) {
                ESP_LOGW(TAG, "modul kamery nie potwierdza sieci - pewnie starsze oprogramowanie");
            }
        }

        portENTER_CRITICAL(&s_lock);
        const bool    req  = s_req;
        const int64_t left = s_until_us - esp_timer_get_time();
        s_req = false;
        portEXIT_CRITICAL(&s_lock);
        if (req) {
            const flora_cmd_t c = {
                .code = FLORA_CMD_CAM_WIFI,
                .arg  = left > 0 ? (uint32_t)((left + 999999) / 1000000) : 0,
            };
            const esp_err_t err = send_awake(FLORA_MSG_CMD, &c, sizeof c);
            ESP_LOGW(TAG, "WiFi modulu kamery na %" PRIu32 " s: %s", c.arg, esp_err_to_name(err));
        }
    }
}

void head_camnet_start(void)
{
    if (head_link_up() && xTaskCreate(task, "head_camnet", 4096, NULL, 3, NULL) != pdPASS) {
        ESP_LOGE(TAG, "brak pamieci na zadanie");
    }
}
