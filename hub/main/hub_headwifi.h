/**
 * @file hub_headwifi.h
 * @brief Przekazuje glowicy siec WiFi bryly (FLORA_MSG_WIFI).
 *
 * Glowica nie ma Bluetooth, wiec bez tego po zmianie WiFi zostalaby w starej
 * sieci. Wysylka po podniesieniu lacza i po zmianie sieci, dopiero gdy bryla ma
 * przez te siec serwer. Glowica zmienia siec tylko, gdy ma inna (head_net.h).
 */
#pragma once

/** Co sekunde z zadania autonomii. Blokuje do 0,5 s, gdy glowica nie odpowiada. */
void hub_headwifi_tick(void);
