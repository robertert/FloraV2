/**
 * @file flora_net.c
 * @brief Polaczenie z siecia: WiFi, potem MQTT, z lancuchem prob awaryjnych.
 *
 * Wspolne dla bryly i glowicy - roznia sie identyfikatorem klienta i tematem
 * statusu (flora_net_cfg_t).
 *
 * Dane dostepowe czytane z NVS, a stale z flora_board.h sluza jako domyslne -
 * ten sam wzorzec co kalibracja gleby. Po pierwszym zapisaniu do NVS zmiana
 * sieci nie wymaga juz rekompilacji.
 */
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_random.h"

#include "flora_net.h"
#include "flora_board.h"
#include "flora_id.h"
#include "flora_store.h"
#include "flora_wifi.h"
#include "flora_mqtt.h"

static const char *TAG = "siec";

static char s_client_id[48];
static char s_status_topic[32] = "status";
static char s_net_topic[32]    = "net";
static void (*s_on_mqtt)(bool connected);

#define JOIN_MS 25000

static volatile bool s_ready;        /**< lancuch prob przy starcie zakonczony */
static volatile bool s_configured;   /**< WiFi ustawione przez czlowieka, nie domyslne */
static volatile bool s_joined;       /**< nowa siec czeka na potwierdzenie brokerem */
static char s_ssid[33], s_pass[65];  /**< siec biezaca, do powrotu po nieudanej zmianie */

/* Skan i zmiana sieci uzywaja tego samego radia - tylko jedno naraz. */
static volatile bool s_busy;
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;

static bool take(void)
{
    portENTER_CRITICAL(&s_lock);
    bool ok = !s_busy;
    s_busy = true;
    portEXIT_CRITICAL(&s_lock);
    return ok;
}

/** Co zglaszamy po polaczeniu: siec faktyczna, nie tylko zapisana. */
static struct {
    uint32_t    id;         /**< losowy na start: klient poznaje nim nowy raport */
    char        ssid[33];   /**< siec biezacej proby */
    char        want[33];   /**< siec zapisana w NVS */
    const char *src;        /**< nvs | prev | default | local */
    const char *fail;       /**< czemu nie "nvs": none | no_ap | auth | wifi | broker */
} s_rep = { .src = "nvs", .fail = "none" };

/** Kopia do JSON: cudzyslow, ukosnik i znaki sterujace zamienione na apostrof. */
static void json_copy(char *out, size_t cap, const char *in)
{
    size_t i = 0;
    for (; in[i] && i < cap - 1; i++) {
        unsigned char c = (unsigned char)in[i];
        out[i] = (c == '"' || c == '\\' || c < 0x20) ? '\'' : in[i];
    }
    out[i] = 0;
}

static void publish_report(void)
{
    bool nvs = strcmp(s_rep.src, "nvs") == 0;
    flora_mqtt_publish_fmt(s_net_topic, 1, true,
                           "{\"id\":\"%08" PRIx32 "\",\"ssid\":\"%s\",\"want\":\"%s\","
                           "\"src\":\"%s\",\"fail\":\"%s\"}",
                           s_rep.id, s_rep.ssid, s_rep.want, s_rep.src,
                           nvs ? "none" : s_rep.fail);
}

/** Powod niepowodzenia WiFi w skrocie dla klienta. */
static const char *wifi_fail(void)
{
    flora_wifi_info_t info = { 0 };
    flora_wifi_get_info(&info);
    switch (info.reason) {
        case 201:                              return "no_ap";
        case 2: case 15: case 202: case 204:   return "auth";
        default:                               return "wifi";
    }
}

static void on_wifi_state(const flora_wifi_info_t *info, void *ctx)
{
    switch (info->state) {
        case FLORA_WIFI_CONNECTED:
            ESP_LOGI(TAG, "  WiFi: adres " IPSTR, IP2STR(&info->ip));
            break;
        case FLORA_WIFI_CONNECTING:
            ESP_LOGI(TAG, "  WiFi: proba %" PRIu32, info->attempt);
            break;
        case FLORA_WIFI_DISCONNECTED:
            ESP_LOGW(TAG, "  WiFi: rozlaczone (%s), nastepna proba za %" PRIu32 " ms",
                     flora_wifi_reason_str(info->reason), info->next_retry_ms);
            break;
        case FLORA_WIFI_FAILED:
            ESP_LOGE(TAG, "  WiFi: poddaje sie");
            break;
    }
}

static void remember_wifi(const char *ssid, const char *pass, const char *pssid, const char *ppass);

static void on_mqtt_state(bool connected, void *ctx)
{
    ESP_LOGI(TAG, "  MQTT: %s", connected ? "polaczony" : "rozlaczony");
    if (connected) {
        /* Nadpisujemy testament, zeby broker pokazal nas jako dostepnych. */
        if (s_joined) {
            s_joined = false;
            remember_wifi(s_ssid, s_pass, "", "");
        }
        flora_mqtt_publish_str(s_status_topic, "online", 1, true);
        publish_report();
    }
    if (s_on_mqtt) {
        s_on_mqtt(connected);
    }
}

/** Jeden zestaw ustawien polaczenia. */
typedef struct {
    const char *src;      /**< nazwa w raporcie */
    const char *label;
    const char *ssid, *pass, *uri, *user, *mpass;
} net_attempt_t;

static esp_err_t start_wifi(const net_attempt_t *a)
{
    s_rep.src = a->src;
    json_copy(s_rep.ssid, sizeof s_rep.ssid, a->ssid);
    strlcpy(s_ssid, a->ssid, sizeof s_ssid);
    strlcpy(s_pass, a->pass, sizeof s_pass);

    flora_wifi_cfg_t wcfg = FLORA_WIFI_DEFAULT_CFG();
    strncpy(wcfg.ssid, a->ssid, sizeof(wcfg.ssid) - 1);
    strncpy(wcfg.password, a->pass, sizeof(wcfg.password) - 1);
    wcfg.on_state = on_wifi_state;
    return flora_wifi_init(&wcfg);
}

static esp_err_t start_mqtt(const net_attempt_t *a)
{
    flora_mqtt_cfg_t mcfg = FLORA_MQTT_DEFAULT_CFG();
    mcfg.uri        = a->uri;
    mcfg.base_topic = flora_id()->base;
    mcfg.client_id  = s_client_id;
    mcfg.lwt_topic  = s_status_topic;
    /* Pusty login = broker bez uwierzytelniania. */
    mcfg.username   = a->user[0] ? a->user : NULL;
    mcfg.password   = a->user[0] ? a->mpass : NULL;
    mcfg.on_state   = on_mqtt_state;
    return flora_mqtt_init(&mcfg);
}

/** Jedna proba: WiFi, potem MQTT. Zostawia dzialajacych klientow nawet
 *  przy ESP_ERR_TIMEOUT brokera, bo ESP-MQTT ponawia w tle.
 *
 *  @param[out] wifi_ok  false, gdy proba padla juz na WiFi i do brokera
 *                       w ogole nie doszlo. Wywolujacy potrzebuje tego
 *                       rozroznienia, bo sam kod bledu go nie niesie:
 *                       ESP_ERR_TIMEOUT wraca i z WiFi, i z brokera. */
static esp_err_t try_connect(const net_attempt_t *a, bool *wifi_ok)
{
    *wifi_ok = false;

    /* --- WiFi --- */
    if (start_wifi(a) != ESP_OK) {
        ESP_LOGE(TAG, "  nie udalo sie podniesc WiFi");
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "  czekam na adres (do 20 s)...");
    esp_err_t r = flora_wifi_wait_connected(20000);
    if (r != ESP_OK) {
        ESP_LOGE(TAG, "  brak polaczenia z \"%s\": %s", a->ssid, esp_err_to_name(r));
        return r;
    }

    *wifi_ok = true;

    /* --- MQTT --- */
    if (start_mqtt(a) != ESP_OK) {
        ESP_LOGE(TAG, "  nie udalo sie uruchomic klienta MQTT");
        return ESP_FAIL;
    }

    /* Nazwa .local rozwiazuje sie zapytaniem mDNS wbudowanym w lwIP
     * (CONFIG_LWIP_DNS_SUPPORT_MDNS_QUERIES), bez osobnego komponentu. */
    /* 30 s, nie 10: gdy pierwsze podejscie ESP-MQTT nie wyjdzie, nastepne
     * rusza dopiero po 10 s, a sam uscisk TLS trwa kolejne 2 s. Przy 10 s
     * dzialajaca siec domowa byla porzucana tuz przed polaczeniem. */
    ESP_LOGI(TAG, "  czekam na brokera %s (do 30 s)...", a->uri);
    for (int i = 0; i < 300 && !flora_mqtt_is_connected(); i++) {
        vTaskDelay(pdMS_TO_TICKS(100));
    }

    if (!flora_mqtt_is_connected()) {
        ESP_LOGE(TAG, "  broker nieosiagalny pod %s", a->uri);
        ESP_LOGE(TAG, "  sprawdz adres, port i czy broker nasluchuje poza localhostem");
        return ESP_ERR_TIMEOUT;
    }
    return ESP_OK;
}

/** Czy obie proby siegaja po te sama siec WiFi. */
static bool same_wifi(const net_attempt_t *a, const net_attempt_t *b)
{
    return strcmp(a->ssid, b->ssid) == 0 && strcmp(a->pass, b->pass) == 0;
}

static bool same_attempt(const net_attempt_t *a, const net_attempt_t *b)
{
    return same_wifi(a, b) &&
           strcmp(a->uri, b->uri) == 0 && strcmp(a->user, b->user) == 0 &&
           strcmp(a->mpass, b->mpass) == 0;
}

/** Zapisuje siec z NVS jako sprawdzona. Tylko przy zmianie, zeby nie zuzywac flasha. */
static void remember_wifi(const char *ssid, const char *pass, const char *pssid, const char *ppass)
{
    if (strcmp(ssid, pssid) == 0 && strcmp(pass, ppass) == 0) {
        return;
    }
    flora_store_t h;
    esp_err_t err = flora_store_open(FLORA_NVS_NS_NET, &h);
    if (err == ESP_OK) {
        err = flora_store_set_str(h, FLORA_NVS_WIFI_PREV_SSID, ssid);
        if (err == ESP_OK) {
            err = flora_store_set_str(h, FLORA_NVS_WIFI_PREV_PASS, pass);
        }
        flora_store_close(h);
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "  nie zapisano sprawdzonej sieci: %s", esp_err_to_name(err));
    }
}

static esp_err_t connect_chain(const flora_net_cfg_t *cfg)
{
    /* Z numerem seryjnym: broker rozlacza starszego klienta o tym samym
     * identyfikatorze, wiec dwa roboty wyrzucalyby sie nawzajem. */
    snprintf(s_client_id, sizeof s_client_id, "%s-%s",
             cfg && cfg->client_id ? cfg->client_id : "flora-hub", flora_id()->serial);
    if (cfg && cfg->status_topic) {
        strncpy(s_status_topic, cfg->status_topic, sizeof s_status_topic - 1);
    }
    if (cfg && cfg->net_topic) {
        strncpy(s_net_topic, cfg->net_topic, sizeof s_net_topic - 1);
    }
    s_on_mqtt = cfg ? cfg->on_mqtt : NULL;

    /* --- dane dostepowe --- */
    char ssid[33], pass[65], uri[96], muser[33], mpass[65];
    char pssid[33] = "", ppass[65] = "";   /* ostatnia siec z NVS, ktora zadzialala */
    flora_store_t store = NULL;

    strncpy(ssid,  FLORA_WIFI_SSID_DEFAULT, sizeof(ssid) - 1);  ssid[sizeof(ssid) - 1] = 0;
    strncpy(pass,  FLORA_WIFI_PASS_DEFAULT, sizeof(pass) - 1);  pass[sizeof(pass) - 1] = 0;
    strncpy(uri,   FLORA_MQTT_URI_DEFAULT,  sizeof(uri) - 1);   uri[sizeof(uri) - 1]  = 0;
    flora_id_login(muser, sizeof muser, mpass, sizeof mpass);

    if (flora_store_open(FLORA_NVS_NS_NET, &store) == ESP_OK) {
        flora_store_get_str(store, FLORA_NVS_WIFI_SSID, ssid, sizeof(ssid), "");
        s_configured = ssid[0] != 0;
        if (!s_configured) {
            strcpy(ssid, FLORA_WIFI_SSID_DEFAULT);
        }
        flora_store_get_str(store, FLORA_NVS_WIFI_PASS, pass, sizeof(pass),
                            FLORA_WIFI_PASS_DEFAULT);
        flora_store_get_str(store, FLORA_NVS_MQTT_URI, uri, sizeof(uri),
                            FLORA_MQTT_URI_DEFAULT);
        flora_store_get_str(store, FLORA_NVS_WIFI_PREV_SSID, pssid, sizeof(pssid), "");
        flora_store_get_str(store, FLORA_NVS_WIFI_PREV_PASS, ppass, sizeof(ppass), "");
        flora_store_close(store);
    }

    s_rep.id = esp_random();
    json_copy(s_rep.want, sizeof s_rep.want, ssid);

    if (strcmp(ssid, "ZMIEN_MNIE") == 0) {
        ESP_LOGW(TAG, "  SSID to nadal wartosc zastepcza - uzupelnij");
        ESP_LOGW(TAG, "  flora_board.h albo zapisz do NVS pod \"%s\"", FLORA_NVS_WIFI_SSID);
        return ESP_ERR_INVALID_STATE;
    }
    if (mpass[0] == 0) {
        ESP_LOGW(TAG, "  brak hasla brokera - serwer odmowi, zostanie broker lokalny");
        ESP_LOGW(TAG, "  ustaw je raz: config/mqtt_pass (z lokalnego panelu)");
    }

    /* Kolejnosc prob. Ustawienia z NVS mozna zmienic zdalnie, wiec literowka
     * w adresie albo hasle nie moze odciac robota na dobre - naprawa bylaby
     * tylko kablem. Kazda kolejna proba to bezpieczniejszy wariant:
     *   1. NVS                    to, co ustawiono zdalnie
     *   2. poprzednia siec        ostatnia z NVS, ktora doprowadzila do brokera:
     *                             po zlym hasle robot wraca do domu, a nie na
     *                             hotspot, ktory akurat moze byc wylaczony
     *   3. serwer z firmware      wkompilowane WiFi i adres, login z produkcji
     *   4. broker na Macu         bez hasel - w domu bez internetu i przy
     *                             zgubionym hasle; stad da sie robota naprawic
     * NVS zostaje nietkniete: po chwilowej awarii serwera nastepny restart
     * znow zacznie od ustawien zapisanych. Identyczne proby sa pomijane,
     * tak samo jak te, ktore roznia sie wylacznie brokerem, gdy poprzednia
     * padla juz na WiFi - do brokera i tak by nie doszlo. */
    const flora_id_t *id = flora_id();
    const net_attempt_t attempts[] = {
        { "nvs",     "z NVS",            ssid, pass, uri, muser, mpass },
        { "prev",    "poprzednia siec",  pssid, ppass, uri, muser, mpass },
        { "default", "serwer domyslny", FLORA_WIFI_SSID_DEFAULT, FLORA_WIFI_PASS_DEFAULT,
                             FLORA_MQTT_URI_DEFAULT, id->serial, id->factory ? id->pass : mpass },
        { "local",   "broker lokalny",  FLORA_WIFI_SSID_DEFAULT, FLORA_WIFI_PASS_DEFAULT,
                             FLORA_MQTT_URI_LOCAL, "", "" },
    };
    const size_t n = sizeof(attempts) / sizeof(attempts[0]);

    esp_err_t r = ESP_FAIL;
    const net_attempt_t *prev = NULL;
    bool wifi_ok = false;
    for (size_t i = 0; i < n; i++) {
        const net_attempt_t *a = &attempts[i];
        if (a->ssid[0] == 0) {
            continue;                      /* poprzedniej sieci jeszcze nie ma */
        }
        if (prev && same_attempt(a, prev)) {
            continue;
        }
        if (prev && !wifi_ok && same_wifi(a, prev)) {
            /* Ta sama siec, ktora przed chwila nie wstala. Kolejne 20 s
             * czekania na ten sam timeout niczego nie sprawdzi. */
            ESP_LOGW(TAG, "  pomijam \"%s\": ta sama siec \"%s\", a ona wlasnie nie wstala",
                     a->label, a->ssid);
            continue;
        }
        if (prev) {
            ESP_LOGW(TAG, "  nie wyszlo - probuje: %s", a->label);
            flora_mqtt_deinit();   /* ESP_ERR_INVALID_STATE, gdy nie doszlo do MQTT - bez znaczenia */
            flora_wifi_deinit();
        }
        ESP_LOGI(TAG, "  [%s] siec \"%s\", broker %s%s%s", a->label, a->ssid, a->uri,
                 a->user[0] ? " jako " : "", a->user);
        r = try_connect(a, &wifi_ok);
        if (r == ESP_OK) {
            if (i == 0) {
                remember_wifi(ssid, pass, pssid, ppass);
            }
            return ESP_OK;
        }
        if (i == 0) {
            s_rep.fail = wifi_ok ? "broker" : wifi_fail();
        }
        prev = a;
    }

    /* Nic nie wstalo (np. po zaniku pradu router startuje dluzej niz robot).
     * W tle ponawiamy siec, ktora juz kiedys dzialala, a nie ostatnia z listy:
     * inaczej robot czekalby na hotspot, stojac obok dzialajacego domowego
     * WiFi. Bez hasla brokera zostaje broker lokalny - serwer i tak odmowi. */
    const net_attempt_t *bg = &attempts[n - 1];
    if (mpass[0]) {
        bg = (pssid[0] && !same_wifi(&attempts[0], &attempts[1])) ? &attempts[1] : &attempts[0];
    }
    if (bg != prev || !wifi_ok) {
        /* Klient MQTT rusza od razu, bez czekania na WiFi: ponawia sam, a bez
         * niego nie przyjelyby sie subskrypcje komend i robot zostalby gluchy
         * az do restartu. */
        flora_mqtt_deinit();
        flora_wifi_deinit();
        if (start_wifi(bg) != ESP_OK || start_mqtt(bg) != ESP_OK) {
            ESP_LOGE(TAG, "  nie udalo sie wznowic laczenia w tle");
            return ESP_FAIL;
        }
    }
    ESP_LOGE(TAG, "  brak polaczenia - w tle ponawiam: %s, siec \"%s\"", bg->label, bg->ssid);
    return r;
}

esp_err_t flora_net_connect(const flora_net_cfg_t *cfg)
{
    esp_err_t err = connect_chain(cfg);
    s_ready = true;
    return err;
}

/* ---- stan i zmiana sieci na zywo ---- */

void flora_net_get_info(flora_net_info_t *out)
{
    out->ready      = s_ready;
    out->configured = s_configured;
    out->wifi       = flora_wifi_is_connected();
    out->server     = flora_mqtt_is_connected();
    out->id         = s_rep.id;
    strcpy(out->ssid, s_rep.ssid);
}

bool flora_net_forget(void)
{
    static const char *const keys[] = {
        FLORA_NVS_WIFI_SSID, FLORA_NVS_WIFI_PASS, FLORA_NVS_WIFI_PREV_SSID, FLORA_NVS_WIFI_PREV_PASS,
    };
    flora_store_t h;
    bool any = false;
    if (flora_store_open(FLORA_NVS_NS_NET, &h) == ESP_OK) {
        for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++) {
            /* erase_key zwraca ESP_OK takze dla brakujacego klucza, a od wyniku
             * zalezy restart glowicy - stad sprawdzenie tresci. */
            char v[65];
            flora_store_get_str(h, keys[i], v, sizeof v, "");
            any |= v[0] && flora_store_erase_key(h, keys[i]) == ESP_OK;
        }
        flora_store_close(h);
    }
    return any;
}

bool flora_net_saved(char ssid[33], char pass[65])
{
    ssid[0] = pass[0] = 0;
    flora_store_t h;
    if (!s_ready || flora_store_open(FLORA_NVS_NS_NET, &h) != ESP_OK) {
        return false;
    }
    flora_store_get_str(h, FLORA_NVS_WIFI_SSID, ssid, 33, "");
    flora_store_get_str(h, FLORA_NVS_WIFI_PASS, pass, 65, "");
    flora_store_close(h);
    return ssid[0] && strcmp(ssid, s_ssid) == 0 && strcmp(pass, s_pass) == 0;
}

esp_err_t flora_net_join(const char *ssid, const char *pass, const char **fail)
{
    *fail = "none";
    if (!s_ready || !take()) {
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t err = flora_wifi_set_network(ssid, pass);
    if (err == ESP_OK) {
        /* Zle haslo widac po kilku odmowach, nie trzeba czekac do konca. */
        err = ESP_ERR_TIMEOUT;
        for (int i = 0; i < JOIN_MS / 250; i++) {
            flora_wifi_info_t w = { 0 };
            flora_wifi_get_info(&w);
            if (flora_wifi_is_connected()) {
                err = ESP_OK;
                break;
            }
            if (w.attempt >= 4) {
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(250));
        }
    }
    if (err == ESP_OK) {
        /* Zapis dopiero teraz: w NVS nigdy nie ma sieci, ktora nie dziala. */
        flora_store_t h;
        err = flora_store_open(FLORA_NVS_NS_NET, &h);
        if (err == ESP_OK) {
            err = flora_store_set_str(h, FLORA_NVS_WIFI_SSID, ssid);
            if (err == ESP_OK) {
                err = flora_store_set_str(h, FLORA_NVS_WIFI_PASS, pass);
            }
            flora_store_close(h);
        }
        strlcpy(s_ssid, ssid, sizeof s_ssid);
        strlcpy(s_pass, pass, sizeof s_pass);
        json_copy(s_rep.ssid, sizeof s_rep.ssid, ssid);
        json_copy(s_rep.want, sizeof s_rep.want, ssid);
        s_rep.src    = "nvs";
        s_rep.id     = esp_random();
        s_configured = true;
        s_joined     = true;      /* "sprawdzona" dopiero, gdy doprowadzi do brokera */
    } else {
        *fail = wifi_fail();
        flora_wifi_set_network(s_ssid, s_pass);
    }
    ESP_LOGI(TAG, "zmiana sieci na \"%s\": %s", ssid, err == ESP_OK ? "ok" : *fail);
    s_busy = false;
    return err;
}

/* ---- skan sieci ---- */

#define SCAN_MAX 20

/** Nazwa do JSON bez zmian tresci: klient odesle ja jako wifi_ssid. */
static bool json_ssid(char *out, size_t cap, const char *in)
{
    size_t n = 0;
    for (; *in; in++) {
        if ((unsigned char)*in < 0x20 || n + 3 > cap) {
            return false;
        }
        if (*in == '"' || *in == '\\') {
            out[n++] = '\\';
        }
        out[n++] = *in;
    }
    out[n] = 0;
    return true;
}

size_t flora_net_aps_json(char *buf, size_t cap, const flora_wifi_ap_t *aps, size_t n,
                          size_t from, size_t *next)
{
    size_t len = 0;
    buf[0] = 0;
    for (*next = from; *next < n; (*next)++) {
        const flora_wifi_ap_t *a = &aps[*next];
        char ssid[68], item[112];
        if (!json_ssid(ssid, sizeof ssid, a->ssid)) {
            continue;
        }
        size_t k = (size_t)snprintf(item, sizeof item, "%s{\"ssid\":\"%s\",\"rssi\":%d,\"ok\":%s}",
                                    len ? "," : "", ssid, a->rssi, a->ok ? "true" : "false");
        if (len + k >= cap) {
            break;
        }
        memcpy(buf + len, item, k + 1);
        len += k;
    }
    return len;
}

esp_err_t flora_net_scan_wait(flora_wifi_ap_t *aps, size_t cap, size_t *n)
{
    *n = 0;
    if (!s_ready || !take()) {
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t err = flora_wifi_scan(aps, cap, n);
    s_busy = false;
    return err;
}

static void scan_task(void *arg)
{
    /* Statyczne, bo skan jest tylko jeden naraz (take). */
    static flora_wifi_ap_t aps[SCAN_MAX];
    static char buf[SCAN_MAX * 104 + 16];
    size_t n = 0;
    esp_err_t err = flora_wifi_scan(aps, SCAN_MAX, &n);
    int len;
    if (err != ESP_OK) {
        len = snprintf(buf, sizeof buf, "{\"err\":\"%s\"}", esp_err_to_name(err));
    } else {
        len = snprintf(buf, sizeof buf, "{\"aps\":[");
        len += (int)flora_net_aps_json(buf + len, sizeof buf - len - 2, aps, n, 0, &(size_t){ 0 });
        len += snprintf(buf + len, sizeof buf - len, "]}");
    }
    /* _live: wynik skanu nie ma czego szukac w buforze telemetrii. */
    flora_mqtt_publish_live("wifi_scan", buf, (size_t)len, 1, false);
    ESP_LOGI(TAG, "skan WiFi: %u sieci (%s)", (unsigned)n, esp_err_to_name(err));
    s_busy = false;
    vTaskDelete(NULL);
}

esp_err_t flora_net_scan(void)
{
    if (!s_ready || !take()) {
        return ESP_ERR_INVALID_STATE;
    }
    if (xTaskCreate(scan_task, "skan_wifi", 5120, NULL, 3, NULL) != pdPASS) {
        s_busy = false;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
