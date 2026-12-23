/**
 * @file head_net.c
 * @brief Siec glowicy - patrz head_net.h.
 *
 * Tematy (baza flora/<numer seryjny>, ten sam login co bryla, inny client_id):
 *   headstatus     "online"/"offline", retain + testament
 *   head/log       logi W i E (i wiecej na zadanie), JSON jak tele/log bryly
 *   head/boot      wersja, powod restartu, licznik startow (retain)
 *   head/boot_prev slad poprzedniego uruchomienia z RTC (retain, flora_diag.h)
 *   head/sys       pamiec co 10 s: sterta wewnetrzna, minimum, najwiekszy blok
 *   head/ota       stan aktualizacji
 *   headcmd/<x>    komendy, odpowiedz w headack/<x> (head_remote.c)
 *
 * Tematy head/... trafiaja do Influxa bez zmian w Telegrafie (subskrybuje flora/+/head/#),
 * z tagiem source=head. Status i komendy sa poza head/, bo to nie JSON.
 */
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_system.h"

#include "head_net.h"
#include "head_remote.h"
#include "flora_diag.h"
#include "flora_head_board.h"
#include "flora_net.h"
#include "flora_ota.h"

static const char *TAG = "siec";

void head_net_early(void)
{
    static const flora_diag_cfg_t diag = {
        .log_topic  = "head/log",
        .boot_topic = "head/boot",
        .sys_topic  = "head/sys",
    };
    if (flora_diag_init(&diag) != ESP_OK) {
        ESP_LOGW(TAG, "diagnostyka zdalna niedostepna - logi tylko przez USB");
    }

    /* Glowica nie ma napedu ani pompki, wiec aktualizacji nic nie blokuje. */
    static const flora_ota_cfg_t ota = {
        .version_prefix = "head-v",
        .dir            = "head",
        .topic          = "head/ota",
    };
    flora_ota_init(&ota);
}

static void on_mqtt(bool connected)
{
    if (connected) {
        flora_diag_publish_boot();
    }
}

static void net_task(void *arg)
{
    /* Jak w bryle: najpierw lancuch prob polaczenia, potem subskrypcja
     * komend. Komponent MQTT odtwarza ja sam po kazdym ponownym polaczeniu,
     * wiec dziala takze wtedy, gdy broker pojawi sie dopiero pozniej. */
    static const flora_net_cfg_t cfg = {
        .client_id    = "flora-head",
        .status_topic = "headstatus",
        .net_topic    = "headnet",
        .on_mqtt      = on_mqtt,
    };
    esp_err_t r = flora_net_connect(&cfg);
    if (r != ESP_OK) {
        ESP_LOGW(TAG, "siec glowicy nie wstala (%s) - ponawia w tle", esp_err_to_name(r));
    }
    if (head_remote_start() != ESP_OK) {
        ESP_LOGE(TAG, "komendy zdalne glowicy niedostepne");
    }
    vTaskDelete(NULL);
}

/* ---- siec od bryly ---- */

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static flora_wifi_msg_t s_new;       /* ostatnia siec od bryly */
static uint32_t s_new_seq;
static bool     s_applying;          /* zadanie juz dziala */
static bool     s_started;

static void apply_task(void *arg)
{
    static flora_wifi_msg_t failed;  /* zadanie jest najwyzej jedno, wiec static wystarcza */
    for (;;) {
        flora_net_info_t n;
        flora_net_get_info(&n);
        if (!n.ready || flora_ota_in_progress()) {
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }
        portENTER_CRITICAL(&s_lock);
        flora_wifi_msg_t m = s_new;
        uint32_t seq = s_new_seq;
        portEXIT_CRITICAL(&s_lock);

        char ssid[33] = "", pass[65] = "", cur_ssid[33], cur_pass[65];
        memcpy(ssid, m.ssid, sizeof m.ssid);
        memcpy(pass, m.pass, sizeof m.pass);
        bool same = flora_net_saved(cur_ssid, cur_pass) &&
                    strcmp(ssid, cur_ssid) == 0 && strcmp(pass, cur_pass) == 0;
        if (!ssid[0] && flora_net_forget()) {
            ESP_LOGW(TAG, "bryla nie ma WiFi - zapominam swoje i restart");
            vTaskDelay(pdMS_TO_TICKS(500));
            esp_restart();
        }
        if (ssid[0] && !same && memcmp(&m, &failed, sizeof m) != 0) {
            ESP_LOGW(TAG, "bryla podala siec \"%s\" - przechodze", ssid);
            const char *fail;
            esp_err_t err = flora_net_join(ssid, pass, &fail);
            if (err != ESP_OK) {
                ESP_LOGW(TAG, "nie udalo sie (%s) - zostaje w poprzedniej", fail);
                failed = m;
            }
        }

        portENTER_CRITICAL(&s_lock);
        bool end = seq == s_new_seq;
        if (end) {
            s_applying = false;
        }
        portEXIT_CRITICAL(&s_lock);
        if (end) {
            vTaskDelete(NULL);
        }
    }
}

void head_net_apply(const flora_wifi_msg_t *m)
{
    if (!s_started) {
        return;
    }
    portENTER_CRITICAL(&s_lock);
    s_new = *m;
    s_new_seq++;
    bool start = !s_applying;
    s_applying = true;
    portEXIT_CRITICAL(&s_lock);
    if (start && xTaskCreate(apply_task, "head_wifi", 4096, NULL, 4, NULL) != pdPASS) {
        s_applying = false;
        ESP_LOGE(TAG, "brak pamieci na zmiane sieci");
    }
}

esp_err_t head_net_start(void)
{
    if (!FLORA_HEAD_NET_DEFAULT) {
        ESP_LOGI(TAG, "siec glowicy wylaczona (FLORA_HEAD_NET_DEFAULT = 0)");
        return ESP_OK;
    }
    s_started = true;
    /* Stos jak w bryle: esp_wifi_init i start klienta MQTT z TLS. */
    return xTaskCreate(net_task, "head_net", 6144, NULL, 4, NULL) == pdPASS
           ? ESP_OK : ESP_ERR_NO_MEM;
}
