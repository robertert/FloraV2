/**
 * @file hub_spool.c
 * @brief Bufor telemetrii we flashu: partycja, odplyw z flora_mqtt i wysylka.
 *
 * Opis w hub_spool.h, format we flashu w flora_spool.h.
 */
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>

#include "esp_log.h"
#include "esp_partition.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "hub_autocfg.h"
#include "hub_spool.h"
#include "flora_mqtt.h"
#include "flora_spool.h"

static const char *TAG = "bufor";

#define TIME_VALID_UNIX  1735689600LL   /**< 2025-01-01, jak w hub_nav.c */
#define BATCH            20             /**< rekordow na partie */
#define ACK_WAIT_MS      10000          /**< czekanie na potwierdzenie partii */
#define STATUS_MS        10000
#define PERIOD_MS        500

/* Tylko pomiary warunkow i poza: to, czego dotycza wymagania P-01 i T-04.
 * Szybkie tematy diagnostyczne (pid, drive, sonar, tagi) zostaja na zywo.
 * "tele/water" publikuja hub_telemetry (czujnik) i hub_water (stan
 * podlewania) - do bufora trafia ten, ktory przyjdzie pierwszy po odstepie. */
static const char *const TOPICS[] = {
    "tele/power", "tele/soil", "tele/temp", "tele/water", "tele/pose",
    "head/weather", "head/sun",
};

static const esp_partition_t *s_part;
static SemaphoreHandle_t      s_lock;
static flora_spool_t          s_sp;        /* ~4,3 kB, z buforem sektora */
static flora_spool_policy_t   s_pol;
static flora_spool_rec_t      s_rec;       /* pod blokada */
static uint32_t               s_boot;
static uint32_t               s_no_time;
static bool                   s_ready;
static volatile bool          s_draining;
static volatile int64_t       s_drain_since_us;

/* ---------------- flash ---------------- */

static int f_read(void *ctx, uint32_t off, void *buf, size_t n)
{
    return esp_partition_read(s_part, off, buf, n) == ESP_OK ? 0 : -1;
}

static int f_write(void *ctx, uint32_t off, const void *buf, size_t n)
{
    return esp_partition_write(s_part, off, buf, n) == ESP_OK ? 0 : -1;
}

static int f_erase(void *ctx, uint32_t off)
{
    return esp_partition_erase_range(s_part, off, FLORA_SPOOL_SECTOR) == ESP_OK ? 0 : -1;
}

/* ---------------- czas ---------------- */

static uint64_t now_unix_ms(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    if ((long long)tv.tv_sec < TIME_VALID_UNIX) {
        return 0;
    }
    return (uint64_t)tv.tv_sec * 1000u + (uint64_t)tv.tv_usec / 1000u;
}

static uint32_t uptime_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

/* ---------------- odplyw z flora_mqtt ---------------- */

/** Wolany z zadania, ktore publikuje, przy braku polaczenia. Bez logow -
 *  logi tez ida przez flora_mqtt. */
static esp_err_t sink(const char *subtopic, const void *data, size_t len, void *ctx)
{
    if (!subtopic || !hub_autocfg_on(HUB_AC_SPOOL_EN) || len > FLORA_SPOOL_DATA_MAX) {
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t ret = ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_pol.gap_ms = (uint32_t)hub_autocfg_get(HUB_AC_SPOOL_S) * 1000u;
    const uint32_t up = uptime_ms();
    if (flora_spool_policy_take(&s_pol, subtopic, up) &&
        flora_spool_append(&s_sp, subtopic, data, len, now_unix_ms(), up) == 0) {
        ret = ESP_OK;
    }
    xSemaphoreGive(s_lock);
    return ret;
}

/* ---------------- wysylka ---------------- */

typedef struct {
    flora_spool_pos_t pos, next;
    uint32_t seq;
} sent_t;

/** "{...}" z rekordu -> "{"ts":...,...}". false = tresc nie jest obiektem JSON. */
static bool with_ts(char *out, size_t cap, const flora_spool_rec_t *r, uint64_t ts, int *n)
{
    if (r->len < 2 || r->data[0] != '{') {
        return false;
    }
    const char *rest = (const char *)r->data + 1;
    *n = snprintf(out, cap, "{\"ts\":%" PRIu64 "%s%s", ts, r->len > 2 ? "," : "", rest);
    return *n > 0 && (size_t)*n < cap;
}

/** Jedna partia: publikacja, czekanie na potwierdzenia, oznaczenie. */
static void send_batch(void)
{
    static sent_t items[BATCH];
    static char payload[FLORA_SPOOL_DATA_MAX + 32];
    char topic[FLORA_SPOOL_TOPIC_MAX + 8];
    int n_items = 0;

    xSemaphoreTake(s_lock, portMAX_DELAY);
    flora_spool_pos_t c = flora_spool_begin(&s_sp);
    while (n_items < BATCH && flora_spool_next(&s_sp, &c, &s_rec)) {
        uint64_t ts;
        if (!flora_spool_resolve_ts(&s_rec, s_boot, uptime_ms(), now_unix_ms(), &ts)) {
            if (s_rec.boot != s_boot) {
                /* Zimny start bez zegara, poprzedni rozruch: czasu juz nie odtworzymy. */
                flora_spool_mark_sent(&s_sp, &s_rec);
                s_no_time++;
                continue;
            }
            break;   /* ten rozruch, zegar jeszcze nie ustawiony - poczekamy na SNTP */
        }
        int len;
        if (!with_ts(payload, sizeof payload, &s_rec, ts, &len)) {
            flora_spool_mark_sent(&s_sp, &s_rec);   /* nie do uzytku, nie blokowac kolejki */
            continue;
        }
        snprintf(topic, sizeof topic, "buf/%s", s_rec.topic);
        if (flora_mqtt_publish_live(topic, payload, (size_t)len, 1, false) != ESP_OK) {
            break;
        }
        items[n_items++] = (sent_t){ s_rec.pos, s_rec.next, s_rec.seq };
    }
    xSemaphoreGive(s_lock);
    if (n_items == 0) {
        return;
    }

    /* Potwierdzenia: outbox pusty = broker przyjal wszystko z QoS 1. */
    for (int waited = 0; !flora_mqtt_outbox_empty(); waited += 100) {
        if (waited >= ACK_WAIT_MS || !flora_mqtt_is_connected()) {
            return;   /* bez oznaczenia - pojdzie jeszcze raz */
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }

    xSemaphoreTake(s_lock, portMAX_DELAY);
    for (int i = 0; i < n_items; i++) {
        s_rec.pos = items[i].pos;
        s_rec.next = items[i].next;
        s_rec.seq = items[i].seq;
        flora_spool_mark_sent(&s_sp, &s_rec);
    }
    xSemaphoreGive(s_lock);
}

static void pub_status(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    const flora_spool_stats_t st = s_sp.st;
    const uint32_t pending = flora_spool_pending(&s_sp);
    long oldest_s = -1;
    flora_spool_pos_t c = flora_spool_begin(&s_sp);
    uint64_t ts, now = now_unix_ms();
    if (now && flora_spool_next(&s_sp, &c, &s_rec) &&
        flora_spool_resolve_ts(&s_rec, s_boot, uptime_ms(), now, &ts) && ts <= now) {
        oldest_s = (long)((now - ts) / 1000u);
    }
    xSemaphoreGive(s_lock);

    flora_mqtt_publish_fmt("tele/spool", 0, false,
                           "{\"pending\":%" PRIu32 ",\"stored\":%" PRIu32 ",\"sent\":%" PRIu32
                           ",\"dropped\":%" PRIu32 ",\"bad\":%" PRIu32 ",\"no_time\":%" PRIu32
                           ",\"errors\":%" PRIu32 ",\"oldest_s\":%ld,\"size_kb\":%" PRIu32 "}",
                           pending, st.stored, st.sent, st.dropped, st.bad, s_no_time,
                           st.errors, oldest_s, (uint32_t)(s_part->size / 1024));
}

static void spool_task(void *arg)
{
    int64_t last_status = 0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(PERIOD_MS));
        if (!flora_mqtt_is_connected()) {
            s_draining = false;
            continue;
        }
        const int64_t now = esp_timer_get_time();
        if (now - last_status >= STATUS_MS * 1000LL) {
            last_status = now;
            pub_status();
        }
        if (flora_spool_pending(&s_sp) == 0) {
            if (s_draining) {
                ESP_LOGI(TAG, "zaleglosci wyslane");
            }
            s_draining = false;
            continue;
        }
        if (!s_draining) {
            s_draining = true;
            s_drain_since_us = now;
            /* Po powrocie do sieci pierwszy pomiar kazdego tematu od razu. */
            xSemaphoreTake(s_lock, portMAX_DELAY);
            flora_spool_policy_reset(&s_pol);
            xSemaphoreGive(s_lock);
            ESP_LOGI(TAG, "wysylam zaleglosci: %" PRIu32 " rekordow", flora_spool_pending(&s_sp));
        }
        send_batch();
    }
}

/* ---------------- start ---------------- */

esp_err_t hub_spool_start(void)
{
    if (s_ready) {
        return ESP_ERR_INVALID_STATE;
    }
    s_part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "spool");
    if (!s_part) {
        ESP_LOGW(TAG, "brak partycji \"spool\" (stara tablica partycji?) - bez bufora, "
                      "pomiary bez polaczenia przepadaja; tablice wgrac kablem");
        return ESP_ERR_NOT_FOUND;
    }
    s_lock = xSemaphoreCreateMutex();
    if (!s_lock) {
        return ESP_ERR_NO_MEM;
    }
    s_boot = esp_random() | 1u;
    const flora_spool_flash_t fl = {
        .read = f_read, .write = f_write, .erase = f_erase, .ctx = NULL,
        .size = (uint32_t)(s_part->size - s_part->size % FLORA_SPOOL_SECTOR),
    };
    const int64_t t0 = esp_timer_get_time();
    int r = flora_spool_init(&s_sp, &fl, s_boot);
    if (r != 0) {
        ESP_LOGE(TAG, "start bufora nie powiodl sie (%d) - bez bufora", r);
        return ESP_FAIL;
    }
    flora_spool_policy_init(&s_pol, TOPICS, sizeof TOPICS / sizeof TOPICS[0],
                            (uint32_t)hub_autocfg_get(HUB_AC_SPOOL_S) * 1000u);
    if (xTaskCreate(spool_task, "bufor", 4096, NULL, 3, NULL) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    flora_mqtt_set_offline_sink(sink, NULL);
    s_ready = true;
    ESP_LOGI(TAG, "bufor %" PRIu32 " kB, do wyslania %" PRIu32 " rekordow%s (skan %lld ms)%s",
             fl.size / 1024, flora_spool_pending(&s_sp),
             s_sp.st.bad ? ", wykryty przerwany zapis" : "",
             (long long)((esp_timer_get_time() - t0) / 1000),
             hub_autocfg_on(HUB_AC_SPOOL_EN) ? "" : " - WYLACZONY (spool_en 0)");
    return ESP_OK;
}

bool hub_spool_ready(void)
{
    return s_ready;
}

bool hub_spool_draining(void)
{
    return s_ready && s_draining && flora_mqtt_is_connected() &&
           esp_timer_get_time() - s_drain_since_us < HUB_SPOOL_DRAIN_MAX_S * 1000000LL;
}
