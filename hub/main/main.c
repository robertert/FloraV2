/**
 * Doniczka-robot, jednostka dolna (bryla).
 *
 * Tryb debugowania przez MQTT: telemetria wszystkiego, co dociera do bryly
 * (wlasne czujniki i wiadomosci glowicy), plus proste sterowanie napedem,
 * pompka i zasilaniem masztu. Panel: tools/dashboard/index.html.
 *
 * Testy rozruchowe, juz zaliczone, czekaja w swoich plikach - lista
 * w bringup_task() ponizej.
 *
 * UWAGA: z panelu robot moze pojechac. Kola w powietrzu albo metr wolnej
 * przestrzeni. Naped staje sam po 1,5 s bez odswiezenia komendy.
 */
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_log.h"
#include "esp_err.h"
#include "driver/i2c_master.h"

#include "bringup_drive.h"
#include "bringup_net.h"
#include "bringup_power.h"
#include "hub_auto.h"
#include "hub_autocfg.h"
#include "hub_ble.h"
#include "hub_button.h"
#include "hub_spool.h"
#include "hub_diag.h"
#include "hub_links.h"
#include "hub_ota.h"
#include "hub_remote.h"
#include "hub_sensorcal.h"
#include "hub_telemetry.h"
#include "flora_board.h"
#include "flora_ina226.h"
#include "flora_id.h"
#include "flora_store.h"

static const char *TAG = "dol";

static flora_ina226_handle_t   s_ina;
static i2c_master_bus_handle_t s_i2c_bus;

/** INA226 jest opcjonalny - daje tylko napiecie szyny w logu testu. */
static void ina226_setup(void)
{
    i2c_master_bus_config_t bus_cfg = {
        .i2c_port          = I2C_NUM_0,
        .sda_io_num        = FLORA_PIN_I2C_SDA,
        .scl_io_num        = FLORA_PIN_I2C_SCL,
        .clk_source        = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    if (i2c_new_master_bus(&bus_cfg, &s_i2c_bus) != ESP_OK) {
        ESP_LOGW(TAG, "magistrala I2C niedostepna");
        return;
    }

    flora_ina226_cfg_t cfg = FLORA_INA226_DEFAULT_CFG();
    cfg.shunt_milliohm = hub_sensorcal_ina_shunt_boot();   /* z kalibracji albo 10 mOhm */
    for (uint8_t addr = 0x40; addr <= 0x4F; addr++) {
        if (i2c_master_probe(s_i2c_bus, addr, 50) != ESP_OK) {
            continue;
        }
        cfg.i2c_address = addr;
        if (flora_ina226_init(s_i2c_bus, &cfg, &s_ina) == ESP_OK) {
            return;
        }
    }
    s_ina = NULL;
    ESP_LOGW(TAG, "nie znalazlem INA226 - test pojdzie bez odczytu zasilania");
}

static void bringup_task(void *arg)
{
    /* Biezacy przedmiot rozruchu. Poprzednie, juz zaliczone, czekaja
     * w swoich plikach i wracaja jednym wywolaniem:
     *   bringup_power_run(s_i2c_bus) - weryfikacja INA226
     *   bringup_drive_calibrate(s_ina, 1) - kalibracja przelozenia
     *   bringup_hydro_run(s_ina)   - pompka, DS18B20
     *   bringup_sensors_run(true)  - gleba, sonar
     *   bringup_net_run()          - WiFi, MQTT
     *   bringup_drive_run(s_ina)   - naped ze straznikiem
     */

    /* Siec pierwsza, ale jej brak nie blokuje reszty: klient MQTT ponawia
     * w tle, a telemetria zacznie plynac, gdy broker sie pojawi. */
    bringup_net_connect();
    /* Bufor telemetrii przed telemetria: od pierwszego pomiaru wszystko,
     * co przyjdzie bez polaczenia, trafia do flasha (hub_spool.h). */
    hub_spool_start();
    ESP_ERROR_CHECK(hub_telemetry_start(s_ina));
    hub_links_start();
    /* Funkcje autonomiczne (straznik, pilot, podlewanie, misja, sen):
     * wszystkie domyslnie wylaczone, przelaczniki w hub_autocfg.h. Przed
     * komendami, zeby cmd/goto czy cmd/mission trafialy w gotowe moduly. */
    hub_auto_start();
    if (hub_ble_start() != ESP_OK) {
        ESP_LOGE(TAG, "konfiguracja przez Bluetooth niedostepna");
    }
    if (hub_button_start() != ESP_OK) {
        ESP_LOGE(TAG, "przycisk BOOT niedostepny");
    }
    if (hub_remote_start() != ESP_OK) {
        ESP_LOGE(TAG, "sterowanie przez MQTT niedostepne");
    }

    ESP_LOGI(TAG, "debug przez MQTT: tematy %s/#", flora_id()->base);
    vTaskDelete(NULL);
}

void app_main(void)
{
    ESP_LOGI(TAG, "doniczka-robot, jednostka dolna: debug przez MQTT");

    /* NVS jako pierwsze: trzymamy w nim kalibracje, a dodatkowo potrzebuja
     * go WiFi (kalibracja PHY) i BLE, gdy dojda. Wywolanie jest idempotentne. */
    ESP_ERROR_CHECK(flora_store_init());
    hub_button_finish_reset();
    flora_id_init();
    /* Zaraz po NVS: od tej chwili ostrzezenia i bledy czekaja w kolejce na
     * wyslanie przez MQTT, takze te z inicjalizacji sprzetu nizej. */
    if (hub_diag_init() != ESP_OK) {
        ESP_LOGW(TAG, "diagnostyka zdalna niedostepna - logi tylko przez USB");
    }
    /* Odliczanie do potwierdzenia nowej wersji po OTA biegnie od startu. */
    hub_ota_check_pending();
    /* T-06: celowo wadliwa wersja, bez sprzetu i sieci - ma sie cofnac po 300 s. */
    ESP_LOGE(TAG, "wersja testowa T-06 - nic nie uruchamiam");
    return;
    flora_store_report_space();
    /* Przelaczniki autonomii przed sprzetem: petla napedu pyta o nie od
     * pierwszego taktu. */
    hub_autocfg_load();

    ina226_setup();
    xTaskCreate(bringup_task, "bringup", 4096, NULL, 5, NULL);
}
