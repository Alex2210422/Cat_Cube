// Пины платы Waveshare ESP32-S3-Touch-AMOLED-2.16.
// Проверено по официальной схеме (ESP32-S3-Touch-AMOLED-2.16-Schematic.pdf, блок KEYS)
// и по BSP waveshare/esp32_s3_touch_amoled_2_16. Экран, тач, I2C, SD — внутри BSP.
#pragma once
#include "driver/gpio.h"

// Кнопка KEY ("+"), Key3 на схеме: на землю, подтяжка 10K к 3.3В -> активный НИЗКИЙ уровень
#define BOARD_BTN_KEY_GPIO   GPIO_NUM_18
// Кнопка BOOT, Key2 на схеме: на землю, подтяжка 10K -> активный НИЗКИЙ уровень
#define BOARD_BTN_BOOT_GPIO  GPIO_NUM_0
// Кнопка PWR (средняя), Key1: идёт на PWRON у AXP2101 и через транзистор BSS138 на GPIO16
// (SYS_OUT). Нажата -> транзистор закрыт -> на GPIO16 ВЫСОКИЙ уровень.
// Долгое удержание PWR выключает питание силами самого AXP2101.
#define BOARD_BTN_PWR_GPIO   GPIO_NUM_16

// AXP2101 на общей шине I2C (SDA 15, SCL 14), адрес 0x34
#define BOARD_AXP2101_ADDR   0x34
