#include "storage.h"
#include <string.h>
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "ff.h"
#include "bsp/esp-bsp.h"
#include "app_state.h"

static const char *TAG = "storage";
#define FLASH_MOUNT "/data"
#define FLASH_LABEL "storage"

static const char *s_root = NULL;
static wl_handle_t s_wl = WL_INVALID_HANDLE;

esp_err_t storage_init(void)
{
    bool sd = false;
    if (bsp_sdcard_mount() == ESP_OK) {
        s_root = BSP_SD_MOUNT_POINT;
        sd = true;
        ESP_LOGI(TAG, "Файлы на карте microSD");
    } else {
        const esp_vfs_fat_mount_config_t cfg = {
            .format_if_mount_failed = true,
            .max_files = 6,
            .allocation_unit_size = 4096,
        };
        esp_err_t err = esp_vfs_fat_spiflash_mount_rw_wl(FLASH_MOUNT, FLASH_LABEL, &cfg, &s_wl);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Не удалось подключить память: %s", esp_err_to_name(err));
            return err;
        }
        s_root = FLASH_MOUNT;
        ESP_LOGI(TAG, "Файлы во встроенной памяти");
    }
    app_state_t *st = app_state_lock();
    st->storage_ok = true;
    st->storage_sd = sd;
    app_state_unlock();
    storage_update_usage();
    return ESP_OK;
}

const char *storage_root(void)
{
    return s_root;
}

void storage_update_usage(void)
{
    if (!s_root) return;
    uint64_t total = 0, freeb = 0;
    if (esp_vfs_fat_info(s_root, &total, &freeb) != ESP_OK) return;
    app_state_t *st = app_state_lock();
    st->storage_total = total;
    st->storage_free = freeb;
    app_state_unlock();
}
