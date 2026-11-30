#include <stdint.h>

#include "esp_err.h"
#include "esp_log.h"
#include "esp_rom_spiflash.h"

/* A flash that answers RDID 20 70 18 - 16 MB on a forum user's S3 board -
 * passes ESP-IDF's first look at XMC parts (vendor 0x20, in its SFDP too) and
 * fails its second, which knows only memory types 0x40, 0x41 and 0x50. Every
 * boot then ended at "XMC flash startup fail" and began again, with ESP-IDF
 * 5.5.5 and 5.5.6 alike; turning the XMC support off fails the same part on
 * its vendor alone. That one type is let through here. Anything else keeps
 * ESP-IDF's answer, failure included. */

static const char *TAG = "xmc_0x70";

esp_err_t __real_bootloader_flash_xmc_startup(void);

esp_err_t __wrap_bootloader_flash_xmc_startup(void)
{
    const esp_err_t err = __real_bootloader_flash_xmc_startup();
    if (err == ESP_OK) return ESP_OK;
    // Read again by the startup flow it just ran, so this is the part as it now answers.
    const uint32_t rdid = g_rom_flashchip.device_id;
    if (((rdid >> 16) & 0xFFU) != 0x20U || ((rdid >> 8) & 0xFFU) != 0x70U) return err;
    ESP_EARLY_LOGW(TAG, "flash %06X is not on ESP-IDF's XMC list; booting on", (unsigned)rdid);
    return ESP_OK;
}
