#!/usr/bin/env bash
set -euo pipefail

project_dir=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
test_build_dir=$(mktemp -d /tmp/jradio-host-tests.XXXXXX)
trap 'rm -rf -- "${test_build_dir}"' EXIT

host_cc=${CC:-gcc}
common_flags=(
    -std=c17
    -Wall
    -Wextra
    -Werror
    -Wpedantic
    -fsanitize=address,undefined
    -fno-omit-frame-pointer
)
include_flags=(
    -I"${project_dir}"
    -I"${project_dir}/components/audio/include"
    -I"${project_dir}/components/audio_tags/include"
    # Vendored, and private to the component on the device; the host build has
    # no CMake to inherit that from.
    -I"${project_dir}/components/audio_tags/stb"
    -I"${project_dir}/components/audio_tags/tjpgd"
    -I"${project_dir}/components/board/include"
    -I"${project_dir}/components/bt_link/include"
    -I"${project_dir}/components/improv/include"
    -I"${project_dir}/components/ota/include"
    -I"${project_dir}/components/diagnostics/include"
    -I"${project_dir}/components/dlna/include"
    -I"${project_dir}/components/internet_radio/include"
    -I"${project_dir}/components/jradio_wifi_provisioning/include"
    -I"${project_dir}/components/player_control/include"
    -I"${project_dir}/components/settings/include"
    -I"${project_dir}/components/song_id/include"
    -I"${project_dir}/components/ui/include"
    -I"${project_dir}/components/file_player/include"
    -I"${project_dir}/components/file_storage/include"
    -I"${project_dir}/components/fm_tuner/include"
    -I"${project_dir}/components/sd_storage/include"
    -I"${project_dir}/components/usb_storage/include"
    -I"${project_dir}/components/version_info/include"
    -I"${project_dir}/components/weather/include"
    -I"${project_dir}/components/web_server"
    -I"${project_dir}/components/web_server/include"
    -I"${project_dir}/components/yandex_music"
    -I"${project_dir}/components/yandex_music/include"
    # For the fixture the tag tests read: real bytes out of a real file, kept
    # next to the tests that assert on them.
    -I"${project_dir}/tests"
)

find_idf_path() {
    if [[ -n ${IDF_PATH:-} && -f ${IDF_PATH}/components/json/cJSON/cJSON.c ]]; then
        printf '%s\n' "${IDF_PATH}"
        return 0
    fi

    local cache_path="${project_dir}/build/CMakeCache.txt"
    if [[ -f ${cache_path} ]]; then
        local cached_path
        cached_path=$(sed -n 's/^IDF_PATH:PATH=//p' "${cache_path}" | head -n 1)
        if [[ -n ${cached_path} && -f ${cached_path}/components/json/cJSON/cJSON.c ]]; then
            printf '%s\n' "${cached_path}"
            return 0
        fi
    fi

    if command -v idf.py >/dev/null 2>&1; then
        local idf_tool idf_from_path
        idf_tool=$(command -v idf.py)
        idf_from_path=$(cd "$(dirname "${idf_tool}")/.." && pwd)
        if [[ -f ${idf_from_path}/components/json/cJSON/cJSON.c ]]; then
            printf '%s\n' "${idf_from_path}"
            return 0
        fi
    fi

    local tools_root=${IDF_TOOLS_PATH:-${HOME}/.espressif}
    local candidate discovered=""
    for candidate in "${tools_root}"/v*/esp-idf; do
        if [[ -f ${candidate}/components/json/cJSON/cJSON.c ]]; then
            discovered=${candidate}
        fi
    done
    if [[ -n ${discovered} ]]; then
        printf '%s\n' "${discovered}"
        return 0
    fi

    return 1
}

idf_path=$(find_idf_path) || {
    printf 'ESP-IDF cJSON source not found; set IDF_PATH and retry.\n' >&2
    exit 1
}
cjson_source="${idf_path}/components/json/cJSON/cJSON.c"
cjson_include="${idf_path}/components/json/cJSON"

run_test() {
    local name=$1
    shift
    "${host_cc}" "${common_flags[@]}" "${include_flags[@]}" "$@" \
        -o "${test_build_dir}/${name}"
    ASAN_OPTIONS=detect_leaks=1 "${test_build_dir}/${name}"
}

cd "${project_dir}"
grep -qx 'CONFIG_ESP_MAIN_TASK_STACK_SIZE=8192' sdkconfig.defaults
# Dynamic TLS buffers lose a record header split across reads on a
# non-blocking socket; internet_radio.c refuses to build with them.
grep -qx '# CONFIG_MBEDTLS_DYNAMIC_BUFFER is not set' sdkconfig.defaults
grep -Fq 'lv_display_set_buffers(s_display, buffer1, NULL,' components/ui/ui.c
# settings.csv has two writer tasks; without this call the lock is never
# created and every write runs unsynchronised again.
grep -Fq 'settings_csv_init();' main/main.c
# Themed colours come out of the palette (ui_theme.c); a colour of the standard
# theme typed into ui.c again would stay the same whatever theme is chosen.
if grep -Ein '0x(101820|1E2C3A|18242E|26343F|334454|F2A33C|FFFFFF|B0BEC5|78909C|37474F|4E606C|2A3B4A|3F6187|8FA8BC|46586A|33445A|2D3F4D|23303C|3E5060|1D2A36|263746|243240)' \
        components/ui/ui.c; then
    echo "components/ui/ui.c: a themed colour typed in rather than read from the palette" >&2
    exit 1
fi
run_test audio_pcm_convert tests/test_audio_pcm_convert.c components/board/audio_pcm_convert.c
run_test audio_spdif tests/test_audio_spdif.c components/board/audio_spdif.c
run_test audio_decimate tests/test_audio_decimate.c components/board/audio_decimate.c -lm
run_test audio_volume tests/test_audio_volume.c components/board/audio_volume.c
run_test audio_tone tests/test_audio_tone.c components/board/audio_tone.c components/board/audio_volume.c -lm
run_test audio_level tests/test_audio_level.c components/board/audio_level.c \
    components/board/audio_tone.c components/board/audio_volume.c -lm
run_test audio_spectrum tests/test_audio_spectrum.c components/board/audio_spectrum.c -lm
run_test audio_source tests/test_audio_source.c components/audio/audio_source_manager.c
run_test rda5807 tests/test_rda5807.c components/fm_tuner/rda5807.c
run_test fm_presets tests/test_fm_presets.c components/fm_tuner/fm_presets.c
run_test rds tests/test_rds.c components/fm_tuner/rds.c
run_test bt_link_model tests/test_bt_link_model.c components/bt_link/bt_link_model.c \
    components/bt_link/jbt_proto.c
# The protocol is one file on both sides. When the module's repository sits
# beside this one, the two copies have to be byte for byte the same, or the
# boards will disagree about a frame while both of their tests pass.
if [ -d "${project_dir}/../jradio-bt/components/jbt_proto" ]; then
    for f in include/jbt_proto.h jbt_proto.c; do
        if ! cmp -s "${project_dir}/components/bt_link/${f}" \
                    "${project_dir}/../jradio-bt/components/jbt_proto/${f}"; then
            echo "components/bt_link/${f} differs from ../jradio-bt/components/jbt_proto/${f}" >&2
            exit 1
        fi
    done
    echo "jbt_proto matches ../jradio-bt"
fi
run_test album_art_decode tests/test_album_art_decode.c components/audio_tags/tjpgd/tjpgd.c
run_test audio_tags_text tests/test_audio_tags_text.c components/audio_tags/audio_tags_text.c
run_test audio_tags_reader tests/test_audio_tags_reader.c \
    components/audio_tags/audio_tags_reader.c components/audio_tags/id3v2.c \
    components/audio_tags/flac_tags.c components/audio_tags/audio_tags_text.c
run_test id3v2 tests/test_id3v2.c components/audio_tags/id3v2.c \
    components/audio_tags/audio_tags_text.c
run_test flac_tags tests/test_flac_tags.c components/audio_tags/flac_tags.c \
    components/audio_tags/audio_tags_text.c
run_test image_scale tests/test_image_scale.c components/audio_tags/image_scale.c
# The second picture decoder builds on the host too: it is the one piece of the
# cover path that is not device-specific, and the fixtures are under 1.5 KB.
run_test image_decode tests/test_image_decode.c components/audio_tags/image_decode.c
run_test cover_file tests/test_cover_file.c components/audio_tags/cover_file.c
run_test board_config -I"${cjson_include}" tests/test_board_config.c \
    components/board/board_config.c components/board/board_config_compiled.c "${cjson_source}"
# The build writes board.bin with tools/board_bin.py; the firmware's fallback
# is board_config_compiled(). Both describe board_options.h, and the text has
# to be the same or a freshly flashed board would read as changed.
"${host_cc}" "${common_flags[@]}" "${include_flags[@]}" tests/print_compiled_board.c \
    components/board/board_config.c components/board/board_config_compiled.c \
    -o "${test_build_dir}/print_compiled_board"
diff <(ASAN_OPTIONS=detect_leaks=1 "${test_build_dir}/print_compiled_board") \
    <(python3 tools/board_bin.py --cc "${host_cc}" -I "${project_dir}" \
          -I "${project_dir}/components/board/include" --csv)
echo "board_bin.py matches board_config_compiled()"
run_test board_audio_health tests/test_board_audio_health.c \
    components/board/board_audio_health.c
run_test board_audio_startup tests/test_board_audio_startup.c \
    components/board/board_audio_startup.c
run_test board_amplifier tests/test_board_amplifier.c \
    components/board/board_amplifier.c
# The half of version_info that has no device in it: the stamp comes off a
# filesystem, so refusing a truncated or hand-edited one is the part worth
# testing, and none of it needs ESP-IDF.
run_test version_info tests/test_version_info.c components/version_info/version_info_parse.c
run_test board_options tests/test_board_options.c
run_test ui_layout tests/test_ui_layout.c
# What the About screen says about the two versions - which is a set of
# decisions, and the reason the screen exists is the one where they disagree.
run_test ui_about tests/test_ui_about.c components/ui/ui_about.c components/settings/device_text.c
run_test board_input tests/test_board_input.c components/board/board_input.c
# The remote control: what the receiver saw, which key it is, and the digits
# dialled into a station number - none of it needs the receiver.
run_test ir_decode tests/test_ir_decode.c components/board/ir_decode.c
run_test remote_map tests/test_remote_map.c components/board/remote_map.c components/board/ir_decode.c
run_test ui_station_dial tests/test_ui_station_dial.c components/ui/ui_station_dial.c
# The sleep timer's arithmetic, which is all of it that can be wrong: the
# rounding the panel shows and the millisecond counter wrapping mid-countdown.
run_test sleep_timer tests/test_sleep_timer.c components/ui/sleep_timer.c
run_test board_button_gesture tests/test_board_button_gesture.c components/board/board_input.c
# Reading a media server on the LAN. Every fixture in these is bytes taken off
# the wire from the server here, not something written from the specification:
# the escaping, the namespace prefixes and the relative service URL are all
# things a client written on paper gets wrong on the first real server.
run_test dlna_xml tests/test_dlna_xml.c components/dlna/dlna_xml.c
run_test dlna_root_filter tests/test_dlna_root_filter.c components/dlna/dlna_root_filter.c
run_test dlna_discovery tests/test_dlna_discovery.c components/dlna/dlna_ssdp.c \
    components/dlna/dlna_device.c components/dlna/dlna_url.c components/dlna/dlna_xml.c
run_test dlna_browse tests/test_dlna_browse.c components/dlna/dlna_soap.c \
    components/dlna/dlna_didl.c components/dlna/dlna_xml.c \
    components/internet_radio/radio_stream_format.c
run_test dlna_browse_stack tests/test_dlna_browse_stack.c \
    components/dlna/dlna_browse_stack.c components/dlna/dlna_didl.c \
    components/dlna/dlna_xml.c components/internet_radio/radio_stream_format.c
run_test hls_playlist tests/test_hls_playlist.c \
    components/internet_radio/hls_playlist.c
run_test ts_demux tests/test_ts_demux.c components/internet_radio/ts_demux.c
run_test icy_metadata tests/test_icy_metadata.c components/internet_radio/icy_metadata.c \
    components/audio_tags/audio_tags_text.c
run_test internet_radio_state tests/test_internet_radio_state.c \
    components/internet_radio/internet_radio_state.c
run_test radio_overlap tests/test_radio_overlap.c components/internet_radio/radio_overlap.c
run_test mp3_stream_info tests/test_mp3_stream_info.c components/internet_radio/mp3_stream_info.c
run_test pcm_diagnostics tests/test_pcm_diagnostics.c components/board/pcm_diagnostics.c
run_test player_control_logic tests/test_player_control_logic.c \
    components/player_control/player_control_logic.c
run_test radio_cover tests/test_radio_cover.c components/player_control/radio_cover.c
run_test song_id tests/test_song_id.c components/song_id/lib/host/libsong_id.a -lm
run_test radio_http_status tests/test_radio_http_status.c \
    components/internet_radio/radio_http_status.c
run_test radio_prebuffer tests/test_radio_prebuffer.c \
    components/internet_radio/radio_prebuffer.c
run_test radio_stream_format tests/test_radio_stream_format.c \
    components/internet_radio/radio_stream_format.c components/internet_radio/station_catalog.c
# The backup archive. A zip the device writes and reads back itself, so the
# round trip and the refusals are the whole of it - there is no library here
# to trust and nothing device-specific to mock.
run_test config_archive tests/test_config_archive.c components/settings/config_archive.c
run_test settings_csv tests/test_settings_csv.c components/settings/settings_csv.c
# The zone table: what a POSIX TZ rule may hold, and what an id may not - the
# id goes into settings.csv, whose separator is the comma every DST rule has.
# Every word the device shows, in both languages. The count is a compile-time
# check; this walks the table for an entry that was added empty.
run_test device_text tests/test_device_text.c components/settings/device_text.c
run_test device_timezone tests/test_device_timezone.c components/settings/device_timezone.c
# The alarm's calendar arithmetic: the week wrap, and the rule that its own
# minute answers with the next occurrence rather than with itself.
run_test alarm_schedule tests/test_alarm_schedule.c components/settings/alarm_schedule.c
run_test device_settings tests/test_device_settings.c components/settings/device_settings.c components/settings/settings_nvs.c components/settings/alarm_schedule.c components/settings/device_timezone.c \
    components/settings/settings_csv.c
run_test station_catalog tests/test_station_catalog.c components/internet_radio/station_catalog.c
run_test station_levels tests/test_station_levels.c components/internet_radio/station_levels.c -lm
run_test station_resume tests/test_station_resume.c components/internet_radio/station_resume.c \
    components/settings/settings_csv.c
run_test system_health tests/test_system_health.c components/diagnostics/system_health.c
run_test ui_autoplay tests/test_ui_autoplay.c components/ui/ui_autoplay.c \
    components/file_storage/file_browser.c components/file_storage/playlist_file.c \
    components/file_storage/cue_sheet.c \
    components/settings/device_settings.c components/settings/settings_nvs.c components/settings/alarm_schedule.c components/settings/device_timezone.c components/settings/settings_csv.c
run_test ui_click_gesture tests/test_ui_click_gesture.c components/ui/ui_click_gesture.c
run_test ui_deferred_start tests/test_ui_deferred_start.c components/ui/ui_deferred_start.c
run_test ui_draw_buffer tests/test_ui_draw_buffer.c components/ui/ui_draw_buffer.c
run_test ui_menu tests/test_ui_menu.c components/ui/ui_menu.c components/settings/device_text.c
run_test ui_busy_bar tests/test_ui_busy_bar.c components/ui/ui_busy_bar.c
run_test ui_feed_model tests/test_ui_feed_model.c components/ui/ui_feed_model.c \
    components/ui/ui_menu.c components/settings/device_text.c
run_test ui_player_state tests/test_ui_player_state.c components/ui/ui_player_state.c
run_test ui_quick_menu tests/test_ui_quick_menu.c components/ui/ui_quick_menu.c \
    components/settings/device_text.c
run_test ui_radio_text tests/test_ui_radio_text.c components/ui/ui_radio_text.c \
    components/internet_radio/radio_stream_format.c
run_test ui_now_playing tests/test_ui_now_playing.c components/ui/ui_now_playing.c
run_test ui_minimal_view tests/test_ui_minimal_view.c components/ui/ui_minimal_view.c \
    components/settings/device_text.c components/file_player/file_track_progress.c
run_test ui_level_text tests/test_ui_level_text.c components/ui/ui_level_text.c -lm
run_test ui_remote_keys tests/test_ui_remote_keys.c components/ui/ui_remote_keys.c
run_test ui_knobs tests/test_ui_knobs.c components/ui/ui_knobs.c
run_test ui_weather_saver tests/test_ui_weather_saver.c components/ui/ui_weather_saver.c \
    components/weather/weather_report.c "${cjson_source}" -I"${cjson_include}"
run_test ui_seek tests/test_ui_seek.c components/ui/ui_seek.c
run_test ui_fm_tune tests/test_ui_fm_tune.c components/ui/ui_fm_tune.c
run_test ui_web_address tests/test_ui_web_address.c components/ui/ui_web_address.c components/settings/device_text.c
run_test ui_screensaver tests/test_ui_screensaver.c components/ui/ui_screensaver.c
run_test ui_peek tests/test_ui_peek.c components/ui/ui_peek.c
run_test ui_auto_backlight tests/test_ui_auto_backlight.c components/ui/ui_auto_backlight.c
run_test ui_dlna_fallback tests/test_ui_dlna_fallback.c components/ui/ui_dlna_fallback.c
run_test ui_settings_model tests/test_ui_settings_model.c components/ui/ui_settings_model.c
run_test ui_buffer_graph tests/test_ui_buffer_graph.c components/ui/ui_buffer_graph.c
run_test ui_status_bar tests/test_ui_status_bar.c components/ui/ui_status_bar.c
run_test ui_text_scroll tests/test_ui_text_scroll.c components/ui/ui_text_scroll.c
run_test ui_theme tests/test_ui_theme.c components/ui/ui_theme.c
run_test improv_proto tests/test_improv_proto.c components/improv/improv_proto.c
run_test ota_image tests/test_ota_image.c components/ota/ota_image.c
run_test ota_tar tests/test_ota_tar.c components/ota/ota_tar.c
run_test ota_www tests/test_ota_www.c components/ota/ota_www.c components/ota/ota_tar.c
run_test ota_offer -I"${cjson_include}" tests/test_ota_offer.c components/ota/ota_offer.c "${cjson_source}"
run_test ui_station_list tests/test_ui_station_list.c components/ui/ui_station_list.c
run_test ui_touch_gesture tests/test_ui_touch_gesture.c components/ui/ui_touch_gesture.c
run_test ui_vu_meter tests/test_ui_vu_meter.c components/ui/ui_vu_meter.c
run_test ui_files_notice tests/test_ui_files_notice.c components/ui/ui_files_notice.c components/settings/device_text.c
run_test ui_yandex_screen tests/test_ui_yandex_screen.c components/ui/ui_yandex_screen.c components/settings/device_text.c
run_test file_browser tests/test_file_browser.c components/file_storage/file_browser.c \
    components/file_storage/playlist_file.c components/file_storage/cue_sheet.c
run_test playlist_file tests/test_playlist_file.c components/file_storage/playlist_file.c \
    components/file_storage/file_browser.c components/file_storage/cue_sheet.c
run_test cue_sheet tests/test_cue_sheet.c components/file_storage/cue_sheet.c
run_test file_track_progress tests/test_file_track_progress.c \
    components/file_player/file_track_progress.c
run_test file_wav tests/test_file_wav.c components/file_player/file_wav.c
run_test mp3_vbr tests/test_mp3_vbr.c components/file_player/mp3_vbr.c
run_test wifi_provisioning tests/test_wifi_provisioning.c \
    components/jradio_wifi_provisioning/wifi_provisioning.c \
    components/settings/wifi_settings.c
run_test wifi_settings tests/test_wifi_settings.c components/settings/wifi_settings.c
run_test web_server -I"${cjson_include}" tests/test_web_server.c \
    components/web_server/web_server.c components/web_server/web_socket.c \
    components/web_server/web_view_model.c components/settings/device_text.c components/web_server/web_json.c \
    components/ui/ui_now_playing.c \
    components/web_server/web_settings.c components/settings/device_settings.c components/settings/settings_nvs.c components/settings/alarm_schedule.c components/settings/device_timezone.c \
    components/settings/settings_csv.c components/settings/wifi_settings.c \
    components/file_storage/file_browser.c components/file_storage/playlist_file.c \
    components/file_storage/cue_sheet.c \
    "${cjson_source}"
run_test web_json tests/test_web_json.c components/web_server/web_json.c
run_test web_protocol -I"${cjson_include}" tests/test_web_protocol.c \
    components/web_server/web_protocol.c "${cjson_source}"
run_test web_view_model tests/test_web_view_model.c \
    components/web_server/web_view_model.c components/settings/device_text.c
run_test web_settings_api -I"${cjson_include}" tests/test_web_settings_api.c \
    components/web_server/web_settings.c components/web_server/web_json.c \
    components/settings/device_settings.c components/settings/settings_nvs.c components/settings/alarm_schedule.c components/settings/device_timezone.c components/settings/settings_csv.c \
    "${cjson_source}"
run_test web_cover tests/test_web_cover.c components/web_server/web_cover.c
run_test web_icon_fetch tests/test_web_icon_fetch.c components/web_server/web_icon_fetch.c
run_test rtc_chip tests/test_rtc_chip.c components/board/rtc_chip.c
run_test ssm3582 tests/test_ssm3582.c components/board/ssm3582.c
run_test es8311 tests/test_es8311.c components/board/es8311.c
run_test es9038q2m tests/test_es9038q2m.c components/board/es9038q2m.c
run_test touch_chip tests/test_touch_chip.c components/board/touch_chip.c
# The weather: three services' answers into one report, and the request each
# one takes. Captured answers are the fixtures; the day/night split is the
# part worth reading, since one service has to have it worked out for it.
run_test weather_report -I"${cjson_include}" tests/test_weather_report.c \
    components/weather/weather_report.c "${cjson_source}"
run_test yandex_catalog tests/test_yandex_catalog.c \
    components/yandex_music/yandex_catalog_parse.c \
    components/yandex_music/yandex_json_reader.c
run_test yandex_tracks tests/test_yandex_tracks.c \
    components/yandex_music/yandex_tracks_parse.c \
    components/yandex_music/yandex_json_reader.c
run_test yandex_feedback tests/test_yandex_feedback.c \
    components/yandex_music/yandex_feedback.c
run_test yandex_session tests/test_yandex_session.c \
    components/yandex_music/yandex_session.c
run_test yandex_likes tests/test_yandex_likes.c \
    components/yandex_music/yandex_likes.c \
    components/yandex_music/yandex_json_reader.c
run_test yandex_link tests/test_yandex_link.c \
    components/yandex_music/yandex_link.c \
    components/yandex_music/yandex_md5.c \
    components/yandex_music/yandex_json_reader.c
run_test yandex_cover tests/test_yandex_cover.c \
    components/yandex_music/yandex_link.c \
    components/yandex_music/yandex_md5.c \
    components/yandex_music/yandex_json_reader.c
run_test yandex_auth_flow tests/test_yandex_auth_flow.c \
    components/yandex_music/yandex_auth_flow.c
run_test yandex_auth_json -I"${cjson_include}" tests/test_yandex_auth_json.c \
    components/yandex_music/yandex_auth_json.c \
    components/yandex_music/yandex_auth_flow.c "${cjson_source}"
run_test yandex_token_store tests/test_yandex_token_store.c \
    components/yandex_music/yandex_token_store.c

if ! command -v node >/dev/null 2>&1; then
    printf 'node is required for web player regression tests.\n' >&2
    exit 127
fi
node tests/test_web_player.js
# The dictionary against the markup: a key used and never defined shows
# itself on the page, and nothing else notices.
node tests/test_web_i18n.js
node tests/test_web_wheel.js
node tests/test_web_settings.js
node tests/test_web_playlist.js
node tests/test_web_station_search.js
node tests/test_web_files.js
node tests/test_web_hardware.js
node tests/test_web_flasher.js
python3 -B tests/test_ota_manifest.py
node tests/test_web_improv.js
node tests/test_web_update.js
node tests/test_web_remote.js
node tests/test_web_fm.js

printf 'All host tests passed.\n'
