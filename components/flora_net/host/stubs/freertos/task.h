#pragma once
#define pdMS_TO_TICKS(x) (x)
#define pdPASS 1
/* Zadanie wykonuje sie od razu, w miejscu. */
static inline int xTaskCreate(void (*fn)(void *), const char *n, int st, void *a, int p, void *h)
{ (void)n; (void)st; (void)p; (void)h; fn(a); return pdPASS; }
static inline void vTaskDelete(void *t) { (void)t; }
static inline void vTaskDelay(int t) { (void)t; }
