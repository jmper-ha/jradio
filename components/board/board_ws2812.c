#include "board_ws2812.h"
#include "board_options.h"
#include "driver/rmt_tx.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdint.h>
#include <math.h>
#define N WS2812_COUNT
static const char *TAG = "ws2812";
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static struct {
    bool wifi, playing, enabled;
    ws_mode_t mode;
    int64_t connected, scroll, scroll_started, volume;
    int scroll_direction;
    unsigned pct, brightness;
    float scroll_position;
    ws_ota_state_t ota;
} state = {.enabled = true, .brightness = WS2812_BRIGHTNESS};
static int64_t ms(void) { return esp_timer_get_time()/1000; }
void ws_configure(bool enabled, unsigned brightness_percent) {
    ws_set_brightness(brightness_percent);
    ws_set_enabled(enabled);
}
void ws_set_enabled(bool enabled) {
    portENTER_CRITICAL(&lock);
    state.enabled = enabled;
    portEXIT_CRITICAL(&lock);
}
void ws_set_brightness(unsigned brightness_percent) {
    if (brightness_percent < 1U) brightness_percent = 1U;
    if (brightness_percent > 100U) brightness_percent = 100U;
    portENTER_CRITICAL(&lock);
    state.brightness = brightness_percent;
    portEXIT_CRITICAL(&lock);
}
void ws_status(bool wifi, bool playing) {
    portENTER_CRITICAL(&lock);
    if (wifi && !state.wifi) state.connected=ms();
    state.wifi=wifi; state.playing=playing;
    portEXIT_CRITICAL(&lock);
}
void ws_mode(ws_mode_t mode) {
    portENTER_CRITICAL(&lock);
    if (state.mode != mode) { state.mode=mode; state.scroll=0; }
    portEXIT_CRITICAL(&lock);
}
void ws_scroll(int direction) {
    const int64_t now = ms();
    portENTER_CRITICAL(&lock);
    /* Carry the previous animation phase forward before changing direction.
     * Detents therefore accumulate instead of restarting the highlight at 0. */
    if (state.scroll > now) {
        state.scroll_position += (float)(now - state.scroll_started) / 105.0f *
                                 (float)state.scroll_direction;
    }
    state.scroll_position += direction < 0 ? -1.0f : 1.0f;
    state.scroll_started = now;
    state.scroll_direction = direction < 0 ? -1 : 1;
    state.scroll = now + 850;
    portEXIT_CRITICAL(&lock);
}
void ws_volume(unsigned pct) { portENTER_CRITICAL(&lock); state.pct=pct>100?100:pct; state.volume=ms()+1500; portEXIT_CRITICAL(&lock); }
void ws_ota_state(ws_ota_state_t ota) {
    portENTER_CRITICAL(&lock);
    state.ota = ota;
    portEXIT_CRITICAL(&lock);
}
static void hsv(float h, unsigned char *r, unsigned char *g, unsigned char *b) {
    h=h-floorf(h); float v=h*6; int k=(int)v; float f=v-k;
    unsigned char x=(unsigned char)(255*(1-f)), y=(unsigned char)(255*f);
    switch(k%6) {
    case 0:*r=255;*g=y;*b=0;break; case 1:*r=x;*g=255;*b=0;break;
    case 2:*r=0;*g=255;*b=y;break; case 3:*r=0;*g=x;*b=255;break;
    case 4:*r=y;*g=0;*b=255;break; default:*r=255;*g=0;*b=x;break;
    }
}
static void task(void *arg) {
    rmt_channel_handle_t ch=NULL; rmt_encoder_handle_t enc=NULL;
    rmt_tx_channel_config_t cfg={.gpio_num=WS2812_GPIO,.clk_src=RMT_CLK_SRC_DEFAULT,.resolution_hz=10000000,.mem_block_symbols=64,.trans_queue_depth=1};
    rmt_copy_encoder_config_t ec={0};
    if (rmt_new_tx_channel(&cfg,&ch)!=ESP_OK) goto fail;
    if (rmt_new_copy_encoder(&ec,&enc)!=ESP_OK) goto fail;
    if (rmt_enable(ch)!=ESP_OK) goto fail;
    rmt_symbol_word_t symbols[N*24+1];
    rmt_transmit_config_t tx={.loop_count=0};
    for (;;) {
        int64_t now=ms(); bool wifi,playing; ws_mode_t mode; ws_ota_state_t ota; int64_t connected,scroll,scroll_started,volume; int scroll_direction; float scroll_position; unsigned pct,brightness; bool enabled;
        portENTER_CRITICAL(&lock);
        wifi=state.wifi; playing=state.playing; mode=state.mode; ota=state.ota; connected=state.connected; scroll=state.scroll; scroll_started=state.scroll_started; scroll_direction=state.scroll_direction; scroll_position=state.scroll_position; volume=state.volume; pct=state.pct; brightness=state.brightness; enabled=state.enabled;
        portEXIT_CRITICAL(&lock);
        for (int i=0;i<N;i++) {
            unsigned char r=0,g=0,b=0;
            if (!enabled) { r=0; g=0; b=0; }
            else if (ota == WS_OTA_RECEIVING) { r=255; }
            else if (ota == WS_OTA_CONFIRM) { if ((now/250)%2==0) g=255; }
            else if (ota == WS_OTA_FAILED) { if ((now/250)%2==0) r=255; }
            else if (!wifi) { if ((now/400)%2==0) r=255; }
            else if (now-connected<1000) {g=220;b=190;}
            /* A recent volume change used to mask list navigation for up to
             * 1.5 s.  In the source/station chooser the yellow/green strip owns
             * the LEDs: encoder turns must show their white travelling pulse
             * immediately, even if the user opened the chooser just after
             * changing volume.  Volume indication is therefore only rendered
             * in the normal (WS_BASE) mode. */
            else if (volume>now && mode==WS_BASE) {
                /* Piecewise RGB interpolation between saturated colour stops.
                 * No cyan-to-red channel blend through white/grey. */
                if (pct > 0U) {
                    static const unsigned char stops[5][3] = {
                        {0,255,255},   /* cyan */
                        {0,255,0},     /* green */
                        {255,255,0},   /* yellow */
                        {255,96,0},    /* orange */
                        {255,0,0}      /* red */
                    };
                    unsigned segment;
                    unsigned position;
                    unsigned span;
                    if (pct <= 25U) { segment = 0U; position = pct - 1U; span = 24U; }
                    else if (pct <= 50U) { segment = 1U; position = pct - 25U; span = 25U; }
                    else if (pct <= 75U) { segment = 2U; position = pct - 50U; span = 25U; }
                    else { segment = 3U; position = pct - 75U; span = 25U; }
                    r = (unsigned char)((stops[segment][0] * (span-position) + stops[segment+1U][0] * position) / span);
                    g = (unsigned char)((stops[segment][1] * (span-position) + stops[segment+1U][1] * position) / span);
                    b = (unsigned char)((stops[segment][2] * (span-position) + stops[segment+1U][2] * position) / span);
                }
            }
            else if (mode!=WS_BASE) {
                /*
                 * A list step is a yellow (or green) strip with a distinct
                 * white highlight travelling across it.  The previous
                 * cosine mixed only a little blue into yellow, so on a short
                 * eight-pixel strip it looked uniformly yellow.  This pulse
                 * reaches full RGB white and has a soft edge on either side.
                 */
                float white = 0.0f;
                if (scroll > now) {
                    float position = fmodf(scroll_position + (float)(now - scroll_started) / 105.0f *
                                            (float)scroll_direction, (float)N);
                    if (position < 0.0f) position += (float)N;
                    float distance = fabsf((float)i - position);
                    if (distance > (float)N * 0.5f) distance = (float)N - distance;
                    white = 1.0f - distance / 1.55f;
                    if (white < 0.0f) white = 0.0f;
                    white = white * white * (3.0f - 2.0f * white);
                }
                if (mode == WS_YELLOW) {
                    r = 255;
                    g = (unsigned char)(190.0f + 65.0f * white);
                    b = (unsigned char)(255.0f * white);
                } else {
                    r = (unsigned char)(255.0f * white);
                    g = (unsigned char)(190.0f + 65.0f * white);
                    b = (unsigned char)(35.0f + 220.0f * white);
                }
            } else { hsv((float)(now% (playing?3000:12000))/(playing?3000:12000)+(playing?(float)i/N:0),&r,&g,&b); }
            unsigned char bytes[3] = {
                (unsigned char)(g * brightness / 100U),
                (unsigned char)(r * brightness / 100U),
                (unsigned char)(b * brightness / 100U)
            };
            for(int j=0;j<24;j++) { bool one=(bytes[j/8]>>(7-j%8))&1; symbols[i*24+j]=(rmt_symbol_word_t){.level0=1,.duration0=one?8:4,.level1=0,.duration1=one?5:9}; }
        }
        symbols[N*24]=(rmt_symbol_word_t){.level0=0,.duration0=500,.level1=0,.duration1=500};
        if (rmt_transmit(ch,enc,symbols,sizeof(symbols),&tx)==ESP_OK) (void)rmt_tx_wait_all_done(ch,100);
        vTaskDelay(pdMS_TO_TICKS(40));
    }
fail:
    ESP_LOGW(TAG,"WS2812 RMT initialization failed");
    if(enc) rmt_del_encoder(enc);
    if(ch) rmt_del_channel(ch);
    vTaskDelete(NULL);
}
void ws_init(void) { if (xTaskCreate(task,"ws2812",3072,NULL,2,NULL)!=pdPASS) ESP_LOGW(TAG,"no memory for LED task"); }
