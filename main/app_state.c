#include "app_state.h"
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_timer.h"

static app_state_t s_state;
static SemaphoreHandle_t s_mtx;

void app_state_init(void)
{
    memset(&s_state, 0, sizeof(s_state));
    s_state.batt_percent = -1;
    s_mtx = xSemaphoreCreateMutex();
}

app_state_t *app_state_lock(void)
{
    xSemaphoreTake(s_mtx, portMAX_DELAY);
    return &s_state;
}

void app_state_unlock(void)
{
    xSemaphoreGive(s_mtx);
}

void app_state_get(app_state_t *out)
{
    xSemaphoreTake(s_mtx, portMAX_DELAY);
    *out = s_state;
    xSemaphoreGive(s_mtx);
}

uint32_t app_millis(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}
