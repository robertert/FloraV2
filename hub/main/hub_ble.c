#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_app_desc.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_srp.h"
#include "esp_timer.h"
#include "protocomm.h"
#include "protocomm_ble.h"
#include "protocomm_security2.h"
#include "sdkconfig.h"

#include "flora_id.h"
#include "flora_net.h"
#include "hub_ble.h"
#include "hub_ota.h"
#include "hub_power.h"

#ifndef CONFIG_BT_NIMBLE_ENABLED
#error "Bluetooth wylaczony w hub/sdkconfig. Zmien nazwe tego pliku, powstanie nowy z sdkconfig.defaults."
#endif

static const char *TAG = "ble";

#define USERNAME        "flora"
#define POP_MIN         8
#define SALT_LEN        16
#define OFFLINE_US      (120 * 1000000LL)   /* tyle bez serwera, zanim sie wlaczy */
#define REQUEST_US      (600 * 1000000LL)   /* okno po cmd/ble on */
#define DONE_US         (60 * 1000000LL)    /* po powrocie serwera - klient ma odczytac wynik */
#define IDLE_US         (300 * 1000000LL)   /* podlaczony, ale milczacy klient */
#define AP_MAX          20
/* Atrybut BLE ma najwyzej 512 B, z czego 16 zabiera podpis AES-GCM. */
#define REPLY_MAX       480

typedef enum { ST_IDLE, ST_BUSY, ST_OK, ST_FAILED } state_t;
static const char *const JOIN_STR[] = { "idle", "busy", "ok", "failed" };
static const char *const SCAN_STR[] = { "busy", "busy", "ok", "err" };

/* Zlecenia ida z zadania NimBLE do naszego: skan i laczenie trwaja sekundy,
 * a w tym czasie Bluetooth musi odpowiadac. Zlecenie jest wazne, gdy stan
 * to ST_BUSY; do jego zakonczenia NimBLE nie rusza danych. */
static volatile state_t s_join, s_scan;
static char             s_ssid[33], s_pass[65];
static const char      *s_fail = "none";
static flora_wifi_ap_t  s_aps[AP_MAX];
static size_t           s_naps;

static volatile bool    s_running, s_client;
static volatile int64_t s_open_until_us, s_last_req_us;
static int64_t          s_offline_since_us;
static esp_timer_handle_t s_watch;

/* ---- punkty koncowe (zadanie NimBLE) ---- */

static esp_err_t reply(const char *text, uint8_t **out, ssize_t *outlen)
{
    *outlen = (ssize_t)strlen(text);
    *out = malloc(*outlen);
    if (!*out) {
        return ESP_ERR_NO_MEM;
    }
    memcpy(*out, text, *outlen);
    s_last_req_us = esp_timer_get_time();
    hub_power_note_activity();      /* robot nie zasypia w trakcie konfiguracji */
    return ESP_OK;
}

/** Tresc zapytania jako tekst; false, gdy sie nie miesci. */
static bool request(char *buf, size_t cap, const uint8_t *in, ssize_t len)
{
    if (len < 0 || (size_t)len >= cap || memchr(in, 0, len)) {
        return false;
    }
    memcpy(buf, in, len);
    buf[len] = 0;
    return true;
}

static esp_err_t on_info(uint32_t session, const uint8_t *in, ssize_t inlen,
                         uint8_t **out, ssize_t *outlen, void *ctx)
{
    flora_net_info_t n;
    flora_net_get_info(&n);
    char buf[REPLY_MAX];
    state_t join = s_join;
    snprintf(buf, sizeof buf,
             "{\"serial\":\"%s\",\"fw\":\"%s\",\"ssid\":\"%s\",\"wifi\":%s,\"server\":%s,"
             "\"join\":\"%s\",\"fail\":\"%s\"}",
             flora_id()->serial, esp_app_get_description()->version, n.ssid,
             n.wifi ? "true" : "false", n.server ? "true" : "false",
             JOIN_STR[join], join == ST_FAILED ? s_fail : "none");
    return reply(buf, out, outlen);
}

static esp_err_t on_scan(uint32_t session, const uint8_t *in, ssize_t inlen,
                         uint8_t **out, ssize_t *outlen, void *ctx)
{
    char arg[8] = "";
    request(arg, sizeof arg, in, inlen);
    if (strcmp(arg, "start") == 0 && s_scan != ST_BUSY && s_join != ST_BUSY) {
        s_scan = ST_BUSY;
    }
    char buf[REPLY_MAX];
    state_t st = s_scan;
    if (st != ST_OK) {
        snprintf(buf, sizeof buf, "{\"state\":\"%s\",\"next\":-1,\"aps\":[]}", SCAN_STR[st]);
        return reply(buf, out, outlen);
    }
    size_t next = 0;
    char aps[REPLY_MAX - 48];
    flora_net_aps_json(aps, sizeof aps, s_aps, s_naps, strtoul(arg, NULL, 10), &next);
    snprintf(buf, sizeof buf, "{\"state\":\"ok\",\"next\":%d,\"aps\":[%s]}",
             next < s_naps ? (int)next : -1, aps);
    return reply(buf, out, outlen);
}

static esp_err_t on_wifi(uint32_t session, const uint8_t *in, ssize_t inlen,
                         uint8_t **out, ssize_t *outlen, void *ctx)
{
    char arg[sizeof s_ssid + sizeof s_pass];
    char *pass = request(arg, sizeof arg, in, inlen) ? strchr(arg, '\n') : NULL;
    if (!pass) {
        return reply("{\"err\":\"arg\"}", out, outlen);
    }
    *pass++ = 0;
    size_t ns = strlen(arg), np = strlen(pass);
    if (ns < 1 || ns > 32 || np < 8 || np > 64 || strchr(pass, '\n')) {
        return reply("{\"err\":\"arg\"}", out, outlen);
    }
    if (s_join == ST_BUSY || s_scan == ST_BUSY || hub_ota_in_progress()) {
        return reply("{\"err\":\"busy\"}", out, outlen);
    }
    strcpy(s_ssid, arg);
    strcpy(s_pass, pass);
    s_join = ST_BUSY;
    return reply("{\"ok\":true}", out, outlen);
}

static esp_err_t on_login(uint32_t session, const uint8_t *in, ssize_t inlen,
                          uint8_t **out, ssize_t *outlen, void *ctx)
{
    char user[33], pass[65], buf[sizeof user + sizeof pass];
    flora_id_login(user, sizeof user, pass, sizeof pass);
    snprintf(buf, sizeof buf, "%s\n%s", user, pass);
    ESP_LOGW(TAG, "telefon pobral login do serwera");
    return reply(buf, out, outlen);
}

/* ---- uruchamianie i zatrzymywanie (wlasne zadanie) ---- */

static void on_transport(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    s_client = id == PROTOCOMM_TRANSPORT_BLE_CONNECTED;
    s_last_req_us = esp_timer_get_time();
    ESP_LOGI(TAG, "telefon %s", s_client ? "podlaczony" : "rozlaczony");
}

typedef struct {
    protocomm_t *pc;
    char *salt, *verifier;
    bool on;
} ble_t;

static void stop(ble_t *b)
{
    if (b->on) {
        protocomm_ble_stop(b->pc);
    }
    esp_event_handler_unregister(PROTOCOMM_TRANSPORT_BLE_EVENT, ESP_EVENT_ANY_ID, on_transport);
    if (b->pc) {
        protocomm_delete(b->pc);
    }
    free(b->salt);
    free(b->verifier);
    memset(b, 0, sizeof *b);
    s_client = false;
}

/** Sol bez zera na poczatku: czesc klientow liczy ja jak liczbe i gubi zera. */
static esp_err_t make_verifier(ble_t *b, protocomm_security2_params_t *sp)
{
    char pop[17];
    flora_id_pop(pop, sizeof pop);
    int vlen = 0;
    for (int i = 0; i < 5; i++) {
        esp_err_t err = esp_srp_gen_salt_verifier(USERNAME, strlen(USERNAME), pop, strlen(pop),
                                                  &b->salt, SALT_LEN, &b->verifier, &vlen);
        if (err != ESP_OK) {
            return err;
        }
        if (b->salt[0] != 0) {
            break;
        }
        free(b->salt);
        free(b->verifier);
        b->salt = b->verifier = NULL;
    }
    if (!b->salt) {
        return ESP_FAIL;
    }
    *sp = (protocomm_security2_params_t){
        .salt = b->salt, .salt_len = SALT_LEN, .verifier = b->verifier, .verifier_len = vlen,
    };
    return ESP_OK;
}

static esp_err_t start(ble_t *b)
{
    protocomm_security2_params_t sp;
    esp_err_t err = make_verifier(b, &sp);
    if (err != ESP_OK) {
        return err;
    }
    b->pc = protocomm_new();
    if (!b->pc) {
        return ESP_ERR_NO_MEM;
    }

    static protocomm_ble_name_uuid_t eps[] = {
        { "prov-session", 0xFF51 }, { "proto-ver", 0xFF53 },
        { "flora-info",   0xFF61 }, { "flora-scan", 0xFF62 }, { "flora-wifi", 0xFF63 },
        { "flora-login",  0xFF64 },
    };
    protocomm_ble_config_t cfg = {
        /* a3e1xxxx-6f1d-4c0b-9b57-0f1e2d3c4b5a, od konca */
        .service_uuid = { 0x5a, 0x4b, 0x3c, 0x2d, 0x1e, 0x0f, 0x57, 0x9b,
                          0x0b, 0x4c, 0x1d, 0x6f, 0x50, 0xff, 0xe1, 0xa3 },
        .nu_lookup = eps, .nu_lookup_count = sizeof eps / sizeof eps[0],
    };
    snprintf(cfg.device_name, sizeof cfg.device_name, "%s", flora_id()->serial);

    err = esp_event_handler_register(PROTOCOMM_TRANSPORT_BLE_EVENT, ESP_EVENT_ANY_ID, on_transport, NULL);
    if (err == ESP_OK) { err = protocomm_ble_start(b->pc, &cfg); }
    if (err != ESP_OK) {
        return err;
    }
    b->on = true;

    err = protocomm_set_security(b->pc, "prov-session", &protocomm_security2, &sp);
    int ver = 2;
    uint8_t patch = 0;
    if (err == ESP_OK) { err = protocomm_get_sec_version(b->pc, &ver, &patch); }
    /* Ksztalt narzuca biblioteka ESPProvision w telefonie. */
    char json[96];
    snprintf(json, sizeof json,
             "{\"prov\":{\"ver\":\"v1.1\",\"sec_ver\":%d,\"sec_patch_ver\":%u,\"cap\":[\"flora\"]}}", ver, patch);
    if (err == ESP_OK) { err = protocomm_set_version(b->pc, "proto-ver", json); }
    if (err == ESP_OK) { err = protocomm_add_endpoint(b->pc, "flora-info", on_info, NULL); }
    if (err == ESP_OK) { err = protocomm_add_endpoint(b->pc, "flora-scan", on_scan, NULL); }
    if (err == ESP_OK) { err = protocomm_add_endpoint(b->pc, "flora-wifi", on_wifi, NULL); }
    if (err == ESP_OK) { err = protocomm_add_endpoint(b->pc, "flora-login", on_login, NULL); }
    return err;
}

static void log_ram(const char *when)
{
    /* Wewnetrzna, nie cala: PSRAM jest duzo, a WiFi i TLS potrzebuja tej. */
    ESP_LOGW(TAG, "%s, wewnetrzny RAM: wolne %u B, najwiekszy blok %u B", when,
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
}

static void ble_task(void *arg)
{
    ble_t b = { 0 };
    log_ram("wlaczam");
    esp_err_t err = start(&b);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nie wystartowal: %s", esp_err_to_name(err));
    } else {
        log_ram("wlaczony");
    }

    int64_t online_since = 0;
    while (err == ESP_OK) {
        vTaskDelay(pdMS_TO_TICKS(200));
        if (s_scan == ST_BUSY) {
            s_scan = flora_net_scan_wait(s_aps, AP_MAX, &s_naps) == ESP_OK ? ST_OK : ST_FAILED;
        }
        if (s_join == ST_BUSY) {
            const char *fail;
            esp_err_t r = flora_net_join(s_ssid, s_pass, &fail);
            memset(s_pass, 0, sizeof s_pass);
            s_fail = strcmp(fail, "none") == 0 ? "wifi" : fail;
            s_join = r == ESP_OK ? ST_OK : ST_FAILED;
            s_last_req_us = esp_timer_get_time();
        }

        int64_t now = esp_timer_get_time();
        flora_net_info_t n;
        flora_net_get_info(&n);
        online_since = !n.server ? 0 : online_since ? online_since : now;
        bool wanted = now < s_open_until_us || !online_since;
        bool client = s_client && now - s_last_req_us < (online_since ? DONE_US : IDLE_US);
        if ((!wanted && !client) || hub_ota_in_progress()) {
            break;
        }
    }
    stop(&b);
    log_ram("wylaczony");
    s_scan = s_join = ST_IDLE;
    s_offline_since_us = 0;         /* nastepna proba najwczesniej za 2 min */
    s_open_until_us = 0;
    s_running = false;
    vTaskDelete(NULL);
}

/** Co sekunde: czy wlaczyc. Zadanie powstaje dopiero wtedy - 6 kB stosu
 *  nie lezy bezczynnie, gdy robot ma siec. */
static void watch(void *arg)
{
    int64_t now = esp_timer_get_time();
    flora_net_info_t n;
    flora_net_get_info(&n);
    if (n.server) {
        s_offline_since_us = 0;
    } else if (!s_offline_since_us) {
        s_offline_since_us = now;
    }
    if (s_running || !n.ready || hub_ota_in_progress()) {
        return;
    }
    bool offline = s_offline_since_us && (now - s_offline_since_us > OFFLINE_US ||
                                          (!n.configured && now < OFFLINE_US));
    if (!offline && now >= s_open_until_us) {
        return;
    }
    s_running = true;
    if (xTaskCreate(ble_task, "ble", 6144, NULL, 4, NULL) != pdPASS) {
        s_running = false;
        s_offline_since_us = 0;
        s_open_until_us = 0;
        ESP_LOGE(TAG, "brak pamieci na zadanie");
    }
}

static bool has_pop(void)
{
    char pop[17];
    flora_id_pop(pop, sizeof pop);
    return strlen(pop) >= POP_MIN;
}

bool hub_ble_active(void)
{
    return s_running;
}

esp_err_t hub_ble_cmd(const char *arg)
{
    if (strcmp(arg, "off") == 0) {
        s_open_until_us = 0;
        return ESP_OK;
    }
    if (strcmp(arg, "on") != 0) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!s_watch || !has_pop()) {
        return ESP_ERR_NOT_ALLOWED;     /* najpierw config/ble_pass i restart */
    }
    s_open_until_us = esp_timer_get_time() + REQUEST_US;
    return ESP_OK;
}

esp_err_t hub_ble_start(void)
{
    if (!has_pop()) {
        ESP_LOGW(TAG, "brak kodu parowania - konfiguracja przez Bluetooth wylaczona");
        return ESP_OK;
    }
    const esp_timer_create_args_t args = { .callback = watch, .name = "ble_watch" };
    esp_err_t err = esp_timer_create(&args, &s_watch);
    return err == ESP_OK ? esp_timer_start_periodic(s_watch, 1000 * 1000) : err;
}
