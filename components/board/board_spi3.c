#include "board.h"

#include "board_config.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"

esp_err_t board_spi3_bus_init(void)
{
    // Both callers run one after the other in app_main, so no lock.
    static bool s_ready;
    const board_config_t *config = board_config_get();
    if (config->spi3_sclk < 0 || config->spi3_mosi < 0 || config->spi3_miso < 0) {
        return ESP_ERR_NOT_SUPPORTED;
    }
    if (s_ready) return ESP_OK;
    const spi_bus_config_t bus = {
        .mosi_io_num = config->spi3_mosi,
        .miso_io_num = config->spi3_miso,
        .sclk_io_num = config->spi3_sclk,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        /* A FAT sector is 512 bytes and the card driver reads a few at a
         * time, an Ethernet frame is 1.5 KB; this is the ceiling on one DMA
         * transfer, not a buffer that gets allocated. */
        .max_transfer_sz = 4096,
    };
    const esp_err_t err = spi_bus_initialize(SPI3_HOST, &bus, SPI_DMA_CH_AUTO);
    if (err != ESP_OK) return err;
    /* A card holds MISO high through its own pull-up only while it is
     * selected. Between transfers the line floats, and a floating input reads
     * back as random bytes during identification. The internal pull-up is
     * weak (~45 k) and no substitute for a resistor on the board, but it costs
     * nothing and makes the difference on wiring that has none. */
    (void)gpio_set_pull_mode(config->spi3_miso, GPIO_PULLUP_ONLY);
    s_ready = true;
    return ESP_OK;
}
