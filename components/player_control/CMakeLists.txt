idf_component_register(
    SRCS "player_control_logic.c" "player_control.c" "radio_cover.c" "radio_cover_fetch.c"
    INCLUDE_DIRS "include"
    REQUIRES audio audio_tags board bt_link dlna fm_tuner internet_radio settings jradio_wifi_provisioning esp_timer file_player file_storage sd_storage usb_storage yandex_music esp_http_client mbedtls song_id
)
