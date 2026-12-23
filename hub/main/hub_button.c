#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "esp_attr.h"
#include "esp_cpu.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_rom_sys.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "soc/gpio_reg.h"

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

enum { OFF = 0x000000, BLUE = 0x000028, RED = 0x280000 };

static void led_init(void)
{
    for (size_t i = 0; i < LED_N; i++) {
        gpio_reset_pin(LED_PINS[i]);
        gpio_set_level(LED_PINS[i], 0);
        gpio_set_direction(LED_PINS[i], GPIO_MODE_OUTPUT);
    }
}

/** 24 bity na oba piny naraz: 0 = 0,3 us stanu wysokiego, 1 = 0,75 us, calosc
 *  1,25 us. Programowo, bez RMT: przerwanie RMT nalezy do jednego rdzenia
 *  i zajete tutaj blokowalo termometr 1-Wire. Trwa 30 us. */
static void IRAM_ATTR led_send(uint32_t grb, uint32_t pins, uint32_t mhz)
{
    static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
    const uint32_t zero = mhz * 3 / 10, one = mhz * 3 / 4, bit = mhz * 5 / 4;
    portENTER_CRITICAL(&lock);
    for (int i = 23; i >= 0; i--) {
        uint32_t high = (grb >> i) & 1 ? one : zero;
        uint32_t t = esp_cpu_get_cycle_count();
        REG_WRITE(GPIO_OUT1_W1TS_REG, pins);
        while (esp_cpu_get_cycle_count() - t < high) { }
        REG_WRITE(GPIO_OUT1_W1TC_REG, pins);
        while (esp_cpu_get_cycle_count() - t < bit) { }
    }
    portEXIT_CRITICAL(&lock);
}

static void led(uint32_t rgb)
{
    static uint32_t shown = 0xFFFFFFFF;   /* pierwsze wywolanie zawsze wysyla */
    if (rgb == shown) {
        return;
    }
    shown = rgb;
    uint32_t pins = 0;
    for (size_t i = 0; i < LED_N; i++) {
        pins |= 1u << (LED_PINS[i] - 32);
    }
    uint32_t grb = (rgb & 0x00FF00) << 8 | (rgb & 0xFF0000) >> 8 | (rgb & 0xFF);
    led_send(grb, pins, esp_rom_get_cpu_ticks_per_us());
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
