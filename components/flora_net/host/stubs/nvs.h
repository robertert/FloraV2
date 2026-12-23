#pragma once
#include <stddef.h>
#include "esp_err.h"
typedef int nvs_handle_t;
#define NVS_READONLY 0
esp_err_t nvs_open_from_partition(const char *part, const char *ns, int mode, nvs_handle_t *h);
esp_err_t nvs_get_str(nvs_handle_t h, const char *key, char *out, size_t *len);
static inline void nvs_close(nvs_handle_t h) { (void)h; }
