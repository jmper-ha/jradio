#include "ota_update.h"

#include <stdlib.h>
#include <string.h>

#include "board_display_profile.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_image_format.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "ota_www.h"
#include "player_control.h"
#include "board_ws2812.h"

static const char *TAG = "ota";

#define OTA_FS_ROOT "/littlefs"

/* Long enough for the page's next poll to read "restarting" rather than lose
 * the connection mid-question and report a failure. */
#define OTA_RESTART_DELAY_US (1500 * 1000)

/* This build's own mark, right after the app description where the next
 * build's check looks for it. Read below as the display an incoming image
 * must match - through a volatile read, because that read is the only thing
 * keeping --gc-sections from dropping the section: a plain one the compiler
 * folds to the constant, which left the first try of this without its mark. */
const __attribute__((section(".rodata_custom_desc"), used)) ota_image_mark_t ota_image_mark = {
    .magic = OTA_IMAGE_MARK_MAGIC,
    .display = DISPLAY,
    .reserved = 0,
};

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static ota_status_t s_status;
/* The writer's own, not esp_ota_begin/write/end: those refuse factory as a
 * place to write ("the staging partition cannot be of type Factory"), and a
 * device running from ota_0 has no other slot to go to. The first update
 * went factory -> ota_0 and passed; the second, back the other way, failed
 * before a byte was written.
 *
 * Only the HTTP worker writes these; the panel reaches s_target through
 * confirm/cancel only once the state says the writing is over. */
static bool s_writing;
static size_t s_written;
static size_t s_erased;
static const esp_partition_t *s_target;
static esp_timer_handle_t s_restart_timer;
/* What the confirm installs: a verified app in s_target, unpacked pages in
 * www.new, or both. The page sends the pages first, then the app, and the
 * one press takes the two together. */
static bool s_app_ready;
static bool s_www_ready;
static char s_www_version[32];
/* In PSRAM, and only while an archive is coming in: it holds a tar block
 * and a path, internal RAM is short, and it is idle all the rest of the
 * time. Only the HTTP worker touches it. */
static ota_www_t *s_www;

static void set_state(ota_state_t state, const char *error)
{
    portENTER_CRITICAL(&s_lock);
    s_status.state = state;
    s_status.error = error;
    ++s_status.serial;
    portEXIT_CRITICAL(&s_lock);

    /* The strip follows the OTA transaction: red while writing, green while
     * waiting for the local confirmation, and red steady on failure. */
    switch (state) {
    case OTA_STATE_RECEIVING: ws_ota_state(WS_OTA_RECEIVING); break;
    /* Green belongs to the explicit confirmation window: the image and web
     * files are already written, and the radio is waiting for the encoder. */
    case OTA_STATE_CONFIRM: ws_ota_state(WS_OTA_CONFIRM); break;
    case OTA_STATE_FAILED: ws_ota_state(WS_OTA_FAILED); break;
    /* Confirmation has been accepted. Do not keep the waiting indication
     * running while the existing restart timer completes. */
    case OTA_STATE_RESTARTING: ws_ota_state(WS_OTA_OFF); break;
    default: ws_ota_state(WS_OTA_OFF); break;
    }
}

void ota_update_get_status(ota_status_t *status)
{
    portENTER_CRITICAL(&s_lock);
    *status = s_status;
    portEXIT_CRITICAL(&s_lock);
}

const char *ota_update_running_slot(void)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    return running != NULL ? running->label : "";
}

/* The app slot that is not running. The table is the one on the board, not
 * the one this firmware was built with, and there are two of them about:
 * ota_0 + ota_1 since v1.6.1, factory + ota_0 on a board last flashed by
 * cable before it. ESP-IDF's helper picks between OTA slots but never
 * answers factory, so the old pair is decided here. */
static const esp_partition_t *other_slot(void)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    if (running != NULL && running->subtype == ESP_PARTITION_SUBTYPE_APP_FACTORY) {
        return esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0,
                                        NULL);
    }
    const esp_partition_t *factory =
        esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, NULL);
    if (factory != NULL) return factory;
    return esp_ota_get_next_update_partition(NULL);
}

static void confirm_running(void *arg);

static void release_handle(void)
{
    s_writing = false;
}

static void drop_staged(void)
{
    s_app_ready = false;
    if (s_www_ready) ota_www_discard(OTA_FS_ROOT);
    s_www_ready = false;
    s_www_version[0] = '\0';
}

/* The sound goes first, for either half. The flash is written with the
 * cache off, and a stream fed between erases only stutters; a stream starting
 * a TLS session beside it is also what internal RAM has least room for. The
 * web files come first and used to leave the music on - stuttering through
 * the archive and stopping only when the firmware began. */
static void stop_sound(void)
{
    const player_command_t stop = {
        .kind = PLAYER_COMMAND_STOP_SOURCE,
        .source = AUDIO_SOURCE_NONE,
        .item_index = PLAYER_ITEM_NONE,
    };
    if (!player_control_post(&stop)) ESP_LOGW(TAG, "stop for the update was not queued");
}

esp_err_t ota_update_begin(const uint8_t *head, size_t head_length, size_t total,
                           ota_image_result_t *why)
{
    *why = OTA_IMAGE_OK;
    ota_status_t now;
    ota_update_get_status(&now);
    if (now.state == OTA_STATE_RESTARTING) return ESP_ERR_INVALID_STATE;
    /* Whatever an earlier upload left open, this one replaces it - a page
     * reloaded mid-upload never sends the end of the first one. */
    release_handle();
    /* An update started inside the first thirty seconds comes from a radio
     * well enough to take one: it is confirmed now, or the bootloader would
     * treat the restart into the new firmware as this one failing. */
    confirm_running(NULL);

    ota_image_info_t info;
    const unsigned own_display = *(const volatile uint16_t *)&ota_image_mark.display;
    *why = ota_image_check(head, head_length, own_display, &info);
    /* Pages unpacked for another version would leave the two halves
     * disagreeing - the very thing the archive is for. Dropped, so the same
     * firmware sent again on its own goes through. */
    if (*why == OTA_IMAGE_OK && s_www_ready && strcmp(s_www_version, info.version) != 0) {
        ESP_LOGW(TAG, "web files are %s, the firmware %s", s_www_version, info.version);
        drop_staged();
        *why = OTA_IMAGE_WEB_MISMATCH;
    }
    if (*why != OTA_IMAGE_OK) {
        ESP_LOGW(TAG, "refused an image: %s (version '%s')", ota_image_result_code(*why),
                 info.version);
        return ESP_ERR_INVALID_ARG;
    }
    s_app_ready = false;
    s_target = other_slot();
    if (s_target == NULL) return ESP_ERR_NOT_FOUND;
    if (total > s_target->size) {
        ESP_LOGW(TAG, "image of %u bytes does not fit the %u-byte slot", (unsigned)total,
                 (unsigned)s_target->size);
        return ESP_ERR_INVALID_SIZE;
    }

    stop_sound();

    portENTER_CRITICAL(&s_lock);
    s_status.done = 0U;
    s_status.total = total;
    memcpy(s_status.version, info.version, sizeof(s_status.version));
    portEXIT_CRITICAL(&s_lock);
    set_state(OTA_STATE_RECEIVING, NULL);

    s_written = 0U;
    s_erased = 0U;
    s_writing = true;
    esp_err_t err = ota_update_write(head, head_length);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "cannot start writing %s: %s", s_target->label, esp_err_to_name(err));
        ota_update_abort("flash");
        return err;
    }
    ESP_LOGI(TAG, "writing %s (%u bytes) to %s", info.version, (unsigned)total,
             s_target->label);
    return ESP_OK;
}

esp_err_t ota_update_write(const void *data, size_t length)
{
    if (!s_writing) return ESP_ERR_INVALID_STATE;
    if (length > s_target->size - s_written) return ESP_ERR_INVALID_SIZE;
    /* Each sector erased as the write reaches it, instead of three megabytes
     * up front - which held the flash, and with it every task running from
     * it, for tens of seconds. */
    esp_err_t err = ESP_OK;
    while (err == ESP_OK && s_erased < s_written + length) {
        err = esp_partition_erase_range(s_target, s_erased, s_target->erase_size);
        s_erased += s_target->erase_size;
    }
    if (err == ESP_OK) err = esp_partition_write(s_target, s_written, data, length);
    if (err == ESP_OK) {
        s_written += length;
        portENTER_CRITICAL(&s_lock);
        s_status.done += length;
        portEXIT_CRITICAL(&s_lock);
    }
    return err;
}

esp_err_t ota_update_finish(bool ask)
{
    if (!s_writing) return ESP_ERR_INVALID_STATE;
    s_writing = false;
    /* The check esp_ota_end makes: the whole image - segments, checksum, the
     * appended SHA-256 - which a file cut short or garbled on the way does
     * not pass. */
    const esp_partition_pos_t where = {.offset = s_target->address, .size = s_target->size};
    esp_image_metadata_t metadata;
    const esp_err_t err = esp_image_verify(ESP_IMAGE_VERIFY, &where, &metadata);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "the written image does not verify: %s", esp_err_to_name(err));
        drop_staged();
        set_state(OTA_STATE_FAILED, "verify");
        return err;
    }
    ESP_LOGI(TAG, "image verified in %s%s%s", s_target->label,
             s_www_ready ? " with its web files" : "", ask ? "; waiting for the encoder" : "");
    s_app_ready = true;
    if (ask) set_state(OTA_STATE_CONFIRM, NULL);
    return ESP_OK;
}

void ota_update_abort(const char *error)
{
    release_handle();
    drop_staged();
    set_state(OTA_STATE_FAILED, error);
}

esp_err_t ota_update_www_begin(size_t total)
{
    ota_status_t now;
    ota_update_get_status(&now);
    if (now.state == OTA_STATE_RESTARTING) return ESP_ERR_INVALID_STATE;
    release_handle();
    drop_staged();
    confirm_running(NULL);
    if (s_www == NULL) {
        s_www = heap_caps_malloc(sizeof(*s_www), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (s_www == NULL) s_www = malloc(sizeof(*s_www));
        if (s_www == NULL) return ESP_ERR_NO_MEM;
    }
    portENTER_CRITICAL(&s_lock);
    s_status.done = 0U;
    s_status.total = total;
    s_status.version[0] = '\0';
    portEXIT_CRITICAL(&s_lock);
    set_state(OTA_STATE_RECEIVING, NULL);
    stop_sound();
    if (!ota_www_begin(s_www, OTA_FS_ROOT)) {
        ESP_LOGE(TAG, "cannot make %s/www.new", OTA_FS_ROOT);
        ota_update_abort("write");
        return ESP_FAIL;
    }
    return ESP_OK;
}

ota_tar_result_t ota_update_www_write(const void *data, size_t length)
{
    const ota_tar_result_t result = ota_www_write(s_www, data, length);
    if (result == OTA_TAR_OK) {
        portENTER_CRITICAL(&s_lock);
        s_status.done += length;
        portEXIT_CRITICAL(&s_lock);
    }
    return result;
}

ota_tar_result_t ota_update_www_finish(bool app_follows)
{
    const ota_tar_result_t result = ota_www_finish(s_www);
    if (result != OTA_TAR_OK) {
        ESP_LOGW(TAG, "web files refused: %s", ota_tar_result_code(result));
        set_state(OTA_STATE_FAILED, ota_tar_result_code(result));
        return result;
    }
    s_www_ready = true;
    memcpy(s_www_version, s_www->version, sizeof(s_www_version));
    portENTER_CRITICAL(&s_lock);
    memcpy(s_status.version, s_www_version, sizeof(s_status.version));
    portEXIT_CRITICAL(&s_lock);
    ESP_LOGI(TAG, "web files for %s unpacked%s", s_www_version,
             app_follows ? "; the firmware comes next" : "; waiting for the encoder");
    /* With a firmware to follow there is nothing to ask yet: the question
     * comes once, after both. */
    set_state(app_follows ? OTA_STATE_IDLE : OTA_STATE_CONFIRM, NULL);
    return OTA_TAR_OK;
}

void ota_update_www_abort(void)
{
    if (s_www != NULL) ota_www_abort(s_www);
    drop_staged();
    set_state(OTA_STATE_FAILED, "upload");
}

void ota_update_boot_cleanup(void)
{
    ota_www_boot_cleanup(OTA_FS_ROOT);
}

static void restart_now(void *arg)
{
    (void)arg;
    esp_restart();
}

/* Both ways in end here: the pages swapped, the boot slot switched, the
 * restart a moment later. */
static esp_err_t install_staged(const char *version)
{
    /* The pages first: if they cannot be swapped the old ones are put back,
     * and the firmware is not switched either - a new app over old pages is
     * the mismatch this was meant to end. */
    if (s_www_ready && !ota_www_apply(OTA_FS_ROOT)) {
        ESP_LOGE(TAG, "cannot swap in the web files for %s", s_www_version);
        drop_staged();
        set_state(OTA_STATE_FAILED, "write");
        return ESP_FAIL;
    }
    s_www_ready = false;
    if (s_app_ready) {
        const esp_err_t err = esp_ota_set_boot_partition(s_target);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "cannot switch to %s: %s", s_target->label, esp_err_to_name(err));
            drop_staged();
            set_state(OTA_STATE_FAILED, "flash");
            return err;
        }
        ESP_LOGW(TAG, "booting %s from %s next; restarting", version, s_target->label);
    } else {
        ESP_LOGW(TAG, "web files for %s installed; restarting", version);
    }
    set_state(OTA_STATE_RESTARTING, NULL);
    if (s_restart_timer == NULL) {
        const esp_timer_create_args_t args = {.callback = restart_now, .name = "ota_restart"};
        if (esp_timer_create(&args, &s_restart_timer) != ESP_OK) esp_restart();
    }
    if (esp_timer_start_once(s_restart_timer, OTA_RESTART_DELAY_US) != ESP_OK) esp_restart();
    return ESP_OK;
}

esp_err_t ota_update_confirm(void)
{
    ota_status_t now;
    ota_update_get_status(&now);
    if (now.state != OTA_STATE_CONFIRM || (!s_app_ready && !s_www_ready)) {
        return ESP_ERR_INVALID_STATE;
    }
    return install_staged(now.version);
}

/* Thirty seconds of a boot that got through app_main: a firmware that resets
 * at start, in the first stream or on the first redraw has done so by then.
 * One that is broken later - a source that fails, say - is not caught; the
 * point is a radio that comes back up, not one that is perfect. */
#define OTA_CONFIRM_AFTER_US (30LL * 1000 * 1000)

static void confirm_running(void *arg)
{
    (void)arg;
    esp_ota_img_states_t state;
    const esp_partition_t *running = esp_ota_get_running_partition();
    if (running == NULL || esp_ota_get_state_partition(running, &state) != ESP_OK ||
        state != ESP_OTA_IMG_PENDING_VERIFY) {
        return;
    }
    const esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "%s confirmed; the bootloader keeps it", running->label);
    } else {
        ESP_LOGE(TAG, "cannot confirm %s: %s", running->label, esp_err_to_name(err));
    }
}

void ota_update_confirm_after_boot(void)
{
    static esp_timer_handle_t timer;
    if (timer != NULL) return;
    const esp_timer_create_args_t args = {.callback = confirm_running, .name = "ota_confirm"};
    if (esp_timer_create(&args, &timer) != ESP_OK ||
        esp_timer_start_once(timer, OTA_CONFIRM_AFTER_US) != ESP_OK) {
        /* No timer, no probation to wait out: confirmed now rather than left
         * for the bootloader to undo at the next reset. */
        confirm_running(NULL);
    }
}

esp_err_t ota_update_install(void)
{
    ota_status_t now;
    ota_update_get_status(&now);
    if (now.state == OTA_STATE_RESTARTING || !s_app_ready) return ESP_ERR_INVALID_STATE;
    return install_staged(now.version);
}

void ota_update_cancel(void)
{
    ota_status_t now;
    ota_update_get_status(&now);
    if (now.state != OTA_STATE_CONFIRM) return;
    ESP_LOGI(TAG, "update to %s declined on the panel", now.version);
    drop_staged();
    set_state(OTA_STATE_IDLE, "declined");
}
