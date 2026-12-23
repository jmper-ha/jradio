#include "board_light.h"

#include "board_config.h"
#include "board_i2c.h"
#include "board_parts.h"
#include "esp_log.h"

static const char *TAG = "light";

#define LIGHT_I2C_HZ 100000U
#define LIGHT_I2C_TIMEOUT_MS 20
#define BH1750_POWER_ON 0x01U
// One lux a count, a result every 120 ms, with no further command.
#define BH1750_CONTINUOUS_HIGH 0x10U

static i2c_master_dev_handle_t s_device;
static bool s_measuring;
// Said once each way: a sensor that is gone is not news four times a second.
static bool s_failure_logged;

static bool open_sensor(void)
{
    if (s_device != NULL) return true;
    if (board_light_sensor() != LIGHT_SENSOR_BH1750) return false;
    i2c_master_bus_handle_t bus = NULL;
    esp_err_t err = board_i2c0_bus(&bus);
    if (err == ESP_OK) {
        const i2c_device_config_t config = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7,
            .device_address = board_config_get()->light_address,
            .scl_speed_hz = LIGHT_I2C_HZ,
        };
        err = i2c_master_bus_add_device(bus, &config, &s_device);
    }
    if (err != ESP_OK) {
        if (!s_failure_logged) ESP_LOGW(TAG, "BH1750: no I2C0: %s", esp_err_to_name(err));
        s_failure_logged = true;
        s_device = NULL;
        return false;
    }
    return true;
}

static esp_err_t send(uint8_t command)
{
    return i2c_master_transmit(s_device, &command, 1, LIGHT_I2C_TIMEOUT_MS);
}

bool board_light_read_lux(uint32_t *lux)
{
    if (lux == NULL || !open_sensor()) return false;
    esp_err_t err = ESP_OK;
    if (!s_measuring) {
        err = send(BH1750_POWER_ON);
        if (err == ESP_OK) err = send(BH1750_CONTINUOUS_HIGH);
        /* The first result comes 120 ms after the command, and a read before
         * it is the chip's zero - a dark room for a moment. */
        if (err == ESP_OK) {
            s_measuring = true;
            return false;
        }
    } else {
        uint8_t bytes[2];
        err = i2c_master_receive(s_device, bytes, sizeof(bytes), LIGHT_I2C_TIMEOUT_MS);
        if (err == ESP_OK) {
            if (s_failure_logged) ESP_LOGI(TAG, "BH1750 answers again");
            s_failure_logged = false;
            // The datasheet's 1.2 counts a lux in this mode.
            *lux = ((uint32_t)bytes[0] << 8 | bytes[1]) * 5U / 6U;
            return true;
        }
    }
    if (!s_failure_logged) {
        ESP_LOGW(TAG, "BH1750 at 0x%02x does not answer: %s", board_config_get()->light_address,
                 esp_err_to_name(err));
    }
    s_failure_logged = true;
    s_measuring = false;
    return false;
}
