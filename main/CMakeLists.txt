idf_component_register(
    SRCS "main.c"
    INCLUDE_DIRS "."
    REQUIRES audio_tags board bt_link diagnostics ethernet fm_tuner improv internet_radio ota jradio_wifi_provisioning file_player lvgl_pool player_control sd_storage settings ui usb_storage weather web_server yandex_music
)
