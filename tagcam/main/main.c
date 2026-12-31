/**
 * Doniczka-robot, modul kamery przeszkod (trzeci modul, w maszcie).
 *
 * Zadanie: kamera z obiektywem 160 stopni patrzy w dol, detektor
 * flora_ground szuka miejsc, w ktorych przestaje byc podloze, i wysyla
 * 16 sektorow z odlegloscia (FLORA_MSG_OBSTACLES). Weto jazdy liczy
 * straznik w bryle.
 *
 * Od 21.11.2026. Wczesniej ten modul szukal znacznikow AprilTag, a
 * przeszkody liczyla glowica - role kamer zostaly zamienione (znaczniki sa
 * teraz w node/main/head_tags.c). Algorytm jest ten sam, przeniesiony
 * z node/main/head_obstacles.c bez zmian.
 *
 * W maszcie jest tylko jeden kabel w dol, wiec modul nie ma wlasnego
 * polaczenia z bryla - gada z glowica, a ta przekazuje ramki dalej.
 *
 * Kamera pracuje tylko, gdy bryla tego chce (FLORA_CMD_SET_CAMERAS przez
 * glowice: jazda i ustalanie pozycji). Poza tym jest deinicjalizowana -
 * XCLK wylaczony, czujnik nie grzeje sie i nie ciagnie pradu.
 *
 * WiFi jest zwykle wylaczone; wlacza je na chwile headcmd/cam_wifi - wtedy
 * dzialaja logi przez MQTT, podglad obrazu i OTA (cam_net.h).
 */
#include <inttypes.h>
#include <stdbool.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/uart.h"
#include "driver/usb_serial_jtag.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "esp_timer.h"

#include "cam_net.h"
#include "flora_cam_board.h"
#include "flora_camera.h"
#include "flora_ground.h"
#include "flora_link.h"
#include "flora_msgs.h"

static const char *TAG = "przeszkody";

static flora_link_handle_t s_link;

static void on_link_state(bool up, void *ctx)
{
    ESP_LOGI(TAG, "lacze do glowicy %s", up ? "nawiazane" : "zerwane");
    if (up) {
        cam_net_head_seen();
        /* Glowica (albo bryla) musi wiedziec, z czym rozmawia i od kiedy. */
        flora_hello_t hello = {
            .msgs_version    = FLORA_MSGS_VERSION,
            .sensors_present = 0,          /* modul nie ma czujnikow I2C */
            .fw_build        = 0,
        };
        flora_link_send(s_link, FLORA_MSG_HELLO, &hello, sizeof hello);
    }
}

/* Liczniki dla zadania statusu. Pisze je tylko obstacles_task, czyta tylko
 * status_task - 32-bitowe zapisy na S3 sa niepodzielne, mutex zbedny. */
static volatile uint32_t s_frames_total;
static volatile uint32_t s_errors_total;
static volatile uint32_t s_grab_ms, s_proc_ms;
static volatile bool     s_camera_ok;
static volatile bool     s_active;
static volatile uint32_t s_cams;
static volatile int64_t  s_cams_us;

static volatile bool     s_dozing;     /**< status wysyla petla snu, nie status_task */

static esp_err_t camera_up(void);

/** Komendy od glowicy; tylko maska kamer, reszta nie dotyczy modulu. */
static void on_cmd(uint8_t type, const void *payload, uint8_t len, void *ctx)
{
    if (len != sizeof(flora_cmd_t)) {
        return;
    }
    const flora_cmd_t *c = payload;
    if (c->code == FLORA_CMD_SET_CAMERAS) {
        s_cams    = c->arg;
        s_cams_us = esp_timer_get_time();
    } else if (c->code == FLORA_CMD_CAM_WIFI) {
        cam_net_request(c->arg);
    }
}

bool cam_main_cams_wanted(void)
{
    return (s_cams & FLORA_CAMS_OBSTACLES) &&
           esp_timer_get_time() - s_cams_us < (int64_t)FLORA_CAMS_TIMEOUT_MS * 1000;
}

void cam_main_stats(cam_main_stats_t *out)
{
    *out = (cam_main_stats_t){
        .camera_ok = s_camera_ok, .active  = s_active,
        .frames    = s_frames_total, .errors = s_errors_total,
        .grab_ms   = s_grab_ms, .proc_ms = s_proc_ms,
    };
}

static bool wanted(void) { return cam_main_cams_wanted() || cam_net_preview_wanted(); }

/** Co ile wysylamy CAM_STATUS. Musi byc wyraznie krotsze niz peer_timeout
 *  lacza (1 s), bo flora_link nie ma wlasnego heartbeatu. */
#define STATUS_PERIOD_MS 500

static void send_status(void)
{
    static uint32_t last_frames;
    const uint32_t frames = s_frames_total;
    flora_cam_status_t st = {
        .uptime_ms        = (uint32_t)(esp_timer_get_time() / 1000),
        .frames_processed = (uint16_t)(frames - last_frames),
        .error_count      = (uint16_t)s_errors_total,
        .camera_ok        = s_camera_ok ? 1 : 0,
        .active           = s_active ? 1 : 0,
    };
    last_frames = frames;
    flora_link_send(s_link, FLORA_MSG_CAM_STATUS, &st, sizeof st);
}

static void status_task(void *arg)
{
    /* Dluzej niz peer_timeout glowicy (1 s): ma zauwazyc nasz restart, bo
     * dopiero po powrocie lacza przysyla siec, login i reszte czasu WiFi. */
    vTaskDelay(pdMS_TO_TICKS(1500));
    while (1) {
        if (!s_dozing) {
            send_status();
        }
        vTaskDelay(pdMS_TO_TICKS(STATUS_PERIOD_MS));
    }
}

/* ================= LEKKI SEN =================
 *
 * Gdy kamera jest niepotrzebna, spi tez procesor. Lekki sen, nie gleboki:
 * z glebokiego budza tylko GPIO 0-21, a lacze jest na 39; przy lekkim
 * zostaje tez pamiec, wiec nie trzeba liczyc od nowa tablic detektora.
 *
 * Budza: poziom niski na RX (bajt od glowicy) albo zegar co DOZE_MS - wtedy
 * idzie sam CAM_STATUS, zeby lacze (peer_timeout 1 s) i panel nie uznaly
 * modulu za zgubiony. Bajty, ktore obudzily uklad, przepadaja: glowica
 * wysyla komende wlaczenia dwa razy (head_cmd.c), a po wybudzeniu z RX
 * czekamy AWAKE_AFTER_RX_MS, czyli dluzej niz okres odswiezania maski. */
#define DOZE_MS            700
#define AWAKE_AFTER_RX_MS  1500
/** Po starcie nie spimy: czas na podlaczenie konsoli i wgranie firmware. */
#define AWAKE_AFTER_BOOT_MS 15000

/** Jedna drzemka. true = obudzila nas glowica. */
static bool doze_once(void)
{
    uart_wait_tx_done(FLORA_CAM_UART_PORT, pdMS_TO_TICKS(50));
    gpio_sleep_sel_dis(FLORA_CAM_UART_TX);     /* TX zostaje w stanie wysokim */
    gpio_wakeup_enable(FLORA_CAM_UART_RX, GPIO_INTR_LOW_LEVEL);
    esp_sleep_enable_gpio_wakeup();
    esp_sleep_enable_timer_wakeup(DOZE_MS * 1000ULL);
    const esp_err_t r = esp_light_sleep_start();
    gpio_wakeup_disable(FLORA_CAM_UART_RX);
    if (r != ESP_OK) {
        vTaskDelay(pdMS_TO_TICKS(100));        /* np. RX juz nisko - nie krecic sie */
        return true;
    }
    return (esp_sleep_get_wakeup_causes() & (1u << ESP_SLEEP_WAKEUP_GPIO)) != 0;
}

/** Spi, dopoki glowica nie odezwie sie albo nie poprosi o kamere. */
static void doze(void)
{
    /* Komputer na USB: sen zrywalby konsole i utrudnial wgrywanie. */
    if (usb_serial_jtag_is_connected() || cam_net_on() ||
        esp_timer_get_time() < AWAKE_AFTER_BOOT_MS * 1000LL) {
        vTaskDelay(pdMS_TO_TICKS(100));
        return;
    }
    s_dozing = true;
    vTaskDelay(pdMS_TO_TICKS(10));             /* status_task konczy wysylke */
    bool by_rx = false;
    while (!by_rx && !wanted() && !cam_net_on()) {
        send_status();
        by_rx = doze_once();
    }
    s_dozing = false;
    for (int ms = 0; ms < AWAKE_AFTER_RX_MS && !wanted(); ms += 20) {
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

/**
 * Takt. Przy 0,2 m/s to 5 cm na klatke przy zasiegu okolo metra. Tempo
 * ograniczamy swiadomie: szybciej nic nie wnosi, a grzeje modul kamery.
 */
#define PERIOD_MS       250
#define MIN_SLEEP_MS    20

static void obstacles_task(void *arg)
{
    uint32_t frames = 0, errors = s_errors_total, sent = 0;
    uint32_t sum_ms = 0, sum_grab = 0, sum_proc = 0, measured = 0;

    while (1) {
        /* Usypianie: bez checi bryly kamera jest wylaczona calkiem. */
        if (!wanted()) {
            if (flora_camera_is_ready()) {
                flora_camera_deinit();
                ESP_LOGI(TAG, "kamera uspiona - bryla jej nie potrzebuje");
            }
            s_active = false;
            doze();
            continue;
        }
        if (!flora_camera_is_ready()) {
            if (camera_up() != ESP_OK) {
                errors++;
                s_errors_total = errors;
                s_camera_ok = false;
                vTaskDelay(pdMS_TO_TICKS(1000));
                continue;
            }
            s_camera_ok = true;
            ESP_LOGI(TAG, "kamera obudzona");
        }
        s_active = true;

        const int64_t t0 = esp_timer_get_time();

        flora_camera_frame_t fr;
        if (flora_camera_grab(&fr, 1000) != ESP_OK) {
            errors++;
            s_errors_total = errors;
            vTaskDelay(pdMS_TO_TICKS(PERIOD_MS));
            continue;
        }
        /* Czas pobrania i liczenia osobno: przy obnizonym zegarze kamera
         * oddaje klatke co kilkaset ms i to ona ogranicza takt. */
        const int64_t t_grabbed = esp_timer_get_time();

        flora_ground_result_t res;
        const int r = flora_ground_process(fr.data, &res);
        const int64_t t_done = esp_timer_get_time();
        const uint32_t ts_us = (uint32_t)fr.timestamp_us;
        if (r == 0) {
            cam_net_preview_put(fr.data, fr.len, &res);
        }
        flora_camera_release(&fr);

        if (r != 0) {
            errors++;
            s_errors_total = errors;
            continue;
        }
        frames++;
        s_frames_total = frames;

        s_grab_ms = (uint32_t)((t_grabbed - t0) / 1000);
        s_proc_ms = (uint32_t)((t_done - t_grabbed) / 1000);
        sum_ms   += (uint32_t)((t_done - t0) / 1000);
        sum_grab += s_grab_ms;
        sum_proc += s_proc_ms;
        measured++;

        flora_obstacles_t msg = {
            /* Znacznik czasu z chwili POBRANIA klatki, jak w ATTITUDE. */
            .timestamp_us = ts_us,
            .fov_cdeg     = 16000,     /* wachlarz 160 stopni */
            .valid        = res.valid,
        };
        memcpy(msg.sectors, res.sectors, FLORA_OBSTACLE_SECTORS);
        /* Bez ACK: nastepna klatka i tak uniewaznia poprzednia. */
        if (flora_link_send(s_link, FLORA_MSG_OBSTACLES, &msg, sizeof msg) == ESP_OK) {
            sent++;
        }

        /* Co 40 klatek, czyli co 10 s: tempo i najblizsza przeszkoda. */
        if (frames % 40 == 0) {
            /* Szukamy po first_ring, NIE po sectors[]: bez wysokosci kamery
             * kazda przeszkoda ma w sectors[] zero ("nie wiem"), a log
             * szukajacy minimum w cm drukowalby "czysto" nad przeszkoda. */
            uint8_t min_ring = 255;
            int min_sec = -1, blind = 0;
            for (int i = 0; i < FLORA_OBSTACLE_SECTORS; i++) {
                if (res.first_ring[i] < min_ring) {
                    min_ring = res.first_ring[i];
                    min_sec = i;
                }
                if (res.first_ring[i] == 255 &&
                    res.sectors[i] == FLORA_OBSTACLE_UNKNOWN) {
                    blind++;
                }
            }
            const uint32_t avg = measured ? sum_ms / measured : 0;
            const uint32_t avg_grab = measured ? sum_grab / measured : 0;
            const uint32_t avg_proc = measured ? sum_proc / measured : 0;
            ESP_LOGI(TAG, "%" PRIu32 " klatek, srednio %" PRIu32 " ms, wyslanych %"
                          PRIu32 ", bledow %" PRIu32 ", zapas stosu %u B",
                     frames, avg, sent, errors,
                     (unsigned)uxTaskGetStackHighWaterMark(NULL));
            ESP_LOGI(TAG, "  z tego czekanie na kamere %" PRIu32 " ms, liczenie %"
                          PRIu32 " ms", avg_grab, avg_proc);
            if (min_sec >= 0 && min_ring != 255) {
                const uint8_t cm = res.sectors[min_sec];
                if (cm == FLORA_OBSTACLE_UNKNOWN) {
                    ESP_LOGI(TAG, "  najblizej: wycinek %d, pierscien %u "
                                  "(cm nieznane - brak FLORA_CAM_HEIGHT_MM)",
                             min_sec, min_ring);
                } else {
                    ESP_LOGI(TAG, "  najblizej: wycinek %d, pierscien %u, %u cm",
                             min_sec, min_ring, cm);
                }
            } else {
                ESP_LOGI(TAG, "  czysto (slepych wycinkow %d/%d)",
                         blind, FLORA_OBSTACLE_SECTORS);
            }
            sum_ms = sum_grab = sum_proc = 0;
            measured = 0;
        }

        /* Spimy RESZTE okresu: przy przekroczeniu budzetu zostaje minimalny
         * oddech dla zadan lacza. */
        const uint32_t elapsed = (uint32_t)((esp_timer_get_time() - t0) / 1000);
        const uint32_t sleep_ms = (elapsed < PERIOD_MS - MIN_SLEEP_MS)
                                ? (PERIOD_MS - elapsed) : MIN_SLEEP_MS;
        vTaskDelay(pdMS_TO_TICKS(sleep_ms));
    }
}

static esp_err_t camera_up(void)
{
    flora_camera_cfg_t cfg = FLORA_CAMERA_DEFAULT_CFG();
    cfg.pins = (flora_camera_pins_t)FLORA_CAM_PINS();
    cfg.pins.xclk_freq_hz = FLORA_CAM_XCLK_HZ;
    cfg.format = FLORA_CAMERA_RGB565;     /* flora_ground odrzuca cien po barwie */
    cfg.width  = 320;
    cfg.height = 240;

    esp_err_t r = flora_camera_init(&cfg);
    /* Obnizony zegar to wybor termiczny - gdyby czujnik przy nim nie ruszyl,
     * lepiej ciepla kamera niz zadna. */
    if (r != ESP_OK && cfg.pins.xclk_freq_hz != 20000000) {
        ESP_LOGW(TAG, "czujnik nie ruszyl przy %d MHz, probuje 20 MHz",
                 cfg.pins.xclk_freq_hz / 1000000);
        cfg.pins.xclk_freq_hz = 20000000;
        r = flora_camera_init(&cfg);
    }
    return r;
}

void app_main(void)
{
    ESP_LOGI(TAG, "doniczka-robot, modul kamery przeszkod");
    cam_net_early();

    flora_link_cfg_t cfg = FLORA_LINK_DEFAULT_CFG();
    cfg.name          = "glowica";
    cfg.port          = FLORA_CAM_UART_PORT;
    cfg.tx_gpio       = FLORA_CAM_UART_TX;
    cfg.rx_gpio       = FLORA_CAM_UART_RX;
    cfg.baud_rate     = FLORA_CAM_BAUD;
    cfg.proto_version = FLORA_MSGS_VERSION;
    cfg.size_of       = flora_msgs_payload_size;
    cfg.ack_type      = FLORA_MSG_ACK;
    cfg.on_state      = on_link_state;

    if (flora_link_init(&cfg, &s_link) != ESP_OK) {
        ESP_LOGE(TAG, "nie udalo sie uruchomic lacza");
        return;
    }
    flora_link_on(s_link, FLORA_MSG_CMD, on_cmd, NULL);
    cam_net_start(s_link);
    xTaskCreate(status_task, "status", 3072, NULL, 5, NULL);

    /* Kamera i detektor. Brak ktoregokolwiek nie blokuje lacza - glowica
     * widzi modul i dostaje camera_ok = 0 zamiast ciszy. Start kamery
     * tutaj to tylko proba przy rozruchu: zadanie zaraz ja uspi, jesli
     * bryla jej nie potrzebuje, a po nieudanej probie sprobuje ponownie,
     * gdy kamera bedzie potrzebna. */
    const bool cam_ok = camera_up() == ESP_OK;
    if (!cam_ok) {
        s_errors_total = 1;
        ESP_LOGE(TAG, "kamera nie wystartowala - sprawdz tasme (styki do dolu) "
                      "i wlaczony PSRAM");
    }

    const flora_ground_cfg_t gcfg = *cam_net_ground_cfg();
    if (gcfg.cam_height_mm <= 0.0f) {
        ESP_LOGW(TAG, "WYSOKOSC KAMERY NIE JEST ZNANA - sektory pojada jako");
        ESP_LOGW(TAG, "nieznane zamiast w centymetrach, czyli bryla ich nie uzyje.");
        ESP_LOGW(TAG, "Zmierz miarka i ustaw camcmd/config/cam_h_mm, potem restart.");
    }

    const size_t need = flora_ground_arena_size(&gcfg);
    /* PSRAM: same tablice przegladowe to ponad 200 kB. */
    void *arena = heap_caps_malloc(need, MALLOC_CAP_SPIRAM);
    if (!arena) {
        ESP_LOGE(TAG, "brak %u kB w PSRAM na tablice", (unsigned)(need / 1024));
        return;
    }
    if (flora_ground_init(&gcfg, arena, need) != 0) {
        ESP_LOGE(TAG, "konfiguracja detektora bez sensu");
        heap_caps_free(arena);
        return;
    }
    ESP_LOGI(TAG, "detektor gotowy: %u kB w PSRAM, %d wycinkow x %d pierscieni, "
                  "wysokosc %.0f mm, przod %.0f st", (unsigned)(need / 1024),
             FLORA_GROUND_SECTORS, gcfg.rings, gcfg.cam_height_mm, gcfg.forward_deg);

    s_camera_ok = cam_ok;
    /* Priorytet 4, ponizej zadan odbiorczych lacza; rdzen 1. */
    xTaskCreatePinnedToCore(obstacles_task, "przeszkody", 4096, NULL, 4, NULL, 1);
}
