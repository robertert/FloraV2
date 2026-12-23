/**
 * @file cam_net.c
 * @brief WiFi modulu na zadanie - patrz cam_net.h.
 */
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_timer.h"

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
#define MAX_ON_S        3600
#define CONFIRM_ON_S    600      /* flora_ota potwierdza po 60 s, poddaje sie po 300 */
#define SILENCE_ON_US   (60 * 1000000LL)
#define PREVIEW_HOLD_US (5 * 1000000LL)
#define FRAME_BYTES     (320 * 240 * 2)

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static int64_t      s_until_us;            /* do kiedy WiFi ma dzialac; 0 = wcale */
static volatile bool s_on;                 /* WiFi podniesione; do restartu */
static volatile bool s_head_seen;          /* glowica odezwala sie od startu */

/* Wiadomosci od glowicy. Zapis do NVS robi zadanie sieci, nie odbiorcze. */
static flora_wifi_msg_t  s_wifi;
static flora_robot_msg_t s_robot;
static bool              s_have_wifi, s_have_robot;

bool cam_net_on(void) { return s_on; }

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

int cam_net_height_mm(void)
{
    int32_t mm = FLORA_CAM_HEIGHT_MM;
    flora_store_t h;
    if (flora_store_open(NVS_NS, &h) == ESP_OK) {
        flora_store_get_i32(h, NVS_HEIGHT, &mm, FLORA_CAM_HEIGHT_MM);
        flora_store_close(h);
    }
    return (int)mm;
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

static esp_err_t cmd_height(const char *arg)
{
    const int mm = atoi(arg);
    if (mm < 50 || mm > 3000) {
        return ESP_ERR_INVALID_ARG;
    }
    flora_store_t h;
    esp_err_t err = flora_store_open(NVS_NS, &h);
    if (err == ESP_OK) {
        err = flora_store_set_i32(h, NVS_HEIGHT, mm);
        flora_store_close(h);
    }
    return err;      /* detektor liczy tablice przy starcie - dziala po restarcie */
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
    else if (strcmp(cmd, "config/cam_h_mm") == 0) { err = cmd_height(arg); }
    else                                          { err = ESP_ERR_NOT_SUPPORTED; }
    ESP_LOGI(TAG, "%s = \"%s\" -> %s", cmd, arg, esp_err_to_name(err));
    ack(cmd, err);
}

/* ================= PODGLAD ================= */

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
    s_res = *res;
    s_frame_seq++;
    xSemaphoreGive(s_frame_lock);
}

/* Konwersja RGB565 (starszy bajt pierwszy) na canvasie, jak w podgladzie
 * glowicy (bringup_cam.c). Pod obrazem odleglosci z 16 wycinkow. */
static const char PAGE[] =
    "<!doctype html><meta charset=utf-8><meta name=viewport "
    "content='width=device-width,initial-scale=1'><title>Flora - kamera przeszkod</title>"
    "<style>body{margin:0;background:#111;color:#ddd;font:14px system-ui;text-align:center}"
    "canvas{width:640px;max-width:100%;image-rendering:pixelated}pre{white-space:pre-wrap}</style>"
    "<canvas id=c></canvas><pre id=s>budze kamere...</pre><script>"
    "const c=document.getElementById('c'),x=c.getContext('2d'),s=document.getElementById('s');"
    "async function tick(){try{const r=await fetch('/raw',{cache:'no-store'});"
    "if(!r.ok)throw await r.text();const w=320,h=240,b=new Uint8Array(await r.arrayBuffer());"
    "c.width=w;c.height=h;const im=x.createImageData(w,h),d=im.data;"
    "for(let i=0,j=0,k=0;i<w*h;i++,j+=2,k+=4){const p=b[j],q=b[j+1];"
    "d[k]=p&0xF8;d[k+1]=((p&7)<<5)|((q&0xE0)>>3);d[k+2]=(q&0x1F)<<3;d[k+3]=255;}"
    "x.putImageData(im,0,0);"
    "s.textContent=JSON.stringify(await(await fetch('/status')).json());"
    "}catch(e){s.textContent='blad: '+e;}setTimeout(tick,500);}tick();</script>";

static esp_err_t page_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, PAGE, sizeof PAGE - 1);
}

static esp_err_t raw_handler(httpd_req_t *req)
{
    const uint32_t seq = s_frame_seq;
    s_preview_us = esp_timer_get_time();
    /* Pobudka kamery trwa ok. 1 s, z proba drugiego zegara dluzej. */
    for (int i = 0; i < 100 && s_frame_seq == seq; i++) {
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    if (s_frame_seq == seq) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                                   cam_main_camera_ok() ? "brak klatki"
                                   : "kamera nie wstala - sprawdz tasme i head/camlog");
    }
    httpd_resp_set_type(req, "application/octet-stream");
    xSemaphoreTake(s_frame_lock, portMAX_DELAY);
    esp_err_t r = httpd_resp_send(req, (const char *)s_frame, FRAME_BYTES);
    xSemaphoreGive(s_frame_lock);
    s_preview_us = esp_timer_get_time();
    return r;
}

static esp_err_t status_handler(httpd_req_t *req)
{
    char b[320];
    xSemaphoreTake(s_frame_lock, portMAX_DELAY);
    const flora_ground_result_t res = s_res;
    xSemaphoreGive(s_frame_lock);
    int n = snprintf(b, sizeof b, "{\"camera_ok\":%s,\"height_mm\":%d,\"valid\":%u,"
                                  "\"lost_px_promile\":%u,\"cm\":[",
                     cam_main_camera_ok() ? "true" : "false", cam_net_height_mm(),
                     res.valid, res.lost_px_permille);
    for (int i = 0; i < FLORA_GROUND_SECTORS; i++) {
        n += snprintf(b + n, sizeof b - n, "%s%u", i ? "," : "", res.sectors[i]);
    }
    n += snprintf(b + n, sizeof b - n, "],\"pierscien\":[");
    for (int i = 0; i < FLORA_GROUND_SECTORS; i++) {
        n += snprintf(b + n, sizeof b - n, "%s%u", i ? "," : "", res.first_ring[i]);
    }
    snprintf(b + n, sizeof b - n, "]}");
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, b);
}

static void preview_start(void)
{
    s_frame_lock = xSemaphoreCreateMutex();
    uint8_t *buf = heap_caps_malloc(FRAME_BYTES, MALLOC_CAP_SPIRAM);
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.lru_purge_enable = true;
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
    take_messages();
    s_on = true;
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
    static const flora_diag_cfg_t diag = {
        .log_topic  = "head/camlog",
        .boot_topic = "head/camboot",
        .sys_topic  = "head/camsys",
    };
    if (flora_diag_init(&diag) != ESP_OK) {
        ESP_LOGW(TAG, "diagnostyka zdalna niedostepna - logi tylko przez USB");
    }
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
    flora_link_on(link, FLORA_MSG_WIFI, on_wifi, NULL);
    flora_link_on(link, FLORA_MSG_ROBOT, on_robot, NULL);
    if (xTaskCreate(net_task, "cam_net", 6144, NULL, 4, NULL) != pdPASS) {
        ESP_LOGE(TAG, "brak pamieci na zadanie sieci");
    }
}
