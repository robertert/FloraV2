/**
 * @file cam_net.c
 * @brief WiFi modulu na zadanie - patrz cam_net.h.
 */
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"

#include "cam_net.h"
#include "flora_board.h"
#include "flora_cam_board.h"
#include "flora_diag.h"
#include "flora_id.h"
#include "flora_mqtt.h"
#include "flora_msgs.h"
#include "flora_net.h"
#include "flora_ota.h"
#include "flora_store.h"
#include "flora_wifi.h"

static const char *TAG = "siec_kam";

#define NVS_NS          "cam"
#define NVS_HEIGHT      "cam_h_mm"
#define NVS_FORWARD     "cam_fwd_deg"
#define MAX_ON_S        3600
#define CONFIRM_ON_S    600      /* flora_ota potwierdza po 60 s, poddaje sie po 300 */
#define SILENCE_ON_US   (60 * 1000000LL)
#define PREVIEW_HOLD_US (5 * 1000000LL)
#define FRAME_BYTES     (320 * 240 * 2)

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static int64_t      s_until_us;            /* do kiedy WiFi ma dzialac; 0 = wcale */
static flora_link_handle_t s_link;
static volatile bool s_on;                 /* siec ruszyla; wraca dopiero przez restart */
static volatile bool s_head_seen;          /* glowica odezwala sie od startu */

/* Wiadomosci od glowicy. Zapis do NVS robi zadanie sieci, nie odbiorcze. */
static flora_wifi_msg_t  s_wifi;
static flora_robot_msg_t s_robot;
static bool              s_have_wifi, s_have_robot;

void cam_net_head_seen(void) { s_head_seen = true; }

void cam_net_request(uint32_t seconds)
{
    if (seconds > MAX_ON_S) {
        seconds = MAX_ON_S;
    }
    portENTER_CRITICAL(&s_lock);
    s_until_us = seconds ? esp_timer_get_time() + seconds * 1000000LL : 0;
    portEXIT_CRITICAL(&s_lock);
}

static bool time_left(void)
{
    portENTER_CRITICAL(&s_lock);
    bool left = s_until_us > esp_timer_get_time();
    portEXIT_CRITICAL(&s_lock);
    return left;
}

bool cam_net_on(void) { return s_on || time_left(); }

static flora_ground_cfg_t s_ground = FLORA_GROUND_DEFAULT_CFG();

const flora_ground_cfg_t *cam_net_ground_cfg(void) { return &s_ground; }

static void load_ground_cfg(void)
{
    int32_t mm = FLORA_CAM_HEIGHT_MM, deg = FLORA_CAM_FORWARD_DEG;
    flora_store_t h;
    if (flora_store_open(NVS_NS, &h) == ESP_OK) {
        flora_store_get_i32(h, NVS_HEIGHT, &mm, FLORA_CAM_HEIGHT_MM);
        flora_store_get_i32(h, NVS_FORWARD, &deg, FLORA_CAM_FORWARD_DEG);
        flora_store_close(h);
    }
    s_ground.cam_height_mm = (float)mm;
    s_ground.forward_deg   = (float)deg;
    s_ground.mirror        = FLORA_CAM_MIRROR;
}

/* ================= OD GLOWICY ================= */

static void on_wifi(uint8_t type, const void *payload, uint8_t len, void *ctx)
{
    if (len != sizeof s_wifi) {
        return;
    }
    portENTER_CRITICAL(&s_lock);
    memcpy(&s_wifi, payload, sizeof s_wifi);
    s_have_wifi = true;
    portEXIT_CRITICAL(&s_lock);
}

static void on_robot(uint8_t type, const void *payload, uint8_t len, void *ctx)
{
    if (len != sizeof s_robot) {
        return;
    }
    portENTER_CRITICAL(&s_lock);
    memcpy(&s_robot, payload, sizeof s_robot);
    s_have_robot = true;
    portEXIT_CRITICAL(&s_lock);
}

/** Zapis sieci, tylko przy zmianie - glowica przysyla ja po kazdym starcie. */
static void save_wifi(const flora_wifi_msg_t *m)
{
    char ssid[33] = "", pass[65] = "", cur[65], cur_pass[65];
    memcpy(ssid, m->ssid, sizeof m->ssid);
    memcpy(pass, m->pass, sizeof m->pass);
    if (!ssid[0]) {
        if (flora_net_forget()) {
            ESP_LOGW(TAG, "robot nie ma WiFi - zapominam swoje");
        }
        return;
    }
    flora_store_t h;
    if (flora_store_open(FLORA_NVS_NS_NET, &h) != ESP_OK) {
        return;
    }
    flora_store_get_str(h, FLORA_NVS_WIFI_SSID, cur, sizeof cur, "");
    flora_store_get_str(h, FLORA_NVS_WIFI_PASS, cur_pass, sizeof cur_pass, "");
    if (strcmp(cur, ssid) != 0 || strcmp(cur_pass, pass) != 0) {
        flora_store_set_str(h, FLORA_NVS_WIFI_SSID, ssid);
        flora_store_set_str(h, FLORA_NVS_WIFI_PASS, pass);
        ESP_LOGI(TAG, "siec od glowicy: \"%s\"", ssid);
    }
    flora_store_close(h);
}

static void take_messages(void)
{
    flora_wifi_msg_t  w;
    flora_robot_msg_t r;
    portENTER_CRITICAL(&s_lock);
    bool have_w = s_have_wifi, have_r = s_have_robot;
    w = s_wifi;
    r = s_robot;
    s_have_wifi = s_have_robot = false;
    portEXIT_CRITICAL(&s_lock);
    if (have_w) {
        save_wifi(&w);
    }
    if (have_r) {
        char serial[21] = "", pass[65] = "";
        memcpy(serial, r.serial, sizeof r.serial);
        memcpy(pass, r.pass, sizeof r.pass);
        flora_id_adopt(serial, pass);
    }
}

/* ================= KOMENDY MQTT ================= */

static void ack(const char *cmd, esp_err_t err)
{
    char topic[48];
    snprintf(topic, sizeof topic, "camack/%s", cmd);
    flora_mqtt_publish_str(topic, err == ESP_OK ? "ok" : esp_err_to_name(err), 0, false);
}

static void reboot_now(void *arg) { esp_restart(); }

/** Restart z opoznieniem, zeby ack zdazyl wyjsc do brokera. */
static esp_err_t cmd_reboot(void)
{
    static esp_timer_handle_t t;
    const esp_timer_create_args_t args = { .callback = reboot_now, .name = "reboot" };
    if (!t) {
        esp_err_t err = esp_timer_create(&args, &t);
        if (err != ESP_OK) {
            return err;
        }
    }
    esp_timer_stop(t);
    return esp_timer_start_once(t, 500 * 1000);
}

/** Liczba do NVS; dziala po restarcie (detektor liczy tablice przy starcie). */
static esp_err_t cmd_number(const char *key, const char *arg, long min, long max)
{
    char *end;
    const long v = strtol(arg, &end, 10);
    if (end == arg || *end || v < min || v > max) {
        return ESP_ERR_INVALID_ARG;
    }
    flora_store_t h;
    esp_err_t err = flora_store_open(NVS_NS, &h);
    if (err == ESP_OK) {
        err = flora_store_set_i32(h, key, (int32_t)v);
        flora_store_close(h);
    }
    return err;
}

static void on_mqtt_cmd(const char *topic, size_t topic_len,
                        const char *data, size_t data_len, void *ctx)
{
    const size_t prefix = strlen(flora_id()->base) + strlen("/camcmd/");
    if (topic_len <= prefix || topic_len - prefix >= 32) {
        return;
    }
    char cmd[32], arg[64];
    memcpy(cmd, topic + prefix, topic_len - prefix);
    cmd[topic_len - prefix] = 0;
    size_t n = data_len < sizeof arg - 1 ? data_len : sizeof arg - 1;
    memcpy(arg, data, n);
    while (n > 0 && (arg[n - 1] == '\n' || arg[n - 1] == '\r' || arg[n - 1] == ' ')) {
        n--;
    }
    arg[n] = 0;

    esp_err_t err = ESP_OK;
    if      (strcmp(cmd, "log") == 0)             { err = flora_diag_set_level(arg); }
    else if (strcmp(cmd, "reboot") == 0)          { err = cmd_reboot(); }
    else if (strcmp(cmd, "ota") == 0)             { err = flora_ota_start(arg); }
    else if (strcmp(cmd, "wifi") == 0)            { cam_net_request((uint32_t)strtoul(arg, NULL, 10)); }
    else if (strcmp(cmd, "config/cam_h_mm") == 0) { err = cmd_number(NVS_HEIGHT, arg, 50, 3000); }
    else if (strcmp(cmd, "config/cam_fwd_deg") == 0) { err = cmd_number(NVS_FORWARD, arg, 0, 359); }
    else                                          { err = ESP_ERR_NOT_SUPPORTED; }
    ESP_LOGI(TAG, "%s = \"%s\" -> %s", cmd, arg, esp_err_to_name(err));
    ack(cmd, err);
}

/* ================= LOGI NA STRONIE ================= */

/* Ostatnie linie logu od startu, takze sprzed wlaczenia WiFi. Wlasny bufor
 * obok flora_diag: tamten wysyla na MQTT i zwalnia linie po wyslaniu. */
#define LOG_LINES 256
#define LOG_LINE  200

typedef struct {
    volatile uint32_t no;          /**< numer linii + 1; 0 = w trakcie zapisu */
    char              text[LOG_LINE];
} log_slot_t;

static log_slot_t       *s_log;    /* PSRAM */
static volatile uint32_t s_log_n;  /* numer nastepnej linii */
static vprintf_like_t    s_log_prev;

static int log_hook(const char *fmt, va_list args)
{
    if (!xPortInIsrContext()) {
        portENTER_CRITICAL(&s_lock);
        const uint32_t n = s_log_n++;
        portEXIT_CRITICAL(&s_lock);
        log_slot_t *l = &s_log[n % LOG_LINES];
        l->no = 0;
        va_list copy;
        va_copy(copy, args);
        vsnprintf(l->text, sizeof l->text, fmt, copy);
        va_end(copy);
        l->no = n + 1;
    }
    return s_log_prev(fmt, args);
}

static void log_start(void)
{
    s_log = heap_caps_calloc(LOG_LINES, sizeof *s_log, MALLOC_CAP_SPIRAM);
    if (s_log) {
        s_log_prev = esp_log_set_vprintf(log_hook);
    }
}

/* ================= PODGLAD ================= */

/** Za obrazem ida w tej samej odpowiedzi wyniki TEJ klatki, zeby nakladka
 *  na stronie nie pochodzila z innej: cm, pierscienie, decyzje komorek. */
#define EXTRA_BYTES (2 * FLORA_GROUND_SECTORS + FLORA_GROUND_SECTORS * FLORA_GROUND_MAX_RINGS)

static SemaphoreHandle_t     s_frame_lock;
static uint8_t              *s_frame;          /* kopia w PSRAM */
static flora_ground_result_t s_res;
static volatile uint32_t     s_frame_seq;
static volatile int64_t      s_preview_us;     /* ostatnie zadanie obrazu, 0 = nikt */

bool cam_net_preview_wanted(void)
{
    const int64_t t = s_preview_us;
    return t && !flora_ota_in_progress() && esp_timer_get_time() - t < PREVIEW_HOLD_US;
}

void cam_net_preview_put(const uint8_t *rgb565, uint32_t len, const flora_ground_result_t *res)
{
    if (!s_frame || len != FRAME_BYTES || !cam_net_preview_wanted() ||
        xSemaphoreTake(s_frame_lock, 0) != pdTRUE) {
        return;      /* poprzednia klatka wciaz wychodzi przez WiFi */
    }
    memcpy(s_frame, rgb565, len);
    uint8_t *x = s_frame + FRAME_BYTES;
    memcpy(x, res->sectors, FLORA_GROUND_SECTORS);
    memcpy(x + FLORA_GROUND_SECTORS, res->first_ring, FLORA_GROUND_SECTORS);
    memcpy(x + 2 * FLORA_GROUND_SECTORS, res->cell_verdict, sizeof res->cell_verdict);
    s_res = *res;
    s_frame_seq++;
    xSemaphoreGive(s_frame_lock);
}

extern const char page_start[] asm("_binary_debug_html_start");
extern const char page_end[]   asm("_binary_debug_html_end");

static esp_err_t page_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, page_start, page_end - page_start - 1);   /* bez zera */
}

/** Liczba z adresu (?nazwa=123); 0, gdy jej nie ma. */
static uint32_t query_u32(httpd_req_t *req, const char *key)
{
    char q[48], v[12];
    if (httpd_req_get_url_query_str(req, q, sizeof q) != ESP_OK ||
        httpd_query_key_value(q, key, v, sizeof v) != ESP_OK) {
        return 0;
    }
    return (uint32_t)strtoul(v, NULL, 10);
}

/** Klatka nowsza niz ?seq=, inaczej od razu 204. Nie czeka na kamere: serwer
 *  ma jedno zadanie i na ten czas stanelyby tez stan i logi. */
static esp_err_t raw_handler(httpd_req_t *req)
{
    s_preview_us = esp_timer_get_time();
    xSemaphoreTake(s_frame_lock, portMAX_DELAY);
    const uint32_t seq = s_frame_seq;
    esp_err_t r;
    if (seq == 0 || seq == query_u32(req, "seq")) {
        httpd_resp_set_status(req, "204 No Content");
        r = httpd_resp_send(req, NULL, 0);
    } else {
        char no[12];
        snprintf(no, sizeof no, "%" PRIu32, seq);
        httpd_resp_set_hdr(req, "X-Seq", no);
        httpd_resp_set_type(req, "application/octet-stream");
        r = httpd_resp_send(req, (const char *)s_frame, FRAME_BYTES + EXTRA_BYTES);
    }
    xSemaphoreGive(s_frame_lock);
    s_preview_us = esp_timer_get_time();
    return r;
}

static esp_err_t status_handler(httpd_req_t *req)
{
    xSemaphoreTake(s_frame_lock, portMAX_DELAY);
    const uint8_t  valid = s_res.valid;
    const uint16_t lost = s_res.lost_px_permille, unusable = s_res.unusable_cells;
    xSemaphoreGive(s_frame_lock);

    cam_main_stats_t m;
    cam_main_stats(&m);
    flora_link_stats_t l = { 0 };
    flora_link_get_stats(s_link, &l);
    wifi_ap_record_t ap = { 0 };
    esp_wifi_sta_get_ap_info(&ap);
    portENTER_CRITICAL(&s_lock);
    const int64_t left = s_until_us - esp_timer_get_time();
    portEXIT_CRITICAL(&s_lock);
    const flora_ground_cfg_t g = s_ground;

    char b[1024];
    snprintf(b, sizeof b,
             "{\"fw\":\"%s\",\"reset\":%d,\"up_ms\":%" PRIu32 ",\"wifi_left_s\":%d,\"rssi\":%d,"
             "\"mqtt\":%s,\"heap_kb\":%u,\"heap_min_kb\":%u,\"psram_kb\":%u,"
             "\"camera_ok\":%s,\"active\":%s,\"wanted\":%s,\"frames\":%" PRIu32 ",\"errors\":%" PRIu32 ","
             "\"grab_ms\":%" PRIu32 ",\"proc_ms\":%" PRIu32 ",\"height_mm\":%d,"
             "\"valid\":%u,\"lost\":%u,\"unusable\":%u,"
             "\"rx_ok\":%" PRIu32 ",\"rx_err\":%" PRIu32 ",\"tx\":%" PRIu32 ","
             "\"geo\":{\"rings\":%u,\"r_in\":%.1f,\"r_out\":%.1f,\"fan\":%.1f,\"forward\":%.1f,\"mirror\":%s}}",
             esp_app_get_description()->version, (int)esp_reset_reason(),
             (uint32_t)(esp_timer_get_time() / 1000), left > 0 ? (int)(left / 1000000) : 0, ap.rssi,
             flora_mqtt_is_connected() ? "true" : "false",
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
             (unsigned)(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) / 1024),
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024),
             m.camera_ok ? "true" : "false", m.active ? "true" : "false",
             cam_main_cams_wanted() ? "true" : "false", m.frames, m.errors, m.grab_ms, m.proc_ms,
             (int)g.cam_height_mm, valid, lost, unusable, l.frames_ok,
             l.err_crc + l.err_type + l.err_length + l.err_flags + l.err_version, l.frames_sent,
             g.rings, g.r_in_px, g.r_out_px, g.fan_deg, g.forward_deg,
             g.mirror ? "true" : "false");
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, b);
}

/** Linie logu od numeru ?from=; numer nastepnej w naglowku X-Next. */
static esp_err_t log_handler(httpd_req_t *req)
{
    const uint32_t end = s_log_n;
    uint32_t n = query_u32(req, "from");
    if (n > end) {
        n = 0;                              /* strona sprzed restartu modulu */
    }
    if (end - n > LOG_LINES) {
        n = end - LOG_LINES;
    }
    char no[12];
    snprintf(no, sizeof no, "%" PRIu32, end);
    httpd_resp_set_hdr(req, "X-Next", no);
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    for (; s_log && n < end; n++) {
        const log_slot_t *l = &s_log[n % LOG_LINES];
        char line[LOG_LINE + 1];
        memcpy(line, l->text, LOG_LINE);
        line[LOG_LINE - 1] = 0;
        size_t len = strlen(line);
        if (l->no != n + 1 || len == 0) {
            continue;                       /* wlasnie nadpisywana */
        }
        if (line[len - 1] != '\n') {
            line[len++] = '\n';
        }
        if (httpd_resp_send_chunk(req, line, len) != ESP_OK) {
            return ESP_FAIL;
        }
    }
    return httpd_resp_send_chunk(req, NULL, 0);
}

static void preview_start(void)
{
    s_frame_lock = xSemaphoreCreateMutex();
    uint8_t *buf = heap_caps_malloc(FRAME_BYTES + EXTRA_BYTES, MALLOC_CAP_SPIRAM);
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.lru_purge_enable = true;
    cfg.stack_size = 6144;
    httpd_handle_t srv;
    if (!s_frame_lock || !buf || httpd_start(&srv, &cfg) != ESP_OK) {
        ESP_LOGW(TAG, "podglad niedostepny");
        free(buf);
        return;
    }
    s_frame = buf;
    const httpd_uri_t uris[] = {
        { .uri = "/",       .method = HTTP_GET, .handler = page_handler },
        { .uri = "/raw",    .method = HTTP_GET, .handler = raw_handler },
        { .uri = "/status", .method = HTTP_GET, .handler = status_handler },
        { .uri = "/log",    .method = HTTP_GET, .handler = log_handler },
    };
    for (size_t i = 0; i < sizeof uris / sizeof uris[0]; i++) {
        httpd_register_uri_handler(srv, &uris[i]);
    }
}

/* ================= ZADANIE ================= */

static void on_mqtt(bool connected)
{
    if (!connected) {
        return;
    }
    flora_diag_publish_boot();
    flora_wifi_info_t info;
    flora_wifi_get_info(&info);
    /* W: takie linie ida na MQTT zawsze, a adres jest tu po to, by go kliknac. */
    ESP_LOGW(TAG, "podglad kamery: http://" IPSTR "/", IP2STR(&info.ip));
}

static bool ota_pending(void)
{
    esp_ota_img_states_t st;
    return esp_ota_get_state_partition(esp_ota_get_running_partition(), &st) == ESP_OK &&
           st == ESP_OTA_IMG_PENDING_VERIFY;
}

static void net_task(void *arg)
{
    if (ota_pending()) {
        cam_net_request(CONFIRM_ON_S);
    }
    while (!time_left()) {
        take_messages();
        if (!s_head_seen && esp_timer_get_time() > SILENCE_ON_US) {
            ESP_LOGW(TAG, "glowica milczy od startu - wlaczam WiFi");
            cam_net_request(MAX_ON_S);
        }
        vTaskDelay(pdMS_TO_TICKS(200));
    }
    s_on = true;
    take_messages();
    ESP_LOGI(TAG, "WiFi wlaczone na zadanie");
    static const flora_net_cfg_t cfg = {
        .client_id    = "flora-cam",
        .status_topic = "camstatus",
        .net_topic    = "camnet",
        .on_mqtt      = on_mqtt,
    };
    esp_err_t r = flora_net_connect(&cfg);
    if (r != ESP_OK) {
        ESP_LOGW(TAG, "siec nie wstala (%s) - ponawia w tle", esp_err_to_name(r));
    }
    if (flora_mqtt_subscribe("camcmd/#", 1, on_mqtt_cmd, NULL) != ESP_OK) {
        ESP_LOGE(TAG, "komendy zdalne niedostepne");
    }
    preview_start();

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(500));
        take_messages();
        if (!time_left() && !flora_ota_in_progress() && !cam_main_cams_wanted()) {
            /* Restart zamiast zwijania stosu: oddaje cala pamiec i wraca
             * zwykla droga startu. */
            ESP_LOGW(TAG, "koniec czasu WiFi - restart bez sieci");
            vTaskDelay(pdMS_TO_TICKS(500));
            esp_restart();
        }
    }
}

static bool may_update(void) { return !cam_main_cams_wanted(); }

void cam_net_early(void)
{
    ESP_ERROR_CHECK(flora_store_init());
    flora_id_init();
    load_ground_cfg();
    static const flora_diag_cfg_t diag = {
        .log_topic  = "head/camlog",
        .boot_topic = "head/camboot",
        .sys_topic  = "head/camsys",
    };
    if (flora_diag_init(&diag) != ESP_OK) {
        ESP_LOGW(TAG, "diagnostyka zdalna niedostepna - logi tylko przez USB");
    }
    log_start();      /* po flora_diag: nasz hak wola jego */
    static const flora_ota_cfg_t ota = {
        .version_prefix = "cam-v",
        .dir            = "cam",
        .topic          = "head/camota",
        .may_start      = may_update,
    };
    flora_ota_init(&ota);
}

void cam_net_start(flora_link_handle_t link)
{
    s_link = link;
    flora_link_on(link, FLORA_MSG_WIFI, on_wifi, NULL);
    flora_link_on(link, FLORA_MSG_ROBOT, on_robot, NULL);
    if (xTaskCreate(net_task, "cam_net", 6144, NULL, 4, NULL) != pdPASS) {
        ESP_LOGE(TAG, "brak pamieci na zadanie sieci");
    }
}
