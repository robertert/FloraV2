/**
 * @file hub_spool.h
 * @brief Bufor telemetrii na czas braku polaczenia (wymaganie T-04).
 *
 * WLACZONY DOMYSLNIE (spool_en = 1, hub_autocfg.h): tylko zapisuje pomiary.
 *
 * Bez polaczenia z brokerem publikacje z listy (zasilanie, gleba,
 * temperatura, woda, poza, pogoda i swiatlo z glowicy) ida do partycji
 * flash "spool" (hub/partitions.csv), kazdy temat najwyzej raz na spool_s.
 * Przezywa reset, deep sleep i zanik zasilania (flora_spool.h). Przy pelnym
 * buforze gina najstarsze rekordy.
 *
 * Po polaczeniu zadanie wysylki oddaje zaleglosci partiami, QoS 1, na
 * buf/<temat> z polem "ts" (czas pomiaru, unix ms). Telegraf ma na to osobne
 * wejscie i zapisuje punkty z tym czasem w tych samych seriach co na zywo
 * (tools/telemetry/telegraf.conf). Partia jest oznaczana jako wyslana dopiero
 * po potwierdzeniu wszystkiego przez broker; przy zerwaniu idzie jeszcze raz,
 * a duplikat InfluxDB po prostu nadpisuje.
 *
 * Stan na tele/spool co 10 s (przy polaczeniu): pending, stored, sent,
 * dropped, bad, no_time, errors, oldest_s.
 *
 * Bez partycji (stara tablica partycji, wgrana przez OTA) modul sie nie
 * wlacza i telemetria dziala jak dawniej - tablice wgrywa sie tylko kablem.
 */
#pragma once

#include <stdbool.h>
#include "esp_err.h"

/** Wolac przed hub_telemetry_start. ESP_ERR_NOT_FOUND = brak partycji. */
esp_err_t hub_spool_start(void);

/** Bufor dziala (partycja jest, odplyw w flora_mqtt ustawiony). */
bool hub_spool_ready(void);

/** Jest polaczenie i trwa wysylka zaleglosci (najwyzej HUB_SPOOL_DRAIN_MAX_S
 *  od polaczenia) - nie zasypiac. */
bool hub_spool_draining(void);

#define HUB_SPOOL_DRAIN_MAX_S 60
