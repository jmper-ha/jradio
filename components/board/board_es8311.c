#include "board_es8311.h"

#include "board_i2c.h"
#include "driver/i2c_master.h"
#include "es8311.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "es8311";

// As the SSM3582's: a handful of writes at boot, on the touch panel's bus.
#define ES8311_I2C_HZ 100000U
#define ES8311_I2C_TIMEOUT_MS 50
#define ES8311_I2C_TRIES 3

static i2c_master_dev_handle_t s_device;
static bool s_present;

static esp_err_t write_register(uint8_t reg, uint8_t value)
{
    const uint8_t bytes[2] = {reg, value};
    esp_err_t err = ESP_FAIL;
    for (int attempt = 0; attempt < ES8311_I2C_TRIES && err != ESP_OK; ++attempt) {
        err = i2c_master_transmit(s_device, bytes, sizeof(bytes), ES8311_I2C_TIMEOUT_MS);
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "write %02x <- %02x failed: %s", reg, value, esp_err_to_name(err));
    }
    return err;
}

static esp_err_t read_register(uint8_t reg, uint8_t *value)
{
    esp_err_t err = ESP_FAIL;
    for (int attempt = 0; attempt < ES8311_I2C_TRIES && err != ESP_OK; ++attempt) {
        err = i2c_master_transmit_receive(s_device, &reg, 1, value, 1, ES8311_I2C_TIMEOUT_MS);
    }
    return err;
}

esp_err_t board_es8311_init(uint8_t address)
{
    if (s_present) return ESP_OK;
    i2c_master_bus_handle_t bus = NULL;
    esp_err_t err = board_i2c0_bus(&bus);
    if (err == ESP_OK && s_device == NULL) {
        const i2c_device_config_t config = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7,
            .device_address = address,
            .scl_speed_hz = ES8311_I2C_HZ,
        };
        err = i2c_master_bus_add_device(bus, &config, &s_device);
    }
    uint8_t id1 = 0U;
    uint8_t id2 = 0U;
    if (err == ESP_OK) err = read_register(ES8311_REG_CHIP_ID1, &id1);
    if (err == ESP_OK) err = read_register(ES8311_REG_CHIP_ID2, &id2);
    if (err == ESP_OK && !es8311_identity_matches(id1, id2)) {
        /* Said, not refused: the ID is the datasheet's, and a relative that
         * answers otherwise may take the same words. */
        ESP_LOGW(TAG, "the chip at 0x%02x reads %02x %02x, not an ES8311's %02x %02x", address,
                 id1, id2, ES8311_CHIP_ID1, ES8311_CHIP_ID2);
    }
    if (err == ESP_OK) {
        const es8311_write_t *writes = NULL;
        const size_t count = es8311_bring_up(&writes);
        for (size_t i = 0U; i < count && err == ESP_OK; ++i) {
            err = write_register(writes[i].reg, writes[i].value);
            if (writes[i].delay_ms != 0U) vTaskDelay(pdMS_TO_TICKS(writes[i].delay_ms));
        }
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "no ES8311 set up at 0x%02x: %s - the speaker stays silent", address,
                 esp_err_to_name(err));
        return err;
    }
    s_present = true;
    ESP_LOGI(TAG, "ES8311 at 0x%02x (id %02x %02x): slave DAC, MCLK 256 x Fs, 16-bit I2S, 0 dB",
             address, id1, id2);
    return ESP_OK;
}
