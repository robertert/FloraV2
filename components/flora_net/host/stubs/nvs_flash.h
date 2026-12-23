#pragma once
#include "esp_err.h"
esp_err_t nvs_flash_init_partition(const char *part);
static inline esp_err_t nvs_flash_deinit_partition(const char *part) { (void)part; return ESP_OK; }
