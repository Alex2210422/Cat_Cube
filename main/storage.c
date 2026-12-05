#include "storage.h"
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "esp_partition.h"
#include <stdlib.h>
#include "driver/sdmmc_host.h"
#include "sdmmc_cmd.h"
#include "wear_levelling.h"
#include "nvs.h"
#include "tinyusb.h"
#include "tinyusb_default_config.h"
#include "tinyusb_msc.h"
#include "app_state.h"

static const char *TAG = "storage";
#define FLASH_MOUNT "/data"
#define FLASH_LABEL "storage"
#define SD_MOUNT    "/sdcard"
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

// Карта microSD (1 бит: CLK 2, CMD 1, D0 3 — как в BSP Waveshare). Только инициализация, без монтирования:
// монтирует её TinyUSB MSC, чтобы карту можно было отдавать компьютеру как флешку.
static sdmmc_card_t *init_sd_card(void)
{
    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    slot.width = 1;
    slot.clk = GPIO_NUM_2;
    slot.cmd = GPIO_NUM_1;
    slot.d0 = GPIO_NUM_3;
    slot.d1 = slot.d2 = slot.d3 = GPIO_NUM_NC;
    slot.d4 = slot.d5 = slot.d6 = slot.d7 = GPIO_NUM_NC;
    slot.cd = SDMMC_SLOT_NO_CD;
    slot.wp = SDMMC_SLOT_NO_WP;
    slot.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;
    if (host.init() != ESP_OK) return NULL;
    if (sdmmc_host_init_slot(host.slot, &slot) != ESP_OK) { sdmmc_host_deinit(); return NULL; }
    sdmmc_card_t *card = calloc(1, sizeof(sdmmc_card_t));
    if (card && sdmmc_card_init(&host, card) == ESP_OK) return card;
    free(card);
    sdmmc_host_deinit();
    return NULL;
}

static esp_err_t init_storage(bool *sd)
{
    tinyusb_msc_driver_config_t dcfg = { 0 };
    dcfg.user_flags.auto_mount_off = 1;     // переключаем память сами, чтобы не выдернуть её во время загрузки
    esp_err_t err = tinyusb_msc_install_driver(&dcfg);
    if (err != ESP_OK) return err;

    tinyusb_msc_storage_config_t scfg = { 0 };
    scfg.mount_point = TINYUSB_MSC_STORAGE_MOUNT_APP;
    scfg.fat_fs.config.max_files = 6;

    sdmmc_card_t *card = init_sd_card();
    if (card) {
        scfg.medium.card = card;
        scfg.fat_fs.base_path = (char *)SD_MOUNT;
        scfg.fat_fs.do_not_format = true;               // чужую карту никогда не форматируем сами
        err = tinyusb_msc_new_storage_sdmmc(&scfg, &s_msc);
        if (err == ESP_OK) {
            *sd = true;
            s_root = SD_MOUNT;
            return ESP_OK;
        }
        ESP_LOGE(TAG, "Карта не читается (%s) — беру встроенную память", esp_err_to_name(err));
        s_msc = NULL;
    }

    const esp_partition_t *part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_FAT, FLASH_LABEL);
    if (!part) return ESP_ERR_NOT_FOUND;
    err = wl_mount(part, &s_wl);
    if (err != ESP_OK) return err;
    scfg.medium.wl_handle = s_wl;
    scfg.fat_fs.base_path = (char *)FLASH_MOUNT;
    scfg.fat_fs.do_not_format = false;
    scfg.fat_fs.config.format_if_mount_failed = true;
    scfg.fat_fs.config.allocation_unit_size = 4096;
    err = tinyusb_msc_new_storage_spiflash(&scfg, &s_msc);
    if (err != ESP_OK) return err;
    *sd = false;
    s_root = FLASH_MOUNT;
    return ESP_OK;
}

esp_err_t storage_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    s_flash_mode = load_flash_mode();
    bool sd = false;
    esp_err_t err = init_storage(&sd);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Не удалось подключить память: %s", esp_err_to_name(err));
        s_root = NULL;
        return err;
    }
    if (s_flash_mode) {
        // USB включаем только в режиме флешки; в режиме «только зарядка» компьютер кубик не видит
        tinyusb_config_t tcfg = TINYUSB_DEFAULT_CONFIG(usb_event);
        if (tinyusb_driver_install(&tcfg) != ESP_OK) ESP_LOGE(TAG, "USB не запустился");
    }
    ESP_LOGI(TAG, "Файлы: %s, USB: %s", sd ? "карта microSD" : "встроенная память", s_flash_mode ? "флешка" : "только зарядка");
    app_state_t *st = app_state_lock();
    st->storage_ok = true;
    st->storage_sd = sd;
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

int storage_busy(void)
{
    return s_busy;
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
    if (!s_msc || !s_flash_mode) return USB_OFF;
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
    if (!s_msc || !s_flash_mode) return;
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
