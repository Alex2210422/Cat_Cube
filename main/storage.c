#include "storage.h"
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "esp_partition.h"
#include "wear_levelling.h"
#include "nvs.h"
#include "tinyusb.h"
#include "tinyusb_default_config.h"
#include "tinyusb_msc.h"
#include "app_state.h"

static const char *TAG = "storage";
#define FLASH_MOUNT "/data"
#define FLASH_LABEL "storage"
#define NVS_NS      "usb"

static const char *s_root = NULL;
static wl_handle_t s_wl = WL_INVALID_HANDLE;
static SemaphoreHandle_t s_lock;
static int s_busy = 0;                         // сколько запросов веб-сервера сейчас работают с файлами
static bool s_flash_mode = false;
static tinyusb_msc_storage_handle_t s_msc = NULL;
static volatile bool s_host = false;           // компьютер подключён (USB настроен хостом)
static bool s_on_usb = false;                  // память сейчас у компьютера
static bool s_want_usb = true;                 // отдавать память компьютеру (false после «Обновить»)

static bool load_flash_mode(void)
{
    nvs_handle_t h;
    uint8_t v = 0;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) == ESP_OK) {
        nvs_get_u8(h, "flash", &v);
        nvs_close(h);
    }
    return v != 0;
}

static void usb_event(tinyusb_event_t *event, void *arg)
{
    if (event->id == TINYUSB_EVENT_ATTACHED) s_host = true;
    else if (event->id == TINYUSB_EVENT_DETACHED) s_host = false;
}

// Переключить владельца памяти. Вызывать под s_lock.
static void set_owner(bool usb)
{
    if (usb == s_on_usb || !s_msc) return;
    esp_err_t err = tinyusb_msc_set_storage_mount_point(s_msc, usb ? TINYUSB_MSC_STORAGE_MOUNT_USB : TINYUSB_MSC_STORAGE_MOUNT_APP);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Не удалось переключить память: %s", esp_err_to_name(err));
        return;
    }
    s_on_usb = usb;
    ESP_LOGI(TAG, "%s", usb ? "Память отдана компьютеру" : "Память у кубика");
}

static esp_err_t init_usb_disk(void)
{
    const esp_partition_t *part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_FAT, FLASH_LABEL);
    if (!part) return ESP_ERR_NOT_FOUND;
    esp_err_t err = wl_mount(part, &s_wl);
    if (err != ESP_OK) return err;

    // Переключаем память сами (auto_mount_off), чтобы не выдернуть её во время загрузки файла
    tinyusb_msc_driver_config_t dcfg = { 0 };
    dcfg.user_flags.auto_mount_off = 1;
    err = tinyusb_msc_install_driver(&dcfg);
    if (err != ESP_OK) return err;

    tinyusb_msc_storage_config_t scfg = { 0 };
    scfg.medium.wl_handle = s_wl;
    scfg.mount_point = TINYUSB_MSC_STORAGE_MOUNT_APP;
    scfg.fat_fs.base_path = (char *)FLASH_MOUNT;
    scfg.fat_fs.config.max_files = 6;
    scfg.fat_fs.config.format_if_mount_failed = true;
    scfg.fat_fs.config.allocation_unit_size = 4096;
    err = tinyusb_msc_new_storage_spiflash(&scfg, &s_msc);
    if (err != ESP_OK) return err;

    tinyusb_config_t tcfg = TINYUSB_DEFAULT_CONFIG(usb_event);
    err = tinyusb_driver_install(&tcfg);
    if (err != ESP_OK) ESP_LOGE(TAG, "USB не запустился: %s", esp_err_to_name(err));
    return ESP_OK;      // файлы доступны кубику даже без USB
}

esp_err_t storage_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    s_flash_mode = load_flash_mode();
    esp_err_t err;
    if (s_flash_mode) {
        err = init_usb_disk();
    } else {
        const esp_vfs_fat_mount_config_t cfg = {
            .format_if_mount_failed = true,
            .max_files = 6,
            .allocation_unit_size = 4096,
        };
        err = esp_vfs_fat_spiflash_mount_rw_wl(FLASH_MOUNT, FLASH_LABEL, &cfg, &s_wl);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Не удалось подключить память: %s", esp_err_to_name(err));
        return err;
    }
    s_root = FLASH_MOUNT;
    ESP_LOGI(TAG, "Файлы во встроенной памяти, USB: %s", s_flash_mode ? "флешка" : "только зарядка");
    app_state_t *st = app_state_lock();
    st->storage_ok = true;
    st->storage_sd = false;
    app_state_unlock();
    storage_update_usage();
    return ESP_OK;
}

const char *storage_root(void)
{
    return s_on_usb ? NULL : s_root;
}

bool storage_acquire(void)
{
    if (!s_root) return false;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    bool ok = !s_on_usb;
    if (ok) s_busy++;
    xSemaphoreGive(s_lock);
    return ok;
}

void storage_release(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_busy > 0) s_busy--;
    xSemaphoreGive(s_lock);
}

void storage_update_usage(void)
{
    if (!storage_acquire()) return;
    uint64_t total = 0, freeb = 0;
    esp_err_t err = esp_vfs_fat_info(s_root, &total, &freeb);
    storage_release();
    if (err != ESP_OK) return;
    app_state_t *st = app_state_lock();
    st->storage_total = total;
    st->storage_free = freeb;
    app_state_unlock();
}

bool storage_usb_flash_mode(void)
{
    return load_flash_mode();
}

esp_err_t storage_set_usb_flash_mode(bool on)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_set_u8(h, "flash", on ? 1 : 0);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

usb_state_t storage_usb_state(void)
{
    if (!s_flash_mode || !s_msc) return USB_OFF;
    if (s_on_usb) return USB_PC;
    return s_host ? USB_CUBE : USB_WAIT;
}

usb_state_t storage_usb_toggle(void)
{
    if (!s_msc) return USB_OFF;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_on_usb) {
        s_want_usb = false;
        set_owner(false);           // компьютер увидит, что флешку извлекли; кубик перечитает файлы
    } else if (s_host) {
        s_want_usb = true;          // вернём компьютеру, как только закончатся загрузки
    }
    xSemaphoreGive(s_lock);
    if (!s_on_usb) storage_update_usage();
    return storage_usb_state();
}

void storage_poll(void)
{
    if (!s_msc) return;
    app_state_t st;
    app_state_get(&st);
    // Без питания от USB компьютера точно нет (на случай, если отключение не пришло событием)
    bool host = s_host && (!st.pmu_ok || st.usb_power);
    bool changed = false;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (!host) {
        s_want_usb = true;          // следующее подключение — снова как флешка
        if (s_on_usb) { set_owner(false); changed = true; }
    } else if (s_want_usb && !s_on_usb && s_busy == 0) {
        set_owner(true);
    }
    xSemaphoreGive(s_lock);
    if (changed) storage_update_usage();
}
