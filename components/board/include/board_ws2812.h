#pragma once
#include <stdbool.h>
// UI calls are non-blocking; all RMT transfers run in the LED task.
typedef enum { WS_BASE, WS_YELLOW, WS_GREEN } ws_mode_t;
typedef enum {
    WS_OTA_OFF,
    WS_OTA_RECEIVING,
    WS_OTA_CONFIRM,
    WS_OTA_FAILED,
    WS_OTA_RESTARTING
} ws_ota_state_t;
void ws_init(void);
void ws_configure(bool enabled, unsigned brightness_percent);
void ws_set_enabled(bool enabled);
void ws_set_brightness(unsigned brightness_percent);
void ws_status(bool wifi, bool playing);
void ws_mode(ws_mode_t mode);
void ws_scroll(int direction);
void ws_volume(unsigned percent);
void ws_ota_state(ws_ota_state_t state);
