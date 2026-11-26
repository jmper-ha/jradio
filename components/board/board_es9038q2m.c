#include "board_es9038q2m.h"

#include "board_i2c.h"
#include "driver/i2c_master.h"
#include "es9038q2m.h"
#include "esp_log.h"

static const char *TAG = "es9038q2m";

/* 100 kHz, as for the rest of I2C0; the chip asks only that SCL stay under
 * MCLK/20, which its own crystal is far above. */
#define ES9038Q2M_I2C_HZ 100000U
#define ES9038Q2M_I2C_TIMEOUT_MS 50
// As the SSM3582 makes: the I2S clock beside the wires spoils a transfer now and then.
#define ES9038Q2M_I2C_TRIES 3

static i2c_master_dev_handle_t s_device;
static bool s_present;
/* Register 7 as last written. Read once at init and then remembered: one
 * byte at a time is all the chip reads ("multi-byte reads are not supported
 * and may cause the I2C decoder to become unresponsive"), and the mute is
 * set under the audio mutex, so nothing else writes it in between. */
static uint8_t s_filter_mute;

static esp_err_t write_register(uint8_t reg, uint8_t value)
{
    const uint8_t bytes[2] = {reg, value};
    esp_err_t err = ESP_FAIL;
    for (int attempt = 0; attempt < ES9038Q2M_I2C_TRIES && err != ESP_OK; ++attempt) {
        err = i2c_master_transmit(s_device, bytes, sizeof(bytes), ES9038Q2M_I2C_TIMEOUT_MS);
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "write %02x <- %02x failed: %s", reg, value, esp_err_to_name(err));
    }
    return err;
}

static esp_err_t read_register(uint8_t reg, uint8_t *value)
{
    esp_err_t err = ESP_FAIL;
    for (int attempt = 0; attempt < ES9038Q2M_I2C_TRIES && err != ESP_OK; ++attempt) {
        err = i2c_master_transmit_receive(s_device, &reg, 1, value, 1, ES9038Q2M_I2C_TIMEOUT_MS);
    }
    return err;
}

static esp_err_t open_at(i2c_master_bus_handle_t bus, uint8_t address)
{
    // A probe first: no device is added for an address nothing answers at.
    esp_err_t err = i2c_master_probe(bus, address, ES9038Q2M_I2C_TIMEOUT_MS);
    if (err != ESP_OK) return err;
    const i2c_device_config_t config = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = address,
        .scl_speed_hz = ES9038Q2M_I2C_HZ,
    };
    err = i2c_master_bus_add_device(bus, &config, &s_device);
    if (err != ESP_OK) return err;
    uint8_t status = 0U;
    err = read_register(ES9038Q2M_REG_CHIP_STATUS, &status);
    if (err == ESP_OK && !es9038q2m_identity_matches(status)) {
        ESP_LOGW(TAG, "0x%02x answers with chip status %02x, not an ES9038Q2M's", address,
                 status);
        err = ESP_ERR_NOT_FOUND;
    }
    if (err == ESP_OK) err = read_register(ES9038Q2M_REG_FILTER_MUTE, &s_filter_mute);
    if (err != ESP_OK) {
        (void)i2c_master_bus_rm_device(s_device);
        s_device = NULL;
    }
    return err;
}

esp_err_t board_es9038q2m_init(void)
{
    if (s_present) return ESP_OK;
    i2c_master_bus_handle_t bus = NULL;
    esp_err_t err = board_i2c0_bus(&bus);
    if (err == ESP_OK) {
        err = open_at(bus, ES9038Q2M_I2C_ADDRESS_LOW);
        if (err != ESP_OK) err = open_at(bus, ES9038Q2M_I2C_ADDRESS_HIGH);
    }
    if (err != ESP_OK) {
        ESP_LOGI(TAG, "ES9038Q2M not on I2C: sound over I2S alone, no soft mute");
        return ESP_ERR_NOT_FOUND;
    }
    s_present = true;
    ESP_LOGI(TAG, "ES9038Q2M on I2C, soft mute by register (filter %u%s)",
             (unsigned)(s_filter_mute >> 5), (s_filter_mute & 1U) != 0U ? ", muted" : "");
    return ESP_OK;
}

bool board_es9038q2m_present(void)
{
    return s_present;
}

void board_es9038q2m_set_muted(bool muted)
{
    if (!s_present) return;
    const uint8_t word = es9038q2m_filter_mute_word(s_filter_mute, muted);
    if (word == s_filter_mute) return;
    if (write_register(ES9038Q2M_REG_FILTER_MUTE, word) == ESP_OK) {
        s_filter_mute = word;
        ESP_LOGI(TAG, "DAC %s", muted ? "muted" : "unmuted");
    }
}
