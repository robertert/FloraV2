#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"

#include "flora_link.h"
#include "flora_msgs.h"
#include "flora_net.h"
#include "hub_headwifi.h"
#include "hub_links.h"

static const char *TAG = "wifi_glowicy";

#define RETRY_US  (10 * 1000000LL)
#define TRIES_MAX 5      /* starsza glowica nie zna tej wiadomosci i nie potwierdzi */

void hub_headwifi_tick(void)
{
    static uint32_t done_id;     /* dla ktorej sieci juz zalatwione, 0 = zadnej */
    static int      tries;
    static int64_t  next_us;

    flora_link_handle_t link = hub_links_handle();
    if (!link || !flora_link_is_up(link)) {
        done_id = 0;             /* po powrocie moze to byc inna albo swieza glowica */
        tries   = 0;
        return;
    }
    flora_net_info_t n;
    flora_net_get_info(&n);
    int64_t now = esp_timer_get_time();
    if (!n.ready || (n.configured && !n.server) || n.id == done_id || now < next_us) {
        return;
    }
    next_us = now + RETRY_US;

    char ssid[33], pass[65];
    bool saved = flora_net_saved(ssid, pass);
    /* Bez WiFi: takze NVS ma byc pusty, inaczej to zmiana czekajaca na restart. */
    if (n.configured ? !saved : ssid[0] != 0) {
        return;
    }
    flora_wifi_msg_t m = { 0 };
    memcpy(m.ssid, ssid, strlen(ssid));
    memcpy(m.pass, pass, strlen(pass));
    if (flora_link_send_reliable(link, FLORA_MSG_WIFI, &m, sizeof m, 100) == ESP_OK) {
        ESP_LOGI(TAG, "glowica dostala siec \"%s\"%s", ssid, ssid[0] ? "" : " - ma zapomniec swoja");
    } else if (++tries < TRIES_MAX) {
        return;
    } else {
        ESP_LOGW(TAG, "glowica nie potwierdza sieci - pewnie ma starsze oprogramowanie");
    }
    done_id = n.id;
    tries   = 0;
}
