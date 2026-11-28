#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The alarm clock: what is set, when it next goes off, and how long the board
 * may sleep before it does.
 *
 * All of it is arithmetic on the wall clock, which is exactly the part that is
 * easy to get wrong and impossible to see going wrong - a device that rings on
 * the wrong day rings once a week. So it lives here, pure and host-tested, and
 * the device files only ask it questions. Nothing in here reads the clock: the
 * caller passes what `device_clock_now()` and `device_clock_today()` gave it.
 *
 * Days are a bitmask over `struct tm.tm_wday` - bit 0 is Sunday - because that
 * is the number the C library hands out and converting it twice is a bug
 * waiting to happen. The page shows Monday first; that is the page's business.
 */

/* Every day. Also the default: a mask is never empty - the setter refuses zero
 * and the page will not let the last day be unticked - because an alarm with
 * no days is a switch that is on and does nothing. */
#define ALARM_DAYS_ALL 0x7FU

/* Minutes in a week, which is what a distance to the next firing is measured
 * in and the largest one there is: the same minute next week. */
#define ALARM_WEEK_MINUTES 10080U

/* What the alarm plays. FM only on a board with a tuner; the setting is kept
 * either way, and a board that has lost its tuner rings the radio instead.
 * LAST is whatever was playing when the radio was switched off, started the
 * way autoplay starts it after the power button - it needs no station of its
 * own (asked for by Ден, 2026-10-29). */
typedef enum {
    ALARM_SOURCE_RADIO = 0,
    ALARM_SOURCE_FM = 1,
    ALARM_SOURCE_LAST = 2,
} alarm_source_t;

typedef struct {
    bool enabled;
    uint8_t hour;   /* 0..23 */
    uint8_t minute; /* 0..59 */
    /* Bit N is weekday N, Sunday first. Never 0 - see ALARM_DAYS_ALL. */
    uint8_t days;
    /* The station's number as the panel and the page print it, counting from
     * 1, not the catalog index. That is what the user chose from the list, and
     * a number is what survives an edit that inserts a row above it about as
     * well as an index does - but at least it is the number they saw. 0 means
     * no station has been chosen and the alarm cannot ring. */
    uint8_t station;
    uint8_t volume; /* 0..100 */
    uint8_t source; /* alarm_source_t */
    /* The FM preset, counting from 1 like `station` - its own number, so
     * switching the source back and forth loses neither choice. */
    uint8_t fm_station;
} alarm_config_t;

/* The switch-off alarm: a second alarm of its own, with its own time and
 * days, that puts the radio to sleep whatever is playing and whoever turned
 * it on. It used to be part of the alarm - a time to switch off at, counted
 * from the ringing and only on a morning the alarm had woken the board - and
 * users found the pair hard to set: the evening's switch-off had to be the
 * morning alarm's. Split off 2026-10-27.
 *
 * Nothing to play and nothing to wake for: a board already asleep at its time
 * has nothing to switch off, so this never arms a wake-up. */
typedef struct {
    bool enabled;
    uint8_t hour;   /* 0..23 */
    uint8_t minute; /* 0..59 */
    uint8_t days;   /* as alarm_config_t's, never 0 */
} alarm_off_t;

/* The source as settings.csv and the web page spell it: "radio", "fm" or
 * "last"; anything out of range is the radio. */
const char *alarm_source_name(alarm_source_t source);

/* Switched on, with a day and numbers in range. */
bool alarm_off_valid(const alarm_off_t *off);
bool alarm_off_due(const alarm_off_t *off, int weekday, int hour, int minute);

/* Whether this configuration could ever ring: switched on, a station chosen
 * for its source - none for LAST - and the numbers in range. */
bool alarm_config_valid(const alarm_config_t *config);

/* The station to play and from where: the FM preset when FM is chosen and the
 * board has a tuner (`fm_present`), the radio's station otherwise - also when
 * FM was chosen on a board that has lost its tuner since. LAST is LAST, with
 * no station: 0, as when there is nothing to play. */
alarm_source_t alarm_play_source(const alarm_config_t *config, bool fm_present);
uint8_t alarm_play_station(const alarm_config_t *config, bool fm_present);

/* Is this very minute the one? The caller asks once a second and the guard
 * below is what turns that into one firing. */
bool alarm_schedule_due(const alarm_config_t *config, int weekday, int hour, int minute);

/* Minutes from the given moment to the next firing, counted *strictly
 * forward*: a call made during the alarm's own minute answers with the one
 * after it, never 0. That is not a detail - it is what stops the sleep button
 * pressed while the alarm is ringing from arming a wake-up one second later
 * and bringing the whole device back. The range is 1..ALARM_WEEK_MINUTES.
 *
 * False when the alarm could not ring at all, which leaves `*minutes_ahead`
 * alone. */
bool alarm_schedule_next_minutes(const alarm_config_t *config, int weekday, int hour,
                                 int minute, uint16_t *minutes_ahead);

/* The same distance in seconds, given where the current minute already is.
 * At least 1, for the reason above. */
bool alarm_schedule_next_seconds(const alarm_config_t *config, int weekday, int hour,
                                 int minute, int second, uint32_t *seconds_ahead);

/* One firing per minute, however often this is asked.
 *
 * `armed` starts true so that a board which boots *into* the alarm's minute -
 * which is precisely what the last hop below is for - rings instead of waiting
 * for the next one. It is armed again as soon as the clock leaves that minute,
 * which needs no timestamp to compare against and so cannot be fooled by the
 * clock being set backwards. */
typedef struct {
    bool armed;
} alarm_guard_t;

void alarm_guard_init(alarm_guard_t *guard);
bool alarm_guard_take_due(alarm_guard_t *guard, const alarm_config_t *config, int weekday,
                          int hour, int minute);

/* The same one-per-minute for the switch-off, with the opposite start: it
 * starts disarmed, so a board switched on during the switch-off's own minute
 * is not put straight back to sleep. It arms once the clock leaves that
 * minute, as the alarm's guard re-arms. */
void alarm_off_guard_init(alarm_guard_t *guard);
bool alarm_off_guard_take_due(alarm_guard_t *guard, const alarm_off_t *off, int weekday,
                              int hour, int minute);

/* How early the board wakes for the quiet check: far enough out that the
 * drift it is there to correct - the RTC counts on an internal RC oscillator
 * while the chip sleeps, and a night of it is worth minutes - cannot have
 * pushed the alarm past this point. Nothing is switched on for it: no panel,
 * no peripheral rail, only Wi-Fi long enough to hear a time server. */
#define ALARM_CHECK_LEAD_SECONDS 600U
/* How early the board boots for real: enough for Wi-Fi, the catalog and a
 * buffer, so the sound starts at the minute rather than a boot after it. */
#define ALARM_BOOT_LEAD_SECONDS 60U
/* Shorter than this is not worth a sleep - the board would spend it booting
 * again - so the last hop just stays awake. */
#define ALARM_MIN_SLEEP_SECONDS 30U

/* How long the alarm takes to come up from silence to its volume. Fixed, not
 * a setting: users asked for the radio to wake them gently, not for one
 * more number to choose (Ден, 2026-11-28). */
#define ALARM_RISE_MS 15000U

/* The volume `elapsed_ms` into the rise towards `target`: 0 at the start,
 * straight up, `target` from ALARM_RISE_MS on. Rounded up, so the first
 * step that can be heard comes as soon as it can. */
uint8_t alarm_rise_volume(uint8_t target, uint32_t elapsed_ms);

/* The lead for the hop being taken now: the long one while there is still
 * room for a quiet check before it, the short one otherwise. */
uint32_t alarm_hop_lead_seconds(uint32_t seconds_to_alarm);

/* The timer to arm when going to sleep, in seconds; 0 when there is no alarm
 * to wake for and the button is the only way back. Never 0 when there is one -
 * an alarm closer than the lead wakes the board at once, which is the honest
 * answer to "sleep now, ring in twenty seconds". */
uint32_t alarm_sleep_wake_after_seconds(const alarm_config_t *config, bool clock_valid,
                                        int weekday, int hour, int minute, int second);

typedef enum {
    /* Nothing to wake for: carry on with the ordinary boot. */
    ALARM_BOOT_NO_ALARM = 0,
    /* Too early still - back to sleep for `sleep_seconds`, screen dark. */
    ALARM_BOOT_SLEEP_AGAIN,
    /* Close enough: finish booting and let it ring. */
    ALARM_BOOT_PROCEED,
} alarm_boot_action_t;

/* What a board woken by the timer should do, once it has had a chance to
 * correct its clock. `seconds_to_alarm` is what alarm_schedule_next_seconds()
 * answered afterwards. */
alarm_boot_action_t alarm_boot_decide(const alarm_config_t *config, bool clock_valid,
                                      uint32_t seconds_to_alarm, uint32_t *sleep_seconds);

/* Which of the two came last before this minute, looking back up to a week:
 * the alarm's ringing (true - the radio should be on) or the switch-off
 * (false). The minute itself counts as passed, and a tie - both set to the
 * same minute - goes to the switch-off, since a board left asleep is the
 * safer guess. False, leaving `*on` alone, unless both are valid. */
bool alarm_schedule_on_now(const alarm_config_t *alarm, const alarm_off_t *off, int weekday,
                           int hour, int minute, bool *on);

/* The power coming back: what a board switched on by its supply rather than
 * by a key should do, when the user has asked it to carry on as it was (asked
 * on the forum 2026-11-08: a shop's radio switching its amplifier woke at
 * night after a power cut). With the alarm and the switch-off both set the
 * schedule decides, since what was going on before the cut may be hours out
 * of date by the time the power comes back; without them, whether the board
 * was asleep when it went. */
typedef enum {
    /* Not a power-on, or not asked for: the ordinary boot. */
    POWER_RESTORE_BOOT = 0,
    /* Boot, and resume what was playing past the autoplay switch. */
    POWER_RESTORE_PLAY,
    /* Back to sleep, waking for the alarm if there is one. */
    POWER_RESTORE_SLEEP,
    /* The schedule decides, and the clock is not known yet: sleep a while
     * and ask again - a router that lost the same power takes minutes. */
    POWER_RESTORE_WAIT_FOR_CLOCK,
    /* Boot, and start nothing: where the timer's end is a pause rather than
     * a sleep (device_timer_off_t), what was off is a radio awake with its
     * sound stopped - the clock on the panel, no music. */
    POWER_RESTORE_QUIET,
} power_restore_action_t;

/* What the mark the board keeps across the cut says. */
typedef enum {
    POWER_MARK_AWAKE = 0,
    POWER_MARK_ASLEEP = 1,
    /* Asleep after a power-on, waiting for a clock to decide by. */
    POWER_MARK_WAITING = 2,
    /* Awake, its sound paused by the sleep timer or the switch-off, and not
     * played since. */
    POWER_MARK_PAUSED = 3,
} power_mark_t;

/* How long POWER_RESTORE_WAIT_FOR_CLOCK sleeps before asking again. */
#define POWER_RESTORE_RETRY_SECONDS 300U

/* `pause_mode` is the timer ending in a pause: the schedule's "off" is then
 * POWER_RESTORE_QUIET rather than a sleep. */
power_restore_action_t power_restore_decide(bool enabled, bool powered_on, power_mark_t mark,
                                            const alarm_config_t *alarm,
                                            const alarm_off_t *off, bool pause_mode,
                                            bool clock_valid, int weekday, int hour,
                                            int minute);

#ifdef ESP_PLATFORM
/* This boot exists because the alarm is about to go off.
 *
 * Set by the boot path before anything else runs and taken once by the UI, so
 * that autoplay does not resume last night's station a minute before the
 * alarm switches to this morning's - and so the panel stays dark until it
 * rings. A plain flag needs no lock: it is written while app_main is still the
 * only task and read after that. */
void alarm_boot_mark_pending(void);
bool alarm_boot_pending(void);
bool alarm_boot_take_pending(void);

/* The mark, in NVS: written as the board goes to sleep and by the power-on
 * check, cleared by a boot that carries on. A write of the value already
 * there writes nothing, so this costs a flash write only when it changes -
 * about twice a day. Read as AWAKE when it was never written. */
power_mark_t power_mark_read(void);
void power_mark_write(power_mark_t mark);

/* This boot came back from a power cut into something that was playing:
 * resume it past the autoplay switch. Set and taken like the alarm's. */
void power_restore_mark_resume(void);
bool power_restore_take_resume(void);
/* This boot came back from a power cut into a radio whose sound was off:
 * start nothing. Set and taken the same way. */
void power_restore_mark_quiet(void);
bool power_restore_quiet_pending(void);
bool power_restore_take_quiet(void);
#endif

/* "HH:MM" both ways, since the setting is stored and sent as text. The parser
 * takes exactly five characters and two-digit fields - "7:5" is refused, not
 * guessed at. */
bool alarm_time_parse(const char *text, uint8_t *hour, uint8_t *minute);
void alarm_time_format(char *out, size_t size, uint8_t hour, uint8_t minute);
