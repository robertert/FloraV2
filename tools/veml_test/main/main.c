/**
 * Test jednego czujnika VEML7700 na golym ESP.
 *
 * Po co: na glowicy czujnik wisi za muxem TCA9548A i dzieli magistrale
 * z ICM i BME, a mux pamieta kanal przez reset - trudno powiedziec, czy
 * winny jest modul, zlacze, zasilanie czy mux. Tu jest tylko ESP i czujnik.
 *
 * Polaczenie (przy WYLACZONYM zasilaniu):
 *   VEML VIN -> 3V3 ESP, GND -> GND, SDA -> GPIO SDA, SCL -> GPIO SCL
 *   (domyslnie 8 / 9, zmiana: idf.py menuconfig -> Test VEML7700)
 *
 * Co 2 s: stan linii, skan adresow, odczyt jasnosci. Wynik w jednej linii
 * WERDYKT na koncu kazdego cyklu.
 */
#include <inttypes.h>
#include <stdio.h>

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "flora_veml7700.h"

static const char *TAG = "veml_test";

#define SDA CONFIG_VEML_TEST_SDA
#define SCL CONFIG_VEML_TEST_SCL

/** Stan linii przed uruchomieniem sterownika: 1/1 = zdrowe. */
static void lines_idle(void)
{
    gpio_config_t io = {
        .pin_bit_mask = (1ULL << SDA) | (1ULL << SCL),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    gpio_config(&io);
    vTaskDelay(pdMS_TO_TICKS(5));
    int sda = gpio_get_level(SDA), scl = gpio_get_level(SCL);
    ESP_LOGI(TAG, "linie w spoczynku: SDA(%d)=%d SCL(%d)=%d (oczekiwane 1/1)", SDA, sda, SCL, scl);
    if (!sda || !scl) {
        ESP_LOGE(TAG, "linia przy masie ZANIM cokolwiek nadalismy: zwarcie albo czujnik bez zasilania");
        ESP_LOGE(TAG, "(niezasilony uklad I2C sciaga linie przez diody) - sprawdz VIN i GND modulu");
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "=== test VEML7700: SDA=%d SCL=%d, 100 kHz ===", SDA, SCL);
    lines_idle();

    i2c_master_bus_config_t bc = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = SDA,
        .scl_io_num = SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t bus;
    ESP_ERROR_CHECK(i2c_new_master_bus(&bc, &bus));

    flora_veml7700_handle_t veml = NULL;
    for (uint32_t cycle = 1;; cycle++) {
        int found = 0, timeouts = 0, veml_seen = 0;
        char list[128] = "";
        size_t n = 0;
        for (uint8_t a = 0x08; a <= 0x77; a++) {
            esp_err_t r = i2c_master_probe(bus, a, 20);
            if (r == ESP_OK) {
                found++;
                if (a == 0x10) veml_seen = 1;
                n += snprintf(list + n, sizeof list - n, " 0x%02X", a);
            } else if (r == ESP_ERR_TIMEOUT) {
                timeouts++;
            }
        }
        ESP_LOGI(TAG, "[%" PRIu32 "] skan: %d adres(ow)%s, timeoutow %d", cycle, found,
                 found ? list : "", timeouts);

        const char *verdict;
        if (timeouts > 10) {
            verdict = "MAGISTRALA LEZY (linia przy masie) - modul albo przewod zwiera, albo brak zasilania VIN";
            if (veml) { flora_veml7700_deinit(veml); veml = NULL; }
            i2c_master_bus_reset(bus);
        } else if (!veml_seen) {
            verdict = "brak odpowiedzi pod 0x10 - modul nie odpowiada (przewod, VIN, uklad)";
            if (veml) { flora_veml7700_deinit(veml); veml = NULL; }
        } else {
            if (!veml) {
                flora_veml7700_cfg_t cfg = FLORA_VEML7700_DEFAULT_CFG();
                if (flora_veml7700_init(bus, &cfg, &veml) != ESP_OK) {
                    veml = NULL;
                }
            }
            float lux = 0.0f;
            uint16_t raw = 0;
            if (veml && flora_veml7700_read_raw(veml, &raw) == ESP_OK &&
                flora_veml7700_read_lux(veml, &lux) == ESP_OK) {
                ESP_LOGI(TAG, "    jasnosc %.1f lx (surowo %u) - zaslon czujnik, liczba ma spasc",
                         lux, raw);
                verdict = "CZUJNIK SPRAWNY";
            } else {
                verdict = "odpowiada pod 0x10, ale konfiguracja/odczyt nie przechodzi - uklad uszkodzony";
                if (veml) { flora_veml7700_deinit(veml); veml = NULL; }
            }
        }
        ESP_LOGW(TAG, "    WERDYKT: %s", verdict);
        vTaskDelay(pdMS_TO_TICKS(2000));
    }
}
