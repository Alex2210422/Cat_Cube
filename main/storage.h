// Хранилище файлов: карта microSD (если вставлена) или встроенная флеш-память.
#pragma once
#include <stdbool.h>
#include "esp_err.h"

esp_err_t storage_init(void);
// Корневая папка для файлов, например "/sdcard" или "/data"
const char *storage_root(void);
// Обновить свободное/всего место в app_state
void storage_update_usage(void);
