// Часы кубика: время с телефона или из интернета, хранится в микросхеме часов PCF85063
// (на плате есть), поэтому не сбрасывается после перезагрузки.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

void clock_init(void);                    // после bsp_i2c_init(): часовой пояс из памяти + время из PCF85063
bool clock_local(struct tm *out);         // местное время; false — время ещё не задано
int  clock_tz_min(void);                  // смещение от UTC в минутах
void clock_set(int64_t epoch_s, bool set_time, int tz_min, bool set_tz);
void clock_sntp_synced(void);             // вызывается после синхронизации по интернету

#ifdef __cplusplus
}
#endif
