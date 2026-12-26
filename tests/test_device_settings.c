#include "device_settings.h"
#include "settings_csv.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static const char *test_path = "/tmp/jradio-device-settings.csv";

static void reset_file(void)
{
    (void)unlink(test_path);
    FILE *file = fopen(test_path, "w");
    assert(file != NULL);
    fputs("unknown,keep\n", file);
    fclose(file);
}

static void test_defaults_and_load(void)
{
    reset_file();
    device_settings_t settings;
    assert(device_settings_init_at(&settings, test_path));
    assert(settings.language == DEVICE_LANGUAGE_RU);
    assert(settings.home_screen == DEVICE_HOME_SCREEN_TEXT);
    assert(!settings.flip_vertical && !settings.flip_horizontal);
    /* Off by default: the profile's measured inversion is the baseline, and
     * this switch is for the other kind of glass. */
    assert(!settings.invert_colors);
    /* On by default: a device whose firmware has Yandex Music should show it
     * without the user first going to find a switch. */
    assert(settings.yandex_music);
    assert(settings.dlna);
    assert(settings.brightness == DEVICE_BRIGHTNESS_DEFAULT);
    /* The encoder steps the volume by five, which is what it did before the
     * step could be changed. */
    assert(settings.volume_step == DEVICE_VOLUME_STEP_DEFAULT);
    assert(DEVICE_VOLUME_STEP_DEFAULT == 5);
    // The colours the panel always had.
    assert(settings.theme == DEVICE_THEME_STANDARD);
    // And the look it always had: Minimal is chosen, never assumed.
    assert(settings.style == DEVICE_STYLE_STANDARD);
    /* Bounce is what the device did before the setting existed. */
    assert(settings.scroll == DEVICE_SCROLL_BOUNCE);
    /* And a number is what the buffer reading was before it could be a strip:
     * a card written by an older build gets the screen it used to have. */
    assert(settings.buffer_view == DEVICE_BUFFER_VIEW_TEXT);
    // Stopping at the end of a folder is what the player always did.
    assert(settings.files_end == DEVICE_FILES_END_STOP);
    assert(strcmp(settings.storage_path, test_path) == 0);
}

static void test_values_and_unknown_lines_are_saved(void)
{
    reset_file();
    device_settings_t settings;
    assert(device_settings_init_at(&settings, test_path));
    assert(device_settings_set_language(&settings, DEVICE_LANGUAGE_EN));
    assert(device_settings_set_home_screen(&settings, DEVICE_HOME_SCREEN_FEED));
    assert(device_settings_set_flip_vertical(&settings, true));
    assert(device_settings_set_flip_horizontal(&settings, true));
    assert(device_settings_set_invert_colors(&settings, true));
    assert(device_settings_set_buffer_view(&settings, DEVICE_BUFFER_VIEW_GRAPH));
    assert(device_settings_set_files_end(&settings, DEVICE_FILES_END_REPEAT));
    assert(device_settings_set_volume_step(&settings, 12U));
    assert(device_settings_set_theme(&settings, DEVICE_THEME_CONTRAST));
    assert(device_settings_set_style(&settings, DEVICE_STYLE_MINIMAL));

    char value[32];
    assert(settings_csv_get(test_path, "unknown", value, sizeof(value)));
    assert(strcmp(value, "keep") == 0);
    assert(settings_csv_get(test_path, "language", value, sizeof(value)));
    assert(strcmp(value, "en") == 0);
    assert(settings_csv_get(test_path, "home_screen", value, sizeof(value)));
    assert(strcmp(value, "feed") == 0);
    assert(settings_csv_get(test_path, "display_flip_vertical", value, sizeof(value)));
    assert(strcmp(value, "1") == 0);
    assert(settings_csv_get(test_path, "display_invert_colors", value, sizeof(value)));
    assert(strcmp(value, "1") == 0);
    assert(settings_csv_get(test_path, "buffer_view", value, sizeof(value)));
    assert(strcmp(value, "graph") == 0);

    device_settings_t reloaded;
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.buffer_view == DEVICE_BUFFER_VIEW_GRAPH);
    assert(settings_csv_get(test_path, "files_end", value, sizeof(value)));
    assert(strcmp(value, "repeat") == 0);
    assert(reloaded.files_end == DEVICE_FILES_END_REPEAT);
    assert(device_settings_set_files_end(&settings, DEVICE_FILES_END_NEXT_FOLDER));
    assert(settings_csv_get(test_path, "files_end", value, sizeof(value)));
    assert(strcmp(value, "next_folder") == 0);
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.files_end == DEVICE_FILES_END_NEXT_FOLDER);
    assert(settings_csv_get(test_path, "volume_step", value, sizeof(value)));
    assert(strcmp(value, "12") == 0);
    assert(reloaded.volume_step == 12U);
    assert(settings_csv_get(test_path, "theme", value, sizeof(value)));
    assert(strcmp(value, "contrast") == 0);
    assert(reloaded.theme == DEVICE_THEME_CONTRAST);
    assert(settings_csv_get(test_path, "style", value, sizeof(value)));
    assert(strcmp(value, "minimal") == 0);
    assert(reloaded.style == DEVICE_STYLE_MINIMAL);
}

static void test_invalid_values_do_not_change_model(void)
{
    reset_file();
    device_settings_t settings;
    assert(device_settings_init_at(&settings, test_path));
    assert(!device_settings_set_language(&settings, (device_language_t)99));
    assert(!device_settings_set_home_screen(&settings, (device_home_screen_t)99));
    assert(!device_settings_set_flip_vertical_value(&settings, 2));
    assert(!device_settings_set_buffer_view(&settings, (device_buffer_view_t)99));
    assert(!device_settings_set_files_end(&settings, (device_files_end_t)99));
    assert(settings.files_end == DEVICE_FILES_END_STOP);
    assert(settings.language == DEVICE_LANGUAGE_RU);
    assert(settings.home_screen == DEVICE_HOME_SCREEN_TEXT);
    assert(!settings.flip_vertical);
    assert(settings.buffer_view == DEVICE_BUFFER_VIEW_TEXT);
    assert(!device_settings_set_volume_step(&settings, DEVICE_VOLUME_STEP_MIN - 1));
    assert(!device_settings_set_volume_step(&settings, DEVICE_VOLUME_STEP_MAX + 1));
    assert(settings.volume_step == DEVICE_VOLUME_STEP_DEFAULT);
    assert(!device_settings_set_theme(&settings, (device_theme_t)7));
    assert(settings.theme == DEVICE_THEME_STANDARD);
    assert(!device_settings_set_style(&settings, (device_style_t)2));
    assert(settings.style == DEVICE_STYLE_STANDARD);
    /* A hand-edited line out of range leaves the default: a step of zero is
     * an encoder that no longer moves the volume at all. */
    assert(settings_csv_set(test_path, "volume_step", "0"));
    device_settings_t reloaded;
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.volume_step == DEVICE_VOLUME_STEP_DEFAULT);
}


static void test_volume_defaults_and_persists(void)
{
    reset_file();
    device_settings_t settings;
    assert(device_settings_init_at(&settings, test_path));
    /* A fresh device must not come up at full blast. */
    assert(settings.volume == DEVICE_VOLUME_DEFAULT);

    assert(device_settings_set_volume(&settings, 35U));
    assert(settings.volume == 35U);
    device_settings_t reloaded;
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.volume == 35U);

    /* Both ends of the range are legitimate settings. */
    assert(device_settings_set_volume(&settings, 0U));
    assert(device_settings_set_volume(&settings, 100U));
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.volume == 100U);

    /* Out of range is a caller bug; refusing it surfaces the bug instead of
     * hiding it behind a clamp. */
    assert(!device_settings_set_volume(&settings, 101U));
    assert(settings.volume == 100U);
}

static void test_a_corrupt_volume_leaves_the_default(void)
{
    /* Neither silence nor full blast is a safe reading of a damaged file. */
    (void)unlink(test_path);
    FILE *file = fopen(test_path, "w");
    assert(file != NULL);
    fputs("volume,loud\n", file);
    fclose(file);

    device_settings_t settings;
    assert(device_settings_init_at(&settings, test_path));
    assert(settings.volume == DEVICE_VOLUME_DEFAULT);

    (void)unlink(test_path);
    file = fopen(test_path, "w");
    assert(file != NULL);
    fputs("volume,150\n", file);
    fclose(file);
    assert(device_settings_init_at(&settings, test_path));
    assert(settings.volume == DEVICE_VOLUME_DEFAULT);
}

static void test_yandex_music_persists(void)
{
    reset_file();
    device_settings_t settings;
    assert(device_settings_init_at(&settings, test_path));
    assert(device_settings_set_yandex_music(&settings, false));
    assert(!settings.yandex_music);

    char value[32];
    assert(settings_csv_get(test_path, "yandex_music", value, sizeof(value)));
    assert(strcmp(value, "0") == 0);

    device_settings_t reloaded;
    assert(device_settings_init_at(&reloaded, test_path));
    assert(!reloaded.yandex_music);
}

/* The same rules as the switch above, and written out rather than assumed:
   the two are separate keys, and one being off must not take the other with
   it. */
static void test_dlna_persists(void)
{
    reset_file();
    device_settings_t settings;
    assert(device_settings_init_at(&settings, test_path));
    assert(settings.dlna);
    assert(device_settings_set_dlna(&settings, false));
    assert(!settings.dlna);
    assert(settings.yandex_music);

    char value[32];
    assert(settings_csv_get(test_path, "dlna", value, sizeof(value)));
    assert(strcmp(value, "0") == 0);

    device_settings_t reloaded;
    assert(device_settings_init_at(&reloaded, test_path));
    assert(!reloaded.dlna);
    assert(reloaded.yandex_music);
}

/* What player_control reads on every snapshot. Narrow rather than a whole
   record, so the thing being checked is that it says the same as the record it
   came from - and that before anything is published it says nothing at all,
   leaving the caller's own answer standing. */
static void test_the_published_switches_are_readable_on_their_own(void)
{
    reset_file();
    device_settings_t settings;
    assert(device_settings_init_at(&settings, test_path));

    /* Before anything is published it answers "I have nothing" and leaves the
       caller's own values alone - which is what lets player_control default to
       "the source is there" for the first second after boot. */
    bool yandex = true;
    bool dlna = true;
    if (!device_settings_published_switches(&yandex, &dlna)) {
        assert(yandex);
        assert(dlna);
    }

    assert(device_settings_set_dlna(&settings, false));
    device_settings_publish(&settings);
    yandex = false;
    dlna = true;
    assert(device_settings_published_switches(&yandex, &dlna));
    assert(yandex);
    assert(!dlna);

    assert(device_settings_set_yandex_music(&settings, false));
    assert(device_settings_set_dlna(&settings, true));
    device_settings_publish(&settings);
    assert(device_settings_published_switches(&yandex, &dlna));
    assert(!yandex);
    assert(dlna);
}

static void test_brightness_persists_and_refuses_a_dark_panel(void)
{
    reset_file();
    device_settings_t settings;
    assert(device_settings_init_at(&settings, test_path));
    assert(device_settings_set_brightness(&settings, 30U));
    assert(settings.brightness == 30U);

    char value[32];
    assert(settings_csv_get(test_path, "brightness", value, sizeof(value)));
    assert(strcmp(value, "30") == 0);

    device_settings_t reloaded;
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.brightness == 30U);

    /* Zero would leave a dark panel, and nothing on a dark panel can turn it
     * back up. Refused, and the stored value left alone. */
    assert(!device_settings_set_brightness(&settings, 0U));
    assert(!device_settings_set_brightness(&settings, 101U));
    assert(settings.brightness == 30U);
}

static void test_a_corrupt_brightness_leaves_the_default(void)
{
    reset_file();
    assert(settings_csv_set(test_path, "brightness", "bright"));
    device_settings_t settings;
    assert(device_settings_init_at(&settings, test_path));
    assert(settings.brightness == DEVICE_BRIGHTNESS_DEFAULT);

    assert(settings_csv_set(test_path, "brightness", "0"));
    assert(device_settings_init_at(&settings, test_path));
    assert(settings.brightness == DEVICE_BRIGHTNESS_DEFAULT);
}

static void test_scroll_mode_persists(void)
{
    reset_file();
    device_settings_t settings;
    assert(device_settings_init_at(&settings, test_path));
    assert(device_settings_set_scroll(&settings, DEVICE_SCROLL_LEFT));

    char value[32];
    assert(settings_csv_get(test_path, "scroll", value, sizeof(value)));
    assert(strcmp(value, "left") == 0);

    device_settings_t reloaded;
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.scroll == DEVICE_SCROLL_LEFT);

    /* An unknown word is the old default rather than an unnamed third mode. */
    assert(settings_csv_set(test_path, "scroll", "sideways"));
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.scroll == DEVICE_SCROLL_BOUNCE);

    assert(!device_settings_set_scroll(&settings, (device_scroll_t)99));
}

static void test_the_yandex_resume_point_persists(void)
{
    reset_file();
    device_settings_t settings;
    assert(device_settings_init_at(&settings, test_path));
    assert(settings.last_source == DEVICE_LAST_SOURCE_NONE);
    assert(settings.last_yandex_id[0] == '\0');

    assert(device_settings_set_last_source(&settings, DEVICE_LAST_SOURCE_YANDEX));
    assert(device_settings_set_last_yandex(&settings, "user:onyourwave", "Моя волна",
                                           "user-onyourwave"));

    device_settings_t reloaded;
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.last_source == DEVICE_LAST_SOURCE_YANDEX);
    assert(strcmp(reloaded.last_yandex_id, "user:onyourwave") == 0);
    // The name is the user's own text and travels whole, Cyrillic and all.
    assert(strcmp(reloaded.last_yandex_name, "Моя волна") == 0);
    assert(strcmp(reloaded.last_yandex_from, "user-onyourwave") == 0);

    /* Written as playback starts, over and over: the same identity again must
     * not cost the flash a write. */
    assert(device_settings_set_last_yandex(&settings, "user:onyourwave", "Моя волна",
                                           "user-onyourwave"));

    // A name and an origin are optional - a station still starts without them.
    assert(device_settings_set_last_yandex(&settings, "genre:jazz", "", ""));
    assert(device_settings_init_at(&reloaded, test_path));
    assert(strcmp(reloaded.last_yandex_id, "genre:jazz") == 0);
    assert(reloaded.last_yandex_name[0] == '\0');

    /* A station name is the account's own text, and settings.csv splits a line
     * on its first comma: the name survives with the comma turned into a
     * space rather than taking the resume point down with it. */
    assert(device_settings_set_last_yandex(&settings, "genre:pop", "Хиты 90-х, лучшее", ""));
    assert(device_settings_init_at(&reloaded, test_path));
    assert(strcmp(reloaded.last_yandex_id, "genre:pop") == 0);
    assert(strcmp(reloaded.last_yandex_name, "Хиты 90-х  лучшее") == 0);

    // Refused rather than truncated: half an id names no station.
    char oversized[DEVICE_LAST_YANDEX_ID_MAX + 8];
    memset(oversized, 'x', sizeof(oversized) - 1U);
    oversized[sizeof(oversized) - 1U] = '\0';
    assert(!device_settings_set_last_yandex(&settings, oversized, "", ""));
    assert(strcmp(settings.last_yandex_id, "genre:pop") == 0);
}

static void test_the_media_server_resume_point_persists(void)
{
    reset_file();
    device_settings_t settings;
    assert(device_settings_init_at(&settings, test_path));
    assert(settings.last_dlna_server[0] == '\0');
    assert(settings.last_dlna_container[0] == '\0');

    assert(device_settings_set_last_source(&settings, DEVICE_LAST_SOURCE_DLNA));
    assert(device_settings_set_last_dlna(&settings, "uuid:4d696e69-444c-164e-9d41-b827eb2f9c1f",
                                         "94502", "94510", "Blue Train"));

    device_settings_t reloaded;
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.last_source == DEVICE_LAST_SOURCE_DLNA);
    assert(strcmp(reloaded.last_dlna_server, "uuid:4d696e69-444c-164e-9d41-b827eb2f9c1f") == 0);
    assert(strcmp(reloaded.last_dlna_container, "94502") == 0);
    assert(strcmp(reloaded.last_dlna_track, "94510") == 0);
    assert(strcmp(reloaded.last_dlna_title, "Blue Train") == 0);

    /* Written as each track starts, over and over: the same place again must
     * not cost the flash a write. */
    assert(device_settings_set_last_dlna(&settings, "uuid:4d696e69-444c-164e-9d41-b827eb2f9c1f",
                                         "94502", "94510", "Blue Train"));

    /* A container title is the library's own text, and settings.csv splits a
     * line on its first comma: the title survives with the comma turned into a
     * space rather than taking the resume point down with it. */
    assert(device_settings_set_last_dlna(&settings, "uuid:4d696e69-444c-164e-9d41-b827eb2f9c1f",
                                         "94502", "94511", "Cowboy Bebop, OST"));
    assert(device_settings_init_at(&reloaded, test_path));
    assert(strcmp(reloaded.last_dlna_track, "94511") == 0);
    assert(strcmp(reloaded.last_dlna_title, "Cowboy Bebop  OST") == 0);

    /* Object ids are opaque and a server may choose long ones - refused rather
     * than truncated, because half of one names nothing the server has. */
    char oversized[DEVICE_LAST_DLNA_ID_MAX + 8];
    memset(oversized, 'x', sizeof(oversized) - 1U);
    oversized[sizeof(oversized) - 1U] = '\0';
    assert(!device_settings_set_last_dlna(&settings, "uuid:1", oversized, "1", ""));
    assert(strcmp(settings.last_dlna_container, "94502") == 0);

    /* An empty heading leaves the previous one alone rather than failing the
     * write: settings.csv cannot hold an empty value, and a heading is what
     * the screen says, not where the music comes from. */
    assert(device_settings_set_last_dlna(&settings, "uuid:4d696e69-444c-164e-9d41-b827eb2f9c1f",
                                         "94503", "94520", ""));
    assert(device_settings_init_at(&reloaded, test_path));
    assert(strcmp(reloaded.last_dlna_container, "94503") == 0);
    assert(strcmp(reloaded.last_dlna_title, "Cowboy Bebop  OST") == 0);
}

static void test_the_clock_settings_persist_and_are_checked(void)
{
    reset_file();
    device_settings_t settings;
    assert(device_settings_init_at(&settings, test_path));
    /* What the device had before either was a setting, so a card that has
     * never seen this page still keeps Moscow time off pool.ntp.org. */
    assert(strcmp(settings.timezone, "europe/moscow") == 0);
    assert(strcmp(settings.ntp_server, "pool.ntp.org") == 0);

    assert(device_settings_set_timezone(&settings, "asia/yekaterinburg"));
    assert(device_settings_set_ntp_server(&settings, "ntp.example.lan"));

    device_settings_t reloaded;
    assert(device_settings_init_at(&reloaded, test_path));
    assert(strcmp(reloaded.timezone, "asia/yekaterinburg") == 0);
    assert(strcmp(reloaded.ntp_server, "ntp.example.lan") == 0);

    /* A zone this build does not have is refused rather than stored: a zone
     * the firmware cannot translate is a clock that silently stays on the old
     * one, hours out with nothing on screen to say why. */
    assert(!device_settings_set_timezone(&settings, "mars/olympus"));
    assert(!device_settings_set_timezone(&settings, ""));
    assert(!device_settings_set_timezone(&settings, NULL));
    assert(strcmp(settings.timezone, "asia/yekaterinburg") == 0);

    /* An empty field on the page means "whatever the device came with": a
     * device with no time server at all is worse than one on the pool. */
    assert(device_settings_set_ntp_server(&settings, ""));
    assert(strcmp(settings.ntp_server, "pool.ntp.org") == 0);

    /* A comma would cut the settings.csv line in two, and a space is not part
     * of any host name. */
    assert(!device_settings_set_ntp_server(&settings, "ntp.example.lan,evil"));
    assert(!device_settings_set_ntp_server(&settings, "ntp example lan"));
    assert(strcmp(settings.ntp_server, "pool.ntp.org") == 0);

    char oversized[DEVICE_NTP_SERVER_MAX + 4];
    memset(oversized, 'a', sizeof(oversized) - 1U);
    oversized[sizeof(oversized) - 1U] = '\0';
    assert(!device_settings_set_ntp_server(&settings, oversized));

    /* The device's own name: empty on a card that never had one, which is
       the built-in "jradio-XXXX" from the MAC. Trimmed, kept across a reload,
       and emptied again by an empty field. A comma would cut the line. */
    assert(settings.device_name[0] == '\0');
    const unsigned char mac[6] = {0x68, 0xEE, 0x8F, 0x4D, 0xB6, 0x70};
    char built_in[DEVICE_NAME_MAX];
    device_settings_default_name(mac, built_in, sizeof(built_in));
    assert(strcmp(built_in, "jradio-B670") == 0);
    assert(device_settings_set_device_name(&settings, "  Кухня  "));
    assert(strcmp(settings.device_name, "Кухня") == 0);
    assert(device_settings_init_at(&reloaded, test_path));
    assert(strcmp(reloaded.device_name, "Кухня") == 0);
    assert(!device_settings_set_device_name(&settings, "a,b"));
    assert(!device_settings_set_device_name(&settings, "a\tb"));
    assert(!device_settings_set_device_name(&settings, "123456789012345678901234567890123"));
    assert(strcmp(settings.device_name, "Кухня") == 0);
    assert(device_settings_set_device_name(&settings, ""));
    assert(settings.device_name[0] == '\0');
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.device_name[0] == '\0');
    /* What the router is told: Latin letters, digits and single hyphens, or
       nothing at all for a name with none of them in it. */
    char host[DEVICE_HOST_NAME_MAX];
    assert(device_settings_host_name("Радио на кухне", host, sizeof(host)));
    assert(strcmp(host, "Radio-na-kukhne") == 0);
    assert(device_settings_host_name("jradio-B670", host, sizeof(host)));
    assert(strcmp(host, "jradio-B670") == 0);
    assert(device_settings_host_name(" Ёлка_№1 (зал) ", host, sizeof(host)));
    assert(strcmp(host, "Elka-1-zal") == 0);
    assert(device_settings_host_name("Щука объём", host, sizeof(host)));
    assert(strcmp(host, "Shchuka-obem") == 0);
    assert(!device_settings_host_name("  ★ ", host, sizeof(host)));
    assert(host[0] == '\0');
    assert(!device_settings_host_name("", host, sizeof(host)));
    /* Sixteen letters of щ are 64 Latin ones; the name stops at 32, and
       never in the middle of a letter's spelling. */
    assert(device_settings_host_name("щщщщщщщщщщщщщщщщ", host, sizeof(host)));
    assert(strlen(host) == 32U && strcmp(host + 28, "shch") == 0);
    char published[DEVICE_NAME_MAX] = "x";
    device_settings_publish(&settings);
    assert(device_settings_published_name(published, sizeof(published)));
    assert(published[0] == '\0');

    /* A file naming a zone this build has never heard of - an older card, or a
     * newer page - leaves the default standing rather than an empty string,
     * which would read as UTC. */
    assert(settings_csv_set(test_path, "timezone", "mars/olympus"));
    assert(device_settings_init_at(&reloaded, test_path));
    assert(strcmp(reloaded.timezone, "europe/moscow") == 0);
}

static void test_the_weather_settings_persist_and_are_checked(void)
{
    reset_file();
    device_settings_t settings;
    assert(device_settings_init_at(&settings, test_path));
    /* Off until somebody says otherwise, and pointed at the same city the
     * default time zone is on, so the two defaults do not contradict. */
    assert(settings.weather_provider == DEVICE_WEATHER_OFF);
    assert(strcmp(settings.weather_latitude, "55.75") == 0);
    assert(strcmp(settings.weather_longitude, "37.62") == 0);

    assert(device_settings_set_weather_provider(&settings, DEVICE_WEATHER_WTTR));
    assert(device_settings_set_weather_latitude(&settings, "-33.8688"));
    assert(device_settings_set_weather_longitude(&settings, "151.2093"));

    device_settings_t reloaded;
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.weather_provider == DEVICE_WEATHER_WTTR);
    assert(strcmp(reloaded.weather_latitude, "-33.8688") == 0);
    assert(strcmp(reloaded.weather_longitude, "151.2093") == 0);

    /* Names in the file, so a line in it reads as a word and the enum's order
     * is free to change. */
    char value[32];
    assert(settings_csv_get(test_path, "weather", value, sizeof(value)));
    assert(strcmp(value, "wttr") == 0);
    assert(device_settings_set_weather_provider(&settings, DEVICE_WEATHER_OPENWEATHERMAP));
    assert(settings_csv_get(test_path, "weather", value, sizeof(value)));
    assert(strcmp(value, "openweathermap") == 0);
    assert(device_settings_set_weather_provider(&settings, DEVICE_WEATHER_OPEN_METEO));
    assert(settings_csv_get(test_path, "weather", value, sizeof(value)));
    assert(strcmp(value, "open_meteo") == 0);
    assert(!device_settings_set_weather_provider(&settings, (device_weather_provider_t)7));

    /* The panel's switch: off is off, and on is the service the page last
     * chose - which survives the file being read again, so a device turned
     * off at the knob and rebooted still comes back to it. */
    assert(device_settings_set_weather_enabled(&settings, false));
    assert(settings.weather_provider == DEVICE_WEATHER_OFF);
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.weather_provider == DEVICE_WEATHER_OFF);
    assert(reloaded.weather_service == DEVICE_WEATHER_OPEN_METEO);
    assert(device_settings_set_weather_enabled(&reloaded, true));
    assert(reloaded.weather_provider == DEVICE_WEATHER_OPEN_METEO);

    /* The shape a coordinate may take, and the globe it has to be on. */
    assert(device_settings_coordinate_valid("0", 90));
    assert(device_settings_coordinate_valid("90", 90));
    assert(device_settings_coordinate_valid("-90.000000", 90));
    assert(device_settings_coordinate_valid("+55.75", 90));
    assert(device_settings_coordinate_valid("179.999999", 180));
    assert(!device_settings_coordinate_valid("90.000001", 90));
    assert(!device_settings_coordinate_valid("-181", 180));
    assert(!device_settings_coordinate_valid("55.", 90));
    assert(!device_settings_coordinate_valid(".5", 90));
    assert(!device_settings_coordinate_valid("55,75", 90));
    assert(!device_settings_coordinate_valid("55.7500001", 90));
    assert(!device_settings_coordinate_valid("1e2", 90));
    assert(!device_settings_coordinate_valid("55.75 ", 90));
    assert(!device_settings_coordinate_valid("", 90));
    assert(!device_settings_coordinate_valid(NULL, 90));

    /* Refused, not clamped: a coordinate off the globe is a typo, and the
     * stored value stays what it was. */
    assert(!device_settings_set_weather_latitude(&settings, "91"));
    assert(!device_settings_set_weather_longitude(&settings, "37,62"));
    assert(strcmp(settings.weather_latitude, "-33.8688") == 0);
    assert(strcmp(settings.weather_longitude, "151.2093") == 0);

    /* An empty field puts the default back, like the time server's. */
    assert(device_settings_set_weather_latitude(&settings, ""));
    assert(device_settings_set_weather_longitude(&settings, NULL));
    assert(strcmp(settings.weather_latitude, "55.75") == 0);
    assert(strcmp(settings.weather_longitude, "37.62") == 0);

    /* A file with a coordinate that would not pass the setter - somebody's
     * edit - leaves the default standing rather than half a number. */
    assert(settings_csv_set(test_path, "weather_latitude", "north"));
    assert(settings_csv_set(test_path, "weather", "accuweather"));
    assert(device_settings_init_at(&reloaded, test_path));
    assert(strcmp(reloaded.weather_latitude, "55.75") == 0);
    assert(reloaded.weather_provider == DEVICE_WEATHER_OFF);

    /* A file from before the service was remembered: the provider that is
     * on is the service, and a fresh file's is the keyless one. */
    reset_file();
    assert(device_settings_init_at(&settings, test_path));
    assert(settings.weather_service == DEVICE_WEATHER_OPEN_METEO);
    assert(device_settings_set_weather_provider(&settings, DEVICE_WEATHER_WTTR));
    assert(settings_csv_get(test_path, "weather_service", value, sizeof(value)));
    assert(strcmp(value, "wttr") == 0);
}

/* Each volume keeps the file it was left on: the drive's survives a spell
   on the card and comes back after a reload, and a volume nothing was played
   from has none. */
static void test_each_volume_keeps_its_own_file(void)
{
    reset_file();
    device_settings_t settings;
    assert(device_settings_init_at(&settings, test_path));
    char path[DEVICE_LAST_FILE_MAX];
    assert(!device_settings_volume_file(&settings, "/usb0", path, sizeof(path)));
    assert(path[0] == '\0');

    assert(device_settings_set_last_file(&settings, "/usb0/a/b/one.mp3"));
    assert(device_settings_set_last_file(&settings, "/usb0/a/b/two.mp3"));
    assert(!device_settings_volume_file(&settings, "/sd0", path, sizeof(path)));
    assert(device_settings_set_last_file(&settings, "/sd0/three.flac"));
    assert(device_settings_volume_file(&settings, "/usb0", path, sizeof(path)));
    assert(strcmp(path, "/usb0/a/b/two.mp3") == 0);
    assert(device_settings_volume_file(&settings, "/sd0", path, sizeof(path)));
    assert(strcmp(path, "/sd0/three.flac") == 0);

    device_settings_t reloaded;
    assert(device_settings_init_at(&reloaded, test_path));
    assert(strcmp(reloaded.last_file, "/sd0/three.flac") == 0);
    assert(device_settings_volume_file(&reloaded, "/usb0", path, sizeof(path)));
    assert(strcmp(path, "/usb0/a/b/two.mp3") == 0);

    /* Back on the drive: the card's file is the one kept now. */
    assert(device_settings_set_last_file(&settings, "/usb0/four.mp3"));
    assert(device_settings_volume_file(&settings, "/sd0", path, sizeof(path)));
    assert(strcmp(path, "/sd0/three.flac") == 0);
    assert(device_settings_volume_file(&settings, "/usb0", path, sizeof(path)));
    assert(strcmp(path, "/usb0/four.mp3") == 0);
    /* A root that is only a prefix of another is not that volume. */
    assert(!device_settings_volume_file(&settings, "/usb", path, sizeof(path)));
}

static void test_the_fm_frequency_persists_and_stays_in_the_band(void)
{
    reset_file();
    device_settings_t settings;
    assert(device_settings_init_at(&settings, test_path));
    assert(settings.fm_frequency_khz == 0UL);
    assert(device_settings_set_fm_frequency(&settings, 101200UL));
    device_settings_t reloaded;
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.fm_frequency_khz == 101200UL);
    assert(!device_settings_set_fm_frequency(&settings, 86900UL));
    assert(!device_settings_set_fm_frequency(&settings, 108100UL));
    assert(settings.fm_frequency_khz == 101200UL);

    // And the source itself, for autoplay.
    assert(device_settings_set_last_source(&settings, DEVICE_LAST_SOURCE_FM));
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.last_source == DEVICE_LAST_SOURCE_FM);

    // A hand-edited file out of the band reads as never tuned.
    FILE *file = fopen(test_path, "w");
    assert(file != NULL);
    fputs("fm_frequency,76000\n", file);
    fclose(file);
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.fm_frequency_khz == 0UL);
}

static void test_the_screensaver_settings_persist_and_are_checked(void)
{
    reset_file();
    device_settings_t settings;
    assert(device_settings_init_at(&settings, test_path));
    /* Off until somebody asks: a panel that goes dark on its own a minute
     * after a fresh flash reads as a fault, not a feature. */
    assert(settings.screensaver == DEVICE_SCREENSAVER_OFF);
    assert(settings.screensaver_seconds == DEVICE_SCREENSAVER_SECONDS_DEFAULT);
    assert(settings.screensaver_brightness == DEVICE_SCREENSAVER_BRIGHTNESS_DEFAULT);
    // From the last touch, as before the choice existed.
    assert(settings.screensaver_when == DEVICE_SCREENSAVER_ALWAYS);

    assert(device_settings_set_screensaver(&settings, DEVICE_SCREENSAVER_CLOCK));
    assert(device_settings_set_screensaver_when(&settings, DEVICE_SCREENSAVER_WHEN_IDLE));
    assert(!device_settings_set_screensaver_when(&settings, (device_screensaver_when_t)5));
    assert(device_settings_set_screensaver_seconds(&settings, 300));
    assert(device_settings_set_screensaver_brightness(&settings, 15));

    device_settings_t reloaded;
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.screensaver == DEVICE_SCREENSAVER_CLOCK);
    assert(reloaded.screensaver_seconds == 300);
    assert(reloaded.screensaver_brightness == 15);
    assert(reloaded.screensaver_when == DEVICE_SCREENSAVER_WHEN_IDLE);

    /* Words in the file, like the weather's. */
    char value[32];
    assert(settings_csv_get(test_path, "screensaver_when", value, sizeof(value)));
    assert(strcmp(value, "idle") == 0);
    assert(settings_csv_get(test_path, "screensaver", value, sizeof(value)));
    assert(strcmp(value, "clock") == 0);
    assert(device_settings_set_screensaver(&settings, DEVICE_SCREENSAVER_DIM));
    assert(settings_csv_get(test_path, "screensaver", value, sizeof(value)));
    assert(strcmp(value, "dim") == 0);
    assert(device_settings_set_screensaver(&settings, DEVICE_SCREENSAVER_BLANK));
    assert(settings_csv_get(test_path, "screensaver", value, sizeof(value)));
    assert(strcmp(value, "blank") == 0);
    /* The weather screen wants a weather service: refused while there is
     * none, and the panel's ring passes it by. */
    assert(settings.weather_provider == DEVICE_WEATHER_OFF);
    assert(!device_settings_screensaver_available(&settings, DEVICE_SCREENSAVER_WEATHER));
    assert(!device_settings_set_screensaver(&settings, DEVICE_SCREENSAVER_WEATHER));
    assert(settings.screensaver == DEVICE_SCREENSAVER_BLANK);
    assert(device_settings_set_screensaver(&settings, DEVICE_SCREENSAVER_CLOCK));
    // The still clock comes next to the drifting one.
    assert(device_settings_next_screensaver(&settings) == DEVICE_SCREENSAVER_CLOCK_STILL);
    assert(device_settings_set_screensaver(&settings, DEVICE_SCREENSAVER_CLOCK_STILL));
    assert(settings_csv_get(test_path, "screensaver", value, sizeof(value)));
    assert(strcmp(value, "clock_still") == 0);
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.screensaver == DEVICE_SCREENSAVER_CLOCK_STILL);
    assert(device_settings_next_screensaver(&settings) == DEVICE_SCREENSAVER_OFF);
    assert(device_settings_set_weather_provider(&settings, DEVICE_WEATHER_WTTR));
    assert(device_settings_next_screensaver(&settings) == DEVICE_SCREENSAVER_WEATHER);
    assert(device_settings_set_screensaver(&settings, DEVICE_SCREENSAVER_WEATHER));
    assert(device_settings_next_screensaver(&settings) == DEVICE_SCREENSAVER_OFF);
    assert(settings_csv_get(test_path, "screensaver", value, sizeof(value)));
    assert(strcmp(value, "weather") == 0);
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.screensaver == DEVICE_SCREENSAVER_WEATHER);
    /* Turning the weather off takes the weather screen to the clock, in the
     * file too. */
    assert(device_settings_set_weather_enabled(&settings, false));
    assert(settings.screensaver == DEVICE_SCREENSAVER_CLOCK);
    assert(settings_csv_get(test_path, "screensaver", value, sizeof(value)));
    assert(strcmp(value, "clock") == 0);
    /* A file that pairs them anyway - older, or edited by hand - loads as
     * the clock. */
    assert(settings_csv_set(test_path, "screensaver", "weather"));
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.screensaver == DEVICE_SCREENSAVER_CLOCK);
    assert(device_settings_set_screensaver(&settings, DEVICE_SCREENSAVER_BLANK));
    assert(!device_settings_set_screensaver(&settings, (device_screensaver_t)9));

    /* The wait is one of the offered steps, not any number: the knob and the
     * page step through the same list, and 45 would be a value neither could
     * land on again. */
    assert(device_settings_screensaver_seconds_valid(15));
    assert(device_settings_screensaver_seconds_valid(600));
    assert(!device_settings_screensaver_seconds_valid(45));
    assert(!device_settings_screensaver_seconds_valid(0));
    assert(!device_settings_set_screensaver_seconds(&settings, 45));
    assert(settings.screensaver_seconds == 300);
    /* And the idle level is refused at zero, the way the brightness is: zero
     * is the blank mode, and a hand-edited zero would be a panel that dims to
     * nothing and cannot be seen to be turned back up. */
    assert(!device_settings_set_screensaver_brightness(&settings, 0));
    assert(!device_settings_set_screensaver_brightness(&settings, 101));
    assert(settings.screensaver_brightness == 15);

    (void)unlink(test_path);
    FILE *file = fopen(test_path, "w");
    assert(file != NULL);
    fputs("screensaver,sparkles\nscreensaver_seconds,45\nscreensaver_brightness,0\n"
          "screensaver_when,sometimes\n", file);
    fclose(file);
    assert(device_settings_init_at(&settings, test_path));
    assert(settings.screensaver == DEVICE_SCREENSAVER_OFF);
    assert(settings.screensaver_seconds == DEVICE_SCREENSAVER_SECONDS_DEFAULT);
    assert(settings.screensaver_brightness == DEVICE_SCREENSAVER_BRIGHTNESS_DEFAULT);
    assert(settings.screensaver_when == DEVICE_SCREENSAVER_ALWAYS);
}

static void test_the_bluetooth_output_persists_and_forgets(void)
{
    reset_file();
    device_settings_t settings;
    assert(device_settings_init_at(&settings, test_path));
    /* Off, no speaker: a fresh card sends to the DAC. */
    assert(!settings.bt_output);
    assert(settings.bt_speaker[0] == '\0' && settings.bt_speaker_name[0] == '\0');

    assert(device_settings_set_bt_output(&settings, true));
    assert(device_settings_set_bt_speaker(&settings, "3D:AB:55:FA:58:FC", "JBL Flip"));
    device_settings_t reloaded;
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.bt_output);
    assert(strcmp(reloaded.bt_speaker, "3D:AB:55:FA:58:FC") == 0);
    assert(strcmp(reloaded.bt_speaker_name, "JBL Flip") == 0);

    /* Forgotten: an empty address, which the file cannot hold, so "-" stands
     * in and reads back as empty. */
    assert(device_settings_set_bt_speaker(&settings, "", ""));
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.bt_speaker[0] == '\0' && reloaded.bt_speaker_name[0] == '\0');
    char value[8];
    assert(settings_csv_get(test_path, "bt_speaker", value, sizeof(value)));
    assert(strcmp(value, "-") == 0);
    /* Too long to be an address is refused. */
    assert(!device_settings_set_bt_speaker(&settings, "3D:AB:55:FA:58:FC:00", "x"));

    /* The speakers known: every one chosen or heard from, newest first, the
       same address once, a name completed later, and each forgettable -
       forgetting the chosen one clears the choice too. Names lose the
       characters the packing uses. */
    device_bt_speaker_t known;
    assert(device_settings_bt_speaker_at(&settings, 0, &known));
    assert(strcmp(known.address, "3D:AB:55:FA:58:FC") == 0 && strcmp(known.name, "JBL Flip") == 0);
    assert(!device_settings_bt_speaker_at(&settings, 1, &known));
    assert(device_settings_remember_bt_speaker(&settings, "49:A7:42:A0:2A:C2", ""));
    assert(device_settings_bt_speaker_at(&settings, 0, &known));
    assert(strcmp(known.address, "49:A7:42:A0:2A:C2") == 0 && known.name[0] == '\0');
    assert(device_settings_remember_bt_speaker(&settings, "49:A7:42:A0:2A:C2", "HOCO|EQ2\tPlus"));
    assert(device_settings_bt_speaker_at(&settings, 0, &known));
    assert(strcmp(known.name, "HOCO EQ2 Plus") == 0);
    assert(device_settings_bt_speaker_at(&settings, 1, &known));
    assert(strcmp(known.address, "3D:AB:55:FA:58:FC") == 0);
    assert(!device_settings_bt_speaker_at(&settings, 2, &known));
    assert(device_settings_remember_bt_speaker(&settings, "3D:AB:55:FA:58:FC", NULL));
    assert(device_settings_bt_speaker_at(&settings, 0, &known));
    assert(strcmp(known.address, "3D:AB:55:FA:58:FC") == 0 && strcmp(known.name, "JBL Flip") == 0);
    assert(device_settings_init_at(&reloaded, test_path));
    assert(device_settings_bt_speaker_at(&reloaded, 1, &known));
    assert(strcmp(known.name, "HOCO EQ2 Plus") == 0);
    /* Six remembered keep the newest five. */
    for (int i = 0; i < 6; ++i) {
        char address[18];
        snprintf(address, sizeof(address), "00:11:22:33:44:%02X", i);
        assert(device_settings_remember_bt_speaker(&settings, address, "Box"));
    }
    assert(device_settings_bt_speaker_at(&settings, 4, &known));
    assert(strcmp(known.address, "00:11:22:33:44:01") == 0);
    assert(!device_settings_bt_speaker_at(&settings, 5, &known));
    assert(device_settings_set_bt_speaker(&settings, "00:11:22:33:44:05", "Box"));
    assert(device_settings_forget_bt_speaker(&settings, "00:11:22:33:44:05"));
    assert(settings.bt_speaker[0] == '\0');
    assert(device_settings_bt_speaker_at(&settings, 0, &known));
    assert(strcmp(known.address, "00:11:22:33:44:04") == 0);
    assert(device_settings_forget_bt_speaker(&settings, "00:11:22:33:44:01"));
    assert(!device_settings_bt_speaker_at(&settings, 4, &known));
}

static void test_the_alarm_persists_and_is_checked(void)
{
    reset_file();
    device_settings_t settings;
    assert(device_settings_init_at(&settings, test_path));
    /* Off, but already pointing at something sensible, so switching it on is
     * one tap rather than four. */
    assert(!settings.alarm.enabled);
    assert(settings.alarm.hour == DEVICE_ALARM_HOUR_DEFAULT);
    assert(settings.alarm.minute == DEVICE_ALARM_MINUTE_DEFAULT);
    assert(settings.alarm.days == ALARM_DAYS_ALL);
    assert(settings.alarm.station == DEVICE_ALARM_STATION_DEFAULT);
    assert(settings.alarm.volume == DEVICE_ALARM_VOLUME_DEFAULT);

    assert(device_settings_set_alarm_enabled(&settings, true));
    assert(device_settings_set_alarm_time(&settings, 6U, 45U));
    assert(device_settings_set_alarm_days(&settings, 0x3EU));
    assert(device_settings_set_alarm_station(&settings, 12U));
    assert(device_settings_set_alarm_volume(&settings, 35U));

    /* Refused, not clamped, and the model is left as it was. */
    assert(!device_settings_set_alarm_time(&settings, 24U, 0U));
    assert(!device_settings_set_alarm_time(&settings, 6U, 60U));
    /* The state worth making unreachable: switched on, no day to ring on. */
    assert(!device_settings_set_alarm_days(&settings, 0U));
    assert(!device_settings_set_alarm_days(&settings, 0x80U));
    assert(!device_settings_set_alarm_station(&settings, DEVICE_ALARM_STATION_MAX + 1U));
    assert(!device_settings_set_alarm_volume(&settings, 101U));

    device_settings_t reloaded;
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.alarm.enabled);
    assert(reloaded.alarm.hour == 6U && reloaded.alarm.minute == 45U);
    assert(reloaded.alarm.days == 0x3EU);
    assert(reloaded.alarm.station == 12U);
    assert(reloaded.alarm.volume == 35U);
    assert(alarm_config_valid(&reloaded.alarm));

    /* What it plays: the radio until somebody says otherwise. And the
     * switch-off alarm beside it, off, with a time and days ready for it. */
    assert(reloaded.alarm.source == ALARM_SOURCE_RADIO);
    assert(reloaded.alarm.fm_station == DEVICE_ALARM_FM_STATION_DEFAULT);
    assert(!reloaded.alarm_off.enabled);
    assert(reloaded.alarm_off.hour == DEVICE_ALARM_OFF_HOUR_DEFAULT);
    assert(reloaded.alarm_off.minute == DEVICE_ALARM_OFF_MINUTE_DEFAULT);
    assert(reloaded.alarm_off.days == ALARM_DAYS_ALL);
    assert(device_settings_set_alarm_source(&reloaded, ALARM_SOURCE_FM));
    assert(device_settings_set_alarm_fm_station(&reloaded, 7U));
    assert(device_settings_set_alarm_off_enabled(&reloaded, true));
    assert(device_settings_set_alarm_off_time(&reloaded, 22U, 30U));
    assert(device_settings_set_alarm_off_days(&reloaded, 0x41U));
    assert(!device_settings_set_alarm_source(&reloaded, 3U));
    assert(!device_settings_set_alarm_fm_station(&reloaded, DEVICE_ALARM_FM_STATION_MAX + 1U));
    assert(!device_settings_set_alarm_off_time(&reloaded, 24U, 0U));
    assert(!device_settings_set_alarm_off_time(&reloaded, 10U, 60U));
    assert(!device_settings_set_alarm_off_days(&reloaded, 0U));
    assert(!device_settings_set_alarm_off_days(&reloaded, 0x80U));
    device_settings_t again;
    assert(device_settings_init_at(&again, test_path));
    assert(again.alarm.source == ALARM_SOURCE_FM);
    assert(again.alarm.fm_station == 7U);
    assert(again.alarm_off.enabled);
    assert(again.alarm_off.hour == 22U && again.alarm_off.minute == 30U);
    assert(again.alarm_off.days == 0x41U);
    // Its own days: the alarm's are still the weekdays set above.
    assert(again.alarm.days == 0x3EU);
    // The radio's station is kept beside the preset, not replaced by it.
    assert(again.alarm.station == 12U);
    assert(alarm_config_valid(&again.alarm));

    // The last source is kept as its own word, and comes back as itself.
    assert(device_settings_set_alarm_source(&again, ALARM_SOURCE_LAST));
    device_settings_t last;
    assert(device_settings_init_at(&last, test_path));
    assert(last.alarm.source == ALARM_SOURCE_LAST);
}

/* A hand-edited card: every damaged field falls back to what the device would
 * have had anyway, and the alarm still rings. */
static void test_a_corrupt_alarm_leaves_the_defaults(void)
{
    (void)unlink(test_path);
    FILE *file = fopen(test_path, "w");
    assert(file != NULL);
    fputs("alarm_enabled,1\n"
          "alarm_time,7-30\n"
          "alarm_days,0\n"
          "alarm_station,200\n"
          "alarm_volume,abc\n"
          "alarm_source,am\n"
          "alarm_fm_station,41\n"
          "alarm_off_enabled,1\n"
          "alarm_off_time,25:00\n"
          "alarm_off_days,0\n",
          file);
    fclose(file);

    device_settings_t settings;
    assert(device_settings_init_at(&settings, test_path));
    assert(settings.alarm.enabled);
    assert(settings.alarm.hour == DEVICE_ALARM_HOUR_DEFAULT);
    assert(settings.alarm.minute == DEVICE_ALARM_MINUTE_DEFAULT);
    assert(settings.alarm.days == ALARM_DAYS_ALL);
    assert(settings.alarm.station == DEVICE_ALARM_STATION_DEFAULT);
    assert(settings.alarm.volume == DEVICE_ALARM_VOLUME_DEFAULT);
    assert(settings.alarm.source == ALARM_SOURCE_RADIO);
    assert(settings.alarm.fm_station == DEVICE_ALARM_FM_STATION_DEFAULT);
    assert(settings.alarm_off.hour == DEVICE_ALARM_OFF_HOUR_DEFAULT);
    assert(settings.alarm_off.days == ALARM_DAYS_ALL);
}

/* A card from before the split: the switch-off that went with the alarm
 * becomes the switch-off alarm, on the alarm's days, and is written out as
 * such - the old keys are not looked at again. */
static void test_the_old_switch_off_moves_to_the_switch_off_alarm(void)
{
    (void)unlink(test_path);
    FILE *file = fopen(test_path, "w");
    assert(file != NULL);
    fputs("alarm_enabled,1\n"
          "alarm_days,62\n"
          "alarm_stop_enabled,1\n"
          "alarm_stop_time,09:15\n",
          file);
    fclose(file);

    device_settings_t settings;
    assert(device_settings_init_at(&settings, test_path));
    assert(settings.alarm_off.enabled);
    assert(settings.alarm_off.hour == 9U && settings.alarm_off.minute == 15U);
    assert(settings.alarm_off.days == 62U);
    char value[16];
    assert(settings_csv_get(test_path, "alarm_off_enabled", value, sizeof(value)));
    assert(strcmp(value, "1") == 0);
    assert(settings_csv_get(test_path, "alarm_off_time", value, sizeof(value)));
    assert(strcmp(value, "09:15") == 0);
    assert(settings_csv_get(test_path, "alarm_off_days", value, sizeof(value)));
    assert(strcmp(value, "62") == 0);

    /* Moved once: the alarm's days changing afterwards leaves the switch-off
     * alarm's alone. */
    assert(device_settings_set_alarm_days(&settings, ALARM_DAYS_ALL));
    device_settings_t reloaded;
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.alarm_off.days == 62U);
    assert(reloaded.alarm_off.enabled);
}

/* The custom theme: seven colours in one key, all or none, starting as the
 * standard theme's - the same numbers test_ui_theme pins for it. */
static void test_the_custom_theme_colors_persist_all_or_none(void)
{
    reset_file();
    device_settings_t settings;
    assert(device_settings_init_at(&settings, test_path));
    const uint32_t standard[DEVICE_THEME_COLORS] = {0x101820, 0xFFFFFF, 0xB0BEC5, 0xB0BEC5,
                                                   0x78909C, 0xF2A33C, 0x000000, 0xF2A33C};
    assert(memcmp(settings.theme_colors, standard, sizeof(standard)) == 0);
    assert(memcmp(device_theme_default_colors, standard, sizeof(standard)) == 0);

    assert(device_settings_set_theme(&settings, DEVICE_THEME_CUSTOM));
    assert(device_settings_set_theme_color(&settings, 0U, 0x000000));
    assert(device_settings_set_theme_color(&settings, 5U, 0xFF8800));
    assert(device_settings_set_theme_color(&settings, 6U, 0x101030));
    assert(device_settings_set_theme_color(&settings, 7U, 0x22CC88));
    assert(!device_settings_set_theme_color(&settings, 8U, 0x123456));
    assert(!device_settings_set_theme_color(&settings, 1U, 0x1000000));
    char value[64];
    assert(settings_csv_get(test_path, "theme_custom", value, sizeof(value)));
    assert(strcmp(value, "000000 FFFFFF B0BEC5 B0BEC5 78909C FF8800 101030 22CC88") == 0);
    assert(settings_csv_get(test_path, "theme", value, sizeof(value)));
    assert(strcmp(value, "custom") == 0);
    device_settings_t reloaded;
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.theme == DEVICE_THEME_CUSTOM);
    assert(reloaded.theme_colors[0] == 0x000000 && reloaded.theme_colors[5] == 0xFF8800);
    assert(reloaded.theme_colors[6] == 0x101030);
    assert(reloaded.theme_colors[7] == 0x22CC88);

    /* Seven are a theme made before the lit source had a colour: kept, the
     * source in that theme's accent, which is what it was drawn in. */
    assert(settings_csv_set(test_path, "theme_custom",
                            "000000 FFFFFF B0BEC5 B0BEC5 78909C FF8800 101030"));
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.theme_colors[6] == 0x101030 && reloaded.theme_colors[7] == 0xFF8800);

    /* Six colours are a theme made before the screensaver had one: kept,
     * with the screensaver black as it was then. */
    assert(settings_csv_set(test_path, "theme_custom", "000000 FFFFFF B0BEC5 B0BEC5 78909C FF8800"));
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.theme_colors[0] == 0x000000 && reloaded.theme_colors[5] == 0xFF8800);
    assert(reloaded.theme_colors[6] == 0x000000);
    assert(reloaded.theme_colors[7] == 0xFF8800);

    // Back to the defaults in one write.
    assert(device_settings_set_theme_colors(&reloaded, device_theme_default_colors));
    assert(settings_csv_get(test_path, "theme_custom", value, sizeof(value)));
    assert(strcmp(value, "101820 FFFFFF B0BEC5 B0BEC5 78909C F2A33C 000000 F2A33C") == 0);

    /* A line with one bad colour, or too few or too many, leaves all eight at
     * the defaults rather than a theme with a hole in it. */
    const char *bad[] = {"000000 FFFFFF B0BEC5 B0BEC5 78909C", "000000 FFFFFF B0BEC5 B0BEC5 78909C GG0000",
                         "000000 FFFFFF B0BEC5 B0BEC5 78909C F2A33C 111111 222222 333333",
                         "000000 FFFFFF B0BEC5 B0BEC5 78909C F2A33C GG0000"};
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        assert(settings_csv_set(test_path, "theme_custom", bad[i]));
        assert(device_settings_init_at(&reloaded, test_path));
        assert(memcmp(reloaded.theme_colors, standard, sizeof(standard)) == 0);
    }
    // A theme name this build does not know reads as Standard.
    assert(settings_csv_set(test_path, "theme", "neon"));
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.theme == DEVICE_THEME_STANDARD);

    uint32_t rgb = 0U;
    assert(device_settings_parse_color("#a0B1c2", &rgb) && rgb == 0xA0B1C2);
    assert(device_settings_parse_color("a0b1c2", &rgb) && rgb == 0xA0B1C2);
    assert(!device_settings_parse_color("#a0b1c", &rgb));
    assert(!device_settings_parse_color("#a0b1c2d", &rgb));
    assert(!device_settings_parse_color("#zzzzzz", &rgb));
    assert(!device_settings_parse_color("", &rgb));
}

/* The minimal style's theme stands apart from the classic one: its own two
 * keys, standard or custom only, seven colours all or none - or the six of a
 * line from before the spectrum had one. */
static void test_the_minimal_theme_is_its_own(void)
{
    reset_file();
    device_settings_t settings;
    assert(device_settings_init_at(&settings, test_path));
    const uint32_t standard[DEVICE_MIN_THEME_COLORS] = {0x0B0B0C, 0xF2F2EF, 0xD8D8D4, 0xB8B8B4,
                                                       0x9A9A96, 0xFFB347, 0x6A6A66};
    assert(settings.min_theme == DEVICE_THEME_STANDARD);
    assert(memcmp(settings.min_theme_colors, standard, sizeof(standard)) == 0);

    assert(!device_settings_set_min_theme(&settings, DEVICE_THEME_CONTRAST));
    assert(device_settings_set_min_theme(&settings, DEVICE_THEME_CUSTOM));
    assert(device_settings_set_min_theme_color(&settings, 5U, 0x4FC3F7));
    assert(device_settings_set_min_theme_color(&settings, 6U, 0x33CC66));
    assert(!device_settings_set_min_theme_color(&settings, 7U, 0x123456));
    assert(!device_settings_set_min_theme_color(&settings, 0U, 0x1000000));
    // The classic theme is not touched by any of it.
    assert(settings.theme == DEVICE_THEME_STANDARD);
    assert(memcmp(settings.theme_colors, device_theme_default_colors,
                  sizeof(settings.theme_colors)) == 0);
    char value[64];
    assert(settings_csv_get(test_path, "min_theme", value, sizeof(value)));
    assert(strcmp(value, "custom") == 0);
    assert(settings_csv_get(test_path, "min_theme_custom", value, sizeof(value)));
    assert(strcmp(value, "0B0B0C F2F2EF D8D8D4 B8B8B4 9A9A96 4FC3F7 33CC66") == 0);
    assert(!settings_csv_get(test_path, "theme", value, sizeof(value)));

    device_settings_t reloaded;
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.min_theme == DEVICE_THEME_CUSTOM);
    assert(reloaded.min_theme_colors[5] == 0x4FC3F7);
    assert(reloaded.min_theme_colors[6] == 0x33CC66);

    // Six, from before the spectrum's colour: kept, the spectrum standard.
    assert(settings_csv_set(test_path, "min_theme_custom", "0B0B0C F2F2EF D8D8D4 B8B8B4 9A9A96 4FC3F7"));
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.min_theme_colors[5] == 0x4FC3F7);
    assert(reloaded.min_theme_colors[6] == 0x6A6A66);

    // Anything else leaves the defaults.
    const char *bad[] = {"0B0B0C F2F2EF D8D8D4 B8B8B4 9A9A96",
                         "0B0B0C F2F2EF D8D8D4 B8B8B4 9A9A96 FFB347 6A6A66 000000",
                         "0B0B0C F2F2EF D8D8D4 B8B8B4 9A9A96 FFB347 GGB347"};
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        assert(settings_csv_set(test_path, "min_theme_custom", bad[i]));
        assert(device_settings_init_at(&reloaded, test_path));
        assert(memcmp(reloaded.min_theme_colors, standard, sizeof(standard)) == 0);
    }
    // A preset the style does not have reads as standard.
    assert(settings_csv_set(test_path, "min_theme", "contrast"));
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.min_theme == DEVICE_THEME_STANDARD);

    // Back to the defaults in one write.
    assert(device_settings_set_min_theme_color(&reloaded, 0U, 0x202020));
    assert(device_settings_set_min_theme_colors(&reloaded, device_min_theme_default_colors));
    assert(settings_csv_get(test_path, "min_theme_custom", value, sizeof(value)));
    assert(strcmp(value, "0B0B0C F2F2EF D8D8D4 B8B8B4 9A9A96 FFB347 6A6A66") == 0);
}

/* The FM level: 0 dB until set, a cut as a negative number, and a value out
 * of its range refused here and left at the default when found on the card. */
static void test_the_fm_level_persists(void)
{
    reset_file();
    device_settings_t settings;
    assert(device_settings_init_at(&settings, test_path));
    assert(settings.fm_gain == 0);
    assert(device_settings_set_fm_gain(&settings, -6));
    assert(device_settings_set_fm_gain(&settings, 9));
    assert(!device_settings_set_fm_gain(&settings, 13));
    assert(!device_settings_set_fm_gain(&settings, -7));
    char value[16];
    assert(settings_csv_get(test_path, "fm_gain", value, sizeof(value)));
    assert(strcmp(value, "9") == 0);
    device_settings_t reloaded;
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.fm_gain == 9);
    const char *bad[] = {"20", "-7", "x", "3dB"};
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        assert(settings_csv_set(test_path, "fm_gain", bad[i]));
        assert(device_settings_init_at(&reloaded, test_path));
        assert(reloaded.fm_gain == 0);
    }
}

/* The balance: in the middle until set, left as a negative step, and a value
 * out of its range refused here and left in the middle when found on the
 * card. */
static void test_the_balance_persists(void)
{
    reset_file();
    device_settings_t settings;
    assert(device_settings_init_at(&settings, test_path));
    assert(settings.balance == 0);
    assert(device_settings_set_balance(&settings, -10));
    assert(device_settings_set_balance(&settings, 4));
    assert(!device_settings_set_balance(&settings, 11));
    assert(!device_settings_set_balance(&settings, -11));
    char value[16];
    assert(settings_csv_get(test_path, "balance", value, sizeof(value)));
    assert(strcmp(value, "4") == 0);
    // Written later, the two steps as one - and then from the file.
    assert(settings_csv_flush_pending() == 1U);
    device_settings_t reloaded;
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.balance == 4);
    const char *bad[] = {"11", "-11", "x", "4R"};
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        assert(settings_csv_set(test_path, "balance", bad[i]));
        assert(device_settings_init_at(&reloaded, test_path));
        assert(reloaded.balance == 0);
    }
}

/* The sleep timer's end: deep sleep until asked, as before the choice; a
 * word in the file, and anything but "pause" read as the old way. */
static void test_what_the_timer_ends_in_persists(void)
{
    reset_file();
    device_settings_t settings;
    assert(device_settings_init_at(&settings, test_path));
    assert(settings.timer_off == DEVICE_TIMER_OFF_SLEEP);
    assert(device_settings_set_timer_off(&settings, DEVICE_TIMER_OFF_PAUSE));
    assert(!device_settings_set_timer_off(&settings, (device_timer_off_t)2));
    assert(settings.timer_off == DEVICE_TIMER_OFF_PAUSE);
    char value[16];
    assert(settings_csv_get(test_path, "timer_off", value, sizeof(value)));
    assert(strcmp(value, "pause") == 0);
    (void)settings_csv_flush_pending();
    device_settings_t reloaded;
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.timer_off == DEVICE_TIMER_OFF_PAUSE);
    assert(settings_csv_set(test_path, "timer_off", "stop"));
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.timer_off == DEVICE_TIMER_OFF_SLEEP);
}

/* Tone and loudness: flat and off until set, refused out of range, and back
 * from the card as they went in - a cut as a negative number. */
static void test_tone_and_loudness_persist(void)
{
    reset_file();
    device_settings_t settings;
    assert(device_settings_init_at(&settings, test_path));
    assert(settings.tone_bass == 0 && settings.tone_treble == 0);
    assert(settings.loudness == DEVICE_LOUDNESS_OFF && !settings.loudness_treble);
    assert(!settings.level_normalize);
    assert(device_settings_set_level_normalize(&settings, true));
    // Not tone at all, but a switch kept the same way: off until turned on.
    assert(!settings.feed_reverse);
    assert(device_settings_set_feed_reverse(&settings, true));
    assert(settings.power_restore == DEVICE_POWER_RESTORE_OFF);
    assert(device_settings_set_power_restore(&settings, DEVICE_POWER_RESTORE_SMART));
    assert(!device_settings_set_power_restore(&settings, (device_power_restore_t)3));
    // The output too: the DAC until S/PDIF is asked for.
    assert(!settings.spdif_output);
    assert(device_settings_set_spdif_output(&settings, true));
    // The slow start is the one that begins on, and is kept off once turned.
    assert(settings.soft_start);
    assert(device_settings_set_soft_start(&settings, false));
    // The light sensor leads only once the page asks it to.
    assert(!settings.auto_brightness);
    assert(device_settings_set_auto_brightness(&settings, true));
    // Covers ask a stranger about every song: off until the page turns them on.
    assert(!settings.radio_covers);
    assert(device_settings_set_radio_covers(&settings, true));
    // Recognition sends Shazam the stream's sound: off until asked for, too.
    assert(settings.song_id == DEVICE_SONG_ID_OFF);
    assert(device_settings_set_song_id(&settings, DEVICE_SONG_ID_ALWAYS));
    assert(!device_settings_set_song_id(&settings, (device_song_id_t)3));
    assert(device_settings_set_tone_bass(&settings, -4));
    assert(device_settings_set_tone_treble(&settings, 7));
    assert(device_settings_set_loudness(&settings, DEVICE_LOUDNESS_MEDIUM));
    assert(device_settings_set_loudness_treble(&settings, true));
    assert(!device_settings_set_tone_bass(&settings, 13));
    assert(!device_settings_set_tone_treble(&settings, -13));
    assert(!device_settings_set_loudness(&settings, 4U));
    device_settings_t reloaded;
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.tone_bass == -4 && reloaded.tone_treble == 7);
    assert(reloaded.loudness == DEVICE_LOUDNESS_MEDIUM && reloaded.loudness_treble);
    assert(reloaded.level_normalize);
    assert(reloaded.feed_reverse);
    assert(reloaded.power_restore == DEVICE_POWER_RESTORE_SMART);
    // SmartStart is still the "1" it was written as when it was a switch.
    char kept[8];
    assert(settings_csv_get(test_path, "power_restore", kept, sizeof(kept)));
    assert(strcmp(kept, "1") == 0);
    assert(device_settings_set_power_restore(&settings, DEVICE_POWER_RESTORE_SLEEP));
    device_settings_t asleep;
    assert(device_settings_init_at(&asleep, test_path));
    assert(asleep.power_restore == DEVICE_POWER_RESTORE_SLEEP);
    assert(device_settings_set_power_restore(&settings, DEVICE_POWER_RESTORE_SMART));
    assert(reloaded.spdif_output);
    assert(!reloaded.soft_start);
    assert(reloaded.auto_brightness);
    assert(reloaded.radio_covers);
    assert(reloaded.song_id == DEVICE_SONG_ID_ALWAYS);
    char mode[16];
    assert(settings_csv_get(test_path, "song_id", mode, sizeof(mode)));
    assert(strcmp(mode, "always") == 0);
    char value[16];
    assert(settings_csv_get(test_path, "loudness", value, sizeof(value)));
    assert(strcmp(value, "medium") == 0);
    // The knob's deferred save writes both, and refuses an out-of-range one.
    assert(device_settings_save_tone_later(&settings, 5, -2));
    assert(settings.tone_bass == 5 && settings.tone_treble == -2);
    assert(!device_settings_save_tone_later(&settings, 13, 0));
    assert(settings_csv_flush_pending() == 2U);
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.tone_bass == 5 && reloaded.tone_treble == -2);
    // The quick panel's loudness, deferred the same way.
    assert(device_settings_save_loudness_later(&settings, DEVICE_LOUDNESS_STRONG));
    assert(settings.loudness == DEVICE_LOUDNESS_STRONG);
    assert(!device_settings_save_loudness_later(&settings, DEVICE_LOUDNESS_STRONG + 1U));
    assert(settings_csv_flush_pending() == 1U);
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.loudness == DEVICE_LOUDNESS_STRONG);
    // A hand-damaged line leaves the default rather than a guess.
    (void)unlink(test_path);
    FILE *file = fopen(test_path, "w");
    assert(file != NULL);
    fputs("tone_bass,20\ntone_treble,x\nloudness,loud\n", file);
    fclose(file);
    assert(device_settings_init_at(&reloaded, test_path));
    assert(reloaded.tone_bass == 0 && reloaded.tone_treble == 0);
    assert(reloaded.loudness == DEVICE_LOUDNESS_OFF);
}

int main(void)
{
    test_tone_and_loudness_persist();
    test_the_fm_level_persists();
    test_the_balance_persists();
    test_the_custom_theme_colors_persist_all_or_none();
    test_the_minimal_theme_is_its_own();
    test_the_bluetooth_output_persists_and_forgets();
    test_the_fm_frequency_persists_and_stays_in_the_band();
    test_each_volume_keeps_its_own_file();
    test_defaults_and_load();
    test_values_and_unknown_lines_are_saved();
    test_invalid_values_do_not_change_model();
    (void)unlink(test_path);
    test_volume_defaults_and_persists();
    test_a_corrupt_volume_leaves_the_default();
    test_yandex_music_persists();
    test_dlna_persists();
    test_the_published_switches_are_readable_on_their_own();
    test_scroll_mode_persists();
    test_the_yandex_resume_point_persists();
    test_the_media_server_resume_point_persists();
    test_the_clock_settings_persist_and_are_checked();
    test_the_weather_settings_persist_and_are_checked();
    test_the_screensaver_settings_persist_and_are_checked();
    test_brightness_persists_and_refuses_a_dark_panel();
    test_a_corrupt_brightness_leaves_the_default();
    test_the_alarm_persists_and_is_checked();
    test_a_corrupt_alarm_leaves_the_defaults();
    test_the_old_switch_off_moves_to_the_switch_off_alarm();
    test_what_the_timer_ends_in_persists();
    puts("device_settings tests passed");
    return 0;
}
