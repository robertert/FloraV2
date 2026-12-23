#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/rmt_encoder.h"
#include "driver/rmt_tx.h"
#include "driver/rtc_io.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "esp_timer.h"

#include "flora_board.h"
#include "flora_pump.h"
#include "flora_store.h"
#include "hub_ble.h"
#include "hub_button.h"
#include "hub_drive.h"
#include "hub_ota.h"
#include "hub_pilot.h"
#include "hub_power.h"

static const char *TAG = "przycisk";

#define POLL_MS    50
#define CONFIG_MS  3000
#define RESET_MS   10000
#define STUCK_MS   30000

/* ---- dioda WS2812 ---- */

/* Zaleznie od wersji plytki dioda jest na GPIO48 albo 38; oba piny sa dla
 * niej zarezerwowane, wiec sterujemy oboma. */
static const gpio_num_t LED_PINS[] = { GPIO_NUM_48, GPIO_NUM_38 };
#define LED_N (sizeof LED_PINS / sizeof LED_PINS[0])

static rmt_channel_handle_t s_led[LED_N];
static rmt_encoder_handle_t s_enc[LED_N];

enum { OFF = 0x000000, BLUE = 0x000028, RED = 0x280000 };

static void led_init(void)
{
    for (size_t i = 0; i < LED_N; i++) {
        const rmt_tx_channel_config_t ch = {
            .gpio_num = LED_PINS[i], .clk_src = RMT_CLK_SRC_DEFAULT,
            .resolution_hz = 10000000, .mem_block_symbols = 48, .trans_queue_depth = 2,
        };
        /* 0,1 us na takt: 0 = 0,3/0,9 us, 1 = 0,9/0,3 us */
        const rmt_bytes_encoder_config_t enc = {
            .bit0 = { .level0 = 1, .duration0 = 3, .level1 = 0, .duration1 = 9 },
            .bit1 = { .level0 = 1, .duration0 = 9, .level1 = 0, .duration1 = 3 },
            .flags.msb_first = 1,
        };
        if (rmt_new_tx_channel(&ch, &s_led[i]) != ESP_OK ||
            rmt_new_bytes_encoder(&enc, &s_enc[i]) != ESP_OK || rmt_enable(s_led[i]) != ESP_OK) {
            ESP_LOGW(TAG, "dioda na GPIO%d niedostepna", LED_PINS[i]);
            s_led[i] = NULL;
        }
    }
}

static void led(uint32_t rgb)
{
    static uint32_t shown = 0xFFFFFFFF;   /* pierwsze wywolanie zawsze wysyla */
    static uint8_t  grb[3];               /* RMT czyta po powrocie z funkcji */
    if (rgb == shown) {
        return;
    }
    shown  = rgb;
    grb[0] = (uint8_t)(rgb >> 8);
    grb[1] = (uint8_t)(rgb >> 16);
    grb[2] = (uint8_t)rgb;
    for (size_t i = 0; i < LED_N; i++) {
        if (s_led[i]) {
            const rmt_transmit_config_t cfg = { 0 };
            rmt_transmit(s_led[i], s_enc[i], grb, sizeof grb, &cfg);
        }
    }
}

/* ---- reset ---- */

static void erase_keys(const char *ns, const char *const *keys, size_t n)
{
    flora_store_t h;
    if (flora_store_open(ns, &h) != ESP_OK) {
        return;
    }
    for (size_t i = 0; i < n; i++) {
        flora_store_erase_key(h, keys[i]);   /* brak klucza nie szkodzi */
    }
    flora_store_close(h);
}

/** Bufor telemetrii: tylko zapisane sektory, bo kasowanie calosci trwa. */
static void erase_spool(void)
{
    const esp_partition_t *p = esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
                                                        ESP_PARTITION_SUBTYPE_ANY, "spool");
    const size_t sector = 4096;
    uint32_t *buf = p ? malloc(sector) : NULL;
    if (!buf) {
        return;
    }
    for (size_t off = 0; off + sector <= p->size; off += sector) {
        bool used = esp_partition_read(p, off, buf, sector) != ESP_OK;
        for (size_t i = 0; i < sector / sizeof *buf && !used; i++) {
            used = buf[i] != 0xFFFFFFFF;
        }
        if (used) {
            esp_partition_erase_range(p, off, sector);
            vTaskDelay(1);
        }
    }
    free(buf);
}

void hub_button_finish_reset(void)
{
    led_init();
    led(OFF);        /* dioda pamieta kolor przez restart */

    bool wanted = false;
    flora_store_t sys;
    if (flora_store_open(FLORA_NVS_NS_SYS, &sys) != ESP_OK) {
        return;
    }
    flora_store_get_bool(sys, FLORA_NVS_RESET, &wanted, false);
    if (wanted) {
        vTaskDelay(1);   /* przerwa miedzy ramkami diody */
        led(RED);
        ESP_LOGW(TAG, "reset: kasuje WiFi i ustawienia ogrodu");
        static const char *const net[] = {
            FLORA_NVS_WIFI_SSID, FLORA_NVS_WIFI_PASS, FLORA_NVS_WIFI_PREV_SSID, FLORA_NVS_WIFI_PREV_PASS,
        };
        /* Po kluczach: w tej samej przestrzeni leza kalibracje. */
        static const char *const garden[] = {
            FLORA_NVS_TAG_MAP, FLORA_NVS_NAV_POSE, FLORA_NVS_SITE_LAT, FLORA_NVS_SITE_LON,
            FLORA_NVS_MAG_DECL,
        };
        erase_keys(FLORA_NVS_NS_NET, net, sizeof net / sizeof net[0]);
        erase_keys(FLORA_NVS_NS_CALIB, garden, sizeof garden / sizeof garden[0]);
        flora_store_t h;
        if (flora_store_open(FLORA_NVS_NS_AUTO, &h) == ESP_OK) {
            flora_store_erase_namespace(h);
            flora_store_close(h);
        }
        erase_spool();
        /* Na koncu: zanik zasilania w polowie = reset dokonczy sie przy
         * nastepnym starcie. */
        flora_store_erase_key(sys, FLORA_NVS_RESET);
        ESP_LOGW(TAG, "reset gotowy");
        led(OFF);
    }
    flora_store_close(sys);
}

/** Restart nowej wersji przed potwierdzeniem cofa ja, a stara moze nie znac resetu. */
static bool unconfirmed(void)
{
    esp_ota_img_states_t st;
    return esp_ota_get_state_partition(esp_ota_get_running_partition(), &st) == ESP_OK &&
           st == ESP_OTA_IMG_PENDING_VERIFY;
}

static void config_task(void *arg)
{
    esp_err_t err = hub_ble_cmd("on");
    ESP_LOGW(TAG, "ponowna konfiguracja: %s", err == ESP_OK ? "Bluetooth na 10 min"
                                                            : "niemozliwa, brak kodu parowania");
    vTaskDelete(NULL);
}

static void reset_task(void *arg)
{
    if (hub_ota_in_progress() || unconfirmed()) {
        ESP_LOGW(TAG, "reset odrzucony: trwa aktualizacja, sprobuj za kilka minut");
        vTaskDelete(NULL);
    }
    hub_pilot_cancel();
    hub_drive_stop();
    flora_pump_stop();
    ESP_LOGW(TAG, "reset przyciskiem - restart");
    flora_store_t h;
    esp_err_t err = flora_store_open(FLORA_NVS_NS_SYS, &h);
    if (err == ESP_OK) {
        err = flora_store_set_bool(h, FLORA_NVS_RESET, true);
        flora_store_close(h);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nie zapisano zadania resetu: %s", esp_err_to_name(err));
        vTaskDelete(NULL);
    }
    vTaskDelay(pdMS_TO_TICKS(500));      /* log ma wyjsc do brokera */
    esp_restart();
}

/* ---- przycisk ---- */

static void poll(void *arg)
{
    static bool     armed;       /* widzielismy puszczony: zwarcie od startu nic nie zrobi */
    static uint32_t held_ms, up_n, blink;

    if (gpio_get_level(FLORA_PIN_BOOT) == 0) {
        up_n = 0;
        if (armed && held_ms <= STUCK_MS) {
            held_ms += POLL_MS;
        }
    } else if (held_ms == 0) {
        armed = true;
    } else if (++up_n >= 2) {    /* dwa odczyty = 100 ms, drgania stykow nie licza */
        uint32_t ms = held_ms;
        held_ms = 0;
        if (ms >= CONFIG_MS && ms < STUCK_MS) {
            hub_power_note_activity();
            /* Osobne zadanie: NVS i czekanie nie moga blokowac timera. */
            xTaskCreate(ms >= RESET_MS ? reset_task : config_task, "przycisk", 4096, NULL, 5, NULL);
        }
    }

    blink = (blink + 1) % (1000 / POLL_MS);
    if (held_ms >= CONFIG_MS) {
        led(held_ms >= STUCK_MS ? OFF : held_ms >= RESET_MS ? RED : BLUE);
    } else {
        led(hub_ble_active() && blink < 500 / POLL_MS ? BLUE : OFF);
    }
}

esp_err_t hub_button_start(void)
{
    rtc_gpio_deinit(FLORA_PIN_BOOT);     /* po wybudzeniu przyciskiem pin nalezy do RTC */
    const gpio_config_t in = {
        .pin_bit_mask = 1ULL << FLORA_PIN_BOOT,
        .mode         = GPIO_MODE_INPUT,
        .pull_up_en   = GPIO_PULLUP_ENABLE,
    };
    esp_err_t err = gpio_config(&in);
    if (err != ESP_OK) {
        return err;
    }
    const esp_timer_create_args_t args = { .callback = poll, .name = "przycisk",
                                           .skip_unhandled_events = true };
    esp_timer_handle_t t;
    err = esp_timer_create(&args, &t);
    return err == ESP_OK ? esp_timer_start_periodic(t, POLL_MS * 1000) : err;
}
