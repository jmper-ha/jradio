#include "fm_tuner.h"

#include "board_config.h"
#include "board_i2c.h"
#include "driver/i2c_master.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "fm_tuner";

/* 100 kHz rather than the chip's 400: the tuner sits on wires across a bench
 * with 4.7 k pull-ups, and a register write a few times a second has no use
 * for the speed. */
#define FM_I2C_HZ 100000U
#define FM_I2C_TIMEOUT_MS 50
/* After the soft reset, before the chip takes a tune: the crystal starting
 * up. Too short and the first tune is lost without an error. */
#define FM_POWER_UP_MS 100

/* The bus is the board's (board_i2c.h): the real-time clock shares it. */
static i2c_master_dev_handle_t s_device;
static SemaphoreHandle_t s_lock;
static rda5807_state_t s_state = {.volume = RDA5807_VOLUME_MAX};
/* The frequency the chip should be on: the last tuned to, or the one a seek
 * was taken to stop on. Never a status read - on the bench a read comes back
 * spoiled a few times a second, and the spoiled one became the station a
 * repair went back to. Kept here, under the lock, so a repair cannot hold
 * the chip to a frequency the player has just tuned away from. */
static uint32_t s_khz;

/* Held for a whole call, a transfer or a few: the power-up is a sequence the
 * status read must not land in the middle of. */
#define LOCKED(call)                                                              \
    do {                                                                          \
        ESP_RETURN_ON_FALSE(s_device != NULL, ESP_ERR_INVALID_STATE, TAG, "no tuner"); \
        xSemaphoreTake(s_lock, portMAX_DELAY);                                    \
        const esp_err_t locked_result = (call);                                   \
        xSemaphoreGive(s_lock);                                                   \
        return locked_result;                                                     \
    } while (0)

/* Each transfer is tried a few times before it counts as failed. With the
 * FP's I2S running, its 1.4 MHz bit clock on the bench's wires beside SCL and
 * SDA spoiled a read about once a second; the next try goes through. Only a
 * transfer that fails every time is logged - the RDS reader asks 25 times a
 * second, and logging each spoiled try buried everything else. */
#define FM_I2C_TRIES 3

static esp_err_t write_register(uint8_t reg, uint16_t value)
{
    const uint8_t bytes[3] = {reg, (uint8_t)(value >> 8), (uint8_t)value};
    esp_err_t err = ESP_FAIL;
    for (int attempt = 0; attempt < FM_I2C_TRIES && err != ESP_OK; ++attempt) {
        err = i2c_master_transmit(s_device, bytes, sizeof(bytes), FM_I2C_TIMEOUT_MS);
    }
    if (err != ESP_OK) ESP_LOGW(TAG, "write %02x failed: %s", reg, esp_err_to_name(err));
    return err;
}

static esp_err_t read_register(uint8_t reg, uint16_t *value)
{
    uint8_t bytes[2] = {0};
    esp_err_t err = ESP_FAIL;
    for (int attempt = 0; attempt < FM_I2C_TRIES && err != ESP_OK; ++attempt) {
        err = i2c_master_transmit_receive(s_device, &reg, 1, bytes, sizeof(bytes),
                                          FM_I2C_TIMEOUT_MS);
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "read %02x failed: %s", reg, esp_err_to_name(err));
        return err;
    }
    *value = (uint16_t)((bytes[0] << 8) | bytes[1]);
    return ESP_OK;
}

esp_err_t fm_tuner_init(void)
{
    const board_config_t *board = board_config_get();
    s_lock = xSemaphoreCreateMutex();
    ESP_RETURN_ON_FALSE(s_lock != NULL, ESP_ERR_NO_MEM, TAG, "lock");
    i2c_master_bus_handle_t bus = NULL;
    ESP_RETURN_ON_ERROR(board_i2c0_bus(&bus), TAG, "bus");
    const i2c_device_config_t device_config = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = RDA5807_I2C_ADDRESS,
        .scl_speed_hz = FM_I2C_HZ,
    };
    esp_err_t err = i2c_master_bus_add_device(bus, &device_config, &s_device);
    uint16_t chip_id = 0U;
    if (err == ESP_OK) err = read_register(RDA5807_REG_CHIP_ID, &chip_id);
    if (err == ESP_OK && (chip_id >> 8) != RDA5807_CHIP_ID_FAMILY) err = ESP_ERR_NOT_FOUND;
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "no RDA5807 on SDA %d / SCL %d (chip id 0x%04x): %s", board->i2c0_sda,
                 board->i2c0_scl, chip_id, esp_err_to_name(err));
        // The bus stays: the clock may be on it.
        if (s_device != NULL) (void)i2c_master_bus_rm_device(s_device);
        s_device = NULL;
        return err;
    }
    /* The wiring says whether its I2S output reaches the S3: the chip id is
     * the same for the FP, which has one, and the M, which has not. An M whose
     * sound goes through an ADC has its analogue output only, and the chip is
     * not told to send I2S. */
    s_state.i2s = board_fm_chip_i2s();
    ESP_LOGI(TAG, "RDA5807 found on SDA %d / SCL %d, chip id 0x%04x%s", board->i2c0_sda,
             board->i2c0_scl, chip_id, s_state.i2s ? ", sound over I2S" : "");
    return ESP_OK;
}

bool fm_tuner_present(void)
{
    return s_device != NULL;
}

static esp_err_t power(bool on)
{
    s_state.enabled = on;
    if (!on) return write_register(RDA5807_REG_CONTROL, rda5807_control_word(&s_state, false, false, false));
    ESP_RETURN_ON_ERROR(write_register(RDA5807_REG_CONTROL,
                                       rda5807_control_word(&s_state, true, false, false)),
                        TAG, "reset");
    ESP_RETURN_ON_ERROR(write_register(RDA5807_REG_CONTROL,
                                       rda5807_control_word(&s_state, false, false, false)),
                        TAG, "enable");
    vTaskDelay(pdMS_TO_TICKS(FM_POWER_UP_MS));
    if (s_state.i2s) {
        ESP_RETURN_ON_ERROR(write_register(RDA5807_REG_I2S, rda5807_i2s_word()), TAG, "i2s");
    }
    ESP_RETURN_ON_ERROR(write_register(RDA5807_REG_OPTIONS, rda5807_options_word(s_state.i2s)),
                        TAG, "options");
    return write_register(RDA5807_REG_VOLUME, rda5807_volume_word(s_state.volume));
}

static esp_err_t set_volume(uint8_t volume)
{
    s_state.volume = volume > RDA5807_VOLUME_MAX ? RDA5807_VOLUME_MAX : volume;
    return write_register(RDA5807_REG_VOLUME, rda5807_volume_word(s_state.volume));
}

static esp_err_t set_muted(bool muted)
{
    s_state.muted = muted;
    return write_register(RDA5807_REG_CONTROL, rda5807_control_word(&s_state, false, false, false));
}

static esp_err_t read_status(rda5807_status_t *status)
{
    uint16_t words[2] = {0U, 0U};
    esp_err_t err = read_register(RDA5807_REG_STATUS, &words[0]);
    if (err == ESP_OK) err = read_register(RDA5807_REG_SIGNAL, &words[1]);
    if (err != ESP_OK) return err;
    rda5807_parse_status(words[0], words[1], status);
    return ESP_OK;
}

static esp_err_t poll(rda5807_status_t *out, uint16_t blocks[4], bool *ready, bool *block_a_ok,
                      bool *block_b_ok)
{
    rda5807_status_t status;
    *ready = false;
    const esp_err_t err = read_status(&status);
    if (err != ESP_OK) return err;
    if (out != NULL) *out = status;
    if (!status.rds_ready) return ESP_OK;
    for (uint8_t i = 0U; i < 4U; ++i) {
        const esp_err_t block_err = read_register((uint8_t)(RDA5807_REG_RDS_A + i), &blocks[i]);
        if (block_err != ESP_OK) return block_err;
    }
    *ready = true;
    // One or two bits corrected is still the block it says it is.
    *block_a_ok = status.rds_block_a_errors <= 1U;
    *block_b_ok = status.rds_block_b_errors <= 1U;
    return ESP_OK;
}

static esp_err_t read_rds(uint16_t blocks[4], bool *ready, bool *block_a_ok, bool *block_b_ok)
{
    return poll(NULL, blocks, ready, block_a_ok, block_b_ok);
}

esp_err_t fm_tuner_power(bool on)
{
    LOCKED(power(on));
}

static esp_err_t tune(uint32_t khz)
{
    s_khz = khz;
    return write_register(RDA5807_REG_CHANNEL, rda5807_tune_word(khz));
}

esp_err_t fm_tuner_tune(uint32_t khz)
{
    LOCKED(tune(khz));
}

esp_err_t fm_tuner_seek(bool up)
{
    LOCKED(write_register(RDA5807_REG_CONTROL, rda5807_control_word(&s_state, false, true, up)));
}

esp_err_t fm_tuner_set_volume(uint8_t volume)
{
    LOCKED(set_volume(volume));
}

esp_err_t fm_tuner_set_muted(bool muted)
{
    LOCKED(set_muted(muted));
}

esp_err_t fm_tuner_status(rda5807_status_t *status)
{
    ESP_RETURN_ON_FALSE(status != NULL, ESP_ERR_INVALID_ARG, TAG, "status");
    LOCKED(read_status(status));
}

/* The chip clears the seek bits in 02h itself when a seek ends, and the
 * soft reset is only ever a pulse: those are not part of what is compared. */
#define CONTROL_SELF_CLEARING 0x0302U

/* A register read the same twice. On the bench a read comes back spoiled a
 * few times a second with no error from the bus - 03h as 189.3 MHz, which is
 * no frequency at all - and a repair that believed one read would retune a
 * playing station on noise. Two spoiled reads agreeing is far rarer. */
static bool read_register_twice(uint8_t reg, uint16_t *value)
{
    uint16_t first = 0U;
    uint16_t second = 0U;
    if (read_register(reg, &first) != ESP_OK || read_register(reg, &second) != ESP_OK) return false;
    if (first != second) return false;
    *value = first;
    return true;
}

static bool repair(void)
{
    const uint32_t khz = s_khz;
    struct {
        uint8_t reg;
        uint16_t want;
        uint16_t mask;
    } setup[] = {
        {RDA5807_REG_CONTROL, rda5807_control_word(&s_state, false, false, false),
         (uint16_t)~CONTROL_SELF_CLEARING},
        {RDA5807_REG_OPTIONS, rda5807_options_word(s_state.i2s), 0xFFFFU},
        {RDA5807_REG_VOLUME, rda5807_volume_word(s_state.volume), 0xFFFFU},
        {RDA5807_REG_I2S, rda5807_i2s_word(), 0xFFFFU},
    };
    const size_t count = s_state.i2s ? 4U : 3U;
    bool repaired = false;
    for (size_t i = 0U; i < count; ++i) {
        uint16_t value = 0U;
        if (!read_register_twice(setup[i].reg, &value)) continue;
        if ((value & setup[i].mask) == (setup[i].want & setup[i].mask)) continue;
        ESP_LOGW(TAG, "%02xh was %04x, not %04x; writing it again", setup[i].reg, value,
                 setup[i].want);
        (void)write_register(setup[i].reg, setup[i].want);
        repaired = true;
    }
    /* The one time this fired on the bench every register it checks was
     * back at the chip's own defaults - a reset, not a spoiled write - and
     * a reset also loses the channel. */
    if (khz == 0U) return repaired;
    if (repaired) {
        (void)write_register(RDA5807_REG_CHANNEL, rda5807_tune_word(khz));
        return true;
    }
    /* And the channel on its own: on 2026-12-17 the bench's chip went to
     * 87.0 MHz - channel 0, where a reset leaves it - in the middle of a
     * station, after 25 ms of silence too short for the pipe to call dead,
     * and played the noise there with every setup register as written. The
     * frequency it is on is 0Ah's, which a seek moves too; with a tune or a
     * seek still running there is nothing to compare yet. */
    uint16_t word = 0U;
    if (!read_register_twice(RDA5807_REG_STATUS, &word)) return false;
    rda5807_status_t status;
    rda5807_parse_status(word, 0U, &status);
    if (!status.tune_complete || status.khz == khz) return false;
    ESP_LOGW(TAG, "on %u kHz, not %u; tuning again", (unsigned)status.khz, (unsigned)khz);
    (void)write_register(RDA5807_REG_CHANNEL, rda5807_tune_word(khz));
    return true;
}

void fm_tuner_settled(uint32_t khz)
{
    if (s_device == NULL) return;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_khz = khz;
    xSemaphoreGive(s_lock);
}

bool fm_tuner_repair(void)
{
    if (s_device == NULL || !s_state.enabled) return false;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    const bool repaired = repair();
    xSemaphoreGive(s_lock);
    return repaired;
}

esp_err_t fm_tuner_poll(rda5807_status_t *status, uint16_t blocks[4], bool *ready,
                        bool *block_a_ok, bool *block_b_ok)
{
    ESP_RETURN_ON_FALSE(status != NULL && blocks != NULL && ready != NULL && block_a_ok != NULL &&
                            block_b_ok != NULL,
                        ESP_ERR_INVALID_ARG, TAG, "poll");
    LOCKED(poll(status, blocks, ready, block_a_ok, block_b_ok));
}

esp_err_t fm_tuner_read_rds(uint16_t blocks[4], bool *ready, bool *block_a_ok, bool *block_b_ok)
{
    ESP_RETURN_ON_FALSE(blocks != NULL && ready != NULL && block_a_ok != NULL && block_b_ok != NULL,
                        ESP_ERR_INVALID_ARG, TAG, "rds");
    LOCKED(read_rds(blocks, ready, block_a_ok, block_b_ok));
}
