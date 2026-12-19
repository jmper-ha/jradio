#pragma once

#include "esp_err.h"

/* A W5500 on SPI3, beside the Wi-Fi rather than instead of it (bench test,
 * 2026-12-19): the cable gets an address of its own by DHCP and the web
 * server answers on it too. ESP_ERR_NOT_SUPPORTED when the board has none. */
esp_err_t ethernet_start(void);
