/**
 * @file hub_button.h
 * @brief Przycisk BOOT (GPIO0) i dioda RGB: ponowna konfiguracja i reset.
 *
 * Trzymany podczas pracy robota; liczy sie chwila PUSZCZENIA:
 *   3-10 s   Bluetooth na 10 min (hub_ble.h), nic nie znika
 *   10-30 s  reset: WiFi, przelaczniki i progi autonomii, mapa palikow, poza,
 *            wspolrzedne i bufor telemetrii. Zostaja kalibracje, login do
 *            serwera, kod parowania i dane z produkcji. Glowica zapomina
 *            swoje WiFi po restarcie (hub_headwifi.h).
 *   dluzej   nic - to raczej zwarcie albo program na USB trzymajacy linie
 * Dopiero po puszczeniu, bo restart z wcisnietym BOOT wchodzi w tryb wgrywania.
 *
 * Dioda: trzymanie od 3 s niebieska, od 10 s czerwona, od 30 s gasnie;
 * miga na niebiesko = czeka na telefon; czerwona po restarcie = kasuje.
 */
#pragma once

#include "esp_err.h"

/**
 * Konczy reset zlecony przed restartem. Zaraz po flora_store_init, zanim
 * ktokolwiek przeczyta ustawienia. Zwykle nic nie robi.
 */
void hub_button_finish_reset(void);

/** Zaczyna pilnowac przycisku. */
esp_err_t hub_button_start(void);
