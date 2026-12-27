#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "device_settings.h"
#include "settings_csv.h"
#include "web_settings.h"

static const char *test_path = "/tmp/jradio-web-settings.csv";

static void reset_file(void)
{
    // A value still waiting for the writer belongs to the file before.
    (void)settings_csv_flush_pending();
    (void)unlink(test_path);
    FILE *file = fopen(test_path, "w");
    assert(file != NULL);
    // A line this layer knows nothing about, to prove a web write leaves the
    // rest of the file alone - the last station lives in here too.
    fputs("station_url,http://example.invalid/stream\n", file);
    fclose(file);
}

static bool parse_one(const char *body, web_settings_change_t *change)
{
    return web_settings_parse(body, strlen(body), change);
}

static void test_choices_are_named_not_numbered(void)
{
    web_settings_change_t change;
    assert(parse_one("{\"field\":\"language\",\"value\":\"en\"}", &change));
    assert(change.field == WEB_SETTINGS_FIELD_LANGUAGE);
    assert(change.value == DEVICE_LANGUAGE_EN);

    assert(parse_one("{\"field\":\"language\",\"value\":\"ru\"}", &change));
    assert(change.value == DEVICE_LANGUAGE_RU);

    assert(parse_one("{\"field\":\"home_screen\",\"value\":\"feed\"}", &change));
    assert(change.field == WEB_SETTINGS_FIELD_HOME_SCREEN);
    assert(change.value == DEVICE_HOME_SCREEN_FEED);

    assert(parse_one("{\"field\":\"scroll\",\"value\":\"left\"}", &change));
    assert(change.field == WEB_SETTINGS_FIELD_SCROLL);
    assert(change.value == DEVICE_SCROLL_LEFT);

    assert(parse_one("{\"field\":\"buffer_view\",\"value\":\"graph\"}", &change));
    assert(change.field == WEB_SETTINGS_FIELD_BUFFER_VIEW);
    assert(change.value == DEVICE_BUFFER_VIEW_GRAPH);
    assert(parse_one("{\"field\":\"buffer_view\",\"value\":\"text\"}", &change));
    assert(change.value == DEVICE_BUFFER_VIEW_TEXT);

    assert(parse_one("{\"field\":\"files_end\",\"value\":\"repeat\"}", &change));
    assert(change.field == WEB_SETTINGS_FIELD_FILES_END);
    assert(change.value == DEVICE_FILES_END_REPEAT);
    assert(parse_one("{\"field\":\"files_end\",\"value\":\"stop\"}", &change));
    assert(change.value == DEVICE_FILES_END_STOP);
    assert(parse_one("{\"field\":\"files_end\",\"value\":\"next_folder\"}", &change));
    assert(change.value == DEVICE_FILES_END_NEXT_FOLDER);
    assert(!parse_one("{\"field\":\"files_end\",\"value\":\"shuffle\"}", &change));

    /* Four choices, not two: the weather service. Named as settings.csv
     * names them. */
    assert(parse_one("{\"field\":\"weather\",\"value\":\"off\"}", &change));
    assert(change.field == WEB_SETTINGS_FIELD_WEATHER);
    assert(change.value == DEVICE_WEATHER_OFF);
    assert(parse_one("{\"field\":\"weather\",\"value\":\"open_meteo\"}", &change));
    assert(change.value == DEVICE_WEATHER_OPEN_METEO);
    assert(parse_one("{\"field\":\"weather\",\"value\":\"wttr\"}", &change));
    assert(change.value == DEVICE_WEATHER_WTTR);
    assert(parse_one("{\"field\":\"weather\",\"value\":\"openweathermap\"}", &change));
    assert(change.value == DEVICE_WEATHER_OPENWEATHERMAP);
    assert(!parse_one("{\"field\":\"weather\",\"value\":\"accuweather\"}", &change));
    assert(!parse_one("{\"field\":\"weather\",\"value\":3}", &change));

    /* The screensaver: a four-way choice, a wait that has to be one of the
     * device's own steps - 45 is refused at the door rather than stored and
     * shown as a value the knob could never land on again - and an idle level
     * inside its own window, which starts below the panel's floor. */
    assert(parse_one("{\"field\":\"screensaver\",\"value\":\"clock\"}", &change));
    assert(change.field == WEB_SETTINGS_FIELD_SCREENSAVER);
    assert(change.value == DEVICE_SCREENSAVER_CLOCK);
    assert(parse_one("{\"field\":\"screensaver\",\"value\":\"dim\"}", &change));
    assert(change.value == DEVICE_SCREENSAVER_DIM);
    assert(parse_one("{\"field\":\"screensaver\",\"value\":\"blank\"}", &change));
    assert(change.value == DEVICE_SCREENSAVER_BLANK);
    assert(!parse_one("{\"field\":\"screensaver\",\"value\":\"stars\"}", &change));
    assert(parse_one("{\"field\":\"screensaver_seconds\",\"value\":300}", &change));
    assert(change.field == WEB_SETTINGS_FIELD_SCREENSAVER_SECONDS);
    assert(change.value == 300);
    assert(!parse_one("{\"field\":\"screensaver_seconds\",\"value\":45}", &change));
    assert(!parse_one("{\"field\":\"screensaver_seconds\",\"value\":\"300\"}", &change));
    assert(parse_one("{\"field\":\"screensaver_brightness\",\"value\":5}", &change));
    assert(change.field == WEB_SETTINGS_FIELD_SCREENSAVER_BRIGHTNESS);
    assert(change.value == 5);
    assert(!parse_one("{\"field\":\"screensaver_brightness\",\"value\":0}", &change));
    assert(!parse_one("{\"field\":\"screensaver_brightness\",\"value\":55}", &change));

    /* The coordinates and the key travel as text; whether they mean anything
     * is the setter's question, and the key's is the store's. */
    assert(parse_one("{\"field\":\"weather_latitude\",\"value\":\"-33.8688\"}", &change));
    assert(change.field == WEB_SETTINGS_FIELD_WEATHER_LATITUDE);
    assert(strcmp(change.text, "-33.8688") == 0);
    assert(parse_one("{\"field\":\"weather_longitude\",\"value\":\"151.2093\"}", &change));
    assert(change.field == WEB_SETTINGS_FIELD_WEATHER_LONGITUDE);
    assert(parse_one("{\"field\":\"openweathermap_key\",\"value\":"
                     "\"0123456789abcdef0123456789abcdef\"}", &change));
    assert(change.field == WEB_SETTINGS_FIELD_OPENWEATHERMAP_KEY);
    assert(strcmp(change.text, "0123456789abcdef0123456789abcdef") == 0);
    assert(!parse_one("{\"field\":\"weather_latitude\",\"value\":55.75}", &change));

    /* A name this build does not know is refused rather than falling back to
     * the first choice: the page would then show a value nobody asked for. */
    assert(!parse_one("{\"field\":\"language\",\"value\":\"de\"}", &change));
    // And the ordinal is not an accepted spelling of the name.
    assert(!parse_one("{\"field\":\"language\",\"value\":1}", &change));
    assert(!parse_one("{\"field\":\"language\",\"value\":true}", &change));
}

static void test_switches_take_booleans_only(void)
{
    web_settings_change_t change;
    assert(parse_one("{\"field\":\"autoplay\",\"value\":true}", &change));
    assert(change.field == WEB_SETTINGS_FIELD_AUTOPLAY);
    assert(change.value == 1);

    assert(parse_one("{\"field\":\"flip_horizontal\",\"value\":false}", &change));
    assert(change.field == WEB_SETTINGS_FIELD_FLIP_HORIZONTAL);
    assert(change.value == 0);

    assert(parse_one("{\"field\":\"invert_colors\",\"value\":true}", &change));
    assert(change.field == WEB_SETTINGS_FIELD_INVERT_COLORS);
    assert(change.value == 1);

    assert(!parse_one("{\"field\":\"autoplay\",\"value\":1}", &change));
    assert(!parse_one("{\"field\":\"autoplay\",\"value\":\"on\"}", &change));
}

/* Brightness stops where the encoder does. Below about ten the panel cannot be
 * read and zero looks like a dead device, so a slider that could reach them
 * would be a way to lose the screen from across the room. */
static void test_numbers_are_range_checked(void)
{
    web_settings_change_t change;
    assert(parse_one("{\"field\":\"brightness\",\"value\":10}", &change));
    assert(change.value == WEB_SETTINGS_BRIGHTNESS_MIN);
    assert(parse_one("{\"field\":\"brightness\",\"value\":100}", &change));
    assert(change.value == WEB_SETTINGS_BRIGHTNESS_MAX);
    assert(!parse_one("{\"field\":\"brightness\",\"value\":9}", &change));
    assert(!parse_one("{\"field\":\"brightness\",\"value\":101}", &change));
    assert(!parse_one("{\"field\":\"brightness\",\"value\":-5}", &change));

    assert(parse_one("{\"field\":\"ws2812_enabled\",\"value\":true}", &change));
    assert(change.field == WEB_SETTINGS_FIELD_WS2812_ENABLED && change.value == 1);
    assert(parse_one("{\"field\":\"ws2812_enabled\",\"value\":false}", &change));
    assert(change.field == WEB_SETTINGS_FIELD_WS2812_ENABLED && change.value == 0);
    assert(parse_one("{\"field\":\"ws2812_brightness\",\"value\":1}", &change));
    assert(change.field == WEB_SETTINGS_FIELD_WS2812_BRIGHTNESS && change.value == 1);
    assert(parse_one("{\"field\":\"ws2812_brightness\",\"value\":100}", &change));
    assert(!parse_one("{\"field\":\"ws2812_brightness\",\"value\":0}", &change));
    assert(!parse_one("{\"field\":\"ws2812_brightness\",\"value\":101}", &change));

    // The encoder's volume step: zero would be a knob that does nothing.
    assert(parse_one("{\"field\":\"volume_step\",\"value\":1}", &change));
    assert(change.field == WEB_SETTINGS_FIELD_VOLUME_STEP && change.value == 1);
    assert(parse_one("{\"field\":\"volume_step\",\"value\":20}", &change));
    assert(!parse_one("{\"field\":\"volume_step\",\"value\":0}", &change));
    assert(!parse_one("{\"field\":\"volume_step\",\"value\":21}", &change));
    // The FM level is signed as well, and narrower.
    assert(parse_one("{\"field\":\"fm_gain\",\"value\":-6}", &change));
    assert(change.field == WEB_SETTINGS_FIELD_FM_GAIN && change.value == -6);
    assert(parse_one("{\"field\":\"fm_gain\",\"value\":12}", &change));
    assert(!parse_one("{\"field\":\"fm_gain\",\"value\":-7}", &change));
    assert(!parse_one("{\"field\":\"fm_gain\",\"value\":13}", &change));
    // The balance: a step either side of the middle, ten at most.
    assert(parse_one("{\"field\":\"balance\",\"value\":-10}", &change));
    assert(change.field == WEB_SETTINGS_FIELD_BALANCE && change.value == -10);
    assert(parse_one("{\"field\":\"balance\",\"value\":10}", &change));
    assert(!parse_one("{\"field\":\"balance\",\"value\":-11}", &change));
    assert(!parse_one("{\"field\":\"balance\",\"value\":11}", &change));
    // The tone controls are a signed range too: a cut is a setting.
    assert(parse_one("{\"field\":\"tone_bass\",\"value\":-12}", &change));
    assert(change.field == WEB_SETTINGS_FIELD_TONE_BASS && change.value == -12);
    assert(parse_one("{\"field\":\"tone_treble\",\"value\":12}", &change));
    assert(!parse_one("{\"field\":\"tone_bass\",\"value\":-13}", &change));
    assert(!parse_one("{\"field\":\"tone_treble\",\"value\":13}", &change));
    assert(!parse_one("{\"field\":\"tone_bass\",\"value\":1.5}", &change));
    assert(parse_one("{\"field\":\"loudness\",\"value\":\"strong\"}", &change));
    assert(change.field == WEB_SETTINGS_FIELD_LOUDNESS && change.value == DEVICE_LOUDNESS_STRONG);
    assert(!parse_one("{\"field\":\"loudness\",\"value\":2}", &change));
    assert(!parse_one("{\"field\":\"loudness_treble\",\"value\":1}", &change));
    // The style by name, and nothing but the two.
    assert(parse_one("{\"field\":\"style\",\"value\":\"minimal\"}", &change));
    assert(change.field == WEB_SETTINGS_FIELD_STYLE && change.value == DEVICE_STYLE_MINIMAL);
    assert(!parse_one("{\"field\":\"style\",\"value\":\"retro\"}", &change));
    // The theme by name, its colours as text, and the reset as `true` only.
    assert(parse_one("{\"field\":\"theme\",\"value\":\"custom\"}", &change));
    assert(change.field == WEB_SETTINGS_FIELD_THEME && change.value == 2);
    assert(!parse_one("{\"field\":\"theme\",\"value\":\"neon\"}", &change));
    assert(parse_one("{\"field\":\"theme_dim\",\"value\":\"#a0b1c2\"}", &change));
    assert(change.field == WEB_SETTINGS_FIELD_THEME_DIM && strcmp(change.text, "#a0b1c2") == 0);
    assert(parse_one("{\"field\":\"theme_reset\",\"value\":true}", &change));
    assert(change.field == WEB_SETTINGS_FIELD_THEME_RESET && change.value == 1);
    // Refused as requests, before anything is written.
    assert(!parse_one("{\"field\":\"theme_dim\",\"value\":\"#a0b1c\"}", &change));
    assert(!parse_one("{\"field\":\"theme_dim\",\"value\":\"red\"}", &change));
    assert(!parse_one("{\"field\":\"theme_reset\",\"value\":false}", &change));
    // The minimal style's own: two presets, no contrast.
    assert(parse_one("{\"field\":\"min_theme\",\"value\":\"custom\"}", &change));
    assert(change.field == WEB_SETTINGS_FIELD_MIN_THEME && change.value == 1);
    assert(!parse_one("{\"field\":\"min_theme\",\"value\":\"contrast\"}", &change));
    assert(parse_one("{\"field\":\"min_theme_station\",\"value\":\"#a0b1c2\"}", &change));
    assert(change.field == WEB_SETTINGS_FIELD_MIN_THEME_STATION);
    assert(parse_one("{\"field\":\"min_theme_spectrum\",\"value\":\"#33cc66\"}", &change));
    assert(change.field == WEB_SETTINGS_FIELD_MIN_THEME_SPECTRUM);
    assert(parse_one("{\"field\":\"min_theme_reset\",\"value\":true}", &change));
    assert(change.field == WEB_SETTINGS_FIELD_MIN_THEME_RESET && change.value == 1);
    assert(!parse_one("{\"field\":\"min_theme_reset\",\"value\":false}", &change));
    // The switch that reversed the encoder is gone; a page that still sends it is refused.
    assert(!parse_one("{\"field\":\"encoder_reverse\",\"value\":true}", &change));

    // The volume has the whole range: silence is a thing to ask for.
    assert(parse_one("{\"field\":\"volume\",\"value\":0}", &change));
    assert(change.field == WEB_SETTINGS_FIELD_VOLUME);
    assert(change.value == 0);
    assert(parse_one("{\"field\":\"volume\",\"value\":100}", &change));
    assert(change.value == 100);
    assert(!parse_one("{\"field\":\"volume\",\"value\":101}", &change));
    // Rounding a fraction behind the caller's back would show a value the
    // device never took.
    assert(!parse_one("{\"field\":\"volume\",\"value\":55.5}", &change));
}

static void test_malformed_requests_are_refused(void)
{
    web_settings_change_t change;
    assert(!parse_one("", &change));
    assert(!parse_one("not json", &change));
    assert(!parse_one("[{\"field\":\"volume\",\"value\":10}]", &change));
    assert(!parse_one("{\"field\":\"volume\"}", &change));
    assert(!parse_one("{\"value\":10}", &change));
    assert(!parse_one("{\"field\":\"nothing\",\"value\":10}", &change));
    /* A third member is refused rather than ignored: it is how a page from an
     * older firmware announces that it means something this build does not,
     * and applying the half that parses would be worse than refusing. */
    assert(!parse_one("{\"field\":\"volume\",\"value\":10,\"extra\":1}", &change));
    // An embedded NUL never reaches cJSON, which would stop at it.
    const char embedded[] = "{\"field\":\"volume\",\"value\"\0:10}";
    assert(!web_settings_parse(embedded, sizeof(embedded) - 1U, &change));
    assert(!web_settings_parse(NULL, 4U, &change));
}

static void test_apply_writes_through_to_the_file(void)
{
    reset_file();
    device_settings_t settings;
    assert(device_settings_init_at(&settings, test_path));

    const web_settings_change_t brightness = {WEB_SETTINGS_FIELD_BRIGHTNESS, 35, ""};
    assert(web_settings_apply(&settings, &brightness));
    assert(settings.brightness == 35);

    const web_settings_change_t led_enabled = {WEB_SETTINGS_FIELD_WS2812_ENABLED, 0, ""};
    assert(web_settings_apply(&settings, &led_enabled));
    assert(!settings.ws2812_enabled);
    const web_settings_change_t led_brightness = {WEB_SETTINGS_FIELD_WS2812_BRIGHTNESS, 65, ""};
    assert(web_settings_apply(&settings, &led_brightness));
    assert(settings.ws2812_brightness == 65);

    const web_settings_change_t step = {WEB_SETTINGS_FIELD_VOLUME_STEP, 3, ""};
    assert(web_settings_apply(&settings, &step));
    const web_settings_change_t fm_gain = {WEB_SETTINGS_FIELD_FM_GAIN, -4, ""};
    assert(web_settings_apply(&settings, &fm_gain));
    assert(settings.fm_gain == -4);
    const web_settings_change_t balance = {WEB_SETTINGS_FIELD_BALANCE, 3, ""};
    assert(web_settings_apply(&settings, &balance));
    assert(settings.balance == 3);
    const web_settings_change_t theme = {WEB_SETTINGS_FIELD_THEME, DEVICE_THEME_CUSTOM, ""};
    assert(web_settings_apply(&settings, &theme));
    const web_settings_change_t style = {WEB_SETTINGS_FIELD_STYLE, DEVICE_STYLE_MINIMAL, ""};
    assert(web_settings_apply(&settings, &style));
    assert(settings.style == DEVICE_STYLE_MINIMAL);
    const web_settings_change_t accent = {WEB_SETTINGS_FIELD_THEME_ACCENT, 0, "#00ff00"};
    assert(web_settings_apply(&settings, &accent));
    assert(settings.theme_colors[5] == 0x00FF00);
    const web_settings_change_t saver_ground = {WEB_SETTINGS_FIELD_THEME_SAVER, 0, "#102030"};
    assert(web_settings_apply(&settings, &saver_ground));
    assert(settings.theme_colors[6] == 0x102030);
    // A colour that is not one is refused by the device, not stored.
    const web_settings_change_t junk = {WEB_SETTINGS_FIELD_THEME_GROUND, 0, "#00ff0"};
    assert(!web_settings_apply(&settings, &junk));
    assert(settings.theme_colors[0] == 0x101820);
    const web_settings_change_t no_reset = {WEB_SETTINGS_FIELD_THEME_RESET, 0, ""};
    assert(!web_settings_apply(&settings, &no_reset));
    assert(settings.theme_colors[5] == 0x00FF00);
    // The minimal theme goes to its own keys and leaves the classic one alone.
    const web_settings_change_t min_theme = {WEB_SETTINGS_FIELD_MIN_THEME, 1, ""};
    assert(web_settings_apply(&settings, &min_theme));
    assert(settings.min_theme == DEVICE_THEME_CUSTOM);
    const web_settings_change_t min_accent = {WEB_SETTINGS_FIELD_MIN_THEME_ACCENT, 0, "#4fc3f7"};
    assert(web_settings_apply(&settings, &min_accent));
    assert(settings.min_theme_colors[5] == 0x4FC3F7);
    const web_settings_change_t min_spectrum = {WEB_SETTINGS_FIELD_MIN_THEME_SPECTRUM, 0, "#33cc66"};
    assert(web_settings_apply(&settings, &min_spectrum));
    assert(settings.min_theme_colors[6] == 0x33CC66);
    assert(settings.theme_colors[5] == 0x00FF00);
    const web_settings_change_t min_reset = {WEB_SETTINGS_FIELD_MIN_THEME_RESET, 1, ""};
    assert(web_settings_apply(&settings, &min_reset));
    assert(settings.min_theme_colors[5] == 0xFFB347);
    assert(web_settings_apply(&settings, &min_accent));

    const web_settings_change_t scroll = {WEB_SETTINGS_FIELD_SCROLL, DEVICE_SCROLL_LEFT, ""};
    assert(web_settings_apply(&settings, &scroll));

    const web_settings_change_t buffer = {WEB_SETTINGS_FIELD_BUFFER_VIEW,
                                          DEVICE_BUFFER_VIEW_GRAPH, ""};
    assert(web_settings_apply(&settings, &buffer));

    /* Read back through a second copy, the way the device's UI task does after
     * it is told the file changed: that round trip is the whole mechanism by
     * which a browser change reaches the panel. */
    const web_settings_change_t weather = {WEB_SETTINGS_FIELD_WEATHER, DEVICE_WEATHER_WTTR, ""};
    assert(web_settings_apply(&settings, &weather));
    const web_settings_change_t latitude = {WEB_SETTINGS_FIELD_WEATHER_LATITUDE, 0, "59.93"};
    assert(web_settings_apply(&settings, &latitude));
    /* A coordinate off the globe is refused by the setter, which is what the
     * handler answers 500 to - and the card keeps what it had. */
    const web_settings_change_t off_globe = {WEB_SETTINGS_FIELD_WEATHER_LONGITUDE, 0, "181"};
    assert(!web_settings_apply(&settings, &off_globe));
    /* The key is not the card's at all: apply refuses it so the handler has
     * to route it, and a handler that forgot would fail loudly rather than
     * write a secret into settings.csv. */
    const web_settings_change_t key = {WEB_SETTINGS_FIELD_OPENWEATHERMAP_KEY, 0, "abcdefgh"};
    assert(!web_settings_apply(&settings, &key));
    const web_settings_change_t saver = {WEB_SETTINGS_FIELD_SCREENSAVER, DEVICE_SCREENSAVER_CLOCK,
                                         ""};
    assert(web_settings_apply(&settings, &saver));
    const web_settings_change_t after = {WEB_SETTINGS_FIELD_SCREENSAVER_SECONDS, 600, ""};
    assert(web_settings_apply(&settings, &after));
    const web_settings_change_t idle = {WEB_SETTINGS_FIELD_SCREENSAVER_BRIGHTNESS, 10, ""};
    assert(web_settings_apply(&settings, &idle));
    /* The device's name comes in as text and is refused by the setter where
     * it would cut the settings line. */
    web_settings_change_t name;
    assert(parse_one("{\"field\":\"device_name\",\"value\":\"Кухня\"}", &name));
    assert(name.field == WEB_SETTINGS_FIELD_DEVICE_NAME);
    assert(web_settings_apply(&settings, &name));
    assert(strcmp(settings.device_name, "Кухня") == 0);
    const web_settings_change_t bad_name = {WEB_SETTINGS_FIELD_DEVICE_NAME, 0, "a,b"};
    assert(!web_settings_apply(&settings, &bad_name));

    /* The alarm, one row per request like everything else. The time arrives as
     * text, since that is what an <input type="time"> has to send. */
    web_settings_change_t alarm_time;
    assert(parse_one("{\"field\":\"alarm_time\",\"value\":\"06:05\"}", &alarm_time));
    assert(web_settings_apply(&settings, &alarm_time));
    const web_settings_change_t bad_time = {WEB_SETTINGS_FIELD_ALARM_TIME, 0, "6:5"};
    assert(!web_settings_apply(&settings, &bad_time));
    const web_settings_change_t alarm_on = {WEB_SETTINGS_FIELD_ALARM_ENABLED, 1, ""};
    assert(web_settings_apply(&settings, &alarm_on));
    const web_settings_change_t alarm_days = {WEB_SETTINGS_FIELD_ALARM_DAYS, 0x3E, ""};
    assert(web_settings_apply(&settings, &alarm_days));
    const web_settings_change_t alarm_station = {WEB_SETTINGS_FIELD_ALARM_STATION, 7, ""};
    assert(web_settings_apply(&settings, &alarm_station));
    const web_settings_change_t alarm_volume = {WEB_SETTINGS_FIELD_ALARM_VOLUME, 30, ""};
    assert(web_settings_apply(&settings, &alarm_volume));
    /* An empty mask is refused all the way down: a page that managed to send
     * one must not be able to leave an alarm that is on and never rings. */
    web_settings_change_t no_days;
    assert(!parse_one("{\"field\":\"alarm_days\",\"value\":0}", &no_days));
    const web_settings_change_t empty_days = {WEB_SETTINGS_FIELD_ALARM_DAYS, 0, ""};
    assert(!web_settings_apply(&settings, &empty_days));
    assert(!parse_one("{\"field\":\"alarm_days\",\"value\":128}", &no_days));
    assert(!parse_one("{\"field\":\"alarm_station\",\"value\":100}", &no_days));

    /* The source by name, the preset by number, the switch-off as a switch
     * and a time like the alarm's own. */
    web_settings_change_t alarm_change;
    assert(parse_one("{\"field\":\"alarm_source\",\"value\":\"fm\"}", &alarm_change));
    assert(web_settings_apply(&settings, &alarm_change));
    assert(!parse_one("{\"field\":\"alarm_source\",\"value\":\"am\"}", &alarm_change));
    assert(parse_one("{\"field\":\"alarm_fm_station\",\"value\":4}", &alarm_change));
    assert(web_settings_apply(&settings, &alarm_change));
    assert(parse_one("{\"field\":\"alarm_off_enabled\",\"value\":true}", &alarm_change));
    assert(web_settings_apply(&settings, &alarm_change));
    assert(parse_one("{\"field\":\"alarm_off_time\",\"value\":\"22:45\"}", &alarm_change));
    assert(web_settings_apply(&settings, &alarm_change));
    assert(parse_one("{\"field\":\"alarm_off_time\",\"value\":\"25:00\"}", &alarm_change));
    assert(!web_settings_apply(&settings, &alarm_change));
    assert(parse_one("{\"field\":\"alarm_off_days\",\"value\":65}", &alarm_change));
    assert(web_settings_apply(&settings, &alarm_change));
    assert(!parse_one("{\"field\":\"alarm_off_days\",\"value\":0}", &alarm_change));
    assert(!parse_one("{\"field\":\"alarm_off_days\",\"value\":128}", &alarm_change));
    // What the sleep timer ends in, by name.
    assert(parse_one("{\"field\":\"timer_off\",\"value\":\"pause\"}", &alarm_change));
    assert(web_settings_apply(&settings, &alarm_change));
    assert(settings.timer_off == DEVICE_TIMER_OFF_PAUSE);
    assert(!parse_one("{\"field\":\"timer_off\",\"value\":\"off\"}", &alarm_change));
    const web_settings_change_t too_far = {WEB_SETTINGS_FIELD_ALARM_FM_STATION, 41, ""};
    assert(!web_settings_apply(&settings, &too_far));

    web_settings_change_t tone_change;
    assert(parse_one("{\"field\":\"tone_bass\",\"value\":-4}", &tone_change));
    assert(web_settings_apply(&settings, &tone_change));
    assert(parse_one("{\"field\":\"tone_treble\",\"value\":6}", &tone_change));
    assert(web_settings_apply(&settings, &tone_change));
    assert(parse_one("{\"field\":\"loudness\",\"value\":\"medium\"}", &tone_change));
    assert(web_settings_apply(&settings, &tone_change));
    assert(parse_one("{\"field\":\"loudness_treble\",\"value\":true}", &tone_change));
    assert(web_settings_apply(&settings, &tone_change));
    assert(parse_one("{\"field\":\"level_normalize\",\"value\":true}", &tone_change));
    assert(web_settings_apply(&settings, &tone_change));
    assert(parse_one("{\"field\":\"spdif_output\",\"value\":true}", &tone_change));
    assert(tone_change.field == WEB_SETTINGS_FIELD_SPDIF_OUTPUT);
    assert(web_settings_apply(&settings, &tone_change));
    assert(parse_one("{\"field\":\"soft_start\",\"value\":false}", &tone_change));
    assert(tone_change.field == WEB_SETTINGS_FIELD_SOFT_START);
    assert(web_settings_apply(&settings, &tone_change));
    assert(parse_one("{\"field\":\"radio_covers\",\"value\":true}", &tone_change));
    assert(tone_change.field == WEB_SETTINGS_FIELD_RADIO_COVERS);
    assert(web_settings_apply(&settings, &tone_change) && settings.radio_covers);
    assert(parse_one("{\"field\":\"song_id\",\"value\":\"remote\"}", &tone_change));
    assert(tone_change.field == WEB_SETTINGS_FIELD_SONG_ID);
    assert(web_settings_apply(&settings, &tone_change) &&
           settings.song_id == DEVICE_SONG_ID_REMOTE);
    assert(!parse_one("{\"field\":\"song_id\",\"value\":true}", &tone_change));
    assert(parse_one("{\"field\":\"feed_reverse\",\"value\":true}", &tone_change));
    assert(tone_change.field == WEB_SETTINGS_FIELD_FEED_REVERSE);
    assert(web_settings_apply(&settings, &tone_change));
    assert(!parse_one("{\"field\":\"power_restore\",\"value\":true}", &tone_change));
    assert(parse_one("{\"field\":\"power_restore\",\"value\":\"sleep\"}", &tone_change));
    assert(tone_change.value == DEVICE_POWER_RESTORE_SLEEP);
    assert(parse_one("{\"field\":\"power_restore\",\"value\":\"smart\"}", &tone_change));
    assert(tone_change.field == WEB_SETTINGS_FIELD_POWER_RESTORE);
    assert(web_settings_apply(&settings, &tone_change));

    device_settings_t reloaded;
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.brightness == 35);
    assert(!reloaded.ws2812_enabled);
    assert(reloaded.ws2812_brightness == 65);
    assert(reloaded.volume_step == 3U);
    assert(reloaded.theme == DEVICE_THEME_CUSTOM);
    assert(reloaded.theme_colors[5] == 0x00FF00);
    const web_settings_change_t reset = {WEB_SETTINGS_FIELD_THEME_RESET, 1, ""};
    assert(web_settings_apply(&reloaded, &reset));
    assert(reloaded.theme_colors[5] == 0xF2A33C);
    assert(reloaded.scroll == DEVICE_SCROLL_LEFT);
    assert(reloaded.buffer_view == DEVICE_BUFFER_VIEW_GRAPH);
    assert(reloaded.weather_provider == DEVICE_WEATHER_WTTR);
    assert(strcmp(reloaded.weather_latitude, "59.93") == 0);
    assert(strcmp(reloaded.weather_longitude, "37.62") == 0);
    assert(reloaded.screensaver == DEVICE_SCREENSAVER_CLOCK);
    assert(reloaded.screensaver_seconds == 600);
    assert(reloaded.screensaver_brightness == 10);
    assert(reloaded.alarm.enabled);
    assert(reloaded.alarm.hour == 6U && reloaded.alarm.minute == 5U);
    assert(reloaded.alarm.days == 0x3EU);
    assert(reloaded.alarm.station == 7U);
    assert(reloaded.alarm.volume == 30U);
    assert(reloaded.alarm.source == ALARM_SOURCE_FM);
    assert(reloaded.alarm.fm_station == 4U);
    assert(reloaded.alarm_off.enabled);
    assert(reloaded.alarm_off.hour == 22U && reloaded.alarm_off.minute == 45U);
    assert(reloaded.alarm_off.days == 65U);
    assert(reloaded.tone_bass == -4 && reloaded.tone_treble == 6);
    assert(reloaded.loudness == DEVICE_LOUDNESS_MEDIUM && reloaded.loudness_treble);
    assert(reloaded.level_normalize);
    assert(reloaded.spdif_output);
    assert(!reloaded.soft_start);
    assert(reloaded.feed_reverse);
    /* With the light sensor leading, the brightness is its own and a slider
     * moved anyway is refused; the manual level waits underneath. */
    web_settings_change_t light_change;
    assert(parse_one("{\"field\":\"auto_brightness\",\"value\":true}", &light_change));
    assert(light_change.field == WEB_SETTINGS_FIELD_AUTO_BRIGHTNESS);
    assert(web_settings_apply(&reloaded, &light_change));
    assert(parse_one("{\"field\":\"brightness\",\"value\":60}", &light_change));
    assert(!web_settings_apply(&reloaded, &light_change));
    device_settings_t sensed;
    assert(device_settings_init_at(&sensed, test_path));
    assert(sensed.auto_brightness && sensed.brightness == 35);
    assert(parse_one("{\"field\":\"auto_brightness\",\"value\":false}", &light_change));
    assert(web_settings_apply(&reloaded, &light_change));
    assert(reloaded.power_restore == DEVICE_POWER_RESTORE_SMART);
    char nothing[8];
    assert(!settings_csv_get(test_path, "openweathermap_key", nothing, sizeof(nothing)));

    char value[64];
    assert(settings_csv_get(test_path, "station_url", value, sizeof(value)));
    assert(strcmp(value, "http://example.invalid/stream") == 0);
}

static void test_document_names_what_the_build_has(void)
{
    reset_file();
    device_settings_t settings;
    assert(device_settings_init_at(&settings, test_path));
    assert(device_settings_set_language(&settings, DEVICE_LANGUAGE_EN));
    assert(device_settings_set_autoplay(&settings, true));
    assert(device_settings_set_volume(&settings, 42));

    web_settings_view_t view;
    web_settings_make_view(&view, &settings, true, false, false, false);
    /* Room for the zone list as well: the document carries every zone the
       firmware knows, which the page builds its menu from. The device's
       buffer for it, WEB_SERVER_FILE_CHUNK_SIZE in web_server.c. */
    char document[4096];
    const web_settings_document_t extras = {
        .ntp_server = settings.ntp_server,
        .device_name = settings.device_name,
        .device_name_default = "jradio-B670",
        .weather_latitude = settings.weather_latitude,
        .weather_longitude = settings.weather_longitude,
        .openweathermap_key_set = true,
        .weather_state = "ok",
        .weather_http_status = 200,
        .weather_valid = true,
        .weather_temperature = -3,
        .weather_icon = "snow",
        .theme_colors = settings.theme_colors,
        .min_theme_colors = settings.min_theme_colors,
    };
    size_t length = web_settings_serialize(document, sizeof(document), &view, &extras);
    assert(length > 0U && length == strlen(document));
    assert(strstr(document, "\"language\":\"en\"") != NULL);
    assert(strstr(document, "\"home_screen\":\"text\"") != NULL);
    assert(strstr(document, "\"scroll\":\"bounce\"") != NULL);
    assert(strstr(document, "\"buffer_view\":\"text\"") != NULL);
    assert(strstr(document, "\"autoplay\":true") != NULL);
    assert(strstr(document, "\"files_end\":\"stop\"") != NULL);
    assert(strstr(document, "\"volume\":42") != NULL);
    assert(strstr(document, "\"brightness\":50") != NULL);
    assert(strstr(document, "\"ws2812_enabled\":true") != NULL);
    assert(strstr(document, "\"ws2812_brightness\":40") != NULL);
    assert(strstr(document, "encoder_reverse") == NULL);
    assert(strstr(document, "\"volume_step\":5") != NULL);
    assert(strstr(document, "\"volume_step_min\":1") != NULL);
    assert(strstr(document, "\"fm_gain\":0") != NULL);
    assert(strstr(document, "\"fm_gain_min\":-6") != NULL);
    assert(strstr(document, "\"fm_gain_max\":12") != NULL);
    assert(strstr(document, "\"balance\":0") != NULL);
    // The theme lives; its colours are in the document, in the picker's case.
    assert(strstr(document, "\"theme\":\"standard\"") != NULL);
    assert(strstr(document, "\"theme_ground\":\"#101820\"") != NULL);
    assert(strstr(document, "\"theme_accent\":\"#f2a33c\"") != NULL);
    assert(strstr(document, "\"theme_saver\":\"#000000\"") != NULL);
    assert(strstr(document, "\"min_theme\":\"standard\"") != NULL);
    assert(strstr(document, "\"min_theme_ground\":\"#0b0b0c\"") != NULL);
    assert(strstr(document, "\"min_theme_accent\":\"#ffb347\"") != NULL);
    assert(strstr(document, "\"min_theme_spectrum\":\"#6a6a66\"") != NULL);
    assert(strstr(document, "\"theme_source\":\"#f2a33c\"") != NULL);
    assert(strstr(document, "\"volume_step_max\":20") != NULL);
    // A build without Yandex Music or a media server says so, so the page
    // drops those rows rather than offering switches behind which there is
    // nothing.
    assert(strstr(document, "\"yandex_music\":false,\"dlna\":false,\"bt_output\":false,\"remote\":false,\"fm\":false,\"spdif\":false,\"light\":false,\"ws2812\":true,\"sleep\":false,\"sleep_at_power_on\":false}") != NULL);
    /* The remote's part of the frame: no receiver, nothing armed, and a
       revision the page compares to know when to fetch the table. */
    assert(strstr(document, "\"remote_learning\":null,\"remote_revision\":0") != NULL);
    assert(strstr(document, "\"home_screen\":true") != NULL);
    assert(strstr(document, "\"brightness_min\":10") != NULL);
    assert(strstr(document, "\"brightness_max\":100") != NULL);
    /* The screensaver, in the live part - the panel's own screen changes it
       too - with its window and its list of waits, so the page offers exactly
       the steps the knob does. */
    assert(strstr(document, "\"screensaver\":\"off\"") != NULL);
    assert(strstr(document, "\"screensaver_seconds\":60") != NULL);
    assert(strstr(document, "\"screensaver_brightness\":20") != NULL);
    assert(strstr(document, "\"idle_brightness_min\":5") != NULL);
    assert(strstr(document, "\"idle_brightness_max\":50") != NULL);
    assert(strstr(document, "\"screensaver_seconds_choices\":[15,30,60,120,300,600]") != NULL);
    /* Flat members named the way they are posted back, so the page's field
     * table needs no special case for them. */
    assert(strstr(document, "\"alarm_enabled\":false") != NULL);
    assert(strstr(document, "\"alarm_time\":\"07:00\"") != NULL);
    assert(strstr(document, "\"alarm_days\":127") != NULL);
    assert(strstr(document, "\"alarm_station\":1") != NULL);
    assert(strstr(document, "\"alarm_volume\":40") != NULL);
    assert(strstr(document, "\"alarm_source\":\"radio\"") != NULL);
    assert(strstr(document, "\"alarm_fm_station\":1") != NULL);
    assert(strstr(document, "\"alarm_off_enabled\":false") != NULL);
    assert(strstr(document, "\"alarm_off_time\":\"23:00\"") != NULL);
    assert(strstr(document, "\"alarm_off_days\":127") != NULL);
    assert(strstr(document, "\"tone_bass\":0") != NULL);
    assert(strstr(document, "\"tone_treble\":0") != NULL);
    assert(strstr(document, "\"loudness\":\"off\"") != NULL);
    assert(strstr(document, "\"loudness_treble\":false") != NULL);
    assert(strstr(document, "\"level_normalize\":false") != NULL);
    assert(strstr(document, "\"spdif_output\":false") != NULL);
    assert(strstr(document, "\"soft_start\":true") != NULL);
    assert(strstr(document, "\"radio_covers\":false") != NULL);
    assert(strstr(document, "\"song_id\":\"off\"") != NULL);
    assert(strstr(document, "\"feed_reverse\":false") != NULL);
    assert(strstr(document, "\"power_restore\":\"off\"") != NULL);
    assert(strstr(document, "\"sleep\":false") != NULL);
    assert(strstr(document, "\"sleep_at_power_on\":false") != NULL);
    assert(strstr(document, "\"tone_min\":-12") != NULL);
    assert(strstr(document, "\"tone_max\":12") != NULL);

    /* The clock: the zone as an id and the server as it stands, plus the list
       to choose from - which is sent rather than written into the page, so
       that adding a zone is one line of firmware. */
    assert(strstr(document, "\"timezone\":\"europe/moscow\"") != NULL);
    assert(strstr(document, "\"ntp_server\":\"pool.ntp.org\"") != NULL);
    /* The name as stored - empty here - beside the built-in one the page
       shows in its place. */
    assert(strstr(document, "\"device_name\":\"\"") != NULL);
    assert(strstr(document, "\"device_name_default\":\"jradio-B670\"") != NULL);
    assert(strstr(document, "\"timezones\":[{\"id\":") != NULL);
    /* The document was built for an English device above, so the zone names
       are English too: a page that said "Москва" beside "Brightness" would be
       the half-translated state this pass exists to end. */
    assert(strstr(document, "\"id\":\"europe/moscow\",\"label\":\"Moscow (UTC+3)\"") != NULL);

    /* The weather: the service in the live part, the rest only here. The
       key is reported as set or not and never as itself. */
    assert(strstr(document, "\"weather\":\"off\"") != NULL);
    assert(strstr(document, "\"weather_latitude\":\"55.75\"") != NULL);
    assert(strstr(document, "\"weather_longitude\":\"37.62\"") != NULL);
    assert(strstr(document, "\"openweathermap_key_set\":true") != NULL);
    assert(strstr(document, "\"openweathermap_key\":") == NULL);
    assert(strstr(document, "\"weather_state\":\"ok\"") != NULL);
    assert(strstr(document, "\"weather_http_status\":200") != NULL);
    assert(strstr(document, "\"weather_report\":{\"temperature\":-3,\"icon\":\"snow\"}") != NULL);

    /* Without a reading the report is null, not a zero. */
    assert(device_settings_set_weather_provider(&settings, DEVICE_WEATHER_OPENWEATHERMAP));
    web_settings_make_view(&view, &settings, true, false, false, false);
    const web_settings_document_t waiting = {
        .ntp_server = settings.ntp_server,
        .weather_latitude = settings.weather_latitude,
        .weather_longitude = settings.weather_longitude,
        .weather_state = "no_key",
    };
    length = web_settings_serialize(document, sizeof(document), &view, &waiting);
    assert(length > 0U);
    assert(strstr(document, "\"weather\":\"openweathermap\"") != NULL);
    assert(strstr(document, "\"openweathermap_key_set\":false") != NULL);
    assert(strstr(document, "\"weather_state\":\"no_key\"") != NULL);
    assert(strstr(document, "\"weather_report\":null") != NULL);

    // Truncation is never handed back as a short document.
    char tight[32];
    assert(web_settings_serialize(tight, sizeof(tight), &view, &extras) == 0U);
    assert(tight[0] == '\0');
    assert(web_settings_serialize(document, sizeof(document), &view, NULL) == 0U);
}

/* The comparison the WebSocket broadcaster runs on every pass to decide whether
 * anything has to be sent. One field at a time, because the whole point is
 * that turning the knob one step must reach an open settings page. */
static void test_view_comparison_notices_every_field(void)
{
    reset_file();
    device_settings_t settings;
    assert(device_settings_init_at(&settings, test_path));

    web_settings_view_t base;
    web_settings_make_view(&base, &settings, true, true, true, true);
    web_settings_view_t other = base;
    other = base;
    other.ws2812_enabled = !base.ws2812_enabled;
    assert(!web_settings_view_equal(&base, &other));
    other = base;
    other.ws2812_brightness = (uint8_t)(base.ws2812_brightness == 100U ? 99U : base.ws2812_brightness + 1U);
    assert(!web_settings_view_equal(&base, &other));
    other = base;
    other.ws2812_available = !base.ws2812_available;
    assert(!web_settings_view_equal(&base, &other));
    other = base;
    assert(web_settings_view_equal(&base, &other));

    other.volume = (uint8_t)(base.volume + 1U);
    assert(!web_settings_view_equal(&base, &other));
    other = base;
    other.brightness = (uint8_t)(base.brightness + 5U);
    assert(!web_settings_view_equal(&base, &other));
    other = base;
    other.volume_step = (uint8_t)(base.volume_step + 1U);
    assert(!web_settings_view_equal(&base, &other));
    other = base;
    other.tone_bass = (int8_t)(base.tone_bass - 1);
    assert(!web_settings_view_equal(&base, &other));
    other = base;
    other.tone_treble = (int8_t)(base.tone_treble + 1);
    assert(!web_settings_view_equal(&base, &other));
    other = base;
    other.loudness = (uint8_t)(base.loudness + 1U);
    assert(!web_settings_view_equal(&base, &other));
    other = base;
    other.loudness_treble = !base.loudness_treble;
    assert(!web_settings_view_equal(&base, &other));
    other = base;
    other.theme = (uint8_t)(base.theme + 1U);
    assert(!web_settings_view_equal(&base, &other));
    other = base;
    other.language = DEVICE_LANGUAGE_EN;
    assert(!web_settings_view_equal(&base, &other));
    other = base;
    other.home_screen = DEVICE_HOME_SCREEN_FEED;
    assert(!web_settings_view_equal(&base, &other));
    other = base;
    other.scroll = DEVICE_SCROLL_LEFT;
    assert(!web_settings_view_equal(&base, &other));
    other = base;
    other.buffer_view = DEVICE_BUFFER_VIEW_GRAPH;
    assert(!web_settings_view_equal(&base, &other));
    other = base;
    other.autoplay = !base.autoplay;
    assert(!web_settings_view_equal(&base, &other));
    other = base;
    other.power_restore = (uint8_t)(base.power_restore + 1U);
    assert(!web_settings_view_equal(&base, &other));
    other = base;
    other.sleep_at_power_on_available = !base.sleep_at_power_on_available;
    assert(!web_settings_view_equal(&base, &other));
    other = base;
    other.sleep_available = !base.sleep_available;
    assert(!web_settings_view_equal(&base, &other));
    other = base;
    other.bt_output = !base.bt_output;
    assert(!web_settings_view_equal(&base, &other));
    other = base;
    other.spdif_output = !base.spdif_output;
    assert(!web_settings_view_equal(&base, &other));
    other = base;
    other.soft_start = !base.soft_start;
    assert(!web_settings_view_equal(&base, &other));
    other = base;
    other.auto_brightness = !base.auto_brightness;
    assert(!web_settings_view_equal(&base, &other));
    other = base;
    other.light_available = !base.light_available;
    assert(!web_settings_view_equal(&base, &other));
    other = base;
    other.spdif_available = !base.spdif_available;
    assert(!web_settings_view_equal(&base, &other));
    other = base;
    other.bt_available = !base.bt_available;
    assert(!web_settings_view_equal(&base, &other));
    other = base;
    other.yandex_music = !base.yandex_music;
    assert(!web_settings_view_equal(&base, &other));
    other = base;
    other.flip_vertical = !base.flip_vertical;
    assert(!web_settings_view_equal(&base, &other));
    other = base;
    other.flip_horizontal = !base.flip_horizontal;
    assert(!web_settings_view_equal(&base, &other));
    other = base;
    other.invert_colors = !base.invert_colors;
    assert(!web_settings_view_equal(&base, &other));
    other = base;
    other.weather = DEVICE_WEATHER_OPEN_METEO;
    assert(!web_settings_view_equal(&base, &other));
    /* The availability flags too: turning the Yandex switch off can take the
     * last choice off the home screen, and the page has to be told the row is
     * gone rather than left offering it. */
    other = base;
    other.home_screen_available = !base.home_screen_available;
    assert(!web_settings_view_equal(&base, &other));
    other = base;
    other.yandex_available = !base.yandex_available;
    assert(!web_settings_view_equal(&base, &other));
    /* Every one of the alarm's five: it is set in a browser and has to reach
     * the others, so a field left out of this comparison is a phone showing
     * yesterday's alarm. */
    other = base;
    other.alarm.enabled = !base.alarm.enabled;
    assert(!web_settings_view_equal(&base, &other));
    other = base;
    other.alarm.hour = (uint8_t)(base.alarm.hour + 1U);
    assert(!web_settings_view_equal(&base, &other));
    other = base;
    other.alarm.minute = (uint8_t)(base.alarm.minute + 5U);
    assert(!web_settings_view_equal(&base, &other));
    other = base;
    other.alarm.days = 0x3EU;
    assert(!web_settings_view_equal(&base, &other));
    other = base;
    other.alarm.station = (uint8_t)(base.alarm.station + 1U);
    assert(!web_settings_view_equal(&base, &other));
    other = base;
    other.alarm.volume = (uint8_t)(base.alarm.volume + 5U);
    assert(!web_settings_view_equal(&base, &other));
}

/* The copy the UI task hands to everyone who must not read the card. */
static void test_published_copy_round_trips(void)
{
    reset_file();
    device_settings_t settings;
    assert(device_settings_init_at(&settings, test_path));
    assert(device_settings_set_volume(&settings, 17));

    device_settings_publish(&settings);
    device_settings_t read_back;
    assert(device_settings_read_published(&read_back));
    assert(read_back.volume == 17);

    // A later publish replaces it rather than accumulating.
    assert(device_settings_set_volume(&settings, 88));
    device_settings_publish(&settings);
    assert(device_settings_read_published(&read_back));
    assert(read_back.volume == 88);
    assert(!device_settings_read_published(NULL));
}

int main(void)
{
    settings_csv_init();
    test_choices_are_named_not_numbered();
    test_switches_take_booleans_only();
    test_numbers_are_range_checked();
    test_malformed_requests_are_refused();
    test_apply_writes_through_to_the_file();
    test_document_names_what_the_build_has();
    test_view_comparison_notices_every_field();
    test_published_copy_round_trips();
    (void)unlink(test_path);
    printf("web settings tests passed\n");
    return 0;
}
