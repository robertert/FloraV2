#pragma once
#define pdMS_TO_TICKS(x) (x)
static inline void vTaskDelay(int t) { (void)t; }
