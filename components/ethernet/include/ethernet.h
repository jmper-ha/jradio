#pragma once

#include "esp_err.h"

/* The W5500 board.csv names (eth_cs), on SPI3 beside the SD card and beside
 * the Wi-Fi rather than instead of it: the cable gets an address of its own
 * by DHCP and the web server answers on it too. ESP_ERR_NOT_SUPPORTED when
 * the board has none. */
esp_err_t ethernet_start(void);
