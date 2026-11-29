// Экран кубика (простой рабочий интерфейс; красивый дизайн и талисман — в последнем этапе).
#include "ui.h"
#include <stdio.h>
#include <string.h>
#include "lvgl.h"
#include "bsp/esp-bsp.h"
#include "bsp/display.h"
#include "esp_log.h"
#include "app_state.h"

LV_FONT_DECLARE(font_cube_20);
LV_FONT_DECLARE(font_cube_28);
LV_FONT_DECLARE(font_cube_44);

#define C_BG      lv_color_hex(0x000000)
#define C_TEXT    lv_color_hex(0xF2F2F2)
#define C_MUTED   lv_color_hex(0x8A8F98)
#define C_ACCENT  lv_color_hex(0x4F8CFF)
#define C_GREEN   lv_color_hex(0x3FB950)
#define C_WARN    lv_color_hex(0xF0B429)
#define C_RED     lv_color_hex(0xF85149)

#define BRIGHT_NORMAL   70      // % яркости
#define BRIGHT_DIM      5       // % в режиме ожидания
#define DIM_AFTER_MS    (3 * 60 * 1000)
#define QR_AUTOCLOSE_MS (90 * 1000)

static lv_obj_t *s_scr;
static lv_obj_t *l_wifi, *l_batt, *l_title, *l_ip, *l_sub, *l_info, *l_storage, *l_last, *l_hint;
static lv_obj_t *s_qr_layer, *s_qr, *l_qr_caption;
static lv_obj_t *s_ota_layer, *l_ota, *s_ota_bar;
static bool s_qr_open = false;
static uint32_t s_qr_opened_ms = 0;
static bool s_screen_off = false;
static int s_brightness = -1;

static void set_brightness(int pct)
{
    if (pct == s_brightness) return;
    s_brightness = pct;
    bsp_display_brightness_set(pct);
}

static lv_obj_t *mk_label(lv_obj_t *parent, const lv_font_t *font, lv_color_t color)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(l, "");
    return l;
}

static void qr_close_cb(lv_event_t *e)
{
    ui_toggle_qr();
}

void ui_init(void)
{
    s_scr = lv_screen_active();
    lv_obj_set_style_bg_color(s_scr, C_BG, 0);
    lv_obj_set_style_bg_opa(s_scr, LV_OPA_COVER, 0);
    lv_obj_remove_flag(s_scr, LV_OBJ_FLAG_SCROLLABLE);

    // Верхняя строка: Wi-Fi слева, батарея справа
    l_wifi = mk_label(s_scr, &font_cube_20, C_MUTED);
    lv_obj_align(l_wifi, LV_ALIGN_TOP_LEFT, 34, 26);
    lv_obj_set_width(l_wifi, 260);
    lv_label_set_long_mode(l_wifi, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(l_wifi, LV_TEXT_ALIGN_LEFT, 0);
    l_batt = mk_label(s_scr, &font_cube_20, C_MUTED);
    lv_obj_align(l_batt, LV_ALIGN_TOP_RIGHT, -34, 26);

    l_title = mk_label(s_scr, &font_cube_20, C_MUTED);
    lv_label_set_text(l_title, "CAT CUBE");
    lv_obj_set_style_text_letter_space(l_title, 4, 0);
    lv_obj_align(l_title, LV_ALIGN_TOP_MID, 0, 90);

    l_ip = mk_label(s_scr, &font_cube_44, C_TEXT);
    lv_obj_align(l_ip, LV_ALIGN_TOP_MID, 0, 122);

    l_sub = mk_label(s_scr, &font_cube_20, C_ACCENT);
    lv_obj_align(l_sub, LV_ALIGN_TOP_MID, 0, 180);

    l_info = mk_label(s_scr, &font_cube_20, C_TEXT);
    lv_obj_set_width(l_info, 420);
    lv_label_set_long_mode(l_info, LV_LABEL_LONG_WRAP);
    lv_obj_align(l_info, LV_ALIGN_TOP_MID, 0, 228);

    l_storage = mk_label(s_scr, &font_cube_20, C_MUTED);
    lv_obj_align(l_storage, LV_ALIGN_BOTTOM_MID, 0, -112);

    l_last = mk_label(s_scr, &font_cube_20, C_GREEN);
    lv_obj_set_width(l_last, 420);
    lv_label_set_long_mode(l_last, LV_LABEL_LONG_DOT);
    lv_obj_align(l_last, LV_ALIGN_BOTTOM_MID, 0, -76);

    l_hint = mk_label(s_scr, &font_cube_20, C_MUTED);
    lv_label_set_text(l_hint, "KEY — QR-код  ·  PWR — экран");
    lv_obj_align(l_hint, LV_ALIGN_BOTTOM_MID, 0, -30);

    // Слой с QR-кодом (белый фон, чтобы телефон легко считал)
    s_qr_layer = lv_obj_create(s_scr);
    lv_obj_remove_style_all(s_qr_layer);
    lv_obj_set_size(s_qr_layer, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(s_qr_layer, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(s_qr_layer, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_qr_layer, LV_OBJ_FLAG_HIDDEN | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_qr_layer, qr_close_cb, LV_EVENT_CLICKED, NULL);
    s_qr = lv_qrcode_create(s_qr_layer);
    lv_qrcode_set_size(s_qr, 330);
    lv_qrcode_set_dark_color(s_qr, lv_color_black());
    lv_qrcode_set_light_color(s_qr, lv_color_white());
    lv_obj_align(s_qr, LV_ALIGN_TOP_MID, 0, 34);
    l_qr_caption = mk_label(s_qr_layer, &font_cube_20, lv_color_black());
    lv_obj_set_width(l_qr_caption, 440);
    lv_label_set_long_mode(l_qr_caption, LV_LABEL_LONG_WRAP);
    lv_obj_align(l_qr_caption, LV_ALIGN_BOTTOM_MID, 0, -22);

    // Слой «Обновление прошивки»
    s_ota_layer = lv_obj_create(s_scr);
    lv_obj_remove_style_all(s_ota_layer);
    lv_obj_set_size(s_ota_layer, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(s_ota_layer, C_BG, 0);
    lv_obj_set_style_bg_opa(s_ota_layer, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_ota_layer, LV_OBJ_FLAG_HIDDEN);
    l_ota = mk_label(s_ota_layer, &font_cube_28, C_TEXT);
    lv_obj_align(l_ota, LV_ALIGN_CENTER, 0, -40);
    s_ota_bar = lv_bar_create(s_ota_layer);
    lv_obj_set_size(s_ota_bar, 360, 14);
    lv_obj_align(s_ota_bar, LV_ALIGN_CENTER, 0, 20);
    lv_obj_set_style_bg_color(s_ota_bar, lv_color_hex(0x262D36), LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_ota_bar, C_ACCENT, LV_PART_INDICATOR);
    lv_bar_set_range(s_ota_bar, 0, 100);

    set_brightness(BRIGHT_NORMAL);
    ui_update();
}

static void fmt_size(uint64_t b, char *out, size_t size)
{
    const char *u[] = { "Б", "КБ", "МБ", "ГБ", "ТБ" };
    double v = (double)b;
    int i = 0;
    while (v >= 1024 && i < 4) { v /= 1024; i++; }
    if (i == 0) snprintf(out, size, "%u %s", (unsigned)b, u[0]);
    else snprintf(out, size, v < 10 ? "%.1f %s" : "%.0f %s", v, u[i]);
}

static const char *batt_symbol(int pct)
{
    if (pct >= 90) return LV_SYMBOL_BATTERY_FULL;
    if (pct >= 65) return LV_SYMBOL_BATTERY_3;
    if (pct >= 40) return LV_SYMBOL_BATTERY_2;
    if (pct >= 15) return LV_SYMBOL_BATTERY_1;
    return LV_SYMBOL_BATTERY_EMPTY;
}

static void fill_qr(const app_state_t *st)
{
    char data[160], cap[200];
    if (st->mode == NET_CONNECTED) {
        snprintf(data, sizeof(data), "http://%s/", st->ip);
        snprintf(cap, sizeof(cap), "Наведите камеру телефона —\nоткроется http://%s", st->ip);
    } else {
        // QR для подключения к точке доступа кубика (камера iPhone/Android понимает такой формат)
        snprintf(data, sizeof(data), "WIFI:T:WPA;S:%s;P:%s;;", st->ap_ssid, st->ap_pass);
        snprintf(cap, sizeof(cap), "Сеть %s, пароль %s\nПотом откройте 192.168.4.1", st->ap_ssid, st->ap_pass);
    }
    lv_qrcode_update(s_qr, data, strlen(data));
    lv_label_set_text(l_qr_caption, cap);
}

void ui_update(void)
{
    app_state_t st;
    app_state_get(&st);
    char buf[256], a[32], b[32];

    // Wi-Fi
    switch (st.mode) {
    case NET_CONNECTED:
        snprintf(buf, sizeof(buf), LV_SYMBOL_WIFI " %s", st.ssid);
        lv_obj_set_style_text_color(l_wifi, C_MUTED, 0);
        break;
    case NET_CONNECTING:
        snprintf(buf, sizeof(buf), LV_SYMBOL_REFRESH " %s", st.ssid);
        lv_obj_set_style_text_color(l_wifi, C_WARN, 0);
        break;
    case NET_SETUP_AP:
        snprintf(buf, sizeof(buf), LV_SYMBOL_SETTINGS " Настройка");
        lv_obj_set_style_text_color(l_wifi, C_WARN, 0);
        break;
    default:
        snprintf(buf, sizeof(buf), LV_SYMBOL_WIFI " …");
        break;
    }
    lv_label_set_text(l_wifi, buf);

    // Батарея
    if (!st.pmu_ok) {
        lv_label_set_text(l_batt, "");
    } else if (!st.batt_present) {
        lv_label_set_text(l_batt, LV_SYMBOL_USB);
    } else {
        snprintf(buf, sizeof(buf), "%s%s %d%%", st.charging ? LV_SYMBOL_CHARGE " " : "",
                 batt_symbol(st.batt_percent), st.batt_percent < 0 ? 0 : st.batt_percent);
        lv_label_set_text(l_batt, buf);
        lv_obj_set_style_text_color(l_batt, (st.batt_percent < 15 && !st.charging) ? C_RED : C_MUTED, 0);
    }

    // Адрес и подсказка
    if (st.mode == NET_CONNECTED) {
        lv_label_set_text(l_ip, st.ip);
        lv_label_set_text(l_sub, "или http://cat-cube.local");
        lv_label_set_text(l_info, "Откройте адрес в браузере телефона\nили компьютера в этой же сети");
    } else if (st.mode == NET_SETUP_AP) {
        lv_label_set_text(l_ip, "192.168.4.1");
        lv_label_set_text(l_sub, "настройка Wi-Fi");
        snprintf(buf, sizeof(buf), "Подключите телефон к сети\n%s  (пароль %s)\nи откройте этот адрес", st.ap_ssid, st.ap_pass);
        lv_label_set_text(l_info, buf);
    } else {
        lv_label_set_text(l_ip, "…");
        lv_label_set_text(l_sub, "");
        snprintf(buf, sizeof(buf), "Подключаюсь к «%s»…", st.ssid);
        lv_label_set_text(l_info, buf);
    }

    // Память
    if (st.storage_ok) {
        fmt_size(st.storage_free, a, sizeof(a));
        fmt_size(st.storage_total, b, sizeof(b));
        snprintf(buf, sizeof(buf), "%s %s: свободно %s из %s", st.storage_sd ? LV_SYMBOL_SD_CARD : LV_SYMBOL_DRIVE,
                 st.storage_sd ? "Карта" : "Память", a, b);
        lv_label_set_text(l_storage, buf);
    } else {
        lv_label_set_text(l_storage, LV_SYMBOL_WARNING " Память недоступна");
    }

    // Последний полученный файл (показываем 3 минуты)
    uint32_t now = app_millis();
    if (st.last_file_ms && now - st.last_file_ms < 3 * 60 * 1000) {
        snprintf(buf, sizeof(buf), LV_SYMBOL_DOWNLOAD " Получено: %s", st.last_file);
        lv_label_set_text(l_last, buf);
    } else {
        lv_label_set_text(l_last, "");
    }

    // Обновление прошивки
    if (st.ota_running) {
        lv_obj_remove_flag(s_ota_layer, LV_OBJ_FLAG_HIDDEN);
        snprintf(buf, sizeof(buf), "Обновление прошивки… %d%%", st.ota_percent);
        lv_label_set_text(l_ota, buf);
        lv_bar_set_value(s_ota_bar, st.ota_percent, LV_ANIM_OFF);
        lv_display_trigger_activity(NULL);
    } else {
        lv_obj_add_flag(s_ota_layer, LV_OBJ_FLAG_HIDDEN);
    }

    // QR: обновляем данные и закрываем сам через 90 с
    if (s_qr_open) {
        if (now - s_qr_opened_ms > QR_AUTOCLOSE_MS) ui_toggle_qr();
    }

    // Яркость: AMOLED боится выгорания — приглушаем экран, когда им не пользуются
    if (s_screen_off) {
        set_brightness(0);
    } else if (lv_display_get_inactive_time(NULL) > DIM_AFTER_MS && !s_qr_open) {
        set_brightness(BRIGHT_DIM);
    } else {
        set_brightness(BRIGHT_NORMAL);
    }
}

void ui_toggle_qr(void)
{
    s_qr_open = !s_qr_open;
    if (s_qr_open) {
        app_state_t st;
        app_state_get(&st);
        fill_qr(&st);
        s_qr_opened_ms = app_millis();
        lv_obj_remove_flag(s_qr_layer, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(s_qr_layer);
        s_screen_off = false;
        lv_display_trigger_activity(NULL);
        set_brightness(100);                // QR лучше читается на полной яркости
    } else {
        lv_obj_add_flag(s_qr_layer, LV_OBJ_FLAG_HIDDEN);
        set_brightness(BRIGHT_NORMAL);
    }
}

void ui_wake(void)
{
    s_screen_off = false;
    lv_display_trigger_activity(NULL);
    set_brightness(BRIGHT_NORMAL);
}

bool ui_is_awake(void)
{
    return !s_screen_off && s_brightness > BRIGHT_DIM;
}

void ui_toggle_screen(void)
{
    s_screen_off = !s_screen_off;
    if (s_screen_off) {
        if (s_qr_open) ui_toggle_qr();
        set_brightness(0);
    } else {
        ui_wake();
    }
}
