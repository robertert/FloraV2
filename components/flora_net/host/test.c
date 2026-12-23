/**
 * Lancuch polaczen flora_net.c na udawanym WiFi i brokerze. Blad tutaj odcina
 * robota od sieci, a naprawa jest wtedy tylko kablem.
 */
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "flora_mqtt.h"
#include "flora_net.h"
#include "flora_store.h"
#include "flora_id.h"
#include "flora_wifi.h"
#include "nvs.h"

static int s_bad;
#define CHECK(c) do { if (!(c)) { printf("FAIL  %s:%d  %s\n", __func__, __LINE__, #c); s_bad++; } } while (0)

/* ---- NVS ---- */
static struct { char k[24], v[100]; } s_nvs[16];
static int s_writes;
static int slot(const char *k)
{
    int i = 0;
    while (s_nvs[i].k[0] && strcmp(s_nvs[i].k, k)) { i++; }
    return i;
}
static void put(const char *k, const char *v)
{
    int i = slot(k);
    snprintf(s_nvs[i].k, sizeof s_nvs[i].k, "%s", k);
    snprintf(s_nvs[i].v, sizeof s_nvs[i].v, "%s", v);
}
static const char *get(const char *k) { return s_nvs[slot(k)].v; }

esp_err_t flora_store_open(const char *ns, flora_store_t *out) { (void)ns; memset(out, 0, sizeof *out); return ESP_OK; }
void flora_store_close(flora_store_t h) { (void)h; }
esp_err_t flora_store_get_str(flora_store_t h, const char *k, char *out, size_t cap, const char *def)
{
    (void)h;
    int i = slot(k);
    snprintf(out, cap, "%s", s_nvs[i].k[0] ? s_nvs[i].v : def);
    return ESP_OK;
}
esp_err_t flora_store_set_str(flora_store_t h, const char *k, const char *v)
{
    (void)h;
    CHECK(strlen(k) <= 15);   /* limit dlugosci klucza w NVS */
    s_writes++;
    put(k, v);
    return ESP_OK;
}
esp_err_t flora_store_erase_key(flora_store_t h, const char *k)
{
    (void)h;
    int i = slot(k);
    if (s_nvs[i].k[0]) { snprintf(s_nvs[i].k, sizeof s_nvs[i].k, "(skasowany %d)", i); }
    return ESP_OK;
}

/* ---- partycja z produkcji (flora_id.c); NULL = nie ma jej ---- */
static const char *s_serial, *s_fpass, *s_fpop;
esp_err_t nvs_flash_init_partition(const char *p)
{ CHECK(strcmp(p, "fctry") == 0); return s_serial ? ESP_OK : ESP_ERR_NOT_FOUND; }
esp_err_t nvs_open_from_partition(const char *p, const char *ns, int m, nvs_handle_t *h)
{ (void)p; (void)m; CHECK(strcmp(ns, "id") == 0); *h = 1; return ESP_OK; }
esp_err_t nvs_get_str(nvs_handle_t h, const char *k, char *out, size_t *len)
{
    (void)h;
    const char *v = strcmp(k, "serial") == 0 ? s_serial : strcmp(k, "pass") == 0 ? s_fpass :
                    strcmp(k, "pop") == 0 ? s_fpop : NULL;
    if (!v) { return ESP_ERR_NOT_FOUND; }
    if (strlen(v) >= *len) { return ESP_FAIL; }
    strcpy(out, v);
    return ESP_OK;
}

uint32_t esp_random(void) { return 0xabcd; }

/* ---- WiFi: sieci w zasiegu ---- */
static struct { const char *ssid, *pass; bool internet, mac; } s_air[4];
static int s_cur;             /* polaczona siec, -1 = zadna */
static bool s_wifi_up;
static flora_wifi_cfg_t s_wcfg;
static uint8_t s_reason;

static void wifi_scan(void)
{
    s_cur = -1;
    s_reason = 201;
    for (int i = 0; i < 4 && s_air[i].ssid; i++) {
        if (strcmp(s_air[i].ssid, s_wcfg.ssid) == 0) {
            if (strcmp(s_air[i].pass, s_wcfg.password) == 0) { s_cur = i; return; }
            s_reason = 15;
        }
    }
}
esp_err_t flora_wifi_init(const flora_wifi_cfg_t *cfg)
{
    CHECK(!s_wifi_up);
    s_wcfg = *cfg; s_wifi_up = true;
    wifi_scan();
    return ESP_OK;
}
esp_err_t flora_wifi_deinit(void) { s_wifi_up = false; s_cur = -1; return ESP_OK; }
esp_err_t flora_wifi_wait_connected(uint32_t ms) { (void)ms; return s_cur >= 0 ? ESP_OK : ESP_ERR_TIMEOUT; }
void flora_wifi_get_info(flora_wifi_info_t *o)
{ memset(o, 0, sizeof *o); o->reason = s_reason; o->attempt = s_cur < 0 ? 4 : 0; }
bool flora_wifi_is_connected(void) { return s_cur >= 0; }
esp_err_t flora_wifi_set_network(const char *ssid, const char *pass)
{
    CHECK(s_wifi_up);
    snprintf(s_wcfg.ssid, sizeof s_wcfg.ssid, "%s", ssid);
    snprintf(s_wcfg.password, sizeof s_wcfg.password, "%s", pass);
    wifi_scan();
    return ESP_OK;
}
const char *flora_wifi_reason_str(uint8_t r) { (void)r; return ""; }

/* ---- MQTT ---- */
static bool s_mqtt_up, s_server_down;
static flora_mqtt_cfg_t s_mcfg;
static char s_uri[96], s_mpass[65], s_user[33], s_base[40], s_client[48];
static const char *s_want_user = "robot1", *s_want_pass = "tajne";   /* konto na serwerze */
static char s_net[256];       /* ostatni raport */

static bool broker_ok(void)
{
    if (!s_mqtt_up || s_cur < 0) { return false; }
    if (strcmp(s_mcfg.uri, "mqtt://mac") == 0) { return s_air[s_cur].mac; }
    return strcmp(s_mcfg.uri, "mqtts://serwer") == 0 && s_air[s_cur].internet && !s_server_down &&
           s_mcfg.password && strcmp(s_user, s_want_user) == 0 &&
           strcmp(s_mcfg.password, s_want_pass) == 0;
}
esp_err_t flora_mqtt_init(const flora_mqtt_cfg_t *cfg)
{
    CHECK(!s_mqtt_up);
    s_mcfg = *cfg; s_mqtt_up = true;
    /* Kopie jak w ESP-MQTT: bufory wywolujacego znikaja po flora_net_connect. */
    snprintf(s_uri, sizeof s_uri, "%s", cfg->uri);
    s_mcfg.uri = s_uri;
    if (cfg->password) {
        snprintf(s_mpass, sizeof s_mpass, "%s", cfg->password);
        s_mcfg.password = s_mpass;
    }
    snprintf(s_user, sizeof s_user, "%s", cfg->username ? cfg->username : "");
    snprintf(s_base, sizeof s_base, "%s", cfg->base_topic);
    snprintf(s_client, sizeof s_client, "%s", cfg->client_id);
    if (broker_ok()) { s_mcfg.on_state(true, NULL); }
    return ESP_OK;
}
esp_err_t flora_mqtt_deinit(void) { s_mqtt_up = false; return ESP_OK; }
bool flora_mqtt_is_connected(void) { return broker_ok(); }
esp_err_t flora_mqtt_publish_str(const char *t, const char *x, int q, bool r)
{ (void)t; (void)x; (void)q; (void)r; return ESP_OK; }
esp_err_t flora_mqtt_publish_fmt(const char *t, int q, bool r, const char *fmt, ...)
{
    CHECK(strcmp(t, "net") == 0 && q == 1 && r);
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(s_net, sizeof s_net, fmt, ap);
    va_end(ap);
    CHECK(n > 0 && n < (int)sizeof s_net);
    return ESP_OK;
}

static char s_scan[4096];
esp_err_t flora_mqtt_publish_live(const char *t, const void *d, size_t len, int q, bool r)
{
    CHECK(strcmp(t, "wifi_scan") == 0 && q == 1 && !r && len < sizeof s_scan);
    memcpy(s_scan, d, len);
    s_scan[len] = 0;
    return ESP_OK;
}
static flora_wifi_ap_t s_found[20];
static size_t s_nfound;
static esp_err_t s_scan_err;
esp_err_t flora_wifi_scan(flora_wifi_ap_t *out, size_t cap, size_t *n)
{
    CHECK(cap >= s_nfound);
    memcpy(out, s_found, s_nfound * sizeof *out);
    *n = s_nfound;
    return s_scan_err;
}

/* ---- scenariusze ---- */
static void reset(void)
{
    memset(s_nvs, 0, sizeof s_nvs); memset(s_air, 0, sizeof s_air);
    s_net[0] = 0; s_writes = 0; s_server_down = false; s_cur = -1; s_wifi_up = s_mqtt_up = false;
    put("mqtt_pass", "tajne");
}
static void air(int i, const char *ssid, const char *pass, bool internet, bool mac)
{ s_air[i].ssid = ssid; s_air[i].pass = pass; s_air[i].internet = internet; s_air[i].mac = mac; }
static esp_err_t boot(void)
{
    s_wifi_up = s_mqtt_up = false; s_net[0] = 0;
    flora_net_cfg_t cfg = { .client_id = "flora-hub" };
    return flora_net_connect(&cfg);
}
static bool rep(const char *src, const char *fail, const char *ssid)
{
    char a[40], b[40], c[60];
    snprintf(a, sizeof a, "\"src\":\"%s\"", src);
    snprintf(b, sizeof b, "\"fail\":\"%s\"", fail);
    snprintf(c, sizeof c, "\"ssid\":\"%s\"", ssid);
    bool ok = strstr(s_net, a) && strstr(s_net, b) && strstr(s_net, c);
    if (!ok) { printf("      raport: %s\n", s_net); }
    return ok;
}

static void test_change(void)
{
    reset();
    air(0, "dom", "domowe-haslo", true, false);
    air(1, "nowa", "nowe-haslo", true, false);
    put("wifi_ssid", "dom"); put("wifi_pass", "domowe-haslo");
    CHECK(boot() == ESP_OK && rep("nvs", "none", "dom"));
    CHECK(strcmp(get("wifi_prev_ssid"), "dom") == 0);
    int w = s_writes;
    CHECK(boot() == ESP_OK && s_writes == w);      /* bez zmian nie pisze do flasha */

    put("wifi_ssid", "nowa"); put("wifi_pass", "literowka");
    CHECK(boot() == ESP_OK && rep("prev", "auth", "dom"));
    CHECK(strstr(s_net, "\"want\":\"nowa\"") != NULL);
    CHECK(strcmp(get("wifi_prev_ssid"), "dom") == 0);

    put("wifi_ssid", "nie-ma-takiej");
    CHECK(boot() == ESP_OK && rep("prev", "no_ap", "dom"));

    put("wifi_ssid", "nowa"); put("wifi_pass", "nowe-haslo");
    CHECK(boot() == ESP_OK && rep("nvs", "none", "nowa"));
    CHECK(strcmp(get("wifi_prev_ssid"), "nowa") == 0);
}
static void test_no_internet(void)
{
    reset();
    air(0, "dom", "domowe-haslo", true, false);
    air(1, "nowa", "nowe-haslo", false, false);
    put("wifi_prev_ssid", "dom"); put("wifi_prev_pass", "domowe-haslo");
    put("wifi_ssid", "nowa"); put("wifi_pass", "nowe-haslo");
    CHECK(boot() == ESP_OK && rep("prev", "broker", "dom"));
}
static void test_default(void)
{
    /* Zly adres serwera ustawiony zdalnie: ta sama siec, adres z firmware. */
    reset();
    air(0, "dom", "domowe-haslo", true, false);
    put("wifi_ssid", "dom"); put("wifi_pass", "domowe-haslo"); put("mqtt_uri", "mqtts://literowka");
    CHECK(boot() == ESP_OK && rep("default", "broker", "dom"));
    CHECK(strcmp(get("wifi_prev_ssid"), "dom") == 0);
    /* Zly adres i zle WiFi naraz: poprzednia siec i adres z firmware. */
    put("wifi_ssid", "nowa"); put("wifi_pass", "literowka");
    CHECK(boot() == ESP_OK && rep("default", "no_ap", "dom"));
    CHECK(strcmp(get("wifi_prev_ssid"), "dom") == 0);
    /* Zly adres, a nowa siec bez internetu. */
    air(1, "nowa", "literowka", false, false);
    CHECK(boot() == ESP_OK && rep("default", "broker", "dom"));
}
static void test_dev_broker(void)
{
    /* Broker na Macu tylko w buildzie deweloperskim. */
    reset();
    air(0, "dom", "domowe-haslo", false, true);
    put("wifi_ssid", "dom"); put("wifi_pass", "domowe-haslo");
#if CONFIG_FLORA_DEV_BROKER
    CHECK(boot() == ESP_OK && rep("local", "broker", "dom"));
#else
    CHECK(boot() != ESP_OK && s_mqtt_up && strcmp(s_mcfg.uri, "mqtts://serwer") == 0);
#endif
}
static void test_background(void)
{
    /* Router wstaje pozniej niz robot: w tle ma byc dom, a klient MQTT uruchomiony. */
    reset();
    put("wifi_ssid", "dom"); put("wifi_pass", "domowe-haslo");
    put("wifi_prev_ssid", "dom"); put("wifi_prev_pass", "domowe-haslo");
    CHECK(boot() != ESP_OK);
    CHECK(s_wifi_up && s_mqtt_up && strcmp(s_wcfg.ssid, "dom") == 0);
    air(0, "dom", "domowe-haslo", true, false);
    wifi_scan();
    CHECK(broker_ok());

    /* Zle nowe dane i brak sieci: w tle ta, ktora dzialala. */
    reset();
    put("wifi_ssid", "nowa"); put("wifi_pass", "literowka");
    put("wifi_prev_ssid", "dom"); put("wifi_prev_pass", "domowe-haslo");
    CHECK(boot() != ESP_OK && s_mqtt_up && strcmp(s_wcfg.ssid, "dom") == 0);

    /* Serwer lezy: w tle dom z serwerem. */
    reset();
    air(0, "dom", "domowe-haslo", true, false);
    s_server_down = true;
    put("wifi_ssid", "dom"); put("wifi_pass", "domowe-haslo");
    CHECK(boot() != ESP_OK && s_mqtt_up && strcmp(s_wcfg.ssid, "dom") == 0);
    CHECK(strcmp(s_mcfg.uri, "mqtts://serwer") == 0);
    s_server_down = false;
    CHECK(broker_ok());
}
static void test_escape(void)
{
    reset();
    air(0, "a\"b\\c", "domowe-haslo", true, false);
    put("wifi_ssid", "a\"b\\c"); put("wifi_pass", "domowe-haslo");
    CHECK(boot() == ESP_OK && rep("nvs", "none", "a'b'c"));
}

static void test_scan(void)
{
    s_nfound = 3;
    s_found[0] = (flora_wifi_ap_t){ "dom \"5\" \\", -50, true };
    s_found[1] = (flora_wifi_ap_t){ "zly\n", -60, true };
    s_found[2] = (flora_wifi_ap_t){ "hotel", -70, false };
    CHECK(flora_net_scan() == ESP_OK);
    CHECK(strcmp(s_scan, "{\"aps\":[{\"ssid\":\"dom \\\"5\\\" \\\\\",\"rssi\":-50,\"ok\":true},"
                         "{\"ssid\":\"hotel\",\"rssi\":-70,\"ok\":false}]}") == 0);
    /* Najgorszy przypadek: komplet nazw z samych cudzyslowow miesci sie caly. */
    s_nfound = 20;
    for (int i = 0; i < 20; i++) {
        memset(s_found[i].ssid, '"', 32);
        s_found[i].ssid[32] = 0; s_found[i].rssi = -100; s_found[i].ok = false;
    }
    CHECK(flora_net_scan() == ESP_OK && strcmp(s_scan + strlen(s_scan) - 3, "}]}") == 0);
    s_nfound = 0;
    CHECK(flora_net_scan() == ESP_OK && strcmp(s_scan, "{\"aps\":[]}") == 0);
    s_scan_err = ESP_FAIL;
    CHECK(flora_net_scan() == ESP_OK && strcmp(s_scan, "{\"err\":\"blad\"}") == 0);
}

static void test_join(void)
{
    const char *fail;
    flora_net_info_t n;
    reset();                                        /* nowy robot: nic nie ustawione */
    CHECK(boot() == ESP_ERR_NOT_FOUND && s_wifi_up && s_mqtt_up && s_wcfg.ssid[0] == 0);
    char ssid[33], pass[65];
    CHECK(!flora_net_saved(ssid, pass));
    flora_net_get_info(&n);
    CHECK(n.ready && !n.configured && !n.wifi && !n.server);

    air(0, "dom", "domowe-haslo", true, false);
    air(1, "bez-netu", "inne-haslo", false, false);
    CHECK(flora_net_join("dom", "literowka", &fail) != ESP_OK && strcmp(fail, "auth") == 0);
    CHECK(flora_net_join("nie-ma", "domowe-haslo", &fail) != ESP_OK && strcmp(fail, "no_ap") == 0);
    CHECK(get("wifi_ssid")[0] == 0);                /* zlej sieci nie zapisujemy */
    CHECK(s_wcfg.ssid[0] == 0);                     /* i nie probujemy jej w kolko */

    CHECK(flora_net_join("dom", "domowe-haslo", &fail) == ESP_OK);
    CHECK(strcmp(get("wifi_ssid"), "dom") == 0 && get("wifi_prev_ssid")[0] == 0);
    CHECK(s_mqtt_up && broker_ok());                /* ten sam klient MQTT, bez restartu */
    s_mcfg.on_state(true, NULL);
    CHECK(rep("nvs", "none", "dom") && strcmp(get("wifi_prev_ssid"), "dom") == 0);
    flora_net_get_info(&n);
    CHECK(n.configured && n.wifi && n.server && strcmp(n.ssid, "dom") == 0);

    CHECK(flora_net_saved(ssid, pass) && strcmp(ssid, "dom") == 0 && strcmp(pass, "domowe-haslo") == 0);
    put("wifi_pass", "czeka-na-restart");           /* zmiana z apki, jeszcze nie sprawdzona */
    CHECK(!flora_net_saved(ssid, pass));
    put("wifi_pass", "domowe-haslo");

    /* Nieudana zmiana dzialajacej sieci: powrot, w NVS bez zmian. */
    CHECK(flora_net_join("bez-netu", "literowka", &fail) != ESP_OK);
    CHECK(strcmp(s_wcfg.ssid, "dom") == 0 && broker_ok() && strcmp(get("wifi_ssid"), "dom") == 0);

    /* Siec bez internetu zapisuje sie, ale nie zastepuje sprawdzonej. */
    CHECK(flora_net_join("bez-netu", "inne-haslo", &fail) == ESP_OK && !broker_ok());
    CHECK(strcmp(get("wifi_prev_ssid"), "dom") == 0);
    CHECK(boot() == ESP_OK && rep("prev", "broker", "dom"));
    CHECK(!flora_net_saved(ssid, pass));            /* siec zapasowa */
}

static void test_forget(void)
{
    char ssid[33], pass[65];
    reset();
    air(0, "dom", "domowe-haslo", true, false);
    put("wifi_ssid", "dom"); put("wifi_pass", "domowe-haslo");
    CHECK(boot() == ESP_OK && flora_net_forget());
    CHECK(!flora_net_saved(ssid, pass) && !ssid[0] && !pass[0]);
    CHECK(get("wifi_prev_ssid")[0] == 0 && strcmp(get("mqtt_pass"), "tajne") == 0);
    CHECK(!flora_net_forget());                     /* drugi raz: nic do zrobienia */
    flora_net_info_t n;
    boot();
    flora_net_get_info(&n);
    CHECK(!n.configured && !n.wifi);
}

static void test_pages(void)
{
    char buf[128];
    size_t next = 0, seen = 0;
    for (int i = 0; i < 7; i++) { s_found[i] = (flora_wifi_ap_t){ "siec-w-ogrodzie", -50 - i, true }; }
    for (int guard = 0; next < 7 && guard < 10; guard++) {
        size_t len = flora_net_aps_json(buf, sizeof buf, s_found, 7, next, &next);
        CHECK(len == strlen(buf) && buf[0] == '{' && buf[len - 1] == '}');
        for (char *p = buf; (p = strstr(p, "ssid")); p++) { seen++; }
    }
    CHECK(seen == 7 && next == 7);
    CHECK(flora_net_aps_json(buf, sizeof buf, s_found, 7, 99, &next) == 0 && buf[0] == 0);
}

/** Ostatni test: flora_id pamieta numer do konca programu, jak na plytce. */
static void test_id(void)
{
    reset();
    air(0, "dom", "domowe-haslo", true, false);
    put("wifi_ssid", "dom"); put("wifi_pass", "domowe-haslo");
    flora_id_init();                                /* plytka bez partycji: jak dotad */
    CHECK(!flora_id()->factory && boot() == ESP_OK);
    CHECK(strcmp(s_base, "flora/robot1") == 0 && strcmp(s_client, "flora-hub-robot1") == 0);

    /* Uszkodzone dane nie zmieniaja numeru. */
    s_serial = "fl/zly#"; s_fpass = "0123456789abcdef";
    flora_id_init();
    s_serial = "fl-abc234"; s_fpass = "krotkie";
    flora_id_init();
    s_fpass = NULL;
    flora_id_init();
    CHECK(!flora_id()->factory && strcmp(flora_id()->serial, "robot1") == 0);
    CHECK(strcmp(get("mqtt_pass"), "tajne") == 0);

    /* Nowy numer: stary login z NVS nie moze przeslonic hasla z produkcji. */
    char pop[17];
    flora_id_pop(pop, sizeof pop);
    CHECK(pop[0] == 0);
    s_fpass = "0123456789abcdef"; s_fpop = "abcd2345";
    put("mqtt_user", "robot1");
    flora_id_init();
    s_want_user = "fl-abc234"; s_want_pass = s_fpass;
    CHECK(flora_id()->factory && boot() == ESP_OK && rep("nvs", "none", "dom"));
    CHECK(strcmp(s_base, "flora/fl-abc234") == 0 && strcmp(s_client, "flora-hub-fl-abc234") == 0);

    flora_id_pop(pop, sizeof pop);
    CHECK(strcmp(pop, "abcd2345") == 0);
    put("ble_pass", "zmieniony1");
    flora_id_pop(pop, sizeof pop);
    CHECK(strcmp(pop, "zmieniony1") == 0);

    /* Haslo zmienione zdalnie przezywa restart. */
    put("mqtt_pass", "nowe-haslo-serwera"); s_want_pass = "nowe-haslo-serwera";
    flora_id_init();
    CHECK(boot() == ESP_OK && rep("nvs", "none", "dom"));

    /* Literowka w tym hasle: robot wraca na haslo z produkcji w tej samej sieci. */
    put("mqtt_pass", "literowka"); s_want_pass = s_fpass;
    CHECK(boot() == ESP_OK && rep("default", "broker", "dom"));
}

int main(void)
{
    test_change(); test_no_internet(); test_default(); test_dev_broker(); test_background(); test_escape(); test_scan(); test_join(); test_forget(); test_pages(); test_id();
    printf("WYNIK: %s\n", s_bad ? "BLEDY" : "OK");
    return s_bad != 0;
}
