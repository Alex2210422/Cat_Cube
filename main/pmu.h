// Контроллер питания AXP2101: батарея, зарядка, USB.
#pragma once
#include "esp_err.h"
#ifdef __cplusplus
extern "C" {
#endif

// Запуск: настройка зарядки и измерений. Требует уже запущенную шину I2C (bsp_i2c_init).
esp_err_t pmu_init(void);
// Прочитать показания и записать в app_state (вызывать раз в несколько секунд)
void pmu_poll(void);

#ifdef __cplusplus
}
#endif
