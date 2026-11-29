// Экран. Все функции вызывать под блокировкой bsp_display_lock().
#pragma once
#include <stdbool.h>

void ui_init(void);
void ui_update(void);        // раз в полсекунды
void ui_toggle_qr(void);     // показать/спрятать QR-код
void ui_toggle_screen(void); // погасить/зажечь экран
void ui_wake(void);          // разбудить приглушённый экран
bool ui_is_awake(void);      // экран светится нормально (не погашен и не приглушён)
