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
#include "flora_wifi.h"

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
void flora_wifi_get_info(flora_wifi_info_t *o) { memset(o, 0, sizeof *o); o->reason = s_reason; }
const char *flora_wifi_reason_str(uint8_t r) { (void)r; return ""; }

/* ---- MQTT ---- */
static bool s_mqtt_up, s_server_down;
static flora_mqtt_cfg_t s_mcfg;
static char s_uri[96], s_mpass[65];
static char s_net[256];       /* ostatni raport */

static bool broker_ok(void)
{
    if (!s_mqtt_up || s_cur < 0) { return false; }
    if (strcmp(s_mcfg.uri, "mqtt://mac") == 0) { return s_air[s_cur].mac; }
    return strcmp(s_mcfg.uri, "mqtts://serwer") == 0 && s_air[s_cur].internet && !s_server_down &&
           s_mcfg.password && strcmp(s_mcfg.password, "tajne") == 0;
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
    reset();                                        /* swiezy NVS, tylko hotspot */
    air(0, "hotspot", "hotspot-haslo", true, false);
    CHECK(boot() == ESP_OK && rep("nvs", "none", "hotspot"));
    memset(s_nvs, 0, sizeof s_nvs);                 /* bez hasla brokera: Mac */
    s_air[0].mac = true;
    CHECK(boot() == ESP_OK && rep("local", "broker", "hotspot"));
    /* Hotspot jako zapas nie moze zostac "sprawdzona siecia" zamiast domu. */
    reset();
    air(0, "hotspot", "hotspot-haslo", true, false);
    put("wifi_ssid", "dom"); put("wifi_pass", "domowe-haslo");
    put("wifi_prev_ssid", "dom"); put("wifi_prev_pass", "domowe-haslo");
    CHECK(boot() == ESP_OK && rep("default", "no_ap", "hotspot"));
    CHECK(strcmp(get("wifi_prev_ssid"), "dom") == 0);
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

    /* Serwer lezy, hotspot jest: w tle dalej dom z serwerem, nie Mac. */
    reset();
    air(0, "dom", "domowe-haslo", true, false);
    air(1, "hotspot", "hotspot-haslo", true, false);
    s_server_down = true;
    put("wifi_ssid", "dom"); put("wifi_pass", "domowe-haslo");
    CHECK(boot() != ESP_OK && s_mqtt_up && strcmp(s_wcfg.ssid, "dom") == 0);
    CHECK(strcmp(s_mcfg.uri, "mqtts://serwer") == 0);

    /* Bez hasla brokera zostaje broker lokalny. */
    reset();
    memset(s_nvs, 0, sizeof s_nvs);
    CHECK(boot() != ESP_OK && s_mqtt_up && strcmp(s_mcfg.uri, "mqtt://mac") == 0);
}
static void test_escape(void)
{
    reset();
    air(0, "a\"b\\c", "domowe-haslo", true, false);
    put("wifi_ssid", "a\"b\\c"); put("wifi_pass", "domowe-haslo");
    CHECK(boot() == ESP_OK && rep("nvs", "none", "a'b'c"));
}

int main(void)
{
    test_change(); test_no_internet(); test_default(); test_background(); test_escape();
    printf("WYNIK: %s\n", s_bad ? "BLEDY" : "OK");
    return s_bad != 0;
}
