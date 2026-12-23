#pragma once
#include <stdio.h>
#define ESP_LOGI(t, ...) ((void)(t), (void)snprintf(NULL, 0, __VA_ARGS__))
#define ESP_LOGW ESP_LOGI
#define ESP_LOGE ESP_LOGI
