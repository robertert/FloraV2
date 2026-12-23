/**
 * @file head_camnet.h
 * @brief Siec dla modulu kamery przeszkod: glowica daje mu WiFi i login robota
 *        po kablu i wlacza jego radio na zadanie (headcmd/cam_wifi <s>).
 */
#pragma once

#include "esp_err.h"

/** Po head_links_init(). */
void head_camnet_start(void);

/** "<sekundy>" 60-3600 albo "0". ESP_ERR_INVALID_STATE, gdy modul nie odpowiada. */
esp_err_t head_camnet_cmd(const char *arg);
