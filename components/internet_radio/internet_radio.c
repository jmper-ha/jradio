#include "internet_radio.h"

#include <ctype.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/select.h>
#include <sys/time.h>
#include <unistd.h>

#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "esp_check.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "lwip/dns.h"
#include "lwip/tcpip.h"

#include "board.h"
#include "board_audio_format.h"
#include "hls_playlist.h"
#include "ts_demux.h"
#include "icy_metadata.h"
#include "pcm_diagnostics.h"
#include "radio_http_status.h"
#include "radio_overlap.h"
#include "radio_prebuffer.h"
#include "radio_decoder.h"
#include "radio_stream_format.h"
#include "song_id_capture.h"
#include "station_levels.h"
#include "station_resume.h"

/* sdkconfig.defaults turns it off, but defaults only fill in missing keys: a
 * source tree updated over an existing sdkconfig keeps it on, and with it the
 * "-0x7200" reconnect every minute or two on HTTPS stations (see the comment
 * there). A build error is the only notice such a builder is sure to read. */
#if CONFIG_MBEDTLS_DYNAMIC_BUFFER
#error "CONFIG_MBEDTLS_DYNAMIC_BUFFER garbles TLS records on the stream's non-blocking socket: delete sdkconfig, or turn it off in menuconfig (Component config > mbedTLS)"
#endif

#define RADIO_HTTP_BUFFER_SIZE 2048
/* esp_http_client builds the whole request line and its headers inside this
 * buffer, and its default is 512 bytes. A station URL never comes close, but a
 * signed Yandex track link is 1108 characters of one opaque path segment, and
 * the client answers a request that does not fit with "Out of buffer" - which
 * looks like a network failure and is not one. */
#define RADIO_HTTP_TX_BUFFER_SIZE 2048
/* Derived from what the catalogue may hold rather than typed: a buffer that
 * does not fit the file truncates it silently, and the count has already been
 * raised once. */
#define RADIO_CATALOG_BUFFER_SIZE STATION_CATALOG_TEXT_MAX_LEN
#define RADIO_HTTP_MAX_REDIRECTS 5U
#define RADIO_HTTP_CONNECT_RETRIES 3U
/* Reopenings of one track in a row that brought nothing before the next
 * drop. Not a limit on drops: a track is picked up however often its
 * connection dies, as long as each pickup plays on - Yandex's tracks are not
 * broken, its servers are. This only stops a track whose every reopening
 * fails at once from holding the chain silent for ever. */
#define RADIO_TRACK_DEAD_RESUMES 3U
/* A track whose server has sent nothing for this long while the loop was
 * asking is reopened, without waiting for the connection to die. Measured
 * 2026-10-13: Yandex's strm-m9 nodes went quiet and reset the connection only
 * ten seconds later, by when the backlog had long run out. Well inside the
 * track's cushion (RADIO_PREBUFFER_TRACK_TARGET, 8 s of 192 kbps). */
#define RADIO_TRACK_STALL_MS 3000U
/* The same for a live station, whose server sends in real time and so is
 * never long silent while the stream is healthy. Shorter, because its
 * backlog is: 32 KB is 2 s of a 128 kbps station, and reconnecting takes
 * about one. */
#define RADIO_LIVE_STALL_MS 1500U
/* A live station's quiet is waited on until this much backlog is left: a
 * background reconnect took 0.4-0.5 s on the bench. */
#define RADIO_LIVE_STALL_RESERVE_MS 1000U
// An Ogg page's flags byte, the last one needed to tell what the page is.
#define RADIO_OGG_FLAGS_END 5U
/* A read that was meant to take only what had arrived and took this long has
 * held the decode task past what the I2S DMA (93 ms) can cover. */
#define RADIO_READ_SLOW_US 50000U
/* The reopening task: the API calls and a TLS handshake, on a PSRAM stack. */
#define RADIO_REOPEN_STACK 12288
/* A live stream that stops delivering has already silenced the DAC well
 * before this fires: even at 128 kbps the input buffer only holds about a
 * second of audio. Waiting 30 s to notice, as this used to, turned a server
 * stall into 30 s of dead air; reconnecting promptly costs a fraction of it. */
#define RADIO_HTTP_IDLE_TIMEOUT_MS 3000U
/* What one esp_http_client_read() may spend waiting on the socket once the
 * body is being read.
 *
 * The 10 s connect timeout is the wrong number here, because it does not bound
 * the wait - it bounds the whole call. esp_http_client_read() keeps going back
 * to the socket until it has filled the length asked for, so a stream that
 * pauses mid-buffer holds the decode loop for the full ten seconds: no reading,
 * no decoding, and the DAC drains. Measured on a station whose server stalls,
 * every gap cost exactly ten seconds and the stream never recovered.
 *
 * Short here means the call returns with whatever it has, which is what the
 * caller wants anyway. The waiting is done by the loop above, which has its own
 * idle budget and knows what it is waiting for.
 *
 * Zero, not a hundred: this is the only thing that bounds how long one pass
 * stays away from the I2S driver, and the DMA holds 93 ms. A hundred did not
 * bound it to a hundred either - the top-up burst checks its budget between
 * reads, so a read that outlasts the budget cannot be caught, and select()
 * promising one segment while the request asks for a chunk means the client
 * waits for a segment the server has not sent yet. Measured on a 1.2 Mbps FLAC
 * station: passes went 100-300 ms without feeding the DAC and it ticked 13
 * times in 100 s; at zero the longest pass was 75 ms and it ticked once. A
 * station whose backlog never reaches the read target - which is every station
 * paced at its own bitrate - reads on every single pass, so this is not a rare
 * path.
 *
 * The urgent path does not lose its wait: radio_http_read_blocking() retries
 * around this call and keeps its own 3 s idle budget. */
#define RADIO_HTTP_STREAM_TIMEOUT_MS 0
/* How long the starved path may wait on the socket between reads. It bounds
 * nothing important - the idle timeout above is what decides a stream is dead -
 * so it only has to be short enough to keep the loop answering a stop request. */
#define RADIO_HTTP_READ_WAIT_MS 20U
#define RADIO_HTTP_RECONNECT_DELAY_MS 500U
/* The client's wait on any one step of an open - the connect, the handshake,
 * the headers. A station that answers at all does so well inside a second;
 * 10 s was what a stop or a station change had to sit through when it landed
 * on a try at a host that never answers, and a lost station is now tried
 * for as long as it takes. */
#define RADIO_HTTP_TIMEOUT_MS 5000
/* An open that took this long before failing waited on a host that never
 * answered; it is not tried again. Half the client's timeout, so a slow
 * server that does answer within it still gets its retries. */
#define RADIO_HTTP_CONNECT_GIVE_UP_MS (RADIO_HTTP_TIMEOUT_MS / 2)
/* Backlog held ahead of the decoder. 16 KB was about a second at 128 kbps but
 * only 90 ms of a 1441 kbps FLAC stream - less cushion than the I2S DMA
 * itself - so high-bitrate streams glitched on any network jitter. 64 KB was
 * still only 0.3 s of the fastest station in use (a 24-bit 48 kHz FLAC at
 * 229 KB/s), which is not enough to ride out one slow round trip. This lives
 * in PSRAM, where a quarter of a megabyte costs nothing. */
#define RADIO_DIRECT_INPUT_SIZE 262144U
/* Wall-clock cap on one top-up burst. The bound has to be time, not a chunk
 * count: a stream we are behind on always has more bytes waiting, so the
 * question is only how long the loop may stay away from the decoder. Well
 * under the ~93 ms of I2S DMA, or the burst starves the DAC it is protecting -
 * which is exactly what an uncapped version did. */
#define RADIO_DIRECT_TOPUP_BUDGET_MS 20U
#define RADIO_DIRECT_NETWORK_CHUNK 2048U
/* How long one write may wait on the I2S driver for room.
 *
 * Not a slice length, which is what this used to claim: i2s_channel_write()'s
 * timeout bounds one DMA buffer acquisition, not the whole call, and a buffer
 * frees every ~11 ms - so twenty never trips while the DAC is draining, a
 * 4096-sample FLAC block still goes out in a single ~85 ms write, and the
 * socket is still read once per block. The health line says so outright:
 * `writes=117 short=0` for 117 blocks in ten seconds.
 *
 * Bounding the write in bytes instead, so the loop really did cycle four times
 * per block, was measured on 2026-09-01 and is worse: 85% of realtime with
 * ~100 underruns per 10 s, against 99-100% and 0-5 the way it stands. The
 * extra socket reads cost the loop more than reading earlier wins it. What the
 * ticking actually came from was the read timeout above.
 *
 * So what this bounds is the wait when the DMA cannot free a buffer at all -
 * a channel being restarted for a new sample rate, or the audio mutex held
 * elsewhere - and the remainder is then carried to the next pass. */
#define RADIO_DIRECT_OUTPUT_WAIT_MS 20U
#define RADIO_DIRECT_PCM_SIZE 16384U
#define RADIO_DIRECT_STOP_TIMEOUT_MS 12000U
#define RADIO_STARVATION_REPORT_MS 10000U
/* Seconds of sound between updates of the bitrate on screen. The first comes
 * after as many: until then the decoder's one-frame figure stands. */
#define RADIO_BITRATE_AVERAGE_S 10U
/* How long the decoder may consume input without producing a single sample
 * before the stream is treated as unplayable rather than slow.
 *
 * It has to be a timeout rather than an error count because a decoder does not
 * have to report an error to make no progress: micro_mp3 answers a corrupt
 * frame with MP3_DECODE_ERROR, which maps to "need more data" so that one bad
 * frame is skipped instead of killing the station - and a stream that turns
 * permanently unparseable then produces that answer forever. Measured on a
 * station that does it: every pass consumed one 208-byte frame and returned
 * need-more-data for as long as it was left running, with the input buffer
 * full, the player still reporting "playing", and nothing in the log.
 *
 * Four hundred milliseconds, once the decoder is in its stride. Measured
 * across eleven stations and about fifteen minutes of MP3, AAC and FLAC: while
 * playing, the longest it ever went without producing while holding input was
 * 41 ms, and nearly every ten-second window reported none at all. Two seconds
 * was therefore mostly silence spent waiting for permission to act - one such
 * stall printed `the DMA ran dry (174 buffers)`, which is 2.0 s of a dead DAC
 * where 0.4 s would have done. The I2S DMA covers the first ~93 ms of it. */
#define RADIO_DIRECT_DECODE_STALL_MS 400U
/* And what applies while the decoder is still looking for its first frame -
 * before it has produced anything, and again after a reset has sent it back to
 * looking. That search legitimately took up to 430 ms in the same measurement,
 * so the short limit cannot cover it: applied there it would fire on every
 * station change and turn an ordinary start into a needless reconnect. Two
 * seconds is what used to be in force everywhere, kept for the one case it
 * suits. */
#define RADIO_DIRECT_DECODE_SYNC_STALL_MS 2000U
/* Room for one HLS playlist. Relax FM's is 653 bytes; the ceiling is a master
 * playlist listing many variants, which is still text and still small. */
#define RADIO_HLS_TEXT_SIZE 8192U
#define RADIO_HLS_URL_MAX 320U
/* How long playback may go without a new segment before the stream counts as
 * dead. Has to be several segments: HLS delivers in ~6 s lumps, so the 3 s
 * that catches a stalled socket would fire between every one of them. */
#define RADIO_HLS_STALL_TIMEOUT_MS 25000U
/* Fallback when a playlist omits EXT-X-TARGETDURATION. */
#define RADIO_HLS_DEFAULT_TARGET_MS 6000U
#define RADIO_HLS_TIMEOUT_MS 10000
/* Cap on one read-ahead attempt into an open segment. Short enough that a
 * genuinely empty buffer costs the decode loop almost nothing. */
#define RADIO_HLS_TOPUP_TIMEOUT_MS 15

static const char *TAG = "internet_radio";

/* Live state of an HLS session: which playlist, how far through it, and the
 * bytes of the current segment still to be skipped. */
typedef struct {
    bool active;
    char media_url[RADIO_HLS_URL_MAX];
    uint64_t next_sequence;
    uint32_t target_duration_ms;
    /* Earliest tick at which the playlist may be fetched again. RFC 8216 bars
     * hammering a live playlist; without this a dry queue would re-fetch in a
     * tight loop for the whole gap before the next segment is published. */
    TickType_t refresh_allowed;
    TickType_t last_segment;
    hls_playlist_t *playlist;
    char *text;
    /* A response body is open on a segment. Not the same as "the connection is
     * open": the connection is held across segments on purpose. */
    bool segment_open;
    /* A request is on the wire whose response has not been collected yet. The
     * gap between the two is where the decoder keeps working. */
    bool request_sent;
    bool request_is_playlist;
    /* First bytes of a segment, read early to look for an ID3 tag and held
     * here when there was none - they are audio and must not be dropped. */
    uint8_t lead[16];
    size_t lead_length;
    size_t lead_offset;
    /* Set for segments in an MPEG transport stream rather than bare ADTS.
     * Allocated only then, and in PSRAM: s_radio lives in internal SRAM. */
    struct radio_hls_ts *ts;
    /* The first segment's opening bytes, read at the start of the session to
     * see what the segments are, and handed out before anything else is
     * read. PSRAM, and only until they have gone. */
    uint8_t *held;
    size_t held_length;
    size_t held_offset;
} radio_hls_t;

/* The transport stream's packets as they came off the network, and the audio
 * taken out of them waiting for the decoder - two chunks, because the decoder
 * may ask for fewer bytes than one packet yields. */
struct radio_hls_ts {
    ts_demux_t demux;
    bool warned_codec;
    uint8_t raw[RADIO_DIRECT_NETWORK_CHUNK];
    size_t raw_length;
    size_t raw_offset;
    uint8_t audio[RADIO_DIRECT_NETWORK_CHUNK];
    size_t audio_length;
    size_t audio_offset;
};

/* A track of a chain reopened by radio_reopen_task() while the decode task
 * plays out what it has buffered. Reopening means two API calls and a TLS
 * handshake - 1.7 s measured - and done on the decode task that was 1.7 s of
 * silence with eight seconds of the track sitting in the buffer. */
typedef enum {
    RADIO_REOPEN_RUNNING = 0,
    RADIO_REOPEN_READY,
    RADIO_REOPEN_FAILED,
} radio_reopen_state_t;

typedef struct {
    /* A track's link, signed afresh - or NULL for a live station, which is
     * opened again at `url`, on its live edge, a few times over. */
    internet_radio_track_reopen_fn resolve;
    bool live;
    char url[STATION_CATALOG_URL_MAX_LEN + 1];
    const atomic_bool *stop;
    // A live station's tries end on a pause as on a stop.
    const atomic_bool *paused;
    // The byte the new body starts from, and whether the server agreed to it.
    size_t offset;
    bool range_granted;
    // The new answer's ICY interval: a station's counts from its own start.
    size_t icy_interval;
    esp_http_client_handle_t client;
    atomic_int state;
    char location[RADIO_HLS_URL_MAX];
    /* A track's last address to try before a fresh link, and the address the
     * reopened body came from - the next pickup's first try. */
    char direct[RADIO_HLS_URL_MAX];
    char final[RADIO_HLS_URL_MAX];
    bool reused;
} radio_reopen_t;

typedef struct {
    esp_http_client_handle_t http;
    radio_hls_t hls;
    icy_metadata_t icy;
    internet_radio_status_t status;
    /* The picture the station names for the song playing (StreamUrl), kept
     * beside the status rather than in it: the status is copied onto the
     * stack of everything that polls it. Under the same lock. */
    char cover_url[ICY_METADATA_URL_MAX_LEN];
    size_t icy_interval;
    size_t pcm_bytes;
    size_t pcm_blocks;
    bool output_logged;
    bool output_started;
    bool initialized;
    radio_stream_format_t stream_format;
    /* In PSRAM, not in this struct: the array is 35 KB, and this struct is a
     * static. Internal DRAM is the scarce resource here - a TLS handshake
     * needs it and cannot borrow from PSRAM - so the one big table that is
     * only ever read from tasks goes where there is room. Allocated once at
     * init and never reallocated, which is what lets readers take no lock;
     * see the note in internet_radio_replace_playlist(). */
    station_catalog_t *catalog;
    radio_decoder_t *decoder;
    TaskHandle_t direct_task;
    SemaphoreHandle_t direct_done;
    SemaphoreHandle_t direct_io_mutex;
    /* Set while the source hands out one finite track at a time. The end of a
     * body is then the end of a track, not a dropped connection. */
    bool track_chain;
    internet_radio_track_source_fn track_source;
    internet_radio_track_reopen_fn track_reopen;
    /* Bytes of the current track's body already taken off the socket, and the
     * offset the next open should ask for with a Range header (0 for the whole
     * body, which is every open but the one that resumes a paused track).
     *
     * Raw body bytes, counted before the ICY layer strips anything, because
     * that is the coordinate a Range is in. */
    size_t track_offset;
    size_t range_offset;
    /* The current track's whole length in bytes, from the answer that opened
     * it - 0 when the server did not say. A jump scales its target by it.
     * Under s_status_lock, with the jump waiting below. */
    size_t track_total_bytes;
    /* A jump asked for and not yet made: to `seek_seconds` of a track
     * `seek_total_seconds` long. Taken by the decode task between passes,
     * as a skip is. */
    bool seek_pending;
    uint32_t seek_seconds;
    uint32_t seek_total_seconds;
    // Whether the last open answered 206 rather than 200 - that is, whether
    // the Range was honoured and what is buffered is still the continuation.
    bool range_granted;
    /* The Location of the last 3xx answer, taken off the headers as they
     * pass: the client keeps its own copy but will not follow it from an
     * https:// origin to an http:// one. */
    char redirect_location[RADIO_HLS_URL_MAX];
    atomic_bool skip_requested;
    atomic_bool direct_stop_requested;
    atomic_bool direct_paused;
    /* Written by the decode task on every pass and read by whoever asks for
     * status. Atomic rather than inside the status critical section: the loop
     * runs thousands of times a second and this is one byte of display. */
    atomic_uint input_fill_percent;
    uint32_t output_sample_rate;
    /* What has gone out of this track, for the position a chain shows. Apart
     * from pcm_bytes, which a chain carries over every track for the health
     * report. 64 bits and under s_status_lock: hi-res wraps 32 in about an hour. */
    uint64_t track_pcm_bytes;
    /* The reopening under way, NULL when there is none. The decode task starts
     * it, takes or drops what it produced, and frees it - and does not end, or
     * open anything else of the chain, while one runs: the rotor's link
     * buffer is in use until it is done. */
    radio_reopen_t *reopen;
    /* The address the stream was started at, for reconnecting a station in
     * the background - which then also works for one being tried from the
     * station search, which has no row in the playlist to look it up by. In
     * PSRAM, allocated at init: STATION_CATALOG_URL_MAX_LEN + 1 bytes. */
    char *stream_url;
    /* Where the current track's body is served from, after the redirects, for
     * picking it up again without a fresh link; RADIO_HLS_URL_MAX bytes in
     * PSRAM, empty when not known. */
    char *track_direct_url;
    /* The longest a read that was meant not to wait took, and how many took
     * RADIO_READ_SLOW_US or more, since the last health line. Such a read is
     * time the decode task spends away from the DAC whatever the backlog. */
    uint32_t read_max_us;
    unsigned int read_slow;
} internet_radio_context_t;

static internet_radio_context_t s_radio;
static portMUX_TYPE s_status_lock = portMUX_INITIALIZER_UNLOCKED;

static bool radio_direct_reconnect(internet_radio_context_t *radio);
static bool radio_show_reconnecting(internet_radio_context_t *radio);
static bool radio_direct_advance(internet_radio_context_t *radio);
static bool radio_direct_resume_track(internet_radio_context_t *radio);
static bool radio_direct_seek(internet_radio_context_t *radio, uint32_t seconds,
                              uint32_t total_seconds);
static bool radio_stream_is_open(const internet_radio_context_t *radio);
/* Defined below, past the HLS layer they dispatch to. */
static esp_err_t radio_stream_open(internet_radio_context_t *radio, const char *url);
static void radio_stream_close(internet_radio_context_t *radio);
// Defined beside the HTTP connect they are built on.
static bool radio_reopen_start(internet_radio_context_t *radio);
static void radio_reopen_drop(internet_radio_context_t *radio);
static void radio_http_stop_blocking(esp_http_client_handle_t client);
static int radio_http_wait_readable(internet_radio_context_t *radio, uint32_t budget_ms);
static int radio_stream_read_blocking(internet_radio_context_t *radio, uint8_t *buffer,
                                      int length);
static int radio_stream_read_ready(internet_radio_context_t *radio, uint8_t *buffer, int length,
                                   uint32_t budget_ms);

static const station_catalog_entry_t s_europa_plus_station = {
    .name = "Европа плюс",
    .url = "http://online-1.gkvr.ru:8000/europa_krd_128.aac",
    .flag = 0,
};

static esp_err_t radio_sync_output(internet_radio_context_t *radio)
{
    internet_radio_status_t status;
    internet_radio_get_status(&status);
    return board_audio_set_enabled(internet_radio_state_output_enabled(status.state));
}

static bool radio_status_apply(internet_radio_context_t *radio, internet_radio_event_t event)
{
    bool applied;
    taskENTER_CRITICAL(&s_status_lock);
    applied = internet_radio_state_apply(&radio->status.state, event);
    taskEXIT_CRITICAL(&s_status_lock);
    return applied;
}

static void radio_dns_clear(void *arg)
{
    (void)arg;
    dns_clear_cache();
}

/* A server that will not answer is asked for by name again next time. lwIP
 * keeps four answers for as long as their TTL says, and a station behind
 * several addresses whose one in the cache has gone dark was tried there
 * over and over: a user's radio failed every connect for ten minutes on a
 * bad day, and a reset - which empties the cache - had it playing at once.
 * Run on lwIP's own thread, which owns the table. */
static void radio_dns_forget(void)
{
    if (tcpip_callback(radio_dns_clear, NULL) != ERR_OK) {
        ESP_LOGW(TAG, "could not clear the DNS cache");
    }
}

static void radio_http_close(internet_radio_context_t *radio)
{
    if (radio->http == NULL) {
        return;
    }
    esp_http_client_close(radio->http);
    esp_http_client_cleanup(radio->http);
    radio->http = NULL;
}

static int radio_http_read_blocking(internet_radio_context_t *radio, uint8_t *buffer, int length)
{
    const TickType_t idle_started = xTaskGetTickCount();
    for (;;) {
        if (atomic_load_explicit(&radio->direct_stop_requested, memory_order_acquire)) {
            return -1;
        }
        const int received = esp_http_client_read(radio->http, (char *)buffer, length);
        const internet_radio_read_action_t action =
            internet_radio_read_classify(received, -ESP_ERR_HTTP_EAGAIN);
        if (action == INTERNET_RADIO_READ_DATA) {
            return received;
        }
        if (action == INTERNET_RADIO_READ_CLOSED) {
            ESP_LOGW(TAG, "HTTP stream closed by server");
            return 0;
        }
        if (action == INTERNET_RADIO_READ_ERROR) {
            ESP_LOGE(TAG, "HTTP stream read failed: result=%d", received);
            return received;
        }
        if ((uint32_t)((xTaskGetTickCount() - idle_started) * portTICK_PERIOD_MS) >=
            RADIO_HTTP_IDLE_TIMEOUT_MS) {
            ESP_LOGW(TAG, "HTTP stream idle for %u ms", RADIO_HTTP_IDLE_TIMEOUT_MS);
            return -1;
        }
        /* Wait on the socket, not on the clock. A fixed sleep here is a rate
         * limit: the read above takes whatever has arrived and returns at once,
         * so a tick of sleep between reads caps this path at one read per tick
         * however fast the link is. At 2048 bytes per read that is about
         * 100 KB/s - under what a 1.4 Mbps FLAC station needs - and a station
         * with no backlog left lives on this path, which is exactly when it can
         * least afford it. Measured: 49-65% of realtime with the sleep, on a
         * link the same station was being served at 166 KB/s. */
        (void)radio_http_wait_readable(radio, RADIO_HTTP_READ_WAIT_MS);
    }
}

/* Reads what the socket holds now, waiting at most `budget_ms` for the first
 * byte and never blocking once data is flowing.
 *
 * The polling matters. esp_http_client_read() loops until it has filled the
 * length asked for (`while (need_read > 0 && is_data_remain)`), blocking on
 * the transport for up to client->timeout_ms - ten seconds here. An earlier
 * version of this function passed the full free space and called itself
 * non-blocking; it was not, which is why the backlog never grew and the loop
 * spent its time waiting on the socket instead of decoding.
 *
 * So: poll first, then read only as much as is already buffered. That caps
 * each call at one socket's worth of data and keeps the decoder running. */
/* Waits for the socket to have something, up to `budget_ms`. Returns >0 when
 * it does, 0 on the budget running out, <0 on a broken socket.
 *
 * select() on the transport's own socket rather than a private
 * esp_http_client call: get_socket is the only readiness hook the public API
 * offers. Over TLS this is a lower bound - esp-tls may already hold a decrypted
 * record with the socket quiet - so every caller reads before it waits, and
 * this only decides how to spend the time when a read came back empty. A
 * missing socket is reported as readable, which just sends the caller to a read
 * that will report the real error. */
static int radio_http_wait_readable(internet_radio_context_t *radio, uint32_t budget_ms)
{
    const int fd = esp_http_client_get_socket(radio->http);
    if (fd < 0) return 1;
    fd_set readable;
    FD_ZERO(&readable);
    FD_SET(fd, &readable);
    struct timeval timeout = {
        .tv_sec = (time_t)(budget_ms / 1000U),
        .tv_usec = (suseconds_t)((budget_ms % 1000U) * 1000U),
    };
    return select(fd + 1, &readable, NULL, NULL, &timeout);
}

/* One read of what has arrived; 0 for nothing yet, -1 for the end or an
 * error. The client polls the transport first, and over TLS that poll counts
 * the decrypted bytes esp-tls already holds - which the socket alone does
 * not show. */
static int radio_http_read_once(internet_radio_context_t *radio, uint8_t *buffer, int length)
{
    const int64_t started_us = esp_timer_get_time();
    const int received = esp_http_client_read(radio->http, (char *)buffer, length);
    const uint32_t took_us = (uint32_t)(esp_timer_get_time() - started_us);
    if (took_us > radio->read_max_us) radio->read_max_us = took_us;
    if (took_us >= RADIO_READ_SLOW_US) ++radio->read_slow;
    switch (internet_radio_read_classify(received, -ESP_ERR_HTTP_EAGAIN)) {
    case INTERNET_RADIO_READ_DATA:
        return received;
    case INTERNET_RADIO_READ_RETRY:
        return 0;
    default:
        return -1;
    }
}

static int radio_http_read_ready(internet_radio_context_t *radio, uint8_t *buffer,
                                 int length, uint32_t budget_ms)
{
    if (length <= 0) return 0;
    /* One MSS at a time, to keep each read short. */
    if (length > RADIO_DIRECT_NETWORK_CHUNK) length = RADIO_DIRECT_NETWORK_CHUNK;
    /* Read first, wait second. This used to ask the socket before reading,
     * and over TLS a quiet socket is not an empty stream: mbedTLS decrypts a
     * whole record of up to 16 KB and hands it out a chunk at a time, so the
     * rest of a record sat unread until the next segment arrived. At the end
     * of a Yandex track no segment ever does - the last 12.7 KB of a file
     * stayed in esp-tls, the track was taken for stalled and reopened, twice,
     * and the next one began seconds late. The socket is non-blocking (see
     * radio_http_stop_blocking), so a read with nothing to give returns at
     * once. */
    const int received = radio_http_read_once(radio, buffer, length);
    if (received != 0 || budget_ms == 0U) return received;
    const int ready = radio_http_wait_readable(radio, budget_ms);
    if (ready < 0) return -1;
    if (ready == 0) return 0;
    return radio_http_read_once(radio, buffer, length);
}

static bool radio_delay_interruptible(internet_radio_context_t *radio, uint32_t delay_ms)
{
    const TickType_t deadline = xTaskGetTickCount() + pdMS_TO_TICKS(delay_ms);
    while ((int32_t)(deadline - xTaskGetTickCount()) > 0) {
        if (atomic_load_explicit(&radio->direct_stop_requested, memory_order_acquire)) {
            return false;
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    return true;
}

static void radio_set_title_with_cover(internet_radio_context_t *radio, const char *title,
                                       const char *cover_url)
{
    taskENTER_CRITICAL(&s_status_lock);
    snprintf(radio->status.title, sizeof(radio->status.title), "%s", title);
    snprintf(radio->cover_url, sizeof(radio->cover_url), "%s", cover_url);
    taskEXIT_CRITICAL(&s_status_lock);
    ESP_LOGI(TAG, "title: %s", title);
}

// A chain's track: no StreamUrl, so no picture of the station's naming.
static void radio_set_title(void *context, const char *title)
{
    radio_set_title_with_cover(context, title, "");
}

// The station's own block: the title and whatever StreamUrl came with it.
static void radio_icy_title(void *context, const char *title)
{
    internet_radio_context_t *radio = context;
    radio_set_title_with_cover(radio, title, radio->icy.stream_url);
}

/* Hands as much of `data` to the output as the DMA will take within
 * RADIO_DIRECT_OUTPUT_WAIT_MS, and reports how much went. A short write is not
 * a failure - the caller keeps the remainder and comes back for it on its next
 * pass - but it is not the common case either: in ordinary playback the whole
 * block goes in one call.
 *
 * `block_start` is true only for the first slice of a decoded block, so the
 * block counter still counts blocks. */
static esp_err_t radio_pcm_output(internet_radio_context_t *radio, const uint8_t *data,
                                  size_t data_size, bool block_start, size_t *written_out)
{
    const uint16_t peak = pcm_s16le_peak(data, (size_t)data_size);
    size_t written = 0;
    esp_err_t result;
    if (internet_radio_output_start_once(&radio->output_started)) {
        /* The silent pre-roll that opens the channel takes the whole slice or
         * none of it, so there is nothing to bound here. */
        result = board_audio_start(data, (size_t)data_size, &written);
    } else {
        result = board_audio_write(data, (size_t)data_size, &written,
                                   RADIO_DIRECT_OUTPUT_WAIT_MS);
        /* The DMA had no room this pass. Everything still to go is held by the
         * caller, so this is a wait, not a loss. */
        if (result == ESP_ERR_TIMEOUT) result = ESP_OK;
    }
    *written_out = written;
    // What went out is what is heard; a recognition listens to that.
    song_id_feed((const int16_t *)data, written / 4U, radio->output_sample_rate);
    radio->pcm_bytes += written;
    taskENTER_CRITICAL(&s_status_lock);
    radio->track_pcm_bytes += written;
    taskEXIT_CRITICAL(&s_status_lock);
    if (block_start) radio->pcm_blocks++;
    if (block_start && radio->pcm_blocks <= 4U) {
        ESP_LOGI(TAG, "PCM progress: block=%u bytes=%u written=%u total=%u peak=%u",
                 (unsigned int)radio->pcm_blocks, (unsigned int)data_size,
                 (unsigned int)written, (unsigned int)radio->pcm_bytes, peak);
    }
    if (!radio->output_logged && written > 0U) {
        // Sampled here rather than at connect time: the I2S DMA buffers are
        // only allocated once output is enabled, so this is the first point
        // that reflects the DMA heap the TLS record decryption will see.
        ESP_LOGI(TAG, "PCM output started: block=%u total=%u peak=%u "
                      "dma_free=%u dma_largest_block=%u",
                 (unsigned int)data_size, (unsigned int)radio->pcm_bytes, peak,
                 (unsigned int)heap_caps_get_free_size(MALLOC_CAP_DMA),
                 (unsigned int)heap_caps_get_largest_free_block(MALLOC_CAP_DMA));
        radio->output_logged = true;
        if (radio_status_apply(radio, INTERNET_RADIO_EVENT_PLAYER_RUNNING)) {
            (void)radio_sync_output(radio);
        }
    }
    if (result != ESP_OK) {
        ESP_LOGE(TAG, "PCM output failed: err=%s written=%u of %u",
                 esp_err_to_name(result), (unsigned int)written, (unsigned int)data_size);
        return ESP_FAIL;
    }
    return ESP_OK;
}

static esp_err_t radio_direct_update_info(internet_radio_context_t *radio,
                                          const radio_decoder_info_t *info)
{
    if (info == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    const uint32_t sample_rate = info->sample_rate;
    bool sample_rate_changed = false;
    bool restart_output = false;
    xSemaphoreTake(radio->direct_io_mutex, portMAX_DELAY);
    taskENTER_CRITICAL(&s_status_lock);
    if (info->bitrate_kbps > 0U && radio->status.bitrate_kbps == 0U) {
        radio->status.bitrate_kbps = (uint16_t)info->bitrate_kbps;
    }
    if (sample_rate > 0U && sample_rate != radio->output_sample_rate) {
        restart_output = internet_radio_output_needs_restart(
            radio->output_sample_rate, sample_rate, radio->output_started);
        radio->output_sample_rate = sample_rate;
        sample_rate_changed = true;
    }
    if (sample_rate > 0U) {
        radio->status.sample_rate_hz = sample_rate;
    }
    taskEXIT_CRITICAL(&s_status_lock);
    esp_err_t result = ESP_OK;
    if (restart_output) {
        ESP_LOGI(TAG, "audio format changed; restarting I2S with silent pre-roll");
        result = board_audio_set_enabled(false);
        if (result == ESP_OK) {
            radio->output_started = false;
        }
    }
    if (sample_rate_changed) {
        if (result == ESP_OK) {
            result = board_audio_set_sample_rate(sample_rate);
        }
    }
    xSemaphoreGive(radio->direct_io_mutex);
    return result;
}

/* Reports what the decoder is producing, on the first block and on every
 * change afterwards. `logged` holds the last line's contents, so calling this
 * per block costs a comparison.
 *
 * Driven from the PCM itself rather than from a header event because the
 * simple decoder can reach its first samples without ever reporting a header,
 * and an AAC stream then played with nothing about its format in the log. The
 * channel count is the value worth having: it is what distinguishes a source
 * that decodes to mono, which the output stage cannot take as it stands. */
static void radio_log_decoder_info(radio_stream_format_t format,
                                   const radio_decoder_info_t *info,
                                   radio_decoder_info_t *logged)
{
    /* An unpopulated info block is not a format change, just a decoder that
     * had nothing to say on this pass. */
    if (info->sample_rate == 0U) return;
    if (info->sample_rate == logged->sample_rate && info->channels == logged->channels &&
        info->bits_per_sample == logged->bits_per_sample) {
        return;
    }
    *logged = *info;
    ESP_LOGI(TAG, "direct decoder ready: codec=%s rate=%u channels=%u bits=%u",
             radio_stream_format_codec_name(format), (unsigned int)info->sample_rate,
             (unsigned int)info->channels, (unsigned int)info->bits_per_sample);
}

static void radio_direct_task(void *arg)
{
    internet_radio_context_t *radio = arg;
    uint8_t *compressed = heap_caps_malloc(RADIO_DIRECT_INPUT_SIZE,
                                           MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (compressed == NULL) {
        compressed = heap_caps_malloc(RADIO_DIRECT_INPUT_SIZE,
                                      MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }
    uint8_t *network = heap_caps_malloc(RADIO_DIRECT_NETWORK_CHUNK,
                                        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (network == NULL) {
        network = heap_caps_malloc(RADIO_DIRECT_NETWORK_CHUNK,
                                   MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }
    uint8_t *audio = heap_caps_malloc(RADIO_DIRECT_NETWORK_CHUNK,
                                      MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (audio == NULL) {
        audio = heap_caps_malloc(RADIO_DIRECT_NETWORK_CHUNK,
                                 MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }
    uint8_t *pcm = heap_caps_malloc(RADIO_DIRECT_PCM_SIZE,
                                    MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (pcm == NULL) {
        pcm = heap_caps_malloc(RADIO_DIRECT_PCM_SIZE,
                               MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }
    /* Where the output buffer starts rather than where it stays. A FLAC
     * station chooses its own block size, and a frame is delivered whole or
     * not at all, so a buffer one sample short of a frame rejects every frame
     * the station sends. The header says how much is needed. */
    size_t pcm_capacity = pcm != NULL ? RADIO_DIRECT_PCM_SIZE : 0U;
    size_t available = 0U;
    size_t compressed_offset = 0U;
    unsigned int decode_error_retries = 0U;
    bool fatal = false;
    radio_prebuffer_config_t prebuffer;
    radio_prebuffer_config_init(&prebuffer, RADIO_DIRECT_INPUT_SIZE,
                                RADIO_DIRECT_NETWORK_CHUNK);
    // The station's target, which a track of a chain grows from.
    const size_t station_target = prebuffer.target;
    if (compressed == NULL || network == NULL || audio == NULL || pcm == NULL || radio->decoder == NULL) {
        ESP_LOGE(TAG, "direct decoder buffer allocation failed");
        fatal = true;
    }
    // Starvation accounting: an audible dropout leaves no other trace, so
    // track how often the decoder was left with an empty input buffer and how
    // low the backlog ran, and pair it with the I2S underrun counter.
    unsigned int starvations = 0U;
    size_t min_available = RADIO_DIRECT_INPUT_SIZE;
    unsigned int last_underruns = board_audio_underrun_count();
    size_t last_pcm_bytes = 0U;
    bool report_armed = false;
    // What the decoder says it is producing. Logged on the first block and on
    // every change rather than only from a header event: the simple decoder
    // reaches its first PCM without ever reporting a header, so an AAC stream
    // used to play with its rate and channel count never printed at all - and
    // the channel count is what tells a mono source apart from a stereo one.
    radio_decoder_info_t logged_info = {0};
    internet_radio_rate_guard_t rate_guard = {0};
    /* When the decoder last produced anything, for RADIO_DIRECT_DECODE_STALL_MS.
     * `decode_stalls` is reported so a station that keeps doing this is visible
     * in the health line instead of only as silence. */
    TickType_t last_pcm_tick = xTaskGetTickCount();
    unsigned int decode_stalls = 0U;
    bool decoder_reset_tried = false;
    /* The displayed backlog and the window it is averaged over. Kept here
     * rather than published raw: see RADIO_PREBUFFER_SMOOTH_MS for what the
     * raw figure looks like on a screen. */
    uint8_t fill_shown = 0U;
    size_t fill_sum = 0U;
    unsigned int fill_samples = 0U;
    TickType_t fill_window = xTaskGetTickCount();
    /* Whether the decoder has found its way into this stream, which is what
     * picks the stall limit. Cleared wherever `last_pcm_tick` is re-armed -
     * every one of those is a point where the search for a frame starts over. */
    bool decoder_synced = false;
    /* Set on a chain source when the body ran out; cleared once the next track
     * is open. Nothing is read from the network while it is set. */
    bool track_ended = false;
    /* Pickups of the current track in a row that brought nothing; see
     * RADIO_TRACK_DEAD_RESUMES. */
    unsigned int track_drop_resumes = 0U;
    // Where the last pickup started, to tell one that played on from one that
    // brought nothing.
    size_t track_resumed_at = SIZE_MAX;
    /* When the current track began, for its read target, and when the
     * socket last gave something the loop was asking for, for a track whose
     * server has stopped sending without closing - see RADIO_TRACK_STALL_MS. */
    TickType_t track_started_tick = xTaskGetTickCount();
    TickType_t last_rx_tick = xTaskGetTickCount();
    // The wait for a second of backlog before a live station's sound starts.
    bool start_holding = false;
    TickType_t start_hold_tick = 0;
    // When a live station's sound last started, for the target below.
    TickType_t sound_started_tick = xTaskGetTickCount();
    /* A station's background reconnect ran out of backlog and the screen was
     * told; the new stream then starts the decoder and the output afresh. */
    bool reconnect_shown = false;
    /* The old stream's last bytes, looked for in a station's reconnected one
     * so that its opening burst is not heard twice. On the stack: the task
     * has some 13 KB of it to spare, and internal SRAM has no 512 B to give. */
    radio_overlap_t overlap;
    radio_overlap_init(&overlap);
    // What the decoder was fed and what came out, for the bitrate on screen.
    uint64_t rate_bytes = 0U;
    uint64_t rate_frames = 0U;
    uint64_t rate_shown_frames = 0U;
    uint32_t rate_hz = 0U;
    /* The decoder can do nothing more with the backlog it has: what is left
     * is a few bytes short of anything. Ogg holds back the last
     * RADIO_OGG_FLAGS_END bytes as a possible page start, so after a dropped
     * connection the backlog never reached zero, the reconnected stream that
     * waited for zero was never taken, and the loop spun without reading or
     * sleeping until the task watchdog fired every 5 s (bench, 2026-11-19,
     * Fallout.FM Vorbis). */
    bool backlog_spent = false;
    /* A decoded block that has not fully reached the I2S DMA yet. The decoder
     * writes into the same buffer, so nothing new is decoded while this is
     * set. A pass normally places the whole block - see
     * RADIO_DIRECT_OUTPUT_WAIT_MS - so what this really carries is the
     * remainder of a write that came back short, which would otherwise be the
     * lost tail of a block. */
    size_t pcm_pending = 0U;
    size_t pcm_delivered = 0U;
    /* Ogg carries FLAC, Vorbis or Opus behind the one Content-Type, so the
     * codec name is read from the first page of the body rather than the
     * headers. Once per stream: the answer cannot change mid-stream, and the
     * bytes it needs are only there before the first decode call. */
    bool ogg_codec_named = false;
    // A stream has started on this decoder, so the next one has to reset it.
    bool ogg_stream_begun = false;
    // The buffer's front is a stream's first page and has been dealt with.
    bool ogg_start_handled = false;
    // How far into the backlog no stream's first page was found.
    size_t ogg_clean = 0U;
    TickType_t next_report = xTaskGetTickCount() + pdMS_TO_TICKS(RADIO_STARVATION_REPORT_MS);

    while (!fatal &&
           !atomic_load_explicit(&radio->direct_stop_requested, memory_order_acquire)) {
        if (atomic_load_explicit(&radio->direct_paused, memory_order_acquire)) {
            /* Nothing reads the socket while paused, so the server drops us
             * anyway - it just does it on its own schedule, and the reconnect
             * then lands minutes later in the middle of the music. Letting go
             * here makes the moment ours, and hands the TLS session's internal
             * SRAM back for as long as the pause lasts.
             *
             * Not while a chain is playing out a finished track: its body is
             * already consumed and the next act is to open the following one,
             * so there is nothing here to reopen. */
            if (radio_stream_is_open(radio) && !track_ended) {
                radio_stream_close(radio);
                if (!radio->track_chain) {
                    /* A live stream has no position to hold. What is buffered
                     * is a few seconds of a broadcast that has since moved on,
                     * and playing it out on resume is how a pause turned into
                     * a delay. */
                    radio_decoder_reset(radio->decoder);
                    available = 0U;
                    compressed_offset = 0U;
                    /* The half-delivered block belongs to the same discarded
                     * stretch as the backlog. */
                    pcm_pending = 0U;
                    pcm_delivered = 0U;
                }
            }
            vTaskDelay(pdMS_TO_TICKS(20));
            /* A pause decodes nothing by design, so it must not age into a
             * stall the moment playback resumes. */
            last_pcm_tick = xTaskGetTickCount();
            decoder_synced = false;
            continue;
        }

        /* A track reopened in the background: taken as the stream when it is
         * still wanted, dropped otherwise - a skip or the end of the track
         * came first. Until then the loop plays from the backlog. */
        if (radio->reopen != NULL && radio->reopen->live) {
            radio_reopen_t *job = radio->reopen;
            const int state = atomic_load_explicit(&job->state, memory_order_acquire);
            /* MP3 and ADTS AAC find their next frame on their own, so the new
             * stream goes on the end of the old one's backlog. Anything with
             * headers of its own - FLAC, Ogg - cannot be spliced onto the
             * middle of another stream: it waits for the backlog to play out
             * and starts the decoder over. */
            const bool splices = radio->stream_format == RADIO_STREAM_FORMAT_MP3 ||
                                 radio->stream_format == RADIO_STREAM_FORMAT_AAC;
            if (state == RADIO_REOPEN_READY && (splices || available == 0U || backlog_spent)) {
                radio->http = job->client;
                job->client = NULL;
                radio->range_granted = false;
                esp_http_client_set_timeout_ms(radio->http, RADIO_HTTP_STREAM_TIMEOUT_MS);
                radio_http_stop_blocking(radio->http);
                radio->icy_interval = job->icy_interval;
                icy_metadata_init(&radio->icy, radio->icy_interval, radio_icy_title, radio);
                if (!splices || reconnect_shown) {
                    radio_decoder_reset(radio->decoder);
                    available = 0U;
                    compressed_offset = 0U;
                    pcm_pending = 0U;
                    pcm_delivered = 0U;
                    decoder_synced = false;
                    last_pcm_tick = xTaskGetTickCount();
                }
                radio_overlap_begin(&overlap, compressed + compressed_offset, available);
                ESP_LOGI(TAG, "station reconnected in the background with %u buffered",
                         (unsigned int)available);
                heap_caps_free(job);
                radio->reopen = NULL;
                reconnect_shown = false;
                backlog_spent = false;
                decode_error_retries = 0U;
                last_rx_tick = xTaskGetTickCount();
            } else if (state == RADIO_REOPEN_FAILED) {
                /* It gives up only on a stop or a pause. A stop ends this loop
                 * below; after a pause the station is reconnected in line,
                 * on the same schedule, saying so on screen. */
                radio_reopen_drop(radio);
                reconnect_shown = false;
                if (!radio_direct_reconnect(radio)) {
                    fatal = !atomic_load_explicit(&radio->direct_stop_requested,
                                                  memory_order_acquire);
                    break;
                }
                available = 0U;
                compressed_offset = 0U;
                pcm_pending = 0U;
                pcm_delivered = 0U;
                decode_error_retries = 0U;
                last_rx_tick = xTaskGetTickCount();
                /* The decoder starts its count from the reconnect, not from the
                 * last sound before it: a station back after twenty seconds of
                 * tries was otherwise "stalled" 21 ms in, and dropped again. */
                last_pcm_tick = xTaskGetTickCount();
                decoder_synced = false;
                continue;
            } else if (available == 0U || backlog_spent) {
                // The backlog is spent and the station is still not back.
                if (!reconnect_shown) reconnect_shown = radio_show_reconnecting(radio);
                vTaskDelay(pdMS_TO_TICKS(10));
                continue;
            }
        } else if (radio->reopen != NULL) {
            radio_reopen_t *job = radio->reopen;
            const int state = atomic_load_explicit(&job->state, memory_order_acquire);
            if (state == RADIO_REOPEN_READY && !track_ended &&
                !atomic_load_explicit(&radio->skip_requested, memory_order_acquire)) {
                radio->http = job->client;
                job->client = NULL;
                radio->range_granted = job->range_granted;
                esp_http_client_set_timeout_ms(radio->http, RADIO_HTTP_STREAM_TIMEOUT_MS);
                radio_http_stop_blocking(radio->http);
                icy_metadata_init(&radio->icy, radio->icy_interval, radio_icy_title, radio);
                if (radio->range_granted) {
                    radio->track_offset = job->offset;
                } else {
                    // Sent from the start: what is held is not its continuation.
                    radio->track_offset = 0U;
                    radio_decoder_reset(radio->decoder);
                    available = 0U;
                    compressed_offset = 0U;
                    pcm_pending = 0U;
                    pcm_delivered = 0U;
                }
                if (radio->track_direct_url != NULL) {
                    memcpy(radio->track_direct_url, job->final, RADIO_HLS_URL_MAX);
                }
                ESP_LOGI(TAG, "picked the track up at %u bytes %s(HTTP %d, %lld more) with %u buffered%s",
                         (unsigned int)job->offset,
                         job->reused ? "from the same address " : "",
                         esp_http_client_get_status_code(radio->http),
                         (long long)esp_http_client_get_content_length(radio->http),
                         (unsigned int)available,
                         radio->range_granted ? "" : " - the server started it over");
                heap_caps_free(job);
                radio->reopen = NULL;
                last_rx_tick = xTaskGetTickCount();
            } else if (state != RADIO_REOPEN_RUNNING) {
                // No longer wanted, or failed: a failure is tried again like a
                // pickup that brought nothing, and only after those does the
                // backlog play out and the chain move on.
                const bool retry = state == RADIO_REOPEN_FAILED && !track_ended &&
                                   !atomic_load_explicit(&radio->skip_requested,
                                                         memory_order_acquire);
                radio_reopen_drop(radio);
                if (retry) {
                    if (track_drop_resumes < RADIO_TRACK_DEAD_RESUMES) {
                        ++track_drop_resumes;
                        ESP_LOGW(TAG, "trying the track again at %u bytes (%u)",
                                 (unsigned int)radio->track_offset, track_drop_resumes);
                        // At once: a wait here would be the decoder's, and the
                        // backlog is still playing.
                        if (radio_reopen_start(radio)) continue;
                    }
                    ESP_LOGW(TAG, "the track would not reopen; moving to the next one");
                    track_ended = true;
                }
            } else if (available == 0U || backlog_spent) {
                // Nothing left to play while it runs.
                vTaskDelay(pdMS_TO_TICKS(10));
                continue;
            }
        }

        /* Resumed, with the pause having closed the stream. A station comes
         * back on the live edge, a track where it left off - which is the
         * whole difference between the two, and the only place it is spelled
         * out. A pending skip is left to the branch below: reopening a track
         * the listener has already asked to leave would cost an API call to
         * throw the answer away. */
        if (!radio_stream_is_open(radio) && !track_ended && radio->reopen == NULL &&
            !atomic_load_explicit(&radio->skip_requested, memory_order_acquire)) {
            const bool reopened = radio->track_chain ? radio_direct_resume_track(radio)
                                                     : radio_direct_reconnect(radio);
            if (!reopened) {
                fatal = !atomic_load_explicit(&radio->direct_stop_requested,
                                              memory_order_acquire);
                break;
            }
            if (!radio->track_chain || !radio->range_granted) {
                // Either a station, whose backlog the pause already dropped,
                // or a server that ignored the Range and is sending the track
                // from its start: what is held is no longer its continuation.
                radio_decoder_reset(radio->decoder);
                available = 0U;
                compressed_offset = 0U;
                pcm_pending = 0U;
                pcm_delivered = 0U;
            }
            decode_error_retries = 0U;
            decoder_reset_tried = false;
            last_pcm_tick = xTaskGetTickCount();
            decoder_synced = false;
            continue;
        }

        if (!radio->output_started) {
            // Output is down (starting up, or torn down by a reconnect, which
            // also zeroes radio->pcm_bytes). Re-arm from scratch so the next
            // window measures a whole interval of real playback instead of
            // straddling the outage and underflowing the byte delta.
            report_armed = false;
        } else if (!report_armed) {
            report_armed = true;
            last_pcm_bytes = radio->pcm_bytes;
            last_underruns = board_audio_underrun_count();
            starvations = 0U;
            min_available = RADIO_DIRECT_INPUT_SIZE;
            next_report = xTaskGetTickCount() + pdMS_TO_TICKS(RADIO_STARVATION_REPORT_MS);
        } else if ((int32_t)(xTaskGetTickCount() - next_report) >= 0) {
            const unsigned int underruns = board_audio_underrun_count();
            // PCM throughput as a percentage of real time tells starvation
            // apart from a decoder that simply cannot keep up: at 44.1 kHz
            // stereo 16-bit, real time is 176400 B/s.
            const size_t pcm_delta = radio->pcm_bytes - last_pcm_bytes;
            const uint32_t expected =
                (radio->output_sample_rate > 0U ? radio->output_sample_rate : 44100U) *
                (uint32_t)AUDIO_CHANNEL_COUNT *
                (uint32_t)(AUDIO_BITS_PER_SAMPLE / 8U) *
                (RADIO_STARVATION_REPORT_MS / 1000U);
            // min_backlog in milliseconds is the number that matters: the same
            // byte count is a second of a 128 kbps stream and 90 ms of FLAC,
            // and what protects the DAC is time, not bytes.
            uint16_t bitrate;
            taskENTER_CRITICAL(&s_status_lock);
            bitrate = radio->status.bitrate_kbps;
            taskEXIT_CRITICAL(&s_status_lock);
            ESP_LOGI(TAG,
                     "stream health: i2s_underruns=%u starvations=%u decode_stalls=%u "
                     "min_backlog=%u/%u (%ums) target=%u (%ums) pcm=%u%% of realtime "
                     "read_max=%ums slow_reads=%u",
                     underruns - last_underruns, starvations, decode_stalls,
                     (unsigned int)min_available, (unsigned int)RADIO_DIRECT_INPUT_SIZE,
                     (unsigned int)radio_prebuffer_millis(min_available, bitrate),
                     (unsigned int)prebuffer.target,
                     (unsigned int)radio_prebuffer_millis(prebuffer.target, bitrate),
                     expected > 0U ? (unsigned int)((pcm_delta * 100U) / expected) : 0U,
                     (unsigned int)(radio->read_max_us / 1000U), radio->read_slow);
            radio->read_max_us = 0U;
            radio->read_slow = 0U;
            last_pcm_bytes = radio->pcm_bytes;
            last_underruns = underruns;
            starvations = 0U;
            decode_stalls = 0U;
            min_available = RADIO_DIRECT_INPUT_SIZE;
            next_report = xTaskGetTickCount() + pdMS_TO_TICKS(RADIO_STARVATION_REPORT_MS);
        }

        if (radio->track_chain && !track_ended) {
            taskENTER_CRITICAL(&s_status_lock);
            const bool seek = radio->seek_pending;
            const uint32_t seek_seconds = radio->seek_seconds;
            const uint32_t seek_total = radio->seek_total_seconds;
            radio->seek_pending = false;
            taskEXIT_CRITICAL(&s_status_lock);
            if (seek) {
                /* What is held is the old place in the track, and the decoder
                 * is mid-frame in it: both go, whether the reopen worked or
                 * not. MP3 and ADTS find their next frame on their own -
                 * internet_radio_track_seekable() lets nothing else here. */
                if (!radio_direct_seek(radio, seek_seconds, seek_total)) {
                    ESP_LOGW(TAG, "the track did not reopen at the jump; moving on");
                    track_ended = true;
                }
                radio_decoder_reset(radio->decoder);
                available = 0U;
                compressed_offset = 0U;
                pcm_pending = 0U;
                pcm_delivered = 0U;
                backlog_spent = false;
                decode_error_retries = 0U;
                decoder_reset_tried = false;
                decoder_synced = false;
                last_pcm_tick = xTaskGetTickCount();
                last_rx_tick = xTaskGetTickCount();
                continue;
            }
        }
        if (radio->track_chain &&
            atomic_exchange_explicit(&radio->skip_requested, false, memory_order_acq_rel)) {
            /* A skip has to be immediate, and the backlog is a second of the
             * track being skipped - so unlike the end of a track, this throws
             * it away rather than playing it out. */
            available = 0U;
            compressed_offset = 0U;
            pcm_pending = 0U;
            pcm_delivered = 0U;
            track_ended = true;
        }
        /* Spent counts as empty: the Ogg path below leaves for the next pass
         * when only its held-back bytes remain, and a pass that started by
         * decoding them again never reached the read below. */
        bool need_input = available == 0U || backlog_spent;
        /* A live station's sound waits for a second of backlog, briefly
         * (radio_prebuffer_start_bytes): until then the decoder is treated as
         * starved, so the loop waits on the socket for more rather than
         * decoding the first frames into a DMA nothing stands behind. Not for a
         * chain's track - its server is always ahead - nor HLS, whose segments
         * come whole. */
        if (!radio->output_started && !radio->track_chain && !radio->hls.active &&
            radio_stream_is_open(radio)) {
            if (!start_holding) {
                start_holding = true;
                start_hold_tick = xTaskGetTickCount();
            }
            uint16_t bitrate = 0U;
            taskENTER_CRITICAL(&s_status_lock);
            bitrate = radio->status.bitrate_kbps;
            taskEXIT_CRITICAL(&s_status_lock);
            const bool short_of_start =
                available < radio_prebuffer_start_bytes(bitrate, prebuffer.target);
            const bool hold_left = (uint32_t)((xTaskGetTickCount() - start_hold_tick) *
                                              portTICK_PERIOD_MS) < RADIO_PREBUFFER_START_HOLD_MS;
            if (short_of_start && hold_left) {
                need_input = true;
                // Waiting by choice is not the decoder stalling.
                last_pcm_tick = xTaskGetTickCount();
            }
        } else if (radio->output_started && start_holding) {
            start_holding = false;
            sound_started_tick = xTaskGetTickCount();
        }
        /* The current track's body has ended. Its bytes are still in the
         * backlog, so the next link is not opened until the decoder has
         * finished them: opening earlier would hand the tail of one track to a
         * decoder that has just been reset for the next one, which sounds like
         * a burst of noise and loses the end of the track. */
        if (track_ended && need_input) {
            // Not while a reopening still holds the source's link buffer.
            radio_reopen_drop(radio);
            if (!radio_direct_advance(radio)) {
                fatal = !atomic_load_explicit(&radio->direct_stop_requested,
                                              memory_order_acquire);
                break;
            }
            track_ended = false;
            // Each track of a chain is its own file, at its own bitrate.
            rate_bytes = 0U;
            rate_frames = 0U;
            rate_shown_frames = 0U;
            track_drop_resumes = 0U;
            track_resumed_at = SIZE_MAX;
            track_started_tick = xTaskGetTickCount();
            last_rx_tick = track_started_tick;
            compressed_offset = 0U;
            decode_error_retries = 0U;
            decoder_reset_tried = false;
            last_pcm_tick = xTaskGetTickCount();
            decoder_synced = false;
            continue;
        }
        if (available < min_available) {
            min_available = available;
        }
        /* Against the target the loop actually chases, not the buffer it lives
         * in: reading stops at the target, so a station in perfect health
         * could never show more than the 13% that is 32 KB of 256 KB.
         *
         * Averaged over a window and then eased towards, because this loop
         * runs far faster than anything watching it: the UI redraws every
         * 10 ms and would show every frame the decoder takes out of the
         * buffer. What is published is the same measurement, at a rate a
         * person can read. */
        fill_sum += radio_prebuffer_percent(available, prebuffer.target);
        ++fill_samples;
        if ((uint32_t)((xTaskGetTickCount() - fill_window) * portTICK_PERIOD_MS) >=
            RADIO_PREBUFFER_SMOOTH_MS) {
            const uint8_t window_average = (uint8_t)((fill_sum + fill_samples / 2U) /
                                                     fill_samples);
            fill_shown = radio_prebuffer_smooth(fill_shown, window_average);
            atomic_store_explicit(&radio->input_fill_percent, fill_shown,
                                  memory_order_relaxed);
            fill_sum = 0U;
            fill_samples = 0U;
            fill_window = xTaskGetTickCount();
        }
        if (need_input && radio->output_started) {
            ++starvations;
        }
        if (pcm_pending > 0U) {
            xSemaphoreTake(radio->direct_io_mutex, portMAX_DELAY);
            const bool output_allowed =
                !atomic_load_explicit(&radio->direct_stop_requested, memory_order_acquire) &&
                !atomic_load_explicit(&radio->direct_paused, memory_order_acquire);
            size_t placed = 0U;
            const esp_err_t output_result =
                output_allowed ? radio_pcm_output(radio, pcm + pcm_delivered, pcm_pending,
                                                  pcm_delivered == 0U, &placed)
                               : ESP_OK;
            xSemaphoreGive(radio->direct_io_mutex);
            if (output_result != ESP_OK) {
                fatal = true;
                break;
            }
            if (!output_allowed) {
                /* Stopped or paused mid-block: the rest of it belongs to a
                 * playback that is over. */
                pcm_pending = 0U;
            } else {
                pcm_delivered += placed;
                pcm_pending -= placed;
            }
            if (pcm_pending == 0U) pcm_delivered = 0U;
        }

        if (!need_input && pcm_pending == 0U) {
            const bool ogg = radio_stream_format_is_ogg(radio->stream_format);
            /* Held to the end of the song in hand, the next one only reaching the
             * decoder after a reset. Given the join as it comes it read the
             * song's last page and then swallowed every byte that followed
             * without a sound or a complaint: no error, no stall, since nothing
             * was left buffered to call one, and silence until somebody pressed
             * pause and play.
             *
             * Only what has not been looked through yet: a live backlog runs to
             * 128 KB in PSRAM and this is asked before every block. The last few
             * bytes wait, since they may be the first of a page that opens one. */
            size_t decode_length = available;
            bool ogg_song_tail = false;
            if (ogg) {
                const uint8_t *const input = compressed + compressed_offset;
                const bool at_start =
                    available > RADIO_OGG_FLAGS_END &&
                    radio_stream_format_next_ogg_start(input, RADIO_OGG_FLAGS_END + 1U) == 0U;
                if (at_start && !ogg_start_handled) {
                    if (ogg_stream_begun) {
                        radio_decoder_reset(radio->decoder);
                        last_pcm_tick = xTaskGetTickCount();
                        decoder_synced = false;
                    }
                    ogg_stream_begun = true;
                    /* Every song, not once: a reconnect asks Content-Type again,
                     * which names FLAC for any Ogg, and the label stayed wrong. */
                    ogg_codec_named = false;
                }
                ogg_start_handled = at_start;
                if (ogg_clean > available) ogg_clean = 0U;
                const size_t from = ogg_clean > 0U ? ogg_clean : (at_start ? 1U : 0U);
                const size_t found =
                    from + radio_stream_format_next_ogg_start(input + from, available - from);
                ogg_song_tail = found < available;
                ogg_clean = ogg_song_tail                    ? found
                            : available > RADIO_OGG_FLAGS_END ? available - RADIO_OGG_FLAGS_END
                                                              : 0U;
                decode_length = ogg_clean;
                if (decode_length == 0U) {
                    need_input = true;
                    backlog_spent = true;
                    continue;
                }
            }
            if (!ogg_codec_named && ogg) {
                ogg_codec_named = true;
                const radio_stream_format_t carried = radio_stream_format_from_ogg_page(
                    compressed + compressed_offset, available, radio->stream_format);
                if (carried != radio->stream_format) {
                    radio->stream_format = carried;
                    taskENTER_CRITICAL(&s_status_lock);
                    snprintf(radio->status.codec, sizeof(radio->status.codec), "%s",
                             radio_stream_format_codec_name(carried));
                    taskEXIT_CRITICAL(&s_status_lock);
                    ESP_LOGI(TAG, "Ogg stream carries %s",
                             radio_stream_format_codec_name(carried));
                }
            }
            size_t consumed = 0U;
            size_t pcm_bytes = 0U;
            radio_decoder_info_t info = {0};
            const radio_decoder_result_t result = radio_decoder_decode(
                radio->decoder, compressed + compressed_offset, decode_length, pcm,
                pcm_capacity, &consumed, &pcm_bytes, &info);
            if (consumed > available) {
                fatal = true;
                break;
            }
            rate_bytes += consumed;
            ogg_clean = ogg_clean > consumed ? ogg_clean - consumed : 0U;
            if (consumed > 0U) {
                available -= consumed;
                // Just advance the read cursor instead of shifting the
                // remaining backlog down on every decode call (a single MP3
                // frame consumes ~100-400 bytes out of a 16 KB buffer); the
                // buffer is only compacted lazily, when a network refill
                // would otherwise run out of trailing room.
                compressed_offset += consumed;
            }
            if (result == RADIO_DECODER_HEADER_READY) {
                decode_error_retries = 0U;
                if (info.pcm_frame_bytes > pcm_capacity) {
                    uint8_t *grown = heap_caps_malloc(info.pcm_frame_bytes,
                                                      MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
                    if (grown == NULL) {
                        grown = heap_caps_malloc(info.pcm_frame_bytes,
                                                 MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
                    }
                    if (grown == NULL) {
                        ESP_LOGE(TAG, "no memory for a %u byte frame",
                                 (unsigned int)info.pcm_frame_bytes);
                        fatal = true;
                        break;
                    }
                    ESP_LOGI(TAG, "output buffer grown from %u to %u bytes for this stream",
                             (unsigned int)pcm_capacity, (unsigned int)info.pcm_frame_bytes);
                    heap_caps_free(pcm);
                    pcm = grown;
                    pcm_capacity = info.pcm_frame_bytes;
                }
                /* A header alone does not change the rate: the block that
                 * follows it would count as its second (see the guard). */
                const bool other_rate = radio->output_sample_rate != 0U &&
                                        info.sample_rate != 0U &&
                                        info.sample_rate != radio->output_sample_rate;
                if (!other_rate && radio_direct_update_info(radio, &info) != ESP_OK) {
                    ESP_LOGE(TAG, "failed to configure audio output for %u Hz",
                             (unsigned int)info.sample_rate);
                    fatal = true;
                    break;
                }
                if (!other_rate) radio_log_decoder_info(radio->stream_format, &info, &logged_info);
            } else if (result == RADIO_DECODER_PCM_READY &&
                       !internet_radio_rate_settled(&rate_guard, radio->output_sample_rate,
                                                    info.sample_rate)) {
                decode_error_retries = 0U;
                ESP_LOGW(TAG, "a block at %u Hz under %u Hz output; dropped until a second one",
                         (unsigned int)info.sample_rate, (unsigned int)radio->output_sample_rate);
                pcm_bytes = 0U;
            } else if (result == RADIO_DECODER_PCM_READY) {
                decode_error_retries = 0U;
                if (radio_direct_update_info(radio, &info) != ESP_OK) {
                    ESP_LOGE(TAG, "failed to configure audio output for %u Hz",
                             (unsigned int)info.sample_rate);
                    fatal = true;
                    break;
                }
                radio_log_decoder_info(radio->stream_format, &info, &logged_info);
                if (info.sample_rate != rate_hz) {
                    rate_hz = info.sample_rate;
                    rate_bytes = consumed;
                    rate_frames = 0U;
                    rate_shown_frames = 0U;
                }
                rate_frames += pcm_bytes / (AUDIO_CHANNEL_COUNT * (AUDIO_BITS_PER_SAMPLE / 8U));
                if (rate_frames - rate_shown_frames >= (uint64_t)rate_hz * RADIO_BITRATE_AVERAGE_S) {
                    rate_shown_frames = rate_frames;
                    const uint32_t kbps =
                        internet_radio_average_kbps(rate_bytes, rate_frames, rate_hz);
                    if (kbps > 0U && kbps <= UINT16_MAX) {
                        taskENTER_CRITICAL(&s_status_lock);
                        radio->status.bitrate_kbps = (uint16_t)kbps;
                        taskEXIT_CRITICAL(&s_status_lock);
                    }
                }
                /* Queued rather than written here so that one place owns the
                 * write: the delivery step at the top of the loop, which can
                 * resume a block that went out short instead of dropping its
                 * tail, and which stops mid-block on a pause or a stop. */
                pcm_pending = pcm_bytes;
                pcm_delivered = 0U;
                need_input = false;
                backlog_spent = false;
            } else if (result == RADIO_DECODER_NEED_MORE_DATA && ogg_song_tail && consumed == 0U) {
                /* Whatever is left of the song will never be enough for it now,
                 * and more from the network would not reach it. */
                available -= decode_length;
                compressed_offset += decode_length;
                ogg_clean = 0U;
            } else if (result == RADIO_DECODER_NEED_MORE_DATA) {
                /* Only when it could make no use of the backlog at all. A
                 * decoder that consumed bytes and produced nothing is
                 * resyncing through data it already has, and sending it back
                 * to the network for every byte of that is what made a station
                 * opening mid-frame take twenty seconds - see
                 * internet_radio_decoder_starved(). */
                need_input = internet_radio_decoder_starved(consumed, available);
                backlog_spent = need_input;
            } else {
                if (radio->stream_format == RADIO_STREAM_FORMAT_MP3 && consumed == 0U &&
                    pcm_bytes == 0U && decode_error_retries < 100U) {
                    ++decode_error_retries;
                    vTaskDelay(pdMS_TO_TICKS(20));
                    continue;
                }
                ESP_LOGE(TAG, "direct decoder error: codec=%s result=%d available=%u consumed=%u pcm=%u",
                         radio_stream_format_codec_name(radio->stream_format), (int)result,
                         (unsigned int)available, (unsigned int)consumed,
                         (unsigned int)pcm_bytes);
                fatal = true;
                break;
            }

            const uint32_t stall_limit_ms = internet_radio_decode_stall_limit(
                decoder_synced, RADIO_DIRECT_DECODE_STALL_MS, RADIO_DIRECT_DECODE_SYNC_STALL_MS);
            if (pcm_bytes > 0U) {
                last_pcm_tick = xTaskGetTickCount();
                decoder_reset_tried = false;
                decoder_synced = true;
            } else if (internet_radio_decode_stalled(
                           (uint32_t)((xTaskGetTickCount() - last_pcm_tick) * portTICK_PERIOD_MS),
                           available, stall_limit_ms)) {
                ++decode_stalls;
                /* Only a decoder that was producing gets the cheap fix first.
                 *
                 * Try the decoder before the network, because the decoder is
                 * what this usually is. An MP3 frame can carry part of its main
                 * data in earlier frames, so once a frame is skipped the ones
                 * referring back to it fail too, and skipping those keeps the
                 * reservoir broken - the failure feeds itself and never ends.
                 * Clearing the decoder's state is enough to break that, and
                 * costs a fraction of what reopening the stream costs.
                 *
                 * None of which applies before the first block: a decoder that
                 * has produced nothing has no state to clear, the reset leaves
                 * the backlog untouched, and it goes back to the same bytes and
                 * fails on them again. Measured across four runs on a station
                 * that opens badly: the reset before the first block was
                 * followed by a reconnect 22 times out of 24, while after the
                 * first block it fixed the stall every time. Skipping it there
                 * takes ~2 s off every failed attempt at such a station. */
                if (decoder_synced) {
                    ESP_LOGW(TAG,
                             "decoder produced nothing for %ums with %u bytes buffered; "
                             "resetting the decoder",
                             (unsigned int)stall_limit_ms, (unsigned int)available);
                    decoder_reset_tried = true;
                    radio_decoder_reset(radio->decoder);
                    last_pcm_tick = xTaskGetTickCount();
                    decoder_synced = false;
                    continue;
                }
                // The decoder cannot make anything of this stream - either it
                // was given a clean start and still produces nothing, or it
                // never found a first frame at all. Either way the fault is in
                // what it is being fed, and reconnecting is what is left.
                if (decoder_reset_tried) {
                    ESP_LOGW(TAG, "decoder still silent after a reset; reconnecting");
                } else {
                    ESP_LOGW(TAG,
                             "decoder found no first frame in %ums with %u bytes buffered; "
                             "reconnecting",
                             (unsigned int)stall_limit_ms, (unsigned int)available);
                }
                if (!radio_direct_reconnect(radio)) {
                    fatal = !atomic_load_explicit(&radio->direct_stop_requested,
                                                  memory_order_acquire);
                    break;
                }
                available = 0U;
                compressed_offset = 0U;
                pcm_pending = 0U;
                pcm_delivered = 0U;
                decode_error_retries = 0U;
                decoder_reset_tried = false;
                last_pcm_tick = xTaskGetTickCount();
                decoder_synced = false;
                continue;
            }
        }

        // Read whenever the backlog is below target, not only once the decoder
        // has drained it to empty. Refilling from empty is what kept
        // min_backlog at a few bytes on a link delivering well above real
        // time, leaving the 93 ms of I2S DMA as the only real cushion.
        if (radio->track_chain && !radio->hls.active) {
            prebuffer.target = radio_prebuffer_track_target(
                &(radio_prebuffer_config_t){.capacity = prebuffer.capacity,
                                            .target = station_target},
                (uint32_t)((xTaskGetTickCount() - track_started_tick) * portTICK_PERIOD_MS));
        } else if (!radio->hls.active) {
            const bool lossless = radio->stream_format == RADIO_STREAM_FORMAT_FLAC ||
                                  radio->stream_format == RADIO_STREAM_FORMAT_OGG_FLAC;
            /* The station's own target until the sound has played for the
             * first few seconds, as a chain's track does: chasing 128 KB from
             * the start, a 256-320 kbps HTTPS station had its burst decrypted
             * - in software, on this task - between the first decoded blocks,
             * and the DMA ran dry 3 to 6 times in the first second. */
            const uint32_t played_ms =
                radio->output_started && !start_holding
                    ? (uint32_t)((xTaskGetTickCount() - sound_started_tick) * portTICK_PERIOD_MS)
                    : 0U;
            prebuffer.target = radio_prebuffer_live_target_after(
                &(radio_prebuffer_config_t){.capacity = prebuffer.capacity,
                                            .target = station_target},
                lossless, played_ms);
        } else {
            prebuffer.target = station_target;
        }
        const radio_prebuffer_plan_t plan =
            radio_prebuffer_plan(&prebuffer, available, need_input);
        // Time spent not asking is not time the server kept anything back.
        if (!plan.should_read) last_rx_tick = xTaskGetTickCount();
        if (plan.should_read && !track_ended && radio->reopen == NULL) {
            const size_t room = plan.max_bytes;
            const int request_length = (int)(room < RADIO_DIRECT_NETWORK_CHUNK
                                                 ? room
                                                 : RADIO_DIRECT_NETWORK_CHUNK);
            // Only a starved decoder may wait on the socket; a top-up takes
            // what has already arrived and returns to decoding.
            const int received =
                plan.budget_ms == 0U
                    ? radio_stream_read_ready(radio, network, request_length, 0U)
                    : radio_stream_read_blocking(radio, network, request_length);
            bool track_stalled = false;
            if (received == 0 && plan.budget_ms == 0U) {
                // Nothing buffered yet and the decoder is not waiting: keep
                // decoding rather than spinning on an idle socket - unless the
                // server has gone quiet for long enough to call it.
                uint32_t quiet_limit_ms = RADIO_TRACK_STALL_MS;
                if (!radio->track_chain) {
                    uint16_t bitrate;
                    taskENTER_CRITICAL(&s_status_lock);
                    bitrate = radio->status.bitrate_kbps;
                    taskEXIT_CRITICAL(&s_status_lock);
                    quiet_limit_ms = internet_radio_live_quiet_limit(
                        radio_prebuffer_millis(available, bitrate), RADIO_LIVE_STALL_MS,
                        RADIO_LIVE_STALL_RESERVE_MS);
                }
                if (radio->hls.active ||
                    (uint32_t)((xTaskGetTickCount() - last_rx_tick) * portTICK_PERIOD_MS) <
                        quiet_limit_ms) {
                    continue;
                }
                track_stalled = true;
            }
            if (received > 0) last_rx_tick = xTaskGetTickCount();
            if (received <= 0) {
                if (atomic_load_explicit(&radio->direct_stop_requested,
                                         memory_order_acquire)) {
                    break;
                }
                if (atomic_load_explicit(&radio->direct_paused, memory_order_acquire)) {
                    continue;
                }
                if (radio->track_chain) {
                    /* A connection that died mid-track is picked up where it
                     * stopped, with a link signed afresh and a Range - the
                     * same reopening a pause uses. Measured 2026-10-13:
                     * Yandex's strm-m9 nodes stopped sending about ten seconds
                     * into a track and reset the connection ten seconds later,
                     * track after track, while a PC behind the same router
                     * read the same tracks through. Moving on, as this used
                     * to, turned that into a radio skipping every 20 seconds.
                     * As often as it takes, while each pickup plays on; see
                     * RADIO_TRACK_DEAD_RESUMES for the one that does not. */
                    if (!esp_http_client_is_complete_data_received(radio->http)) {
                        if (radio->track_offset != track_resumed_at) track_drop_resumes = 0U;
                        if (track_drop_resumes < RADIO_TRACK_DEAD_RESUMES) {
                            ++track_drop_resumes;
                            track_resumed_at = radio->track_offset;
                            ESP_LOGW(TAG, "track %s at %u bytes (body %lld); picking it up there (%u)",
                                     track_stalled ? "stalled" : "cut off",
                                     (unsigned int)radio->track_offset,
                                     (long long)esp_http_client_get_content_length(radio->http),
                                     track_drop_resumes);
                            radio_stream_close(radio);
                            if (radio_reopen_start(radio)) {
                                last_rx_tick = xTaskGetTickCount();
                                continue;
                            }
                            if (radio_direct_resume_track(radio)) {
                                if (!radio->range_granted) {
                                    radio_decoder_reset(radio->decoder);
                                    available = 0U;
                                    compressed_offset = 0U;
                                    pcm_pending = 0U;
                                    pcm_delivered = 0U;
                                }
                                decode_error_retries = 0U;
                                last_rx_tick = xTaskGetTickCount();
                                continue;
                            }
                        }
                        ESP_LOGW(TAG, "track ended early; moving to the next one");
                    }
                    track_ended = true;
                    continue;
                }
                /* A station is reconnected in the background while what it
                 * already sent plays out, as a track is reopened: done in
                 * line, a dropped connection was silence from the first
                 * moment, with the backlog thrown away. */
                if (!radio->hls.active) {
                    ESP_LOGW(TAG, "station %s; reconnecting in the background with %u buffered",
                             track_stalled ? "went quiet" : "connection lost",
                             (unsigned int)available);
                    radio_stream_close(radio);
                    if (radio_reopen_start(radio)) {
                        last_rx_tick = xTaskGetTickCount();
                        continue;
                    }
                }
                if (radio_direct_reconnect(radio)) {
                    available = 0U;
                    compressed_offset = 0U;
                    pcm_pending = 0U;
                    pcm_delivered = 0U;
                    decode_error_retries = 0U;
                    // As above: the stall check counts from here.
                    last_pcm_tick = xTaskGetTickCount();
                    decoder_synced = false;
                    continue;
                }
                if (atomic_load_explicit(&radio->direct_paused, memory_order_acquire)) {
                    continue;
                }
                fatal = !atomic_load_explicit(&radio->direct_stop_requested,
                                              memory_order_acquire);
                break;
            }
            int chunk = received;
            const TickType_t topup_started = xTaskGetTickCount();
            for (;;) {
                /* Counted before the ICY layer takes its bytes out, because a
                 * Range is in body coordinates - and for every chunk of the
                 * top-up, not only the read that started it. Counting the
                 * first alone undercounted by whatever the top-up drained, so
                 * a track picked up after a dropped connection asked for bytes
                 * it had already played: the music jumped back, by seconds
                 * once a track's backlog grew to 192 KB. HLS is left out: its
                 * reads are segments, and a resumed byte offset would mean
                 * nothing across them - a live playlist is not something a
                 * pause holds a place in anyway. */
                if (radio->track_chain && !radio->hls.active) {
                    radio->track_offset += (size_t)chunk;
                }
                size_t audio_length = 0U;
                const icy_metadata_result_t icy_result = icy_metadata_feed(
                    &radio->icy, network, (size_t)chunk, audio, RADIO_DIRECT_NETWORK_CHUNK,
                    &audio_length);
                if (icy_result != ICY_METADATA_OK) {
                    ESP_LOGE(TAG, "ICY metadata processing failed: result=%d received=%d",
                             (int)icy_result, chunk);
                    fatal = true;
                    break;
                }
                if (audio_length > RADIO_DIRECT_INPUT_SIZE - available) {
                    ESP_LOGE(TAG, "direct compressed buffer overflow: audio=%u available=%u",
                             (unsigned int)audio_length, (unsigned int)available);
                    fatal = true;
                    break;
                }
                if (audio_length > 0U) {
                    if (compressed_offset + available + audio_length > RADIO_DIRECT_INPUT_SIZE) {
                        // Trailing room ran out; reclaim the space already
                        // freed by consumed frames with one compaction instead
                        // of shifting on every decode call.
                        if (available > 0U) {
                            memmove(compressed, compressed + compressed_offset, available);
                        }
                        compressed_offset = 0U;
                    }
                    memcpy(compressed + compressed_offset + available, audio, audio_length);
                    available += audio_length;
                    backlog_spent = false;
                    const size_t repeated = radio_overlap_take(
                        &overlap, compressed + compressed_offset, &available, audio_length);
                    if (repeated > 0U) {
                        uint16_t bitrate;
                        taskENTER_CRITICAL(&s_status_lock);
                        bitrate = radio->status.bitrate_kbps;
                        taskEXIT_CRITICAL(&s_status_lock);
                        ESP_LOGI(TAG, "reconnect burst: dropped %u bytes (%u ms) already buffered",
                                 (unsigned int)repeated,
                                 (unsigned int)radio_prebuffer_millis(repeated, bitrate));
                    }
                }

                // Drain whatever else the socket already holds, bounded by
                // time rather than by a chunk count: what must not happen is
                // spending longer here than the DMA can cover, and that is a
                // duration. An early exit is cheap - the next pass reads again
                // as soon as the decoder has produced a block.
                if (available >= prebuffer.target ||
                    (uint32_t)((xTaskGetTickCount() - topup_started) *
                               portTICK_PERIOD_MS) >= RADIO_DIRECT_TOPUP_BUDGET_MS) {
                    break;
                }
                const size_t free_room = RADIO_DIRECT_INPUT_SIZE - available;
                const int ready_length = (int)(free_room < RADIO_DIRECT_NETWORK_CHUNK
                                                   ? free_room
                                                   : RADIO_DIRECT_NETWORK_CHUNK);
                chunk = radio_stream_read_ready(radio, network, ready_length, 0U);
                if (chunk <= 0) break;
            }
            if (fatal) break;
        } else if (internet_radio_input_buffer_stalled(need_input, available,
                                                       RADIO_DIRECT_INPUT_SIZE)) {
            ESP_LOGE(TAG, "decoder needs more data but compressed buffer is full");
            fatal = true;
        }
    }

    if (fatal &&
        !atomic_load_explicit(&radio->direct_stop_requested, memory_order_acquire)) {
        ESP_LOGE(TAG, "direct decoder stopped with an error");
        (void)radio_status_apply(radio, INTERNET_RADIO_EVENT_FATAL);
        (void)radio_sync_output(radio);
    }
    (void)board_audio_set_enabled(false);
    // Nothing is buffered once the task is gone; leaving the last reading in
    // place would show a healthy buffer on a stopped player.
    atomic_store_explicit(&radio->input_fill_percent, 0U, memory_order_relaxed);
    // Before the source can be stopped: it may still be resolving the link.
    radio_reopen_drop(radio);
    radio_stream_close(radio);
    radio_decoder_destroy(radio->decoder);
    radio->decoder = NULL;
    heap_caps_free(compressed);
    heap_caps_free(network);
    heap_caps_free(audio);
    heap_caps_free(pcm);
    /* The handle belongs to whoever started this task, and clearing it here
     * raced with them writing it: the store happens after xTaskCreate returns,
     * so a task that failed early cleared a handle that had not been published
     * yet and the creator then restored a dead one. internet_radio_stop() owns
     * it now and clears it once this semaphore says the task is gone. Every
     * reader is really asking whether the session is live, which is what the
     * control side knows anyway. */
    if (radio->direct_done != NULL) {
        xSemaphoreGive(radio->direct_done);
    }
    /* The WithCaps pair of the create above: a plain vTaskDelete() would leave
     * the PSRAM stack allocated for ever, since the idle task frees only what
     * it allocated. Self-deletion is supported - IDF spawns a short-lived
     * cleaner at this task's priority to free the stack after it is gone. */
    vTaskDeleteWithCaps(NULL);
}

static esp_err_t radio_http_event(esp_http_client_event_t *event)
{
    internet_radio_context_t *radio = event->user_data;
    if (radio == NULL || event->event_id != HTTP_EVENT_ON_HEADER || event->header_key == NULL ||
        event->header_value == NULL) {
        return ESP_OK;
    }
    if (strcasecmp(event->header_key, "icy-metaint") == 0) {
        radio->icy_interval = (size_t)strtoul(event->header_value, NULL, 10);
    } else if (strcasecmp(event->header_key, "icy-br") == 0) {
        const uint16_t bitrate = radio_stream_bitrate_kbps_from_icy_header(event->header_value);
        if (bitrate > 0U) {
            taskENTER_CRITICAL(&s_status_lock);
            radio->status.bitrate_kbps = bitrate;
            taskEXIT_CRITICAL(&s_status_lock);
        }
    } else if (strcasecmp(event->header_key, "Content-Type") == 0) {
        // The server knows what it is sending; the URL suffix is only a guess
        // and misses streams served from extensionless or oddly named paths.
        radio_stream_format_t format = radio->stream_format;
        if (radio_stream_format_from_content_type(event->header_value, &format) &&
            format != radio->stream_format) {
            ESP_LOGI(TAG, "codec from Content-Type '%s': %s (URL suggested %s)",
                     event->header_value, radio_stream_format_codec_name(format),
                     radio_stream_format_codec_name(radio->stream_format));
            radio->stream_format = format;
        }
    } else if (strcasecmp(event->header_key, "icy-name") == 0) {
        // Converted outside the lock: a critical section is no place for a
        // character-by-character loop. Windows-1251 here is common - see
        // icy_metadata_text_to_utf8().
        char station[sizeof(radio->status.station)];
        (void)icy_metadata_text_to_utf8(event->header_value, station, sizeof(station));
        taskENTER_CRITICAL(&s_status_lock);
        memcpy(radio->status.station, station, sizeof(station));
        taskEXIT_CRITICAL(&s_status_lock);
    } else if (strcasecmp(event->header_key, "Location") == 0) {
        snprintf(radio->redirect_location, sizeof(radio->redirect_location), "%s",
                 event->header_value);
    }
    return ESP_OK;
}

/* Opens `url` into `*client` and follows redirects, leaving the response body
 * ready to read; asks for the body from `range_offset` when that is not 0, and
 * says in `*range_granted` whether the server agreed. `location` is where the
 * event handler leaves a 3xx answer's Location. On failure `*client` is NULL.
 *
 * Takes the handle and its handler apart from the radio so that a track can
 * be reopened by another task while the decode task plays out its backlog -
 * see radio_reopen_task(). */
static esp_err_t radio_http_connect_client(const char *url, size_t range_offset,
                                           esp_http_client_handle_t *client,
                                           bool *range_granted, char *location,
                                           http_event_handle_cb handler, void *user_data,
                                           char *final_url)
{
    *client = NULL;
    *range_granted = false;
    /* Where the body finally came from, after the redirects - RADIO_HLS_URL_MAX
     * bytes, or NULL when nobody wants it. Left empty when it cannot be told:
     * a relative redirect, or an address too long to keep whole. */
    if (final_url != NULL) {
        const int length = snprintf(final_url, RADIO_HLS_URL_MAX, "%s", url != NULL ? url : "");
        if (length < 0 || length >= (int)RADIO_HLS_URL_MAX) final_url[0] = '\0';
    }
    if (url == NULL || url[0] == '\0') return ESP_ERR_INVALID_ARG;
    const esp_http_client_config_t config = {
        .url = url,
        .buffer_size = RADIO_HTTP_BUFFER_SIZE,
        .buffer_size_tx = RADIO_HTTP_TX_BUFFER_SIZE,
        .timeout_ms = RADIO_HTTP_TIMEOUT_MS,
        .keep_alive_enable = false,
        .user_agent = "VLC/3.0",
        .disable_auto_redirect = true,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .event_handler = handler,
        .user_data = user_data,
    };
    esp_http_client_handle_t http = esp_http_client_init(&config);
    if (http == NULL) {
        return ESP_ERR_NO_MEM;
    }

    esp_err_t err = esp_http_client_set_header(http, "Icy-MetaData", "1");
    if (err == ESP_OK && range_offset > 0U) {
        char range[32];
        snprintf(range, sizeof(range), "bytes=%u-", (unsigned int)range_offset);
        err = esp_http_client_set_header(http, "Range", range);
    }
    unsigned int redirects = 0U;
    location[0] = '\0';
    while (err == ESP_OK) {
        // MALLOC_CAP_DMA is reported separately and deliberately: it is a
        // strict subset of the internal pool (PSRAM never carries this flag,
        // even on targets whose GDMA can reach it), and it is the pool the
        // hardware AES driver allocates its DMA descriptors from on every TLS
        // record. An HTTPS stream can therefore fail while the internal
        // figures still look healthy.
        const uint32_t internal_caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
        ESP_LOGI(TAG,
                 "HTTP open heap: internal_free=%u largest_block=%u "
                 "dma_free=%u dma_largest_block=%u",
                 (unsigned int)heap_caps_get_free_size(internal_caps),
                 (unsigned int)heap_caps_get_largest_free_block(internal_caps),
                 (unsigned int)heap_caps_get_free_size(MALLOC_CAP_DMA),
                 (unsigned int)heap_caps_get_largest_free_block(MALLOC_CAP_DMA));
        err = esp_http_client_open(http, 0);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "HTTP open failed after %u redirects: %s", redirects,
                     esp_err_to_name(err));
            if (err == ESP_ERR_HTTP_CONNECT) radio_dns_forget();
            int tls_error = 0;
            int tls_flags = 0;
            if (esp_http_client_get_and_clear_last_tls_error(http, &tls_error,
                                                              &tls_flags) == ESP_OK &&
                (tls_error != 0 || tls_flags != 0)) {
                ESP_LOGE(TAG, "TLS details: error=%d flags=0x%x", tls_error, tls_flags);
            }
            break;
        }
        if (esp_http_client_fetch_headers(http) < 0) {
            err = ESP_FAIL;
            ESP_LOGE(TAG, "HTTP header fetch failed after %u redirects", redirects);
            break;
        }

        const int status_code = esp_http_client_get_status_code(http);
        if (!radio_http_status_is_redirect(status_code)) {
            const radio_http_body_t body = radio_http_body_kind(status_code);
            if (body == RADIO_HTTP_BODY_FAILED) {
                err = ESP_FAIL;
                ESP_LOGE(TAG, "HTTP status %d", status_code);
            }
            *range_granted = body == RADIO_HTTP_BODY_PARTIAL;
            break;
        }
        if (redirects >= RADIO_HTTP_MAX_REDIRECTS) {
            err = ESP_FAIL;
            ESP_LOGE(TAG, "HTTP redirect limit reached; status=%d", status_code);
            break;
        }
        ESP_LOGI(TAG, "HTTP redirect %u: status=%d -> %s", redirects + 1U, status_code,
                 location);
        /* Followed by hand, from the Location taken off the headers: the
         * client's own esp_http_client_set_redirection() refuses to go from
         * an https:// origin to an http:// target as a downgrade, and
         * stations do exactly that - a TLS front door on port 443 sending
         * the player to the Icecast on port 8002. There is nothing here a
         * downgrade could expose: the stream is public and the player sends
         * no secret. A relative Location, which the client resolves and the
         * header alone does not, is left to the client's own follow. */
        if (strncasecmp(location, "http://", 7) == 0 ||
            strncasecmp(location, "https://", 8) == 0) {
            err = esp_http_client_set_url(http, location);
            if (final_url != NULL) memcpy(final_url, location, RADIO_HLS_URL_MAX);
        } else {
            err = esp_http_client_set_redirection(http);
            if (final_url != NULL) final_url[0] = '\0';
        }
        location[0] = '\0';
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "HTTP redirect target unavailable: %s", esp_err_to_name(err));
            break;
        }
        err = esp_http_client_close(http);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "HTTP redirect close failed: %s", esp_err_to_name(err));
            break;
        }
        ++redirects;
    }
    if (err != ESP_OK) {
        esp_http_client_close(http);
        esp_http_client_cleanup(http);
        return err;
    }
    *client = http;
    return ESP_OK;
}

/* Into radio->http, with the radio's own header handler. Split out of
 * radio_http_open() because an HLS session runs this once per segment, and
 * must not reset the per-station counters and status that opening a stream
 * does. */
static esp_err_t radio_http_connect(internet_radio_context_t *radio, const char *url)
{
    return radio_http_connect_client(url, radio->range_offset, &radio->http,
                                     &radio->range_granted, radio->redirect_location,
                                     radio_http_event, radio,
                                     radio->track_chain ? radio->track_direct_url : NULL);
}

/* Only the Location: everything else the radio's handler takes off the
 * headers is the station's, and is already known for the track resumed. */
static esp_err_t radio_reopen_http_event(esp_http_client_event_t *event)
{
    radio_reopen_t *job = event->user_data;
    if (job == NULL || event->event_id != HTTP_EVENT_ON_HEADER || event->header_key == NULL ||
        event->header_value == NULL) {
        return ESP_OK;
    }
    if (strcasecmp(event->header_key, "Location") == 0) {
        snprintf(job->location, sizeof(job->location), "%s", event->header_value);
    } else if (strcasecmp(event->header_key, "icy-metaint") == 0) {
        job->icy_interval = (size_t)strtoul(event->header_value, NULL, 10);
    }
    return ESP_OK;
}

// False when the wait was cut short: the station was stopped or paused.
static bool radio_reopen_wait(const radio_reopen_t *job, uint32_t delay_ms)
{
    const TickType_t deadline = xTaskGetTickCount() + pdMS_TO_TICKS(delay_ms);
    for (;;) {
        if (atomic_load_explicit(job->stop, memory_order_acquire) ||
            atomic_load_explicit(job->paused, memory_order_acquire)) {
            return false;
        }
        if ((int32_t)(deadline - xTaskGetTickCount()) <= 0) return true;
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

static bool radio_netif_up(const char *key)
{
    esp_netif_t *netif = esp_netif_get_handle_from_ifkey(key);
    esp_netif_ip_info_t ip;
    return netif != NULL && esp_netif_is_netif_up(netif) &&
           esp_netif_get_ip_info(netif, &ip) == ESP_OK && ip.ip.addr != 0U;
}

/* The Wi-Fi or the cable, whichever has an address: on the cable Wi-Fi is
 * off, and a track cut by the switch to it waited for the Wi-Fi for ever
 * (bench, 2026-12-20). */
static bool radio_network_up(void)
{
    return radio_netif_up("WIFI_STA_DEF") || radio_netif_up("ETH_DEF");
}

/* A track is not given up on while there is no network to fetch it over. Its
 * three tries took some 20 s of an outage, then the chain moved to the next
 * track - and that one failed too, so a media server's album came back on a
 * track the listener had not got to, from its start (bench, 2026-11-16). The
 * pickup waits here instead, and the track goes on from the byte it stopped
 * at. False on a stop or a pause, which end the wait like any other. */
static bool radio_reopen_wait_for_network(const radio_reopen_t *job)
{
    if (radio_network_up()) return true;
    ESP_LOGW(TAG, "no network; the track waits for it at %u bytes", (unsigned int)job->offset);
    while (!radio_network_up()) {
        if (!radio_reopen_wait(job, 500U)) return false;
    }
    ESP_LOGI(TAG, "the network is back; picking the track up");
    return true;
}

static void radio_reopen_task(void *arg)
{
    radio_reopen_t *job = arg;
    int outcome = RADIO_REOPEN_FAILED;
    if (job->live) {
        /* For as long as it takes, on the schedule radio_direct_reconnect()
         * keeps (internet_radio_state.h). It used to give up after three tries
         * in a second and a half, and the decode task then reconnected in
         * line - throwing away the seconds still buffered, which would have
         * covered a short drop with nobody hearing it. Now the backlog plays
         * out while this goes on, and only when it is spent does the screen
         * say "Reconnecting...". A stop or a pause ends it. */
        for (uint32_t attempt = 0U;; ++attempt) {
            if (!radio_reopen_wait(job, attempt == 0U ? 0U
                                                      : internet_radio_reconnect_delay_ms(attempt - 1U))) {
                break;
            }
            job->icy_interval = 0U;
            if (radio_http_connect_client(job->url, 0U, &job->client, &job->range_granted,
                                          job->location, radio_reopen_http_event, job,
                                          NULL) == ESP_OK) {
                outcome = RADIO_REOPEN_READY;
                break;
            }
            ESP_LOGW(TAG, "background reconnect attempt %u failed; next in %u ms",
                     (unsigned int)attempt + 1U,
                     (unsigned int)internet_radio_reconnect_delay_ms(attempt));
        }
    } else if (radio_reopen_wait_for_network(job)) {
        /* The address the track was last served from, first: Yandex hands
         * out the same one for minutes - four pickups in a row over a minute
         * and a half went to one storage node with one signature in a user's
         * log - and asking it again is one TLS handshake, where a fresh link
         * is two API calls before that. On that user's line those took 2 to 8
         * seconds and the backlog ran out under them. */
        if (job->direct[0] != '\0' &&
            radio_http_connect_client(job->direct, job->offset, &job->client,
                                      &job->range_granted, job->location,
                                      radio_reopen_http_event, job, job->final) == ESP_OK) {
            job->reused = true;
            outcome = RADIO_REOPEN_READY;
        } else {
            if (job->direct[0] != '\0') {
                ESP_LOGI(TAG, "the track's last address did not answer; asking for a new one");
            }
            /* A stop asked for while the old address was being tried: the
             * new link is two API calls the stop would have to wait out, and
             * nothing would play it. */
            const char *url = atomic_load_explicit(job->stop, memory_order_acquire)
                                  ? NULL
                                  : job->resolve();
            if (url == NULL) {
                ESP_LOGW(TAG, "the track could not be resolved again");
            } else if (radio_http_connect_client(url, job->offset, &job->client,
                                                 &job->range_granted, job->location,
                                                 radio_reopen_http_event, job,
                                                 job->final) == ESP_OK) {
                outcome = RADIO_REOPEN_READY;
            } else {
                ESP_LOGW(TAG, "the track did not reopen");
            }
        }
    }
    atomic_store_explicit(&job->state, outcome, memory_order_release);
    vTaskDeleteWithCaps(NULL);
}

/* Starts reopening the current track at its offset. False when it could not
 * be started, which leaves the caller to reopen it in line. */
static bool radio_reopen_start(internet_radio_context_t *radio)
{
    if (radio->reopen != NULL) return false;
    if (radio->track_chain ? radio->track_reopen == NULL : radio->hls.active) return false;
    radio_reopen_t *job = heap_caps_calloc(1, sizeof(*job), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (job == NULL) return false;
    job->stop = &radio->direct_stop_requested;
    job->paused = &radio->direct_paused;
    if (radio->track_chain) {
        job->resolve = radio->track_reopen;
        job->offset = radio->track_offset;
        if (radio->track_direct_url != NULL) {
            memcpy(job->direct, radio->track_direct_url, RADIO_HLS_URL_MAX);
        }
    } else {
        if (radio->stream_url == NULL || radio->stream_url[0] == '\0') {
            heap_caps_free(job);
            return false;
        }
        job->live = true;
        snprintf(job->url, sizeof(job->url), "%s", radio->stream_url);
    }
    atomic_init(&job->state, RADIO_REOPEN_RUNNING);
    /* In PSRAM, as the decode task's own: two API calls and a TLS handshake,
     * the same work that task did here before, with nothing written to
     * flash. */
    if (xTaskCreatePinnedToCoreWithCaps(radio_reopen_task, "radio_reopen", RADIO_REOPEN_STACK,
                                        job, 5, NULL, 0, MALLOC_CAP_SPIRAM) != pdPASS) {
        heap_caps_free(job);
        return false;
    }
    radio->reopen = job;
    return true;
}

/* Waits for a reopening that is still running and drops what it opened. For
 * a skip, a stop, or anything else that leaves the track it was for. */
static void radio_reopen_drop(internet_radio_context_t *radio)
{
    radio_reopen_t *job = radio->reopen;
    if (job == NULL) return;
    while (atomic_load_explicit(&job->state, memory_order_acquire) == RADIO_REOPEN_RUNNING) {
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    if (job->client != NULL) {
        esp_http_client_close(job->client);
        esp_http_client_cleanup(job->client);
    }
    heap_caps_free(job);
    radio->reopen = NULL;
}

/* Resets the per-station counters and publishes the codec. Everything here is
 * once per station, not once per HTTP response. */
static void radio_stream_reset_status(internet_radio_context_t *radio)
{
    radio->icy_interval = 0;
    // A body about to be read from the start, unless the open that follows
    // asked for a Range and got one - which is where this is set again.
    radio->track_offset = 0U;
    radio->pcm_bytes = 0;
    radio->pcm_blocks = 0;
    radio->output_logged = false;
    radio->output_started = false;
    radio->output_sample_rate = 0U;
    taskENTER_CRITICAL(&s_status_lock);
    radio->track_pcm_bytes = 0U;
    radio->track_total_bytes = 0U;
    radio->status.bitrate_kbps = 0U;
    radio->status.sample_rate_hz = 0U;
    snprintf(radio->status.codec, sizeof(radio->status.codec), "%s",
             radio_stream_format_codec_name(radio->stream_format));
    taskEXIT_CRITICAL(&s_status_lock);
}

/* Makes reads on the stream's socket return at once when nothing is there.
 *
 * Over TLS a read the socket says is ready can still wait: mbedTLS decrypts
 * whole records, up to 16 KB, and once the first segments of one have arrived
 * it blocks in recv() for the rest - bounded only by the receive timeout
 * esp-tls set from the 10 s connect timeout. On a lossy link that is the
 * decode task held for as long as TCP takes to retransmit, the DAC running
 * dry after 93 ms, and the backlog meter frozen at 100% because the same task
 * draws it: users reported exactly that - dropouts with a full buffer, where
 * another player showed its buffer draining instead.
 *
 * On a non-blocking socket mbedTLS answers "want read" and keeps the partial
 * record for the next call; esp_http_client reports that as EAGAIN, which the
 * readers here already treat as "nothing yet". Only once the headers are in:
 * the handshake and the request still want the blocking socket. */
static void radio_http_stop_blocking(esp_http_client_handle_t client)
{
    const int fd = esp_http_client_get_socket(client);
    if (fd < 0) return;
    const int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) {
        ESP_LOGW(TAG, "stream socket stays blocking");
    }
}

static esp_err_t radio_http_open(internet_radio_context_t *radio, const char *url)
{
    radio_stream_reset_status(radio);
    const esp_err_t err = radio_http_connect(radio, url);
    if (err != ESP_OK) return err;

    /* A 206 says how much is left from the Range on, a 200 the whole file:
     * either way the start plus the body is the track. Chunked bodies give
     * -1, and a track that long cannot be jumped in. */
    if (radio->track_chain) {
        const int64_t length = esp_http_client_get_content_length(radio->http);
        const size_t start = radio->range_granted ? radio->range_offset : 0U;
        taskENTER_CRITICAL(&s_status_lock);
        radio->track_total_bytes = length > 0 ? start + (size_t)length : 0U;
        taskEXIT_CRITICAL(&s_status_lock);
    }

    /* Headers are in; from here the client only reads the body, so the long
     * connect timeout has to go - see RADIO_HTTP_STREAM_TIMEOUT_MS. */
    esp_http_client_set_timeout_ms(radio->http, RADIO_HTTP_STREAM_TIMEOUT_MS);
    radio_http_stop_blocking(radio->http);
    icy_metadata_init(&radio->icy, radio->icy_interval, radio_icy_title, radio);
    // Headers have been parsed by now, so Content-Type may have corrected the
    // format guessed from the URL; republish the codec name to match.
    taskENTER_CRITICAL(&s_status_lock);
    snprintf(radio->status.codec, sizeof(radio->status.codec), "%s",
             radio_stream_format_codec_name(radio->stream_format));
    taskEXIT_CRITICAL(&s_status_lock);
    ESP_LOGI(TAG, "HTTP connected: status=%d icy-metaint=%u codec=%s",
             esp_http_client_get_status_code(radio->http), (unsigned int)radio->icy_interval,
             radio_stream_format_codec_name(radio->stream_format));
    return ESP_OK;
}

/* ---------------------------------------------------------------- HLS ----
 *
 * An .m3u8 station is an index, not a stream: a text file naming a handful of
 * short files that the server keeps replacing as time passes. Playing it means
 * fetching segments back to back and re-fetching the index when the queue runs
 * dry, while the decode loop upstream still believes it is reading one endless
 * socket. That illusion is what these functions provide - radio_hls_read()
 * has the same contract as radio_http_read_*(), so nothing above it changes.
 *
 * Everything goes over one keep-alive connection, deliberately. The first
 * version opened a fresh client per segment and the TLS handshake - several
 * hundred milliseconds at this signal strength - blocked the decode loop once
 * every six seconds, far longer than the ~93 ms of I2S DMA, so the DAC ran dry
 * on every segment boundary. Reusing the connection turns that into one
 * request on an open socket.
 *
 * The parsing lives in hls_playlist.c, where it is host-tested; only the
 * fetching and the sequencing are here.
 */

static void radio_hls_stop(internet_radio_context_t *radio)
{
    radio->hls.active = false;
    radio->hls.segment_open = false;
    radio->hls.request_sent = false;
    radio->hls.lead_length = 0U;
    radio->hls.lead_offset = 0U;
    if (radio->hls.playlist != NULL) {
        heap_caps_free(radio->hls.playlist);
        radio->hls.playlist = NULL;
    }
    if (radio->hls.ts != NULL) {
        heap_caps_free(radio->hls.ts);
        radio->hls.ts = NULL;
    }
    if (radio->hls.held != NULL) {
        heap_caps_free(radio->hls.held);
        radio->hls.held = NULL;
    }
    radio->hls.held_length = 0U;
    radio->hls.held_offset = 0U;
    if (radio->hls.text != NULL) {
        heap_caps_free(radio->hls.text);
        radio->hls.text = NULL;
    }
}

/* Puts a GET on the wire and returns without waiting for the answer.
 *
 * This split is the whole trick. Opening a segment used to be one blocking
 * call, and the round trip - 77 to 180 ms measured on the device - stopped the
 * decode loop for longer than the ~93 ms the I2S DMA holds, so the DAC ran dry
 * at every segment boundary. Writing the request is fast on an already
 * connected socket; only the reply costs a round trip, and the decoder can
 * spend that time on the two seconds of audio already in its buffer. */
static esp_err_t radio_hls_send_request(internet_radio_context_t *radio, const char *url)
{
    esp_err_t err = esp_http_client_set_url(radio->http, url);
    if (err != ESP_OK) return err;
    err = esp_http_client_open(radio->http, 0);
    if (err != ESP_OK) {
        // The pooled socket may have been closed by the server while idle.
        // One reconnect covers that; a second failure is a real one.
        esp_http_client_close(radio->http);
        err = esp_http_client_open(radio->http, 0);
        if (err != ESP_OK) return err;
    }
    radio->hls.request_sent = true;
    return ESP_OK;
}

/* True once the reply to the outstanding request has started to arrive.
 *
 * select() is exact here, unlike in the middle of a transfer: nothing is
 * waiting inside esp-tls, because the reply has not begun. */
static bool radio_hls_response_ready(internet_radio_context_t *radio, uint32_t budget_ms)
{
    const int fd = esp_http_client_get_socket(radio->http);
    if (fd < 0) return true;
    fd_set readable;
    FD_ZERO(&readable);
    FD_SET(fd, &readable);
    struct timeval timeout = {
        .tv_sec = (time_t)(budget_ms / 1000U),
        .tv_usec = (suseconds_t)((budget_ms % 1000U) * 1000U),
    };
    return select(fd + 1, &readable, NULL, NULL, &timeout) > 0;
}

/* Reads the response headers of the outstanding request. Only called once the
 * reply is known to have arrived, so it does not wait on the network. */
static esp_err_t radio_hls_collect_headers(internet_radio_context_t *radio)
{
    radio->hls.request_sent = false;
    if (esp_http_client_fetch_headers(radio->http) < 0) {
        esp_http_client_close(radio->http);
        return ESP_FAIL;
    }
    const int status = esp_http_client_get_status_code(radio->http);
    if (radio_http_status_is_redirect(status)) {
        if (esp_http_client_set_redirection(radio->http) != ESP_OK ||
            esp_http_client_open(radio->http, 0) != ESP_OK ||
            esp_http_client_fetch_headers(radio->http) < 0) {
            esp_http_client_close(radio->http);
            return ESP_FAIL;
        }
    } else if (status != 200) {
        ESP_LOGW(TAG, "HLS request status %d", status);
        esp_http_client_close(radio->http);
        return ESP_FAIL;
    }
    return ESP_OK;
}

/* Drains the body of a playlist response and parses it. */
static esp_err_t radio_hls_read_playlist_body(internet_radio_context_t *radio)
{
    size_t length = 0U;
    while (length + 1U < RADIO_HLS_TEXT_SIZE) {
        if (atomic_load_explicit(&radio->direct_stop_requested, memory_order_acquire)) {
            return ESP_ERR_INVALID_STATE;
        }
        const int received = esp_http_client_read(radio->http, radio->hls.text + length,
                                                  (int)(RADIO_HLS_TEXT_SIZE - 1U - length));
        if (received < 0) return ESP_FAIL;
        if (received == 0) break;
        length += (size_t)received;
    }
    radio->hls.text[length] = '\0';
    if (!hls_playlist_parse(radio->hls.text, length, radio->hls.playlist)) {
        ESP_LOGE(TAG, "HLS playlist parse failed: %u bytes", (unsigned int)length);
        return ESP_ERR_INVALID_RESPONSE;
    }
    return ESP_OK;
}

/* Blocking playlist fetch, used only while starting a session - there is no
 * audio to protect yet, so the round trip costs nothing. */
static esp_err_t radio_hls_load_playlist(internet_radio_context_t *radio, const char *url)
{
    esp_err_t err = radio_hls_send_request(radio, url);
    if (err != ESP_OK) return err;
    (void)radio_hls_response_ready(radio, RADIO_HLS_TIMEOUT_MS);
    err = radio_hls_collect_headers(radio);
    if (err != ESP_OK) return err;
    return radio_hls_read_playlist_body(radio);
}

static esp_err_t radio_hls_probe(internet_radio_context_t *radio);

/* Opens an HLS session: create the connection, fetch the playlist, follow a
 * master playlist to its variant, and pick the segment to join at. No segment
 * is opened here - the read path fetches the first one like every other. */
static esp_err_t radio_hls_start(internet_radio_context_t *radio, const char *url)
{
    radio_hls_stop(radio);
    radio_http_close(radio);
    radio->hls.playlist = heap_caps_malloc(sizeof(hls_playlist_t),
                                           MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (radio->hls.playlist == NULL) {
        radio->hls.playlist = heap_caps_malloc(sizeof(hls_playlist_t),
                                               MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }
    radio->hls.text = heap_caps_malloc(RADIO_HLS_TEXT_SIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (radio->hls.text == NULL) {
        radio->hls.text = heap_caps_malloc(RADIO_HLS_TEXT_SIZE,
                                           MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }
    if (radio->hls.playlist == NULL || radio->hls.text == NULL) {
        ESP_LOGE(TAG, "HLS buffer allocation failed");
        radio_hls_stop(radio);
        return ESP_ERR_NO_MEM;
    }
    if (snprintf(radio->hls.media_url, sizeof(radio->hls.media_url), "%s", url) >=
        (int)sizeof(radio->hls.media_url)) {
        ESP_LOGE(TAG, "HLS playlist URL too long");
        radio_hls_stop(radio);
        return ESP_ERR_INVALID_ARG;
    }

    const esp_http_client_config_t config = {
        .url = url,
        .buffer_size = RADIO_HTTP_BUFFER_SIZE,
        .timeout_ms = RADIO_HLS_TIMEOUT_MS,
        // The whole point: one handshake for the session, not one per segment.
        .keep_alive_enable = true,
        .user_agent = "VLC/3.0",
        .disable_auto_redirect = true,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .event_handler = radio_http_event,
        .user_data = radio,
    };
    radio->http = esp_http_client_init(&config);
    if (radio->http == NULL) {
        radio_hls_stop(radio);
        return ESP_ERR_NO_MEM;
    }

    esp_err_t err = radio_hls_load_playlist(radio, radio->hls.media_url);
    if (err == ESP_OK && radio->hls.playlist->is_master) {
        char variant[RADIO_HLS_URL_MAX];
        if (!hls_url_resolve(radio->hls.media_url, radio->hls.playlist->variant_uri, variant,
                             sizeof(variant))) {
            ESP_LOGE(TAG, "HLS variant URL does not fit");
            err = ESP_ERR_INVALID_ARG;
        } else {
            ESP_LOGI(TAG, "HLS variant selected: %u bps",
                     (unsigned int)radio->hls.playlist->variant_bandwidth);
            snprintf(radio->hls.media_url, sizeof(radio->hls.media_url), "%s", variant);
            err = radio_hls_load_playlist(radio, radio->hls.media_url);
            if (err == ESP_OK && radio->hls.playlist->is_master) {
                ESP_LOGE(TAG, "HLS variant is another master playlist");
                err = ESP_ERR_INVALID_RESPONSE;
            }
        }
    }
    if (err == ESP_OK && radio->hls.playlist->segment_count == 0U) {
        ESP_LOGE(TAG, "HLS playlist has no segments");
        err = ESP_ERR_INVALID_RESPONSE;
    }
    if (err != ESP_OK) {
        radio_http_close(radio);
        radio_hls_stop(radio);
        return err;
    }

    radio->hls.target_duration_ms = radio->hls.playlist->target_duration_ms > 0U
                                        ? radio->hls.playlist->target_duration_ms
                                        : RADIO_HLS_DEFAULT_TARGET_MS;
    radio->hls.next_sequence = hls_playlist_live_start(radio->hls.playlist);
    radio->hls.refresh_allowed = xTaskGetTickCount();
    radio->hls.last_segment = xTaskGetTickCount();
    radio->hls.segment_open = false;
    radio->hls.request_sent = false;
    radio->hls.lead_length = 0U;
    radio->hls.lead_offset = 0U;
    radio->hls.active = true;

    // The segment names carry the codec; the playlist URL says nothing about
    // it, so without this every HLS station would be decoded as MP3. A guess
    // the first segment's own bytes then confirm or overrule.
    radio->stream_format = radio_stream_format_from_url(radio->hls.playlist->segments[0].uri);
    if (ts_uri_is_transport_stream(radio->hls.playlist->segments[0].uri)) {
        radio->stream_format = RADIO_STREAM_FORMAT_AAC;
    }
    err = radio_hls_probe(radio);
    if (err != ESP_OK) {
        radio_hls_stop(radio);
        return err;
    }
    radio_stream_reset_status(radio);
    // HLS carries no ICY metadata; an interval of 0 makes the feed a
    // pass-through so the decode loop needs no special case.
    icy_metadata_init(&radio->icy, 0U, radio_icy_title, radio);
    ESP_LOGI(TAG, "HLS session: %u segments, target %u ms, joining at %llu, codec=%s%s",
             (unsigned int)radio->hls.playlist->segment_count,
             (unsigned int)radio->hls.target_duration_ms,
             (unsigned long long)radio->hls.next_sequence,
             radio_stream_format_codec_name(radio->stream_format),
             radio->hls.ts != NULL ? " in MPEG-TS" : "");
    return ESP_OK;
}

/* Discards the ID3 tag every elementary-AAC segment starts with. The tag has
 * to go before the decoder sees the bytes - it looks for an ADTS sync word -
 * and this is the only place that knows where a segment begins. */
static esp_err_t radio_hls_consume_lead(internet_radio_context_t *radio)
{
    radio->hls.lead_length = 0U;
    radio->hls.lead_offset = 0U;
    // esp_http_client_read() returns short only at the end of the body, so a
    // segment with fewer than ten bytes in it is broken rather than slow.
    const int received = esp_http_client_read(radio->http, (char *)radio->hls.lead, 10);
    if (received < 10) return ESP_FAIL;

    const size_t prefix = hls_id3_prefix_length(radio->hls.lead, (size_t)received);
    if (prefix == 0U) {
        // No tag: those ten bytes are audio, so hand them to the decoder.
        radio->hls.lead_length = (size_t)received;
        return ESP_OK;
    }

    size_t remaining = prefix - (size_t)received;
    char scratch[128];
    while (remaining > 0U) {
        const int want = (int)(remaining < sizeof(scratch) ? remaining : sizeof(scratch));
        const int skipped = esp_http_client_read(radio->http, scratch, want);
        if (skipped <= 0) return ESP_FAIL;
        remaining -= (size_t)skipped;
    }
    return ESP_OK;
}

/* Puts the next request on the wire: a segment when one is published, a
 * playlist refresh when the queue has run dry. ESP_ERR_NOT_FOUND means there
 * is nothing to ask for yet - a wait, not a failure. */
static esp_err_t radio_hls_send_next(internet_radio_context_t *radio)
{
    const size_t index = hls_playlist_index_of(radio->hls.playlist, radio->hls.next_sequence);
    if (index == HLS_SEGMENT_NONE) {
        if ((int32_t)(xTaskGetTickCount() - radio->hls.refresh_allowed) < 0) {
            return ESP_ERR_NOT_FOUND;
        }
        // Half the target duration is the RFC 8216 rate for re-reading a
        // playlist that gained nothing last time.
        radio->hls.refresh_allowed =
            xTaskGetTickCount() + pdMS_TO_TICKS(radio->hls.target_duration_ms / 2U);
        radio->hls.request_is_playlist = true;
        return radio_hls_send_request(radio, radio->hls.media_url);
    }

    char url[RADIO_HLS_URL_MAX];
    if (!hls_url_resolve(radio->hls.media_url, radio->hls.playlist->segments[index].uri, url,
                         sizeof(url))) {
        ESP_LOGE(TAG, "HLS segment URL does not fit; skipping sequence %llu",
                 (unsigned long long)radio->hls.next_sequence);
        ++radio->hls.next_sequence;
        return ESP_ERR_NOT_FOUND;
    }
    radio->hls.request_is_playlist = false;
    return radio_hls_send_request(radio, url);
}

/* Collects the reply to the outstanding request. ESP_OK means a segment body
 * is now open; ESP_ERR_NOT_FOUND means the reply was a playlist and the caller
 * should ask again. */
static esp_err_t radio_hls_collect(internet_radio_context_t *radio)
{
    const bool was_playlist = radio->hls.request_is_playlist;
    esp_err_t err = radio_hls_collect_headers(radio);
    if (err != ESP_OK) {
        if (was_playlist) return err;
        // One segment the server will not serve is not a dead station. Step
        // over it - the stall timeout still fires if every segment fails,
        // because it is only cleared by a segment that actually opened.
        ESP_LOGW(TAG, "HLS segment %llu unavailable; skipping",
                 (unsigned long long)radio->hls.next_sequence);
        ++radio->hls.next_sequence;
        return ESP_ERR_NOT_FOUND;
    }

    if (was_playlist) {
        err = radio_hls_read_playlist_body(radio);
        if (err != ESP_OK) return err;
        if (radio->hls.playlist->has_endlist &&
            radio->hls.next_sequence >=
                radio->hls.playlist->media_sequence + radio->hls.playlist->segment_count) {
            ESP_LOGI(TAG, "HLS playlist ended");
            return ESP_FAIL;
        }
        if (radio->hls.next_sequence < radio->hls.playlist->media_sequence) {
            // The window slid past while we were behind: the audio in between
            // is gone, and chasing it would only fall further behind.
            ESP_LOGW(TAG, "HLS fell behind the window: wanted %llu, rejoining at %llu",
                     (unsigned long long)radio->hls.next_sequence,
                     (unsigned long long)radio->hls.playlist->media_sequence);
            radio->hls.next_sequence = radio->hls.playlist->media_sequence;
        }
        return ESP_ERR_NOT_FOUND;
    }

    ++radio->hls.next_sequence;
    radio->hls.last_segment = xTaskGetTickCount();
    radio->hls.segment_open = true;
    if (radio_hls_consume_lead(radio) != ESP_OK) {
        ESP_LOGW(TAG, "HLS segment too short to read; skipping");
        radio->hls.segment_open = false;
        esp_http_client_close(radio->http);
        return ESP_ERR_NOT_FOUND;
    }
    return ESP_OK;
}

/* What the segments are, from the first one's own bytes rather than from
 * its name: a station whose segments are not called .ts - or are called .ts
 * and are not - is told by the sync byte every transport-stream packet starts
 * with, and the codec by the PMT, before the decoder is chosen. The bytes go
 * nowhere: they are held and read out ahead of the rest of the segment.
 *
 * Best effort. A first segment that will not open leaves the guess from the
 * name standing, and the read path asks for it again as it would anyway. */
static esp_err_t radio_hls_ts_attach(internet_radio_context_t *radio)
{
    radio->hls.ts = heap_caps_malloc(sizeof(*radio->hls.ts), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (radio->hls.ts == NULL) {
        radio->hls.ts = heap_caps_malloc(sizeof(*radio->hls.ts),
                                         MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }
    if (radio->hls.ts == NULL) {
        ESP_LOGE(TAG, "HLS transport stream buffer allocation failed");
        return ESP_ERR_NO_MEM;
    }
    memset(radio->hls.ts, 0, sizeof(*radio->hls.ts));
    ts_demux_init(&radio->hls.ts->demux);
    return ESP_OK;
}

static esp_err_t radio_hls_probe(internet_radio_context_t *radio)
{
    const bool named_ts = ts_uri_is_transport_stream(radio->hls.playlist->segments[0].uri);
    bool opened = false;
    // A couple of tries: the first answer may be a segment the server skips.
    for (int attempt = 0; attempt < 3 && !opened; ++attempt) {
        if (!radio->hls.request_sent && radio_hls_send_next(radio) != ESP_OK) break;
        if (!radio_hls_response_ready(radio, RADIO_HLS_TIMEOUT_MS)) break;
        const esp_err_t err = radio_hls_collect(radio);
        if (err == ESP_OK) opened = true;
        else if (err != ESP_ERR_NOT_FOUND) break;
    }
    uint8_t *probe = NULL;
    size_t length = 0U;
    if (opened) probe = heap_caps_malloc(TS_PROBE_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (probe != NULL) {
        // The ID3 test's bytes are the segment's first; they lead the probe.
        length = radio->hls.lead_length - radio->hls.lead_offset;
        memcpy(probe, radio->hls.lead + radio->hls.lead_offset, length);
        radio->hls.lead_length = 0U;
        radio->hls.lead_offset = 0U;
        while (length < TS_PROBE_BYTES) {
            const int got = esp_http_client_read(radio->http, (char *)probe + length,
                                                 (int)(TS_PROBE_BYTES - length));
            if (got <= 0) break;
            length += (size_t)got;
        }
        radio->hls.held = probe;
        radio->hls.held_length = length;
        radio->hls.held_offset = 0U;
    }

    const bool is_ts = probe != NULL ? ts_looks_like_transport_stream(probe, length) : named_ts;
    if (probe != NULL && is_ts != named_ts) {
        ESP_LOGW(TAG, "HLS segment %s named like one: going by its bytes",
                 is_ts ? "is MPEG-TS though not" : "is not MPEG-TS though");
    }
    if (!is_ts) return ESP_OK;
    const esp_err_t err = radio_hls_ts_attach(radio);
    if (err != ESP_OK) return err;
    const uint8_t type = probe != NULL ? ts_probe_stream_type(probe, length) : TS_STREAM_TYPE_NONE;
    /* MPEG audio is the one other codec the decoder takes from a TS; anything
     * else - or no PMT in the first bytes - is taken for the AAC every such
     * station met so far carries. */
    radio->stream_format = type == TS_STREAM_TYPE_MPEG1_AUDIO || type == TS_STREAM_TYPE_MPEG2_AUDIO
                               ? RADIO_STREAM_FORMAT_MP3
                               : RADIO_STREAM_FORMAT_AAC;
    if (type != TS_STREAM_TYPE_NONE && type != TS_STREAM_TYPE_AAC_ADTS &&
        type != TS_STREAM_TYPE_MPEG1_AUDIO && type != TS_STREAM_TYPE_MPEG2_AUDIO) {
        ESP_LOGW(TAG, "HLS transport stream names stream type 0x%02x; trying AAC",
                 (unsigned int)type);
    }
    return ESP_OK;
}

/* Reads ahead into the open segment without waiting on real time.
 *
 * radio_http_read_ready() cannot be used here. It polls the socket, and over
 * TLS the socket says nothing while esp-tls holds a decrypted record - which
 * is most of the time, since one 16 KB record feeds eight 2 KB reads. The
 * backlog therefore never grew past a single chunk and every segment boundary
 * emptied the DMA.
 *
 * Reading ahead is safe here in a way it is not on a live socket: a segment is
 * a finished file already sitting on the server, so the bytes are a download,
 * not a wait for the next moment of audio to happen. esp_http_client_read()
 * blocks until it fills the request, so the bound is the timeout - buffered
 * bytes come back at once, an empty buffer costs 15 ms and returns whatever
 * had arrived. */
static int radio_hls_read_topup(internet_radio_context_t *radio, uint8_t *buffer, int length)
{
    if (length > (int)RADIO_DIRECT_NETWORK_CHUNK) length = (int)RADIO_DIRECT_NETWORK_CHUNK;
    esp_http_client_set_timeout_ms(radio->http, RADIO_HLS_TOPUP_TIMEOUT_MS);
    const int received = esp_http_client_read(radio->http, (char *)buffer, length);
    esp_http_client_set_timeout_ms(radio->http, RADIO_HLS_TIMEOUT_MS);
    switch (internet_radio_read_classify(received, -ESP_ERR_HTTP_EAGAIN)) {
    case INTERNET_RADIO_READ_DATA:
        return received;
    case INTERNET_RADIO_READ_RETRY:
        return 0;
    case INTERNET_RADIO_READ_CLOSED:
        // May be the end of the segment body; the caller decides by asking
        // whether the whole response arrived.
        return 0;
    default:
        return -1;
    }
}

/* Same contract as radio_http_read_*: bytes read, 0 for nothing available
 * right now, negative for a stream that needs reconnecting. Segment
 * boundaries are invisible to the caller. */
static int radio_hls_read_raw(internet_radio_context_t *radio, uint8_t *buffer, int length,
                              bool blocking)
{
    if (length <= 0) return 0;
    for (;;) {
        if (atomic_load_explicit(&radio->direct_stop_requested, memory_order_acquire)) {
            return -1;
        }
        // The probe's bytes, then the bytes read to test for an ID3 tag, come
        // first, or the start of the segment they were read from would be lost.
        if (radio->hls.held_offset < radio->hls.held_length) {
            const size_t held = radio->hls.held_length - radio->hls.held_offset;
            const size_t take = held < (size_t)length ? held : (size_t)length;
            memcpy(buffer, radio->hls.held + radio->hls.held_offset, take);
            radio->hls.held_offset += take;
            if (radio->hls.held_offset == radio->hls.held_length) {
                heap_caps_free(radio->hls.held);
                radio->hls.held = NULL;
                radio->hls.held_length = 0U;
                radio->hls.held_offset = 0U;
            }
            return (int)take;
        }
        if (radio->hls.lead_offset < radio->hls.lead_length) {
            const size_t held = radio->hls.lead_length - radio->hls.lead_offset;
            const size_t take = held < (size_t)length ? held : (size_t)length;
            memcpy(buffer, radio->hls.lead + radio->hls.lead_offset, take);
            radio->hls.lead_offset += take;
            return (int)take;
        }

        if (!radio->hls.segment_open) {
            if ((uint32_t)((xTaskGetTickCount() - radio->hls.last_segment) *
                           portTICK_PERIOD_MS) >= RADIO_HLS_STALL_TIMEOUT_MS) {
                ESP_LOGW(TAG, "HLS published no segment for %u ms", RADIO_HLS_STALL_TIMEOUT_MS);
                return -1;
            }
            if (!radio->hls.request_sent) {
                const esp_err_t err = radio_hls_send_next(radio);
                if (err == ESP_ERR_NOT_FOUND) {
                    // Nothing published yet. Only a starved decoder waits;
                    // anyone else returns to decoding what it already has.
                    if (!blocking) return 0;
                    vTaskDelay(pdMS_TO_TICKS(50));
                    continue;
                }
                if (err != ESP_OK) return -1;
            }
            // The reply is worth waiting for only when there is nothing left
            // to decode. Otherwise return empty-handed and let the loop spend
            // the round trip on the backlog - which is the point of sending
            // the request ahead of needing it.
            if (!radio_hls_response_ready(radio, blocking ? 50U : 0U)) {
                if (!blocking) return 0;
                continue;
            }
            const esp_err_t err = radio_hls_collect(radio);
            if (err == ESP_ERR_NOT_FOUND) continue;
            if (err != ESP_OK) return -1;
            // Round again so the bytes held back from the ID3 test go out
            // first. Read straight on, they followed the segment's first
            // chunk: one spoilt frame in bare ADTS, which the decoder rode
            // over unheard, but the PAT itself in a transport stream.
            continue;
        }

        const int received = blocking ? radio_http_read_blocking(radio, buffer, length)
                                      : radio_hls_read_topup(radio, buffer, length);
        if (received > 0) return received;
        if (received < 0) {
            // A segment that dies mid-download is not a dead stream: drop the
            // connection and move on, the next segment is a separate request.
            ESP_LOGW(TAG, "HLS segment read failed; advancing");
            radio->hls.segment_open = false;
            radio->hls.request_sent = false;
            esp_http_client_close(radio->http);
            continue;
        }
        if (!esp_http_client_is_complete_data_received(radio->http)) {
            // A top-up reading nothing means only that the socket is quiet.
            if (!blocking) return 0;
            // A blocking read reaching zero is different: it waits for data
            // and returns zero only when the transport closed, so the body
            // ended short. Retrying would spin the task forever on a segment
            // that has no more bytes to give.
            ESP_LOGW(TAG, "HLS segment truncated; advancing");
            radio->hls.segment_open = false;
            radio->hls.request_sent = false;
            esp_http_client_close(radio->http);
            continue;
        }
        // Body complete. Leave the connection alone - keep-alive is what makes
        // the next segment cost a request instead of a handshake.
        radio->hls.segment_open = false;
    }
}

/* The segments' bytes as the decoder wants them: as they are for bare ADTS,
 * the audio taken out of the packets for a transport stream. */
static int radio_hls_read(internet_radio_context_t *radio, uint8_t *buffer, int length,
                          bool blocking)
{
    struct radio_hls_ts *ts = radio->hls.ts;
    if (ts == NULL) return radio_hls_read_raw(radio, buffer, length, blocking);
    if (length <= 0) return 0;
    for (;;) {
        if (ts->audio_offset < ts->audio_length) {
            const size_t held = ts->audio_length - ts->audio_offset;
            const size_t take = held < (size_t)length ? held : (size_t)length;
            memcpy(buffer, ts->audio + ts->audio_offset, take);
            ts->audio_offset += take;
            return (int)take;
        }
        if (ts->raw_offset < ts->raw_length) {
            size_t consumed = 0U;
            ts->audio_length =
                ts_demux_feed(&ts->demux, ts->raw + ts->raw_offset,
                              ts->raw_length - ts->raw_offset, &consumed, ts->audio,
                              sizeof(ts->audio));
            ts->audio_offset = 0U;
            ts->raw_offset += consumed;
            const bool mpeg_audio = ts->demux.stream_type == TS_STREAM_TYPE_MPEG1_AUDIO ||
                                    ts->demux.stream_type == TS_STREAM_TYPE_MPEG2_AUDIO;
            if (!ts->warned_codec && ts->demux.stream_type != TS_STREAM_TYPE_NONE &&
                mpeg_audio != (radio->stream_format == RADIO_STREAM_FORMAT_MP3)) {
                // A PMT that changed its mind after the probe read the first.
                ts->warned_codec = true;
                ESP_LOGW(TAG, "HLS transport stream now carries stream type 0x%02x",
                         (unsigned int)ts->demux.stream_type);
            }
            continue;
        }
        // Packet and table bytes alone give the decoder nothing, so an empty
        // result here is a reason to read on, not to return.
        const int received = radio_hls_read_raw(radio, ts->raw, (int)sizeof(ts->raw), blocking);
        if (received <= 0) return received;
        ts->raw_length = (size_t)received;
        ts->raw_offset = 0U;
    }
}

static esp_err_t radio_stream_open(internet_radio_context_t *radio, const char *url)
{
    if (hls_url_is_playlist(url)) {
        return radio_hls_start(radio, url);
    }
    radio_hls_stop(radio);
    return radio_http_open(radio, url);
}

static void radio_stream_close(internet_radio_context_t *radio)
{
    radio_http_close(radio);
    radio_hls_stop(radio);
}

/* Whether there is a connection to read from. False between a pause closing
 * one and the resume reopening it, which is the only moment the decode loop
 * has to tell apart - a chain playing out the tail of a finished track still
 * has its connection, it simply has nothing left to give. */
static bool radio_stream_is_open(const internet_radio_context_t *radio)
{
    return radio->http != NULL || radio->hls.active;
}

static int radio_stream_read_blocking(internet_radio_context_t *radio, uint8_t *buffer,
                                      int length)
{
    if (radio->hls.active) return radio_hls_read(radio, buffer, length, true);
    return radio_http_read_blocking(radio, buffer, length);
}

static int radio_stream_read_ready(internet_radio_context_t *radio, uint8_t *buffer, int length,
                                   uint32_t budget_ms)
{
    if (radio->hls.active) return radio_hls_read(radio, buffer, length, false);
    return radio_http_read_ready(radio, buffer, length, budget_ms);
}

/* Says the station is being reconnected and takes the output down, the way a
 * reconnect always has - so the screen says why it is silent, and the output
 * starts again cleanly once there is something to play. False when the
 * station was stopped or paused meanwhile. */
static bool radio_show_reconnecting(internet_radio_context_t *radio)
{
    xSemaphoreTake(radio->direct_io_mutex, portMAX_DELAY);
    if (atomic_load_explicit(&radio->direct_stop_requested, memory_order_acquire) ||
        atomic_load_explicit(&radio->direct_paused, memory_order_acquire)) {
        xSemaphoreGive(radio->direct_io_mutex);
        return false;
    }
    (void)radio_status_apply(radio, INTERNET_RADIO_EVENT_FAILURE);
    (void)radio_sync_output(radio);
    radio->output_started = false;
    /* The first sound out is what says "playing" again. A reconnect in line
     * reopens through radio_stream_reset_status, which clears this anyway; a
     * station back from the background one comes in on its own client, and
     * with this left set the screen read "Reconnecting..." over the music
     * for as long as it played. */
    radio->output_logged = false;
    xSemaphoreGive(radio->direct_io_mutex);
    return true;
}

static bool radio_direct_reconnect(internet_radio_context_t *radio)
{
    internet_radio_status_t status;
    internet_radio_get_status(&status);
    if (status.station_index >= radio->catalog->count ||
        atomic_load_explicit(&radio->direct_stop_requested, memory_order_acquire) ||
        atomic_load_explicit(&radio->direct_paused, memory_order_acquire)) {
        return false;
    }

    if (!radio_show_reconnecting(radio)) return false;

    radio_stream_close(radio);
    radio_decoder_reset(radio->decoder);
    const char *url = radio->catalog->entries[status.station_index].url;
    /* Until it answers or somebody stops it (internet_radio_state.h): the
     * wait between tries is interruptible, and a try itself is bounded by the
     * client's timeout. Only a stop, a pause or a state that is no longer
     * ours ends this without a stream. */
    for (uint32_t attempt = 0U;; ++attempt) {
        if (!radio_delay_interruptible(radio, attempt == 0U ? RADIO_HTTP_RECONNECT_DELAY_MS
                                                            : internet_radio_reconnect_delay_ms(attempt - 1U))) {
            return false;
        }
        if (!radio_status_apply(radio, INTERNET_RADIO_EVENT_RETRY)) {
            return false;
        }
        const esp_err_t err = radio_stream_open(radio, url);
        if (err == ESP_OK) {
            ESP_LOGI(TAG, "HTTP stream reconnected on attempt %u", (unsigned int)attempt + 1U);
            return true;
        }
        if (atomic_load_explicit(&radio->direct_stop_requested, memory_order_acquire) ||
            atomic_load_explicit(&radio->direct_paused, memory_order_acquire)) {
            return false;
        }
        if (!radio_status_apply(radio, INTERNET_RADIO_EVENT_FAILURE)) {
            return false;
        }
        ESP_LOGW(TAG, "HTTP reconnect attempt %u failed: %s; next in %u ms",
                 (unsigned int)attempt + 1U, esp_err_to_name(err),
                 (unsigned int)internet_radio_reconnect_delay_ms(attempt));
    }
}

/* Moves a chain source on to its next track: ask for a link, reset the
 * decoder, open it. Unlike a reconnect this is not a failure, so the state
 * stays PLAYING and the screen shows a new title rather than "reconnecting".
 *
 * The link is fetched here, on the decode task, because it expires in about a
 * minute - fetching it in advance would mean holding a link that dies while
 * the previous track is still playing. It costs three API calls, which the
 * backlog this runs at the end of is there to cover. */
/* Reopens the track a pause closed, at the byte it stopped on.
 *
 * The link is asked for again rather than kept: a signed link is short-lived,
 * and after a pause of any length the one that was playing has usually
 * expired. What comes back names the same track - that is the whole point of
 * a separate source from the one that hands out the next one.
 *
 * The output counters are carried across for the reason radio_direct_advance
 * gives: the I2S channel is still running, and starting a running channel
 * fails in a way the decode task treats as fatal.
 *
 * A server that ignores the Range answers 200 and starts the track again;
 * radio->range_granted says which happened, and the caller throws its backlog
 * away when the answer is no. */
static bool radio_direct_resume_track(internet_radio_context_t *radio)
{
    if (radio->track_reopen == NULL) {
        ESP_LOGW(TAG, "no way to reopen the track; moving on");
        return false;
    }
    const char *url = radio->track_reopen();
    if (url == NULL) {
        ESP_LOGW(TAG, "the track could not be resolved again");
        return false;
    }
    const bool output_was_started = radio->output_started;
    const bool output_was_logged = radio->output_logged;
    const uint32_t output_rate = radio->output_sample_rate;
    const size_t played_bytes = radio->pcm_bytes;
    const size_t played_blocks = radio->pcm_blocks;
    const size_t resume_offset = radio->track_offset;
    taskENTER_CRITICAL(&s_status_lock);
    const uint64_t track_bytes = radio->track_pcm_bytes;
    taskEXIT_CRITICAL(&s_status_lock);
    radio->range_offset = resume_offset;
    const esp_err_t err = radio_stream_open(radio, url);
    radio->range_offset = 0U;
    radio->output_started = output_was_started;
    radio->output_logged = output_was_logged;
    radio->output_sample_rate = output_rate;
    radio->pcm_bytes = played_bytes;
    radio->pcm_blocks = played_blocks;
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "the track did not reopen: %s", esp_err_to_name(err));
        return false;
    }
    // The open reset the counter to zero; the body it returned starts where
    // the pause stopped, unless the Range was refused.
    radio->track_offset = radio->range_granted ? resume_offset : 0U;
    if (radio->range_granted) {
        taskENTER_CRITICAL(&s_status_lock);
        radio->track_pcm_bytes = track_bytes;
        taskEXIT_CRITICAL(&s_status_lock);
    }
    ESP_LOGI(TAG, "resumed the track at %u bytes%s", (unsigned int)resume_offset,
             radio->range_granted ? "" : " - the server ignored it and started over");
    return true;
}

/* Jumps within the track: reopens it at the byte that far into it, the way a
 * resume after a pause does. The byte is the time's share of the file, which
 * for a constant bitrate is the time to within the tag at its head - an
 * ID3v2 picture moves the landing by its own length at most.
 *
 * False when the track would not reopen; the caller then treats it as one
 * that dropped and would not come back. */
static bool radio_direct_seek(internet_radio_context_t *radio, uint32_t seconds,
                              uint32_t total_seconds)
{
    taskENTER_CRITICAL(&s_status_lock);
    const size_t total_bytes = radio->track_total_bytes;
    taskEXIT_CRITICAL(&s_status_lock);
    if (total_bytes == 0U || total_seconds == 0U) return true;
    // Somewhere before the end, or the reopen would ask for nothing at all.
    if (seconds >= total_seconds) seconds = total_seconds - 1U;
    const size_t offset = (size_t)(((uint64_t)total_bytes * seconds) / total_seconds);
    radio_reopen_drop(radio);
    radio_stream_close(radio);
    radio->track_offset = offset;
    if (!radio_direct_resume_track(radio)) return false;
    /* The position counts from the PCM that went out, so it is set to the
     * time jumped to - or to the start, when the server ignored the Range
     * and is sending the track over. */
    const uint64_t pcm_bytes =
        radio->range_granted ? (uint64_t)seconds * radio->output_sample_rate *
                                   AUDIO_CHANNEL_COUNT * (AUDIO_BITS_PER_SAMPLE / 8U)
                             : 0U;
    taskENTER_CRITICAL(&s_status_lock);
    radio->track_pcm_bytes = pcm_bytes;
    taskEXIT_CRITICAL(&s_status_lock);
    ESP_LOGI(TAG, "jumped to %u s of %u: byte %u of %u", (unsigned int)seconds,
             (unsigned int)total_seconds, (unsigned int)offset, (unsigned int)total_bytes);
    return true;
}

static bool radio_direct_advance(internet_radio_context_t *radio)
{
    // A jump asked for in the track that ended is not one for the next.
    taskENTER_CRITICAL(&s_status_lock);
    radio->seek_pending = false;
    taskEXIT_CRITICAL(&s_status_lock);
    if (radio->track_source == NULL) return false;

    for (unsigned int attempt = 0U; attempt < RADIO_HTTP_CONNECT_RETRIES; ++attempt) {
        if (atomic_load_explicit(&radio->direct_stop_requested, memory_order_acquire)) {
            return false;
        }
        if (attempt > 0U && !radio_delay_interruptible(radio, RADIO_HTTP_RECONNECT_DELAY_MS)) {
            return false;
        }
        char title[INTERNET_RADIO_TITLE_MAX_LEN];
        title[0] = '\0';
        const char *url = radio->track_source(title, sizeof(title));
        if (url == NULL) {
            ESP_LOGW(TAG, "no next track on attempt %u/%u", attempt + 1U,
                     RADIO_HTTP_CONNECT_RETRIES);
            continue;
        }
        radio_stream_close(radio);
        radio_decoder_reset(radio->decoder);
        /* Opening a stream resets what the output has done so far, which is
         * right for a new station and wrong here: the I2S channel is still
         * running and must keep running, or there would be a gap between
         * every pair of tracks. Starting an already-started channel fails
         * with ESP_ERR_INVALID_STATE, and the decode task treats a failed
         * PCM write as fatal - so this is not cosmetic, it is the difference
         * between a chain that plays on and one that dies on track two. */
        const bool output_was_started = radio->output_started;
        const bool output_was_logged = radio->output_logged;
        const uint32_t output_rate = radio->output_sample_rate;
        const size_t played_bytes = radio->pcm_bytes;
        const size_t played_blocks = radio->pcm_blocks;
        const esp_err_t err = radio_stream_open(radio, url);
        radio->output_started = output_was_started;
        radio->output_logged = output_was_logged;
        radio->output_sample_rate = output_rate;
        /* Kept for the same reason: the health report measures PCM against
         * elapsed time, and a counter that restarts mid-window underflows
         * into a meaningless percentage. */
        radio->pcm_bytes = played_bytes;
        radio->pcm_blocks = played_blocks;
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "next track did not open on attempt %u/%u: %s", attempt + 1U,
                     RADIO_HTTP_CONNECT_RETRIES, esp_err_to_name(err));
            continue;
        }
        /* After the open, which resets the status line the stream reports. */
        radio_set_title(radio, title);
        return true;
    }
    return false;
}

static void radio_load_catalog(internet_radio_context_t *radio)
{
    FILE *file = fopen(STATION_CATALOG_PATH, "r");
    if (file == NULL) {
        radio->catalog->count = 0;
        ESP_LOGW(TAG, "station catalog unavailable: %s", STATION_CATALOG_PATH);
        return;
    }
    char *text = malloc(RADIO_CATALOG_BUFFER_SIZE);
    if (text == NULL) {
        fclose(file);
        radio->catalog->count = 0;
        ESP_LOGE(TAG, "station catalog allocation failed");
        return;
    }
    const size_t bytes_read = fread(text, 1, RADIO_CATALOG_BUFFER_SIZE - 1, file);
    const bool complete = feof(file) != 0;
    fclose(file);
    if (!complete) {
        free(text);
        radio->catalog->count = 0;
        ESP_LOGE(TAG, "station catalog is too large or unreadable");
        return;
    }
    text[bytes_read] = '\0';
    (void)station_catalog_load_text(text, radio->catalog);
    /* Only as a last resort, when the file gave nothing: an empty or
     * unreadable-but-present catalog would otherwise leave the device with
     * no station to play, so it keeps one built in. A curated list is left
     * exactly as written - a user with 38 stations was surprised to find 39,
     * this station appended to every catalog since it seeded the AAC decoder
     * when that support was new. */
    if (radio->catalog->count == 0 &&
        station_catalog_append_if_missing(radio->catalog, &s_europa_plus_station)) {
        ESP_LOGI(TAG, "empty catalog; added the built-in station");
    }
    free(text);
    ESP_LOGI(TAG, "loaded %u internet radio stations", (unsigned int)radio->catalog->count);
}

esp_err_t internet_radio_catalog_replace(const char *text, size_t length, size_t *out_count,
                                         bool *out_active_station_removed)
{
    if (out_active_station_removed != NULL) {
        *out_active_station_removed = false;
    }
    if (!s_radio.initialized || text == NULL || length == 0U || length >= RADIO_CATALOG_BUFFER_SIZE) {
        return ESP_ERR_INVALID_ARG;
    }

    char *buffer = malloc(length + 1U);
    if (buffer == NULL) {
        return ESP_ERR_NO_MEM;
    }
    memcpy(buffer, text, length);
    buffer[length] = '\0';

    station_catalog_t *parsed = heap_caps_malloc(sizeof(station_catalog_t),
                                                 MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (parsed == NULL) {
        parsed = heap_caps_malloc(sizeof(station_catalog_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }
    if (parsed == NULL) {
        free(buffer);
        return ESP_ERR_NO_MEM;
    }
    (void)station_catalog_load_text(buffer, parsed);

    bool has_content = false;
    for (size_t index = 0U; index < length; ++index) {
        if (!isspace((unsigned char)buffer[index])) {
            has_content = true;
            break;
        }
    }
    if (parsed->count == 0U && has_content) {
        ESP_LOGW(TAG, "playlist replace rejected: no valid station lines found");
        free(buffer);
        heap_caps_free(parsed);
        return ESP_ERR_INVALID_ARG;
    }

    FILE *file = fopen(STATION_CATALOG_TEMP_PATH, "w");
    if (file == NULL) {
        free(buffer);
        heap_caps_free(parsed);
        return ESP_FAIL;
    }
    const bool write_ok = fwrite(buffer, 1, length, file) == length;
    const bool close_ok = fclose(file) == 0;
    free(buffer);
    if (!write_ok || !close_ok) {
        (void)unlink(STATION_CATALOG_TEMP_PATH);
        heap_caps_free(parsed);
        return ESP_FAIL;
    }
    if (rename(STATION_CATALOG_TEMP_PATH, STATION_CATALOG_PATH) != 0) {
        (void)unlink(STATION_CATALOG_TEMP_PATH);
        heap_caps_free(parsed);
        return ESP_FAIL;
    }

    // Install the new catalog and, if a station is currently playing,
    // re-resolve its index by URL so status/list highlighting stays correct
    // even if the save reordered or removed entries ahead of it.
    //
    // Only the status bookkeeping runs under s_status_lock. The catalog copy
    // (35 KB) and the URL search must stay outside it: taskENTER_CRITICAL
    // disables interrupts on this core, and holding it that long starves the
    // I2S DMA and Wi-Fi ISRs. Readers of s_radio.catalog
    // (internet_radio_station_at() and friends) do not take this lock anyway:
    // the entries array is fixed-size and never reallocated, so a concurrent
    // read during the copy can at worst observe a torn (mixed old/new)
    // station name/url for a single UI refresh, never an out-of-bounds
    // access. That is accepted as a minor, self-correcting cosmetic race
    // rather than full read-side thread-safety.
    taskENTER_CRITICAL(&s_status_lock);
    const size_t playing_index = s_radio.status.station_index;
    taskEXIT_CRITICAL(&s_status_lock);

    char playing_url[STATION_CATALOG_URL_MAX_LEN] = {0};
    bool was_playing = false;
    if (playing_index < s_radio.catalog->count) {
        snprintf(playing_url, sizeof(playing_url), "%s",
                 s_radio.catalog->entries[playing_index].url);
        was_playing = true;
    }

    *s_radio.catalog = *parsed;
    heap_caps_free(parsed);
    size_t new_index = SIZE_MAX;
    if (was_playing) {
        (void)station_catalog_find_by_url(s_radio.catalog, playing_url, &new_index);
    }
    const size_t resulting_count = s_radio.catalog->count;

    // Publish the re-resolved index, unless another task switched stations
    // while the catalog was being installed - that newer choice wins.
    bool must_stop_playing = false;
    taskENTER_CRITICAL(&s_status_lock);
    if (was_playing && s_radio.status.station_index == playing_index) {
        s_radio.status.station_index = new_index;
        must_stop_playing = new_index == SIZE_MAX;
    }
    taskEXIT_CRITICAL(&s_status_lock);

    // Stopping is left to the caller: internet_radio_stop() blocks for up to
    // RADIO_DIRECT_STOP_TIMEOUT_MS waiting for the decoder task, and this
    // function runs on the single esp_http_server worker task, which would
    // stall every other HTTP request and WebSocket broadcast meanwhile.
    if (must_stop_playing) {
        ESP_LOGW(TAG, "playing station removed from playlist; stop requested");
    }
    if (out_active_station_removed != NULL) {
        *out_active_station_removed = must_stop_playing;
    }
    if (out_count != NULL) {
        *out_count = resulting_count;
    }
    ESP_LOGI(TAG, "playlist replaced: %u stations", (unsigned int)resulting_count);
    return ESP_OK;
}

/* What levelling learned per station (station_levels.h), in PSRAM: NULL when
 * there was none to spare, and stations then start unmeasured every time.
 * Only the control side touches it - starting and stopping run there, and so
 * does the write. */
static station_levels_t *s_levels;
static uint32_t s_level_key;
static bool s_level_keyed;

/* The station that is ending keeps what was measured for it, if there is
 * anything new: only an estimate from 20 s of sound (audio_level.h's keep),
 * and one that moved by less than half a decibel is not worth a write to
 * flash. Flicking through stations leaves what each had before alone. */
static void radio_level_keep(void)
{
    if (!s_level_keyed || s_levels == NULL) return;
    s_level_keyed = false;
    audio_level_status_t status;
    board_audio_level_status(&status);
    if (!status.keep) return;
    if (!station_levels_note(s_levels, s_level_key, status.loudness)) return;
    if (station_levels_save(s_levels, STATION_LEVELS_PATH)) {
        ESP_LOGI(TAG, "level of station %08lx kept: %.1f LUFS (%.1f dB)",
                 (unsigned long)s_level_key, (double)status.loudness, (double)status.wanted_db);
    } else {
        ESP_LOGW(TAG, "could not save %s", STATION_LEVELS_PATH);
    }
}

/* A station starts at what it was found to need before. A chain - a Yandex
 * station, a media server's album - is a different recording every track and
 * keeps nothing: the rotor says per track where each starts (it has the
 * service's own measurement), and a media server's tracks are measured as
 * they go from where the source began. Nothing is said here for a chain, then
 * - the rotor's word for the first track came before this, when the chain
 * asked it for a link, and a fresh start here would undo it. */
static void radio_level_begin(const char *url, bool track_chain)
{
    radio_level_keep();
    if (track_chain) return;
    if (s_levels == NULL) {
        board_audio_level_begin(0.0f, false, false);
        return;
    }
    s_level_key = station_levels_key(url);
    s_level_keyed = true;
    float lufs = 0.0f;
    const bool remembered = station_levels_find(s_levels, s_level_key, &lufs);
    // Against today's target, whatever it was when the loudness was kept.
    const float db = remembered ? audio_level_correction_db(lufs) : 0.0f;
    const int nudge = station_levels_nudge(s_levels, s_level_key);
    if (remembered || nudge != 0) {
        ESP_LOGI(TAG, "level of station %08lx: %.1f LUFS, %.1f dB%s, nudge %+d dB",
                 (unsigned long)s_level_key, (double)lufs, (double)db,
                 remembered ? ", remembered" : "", nudge);
    }
    board_audio_level_begin(db, remembered, false);
    board_audio_level_offer_nudge(true, nudge);
}

bool internet_radio_set_level_nudge(int nudge_db)
{
    if (!s_level_keyed || s_levels == NULL) return false;
    if (nudge_db > AUDIO_LEVEL_NUDGE_LIMIT_DB) nudge_db = AUDIO_LEVEL_NUDGE_LIMIT_DB;
    if (nudge_db < -AUDIO_LEVEL_NUDGE_LIMIT_DB) nudge_db = -AUDIO_LEVEL_NUDGE_LIMIT_DB;
    board_audio_level_offer_nudge(true, nudge_db);
    /* Written at once, unlike the measurement: it is a step at a time by
     * hand, so a few writes at most, and a board switched off at the wall
     * straight after would otherwise forget what was just set by ear. */
    if (!station_levels_set_nudge(s_levels, s_level_key, nudge_db)) return true;
    if (station_levels_save(s_levels, STATION_LEVELS_PATH)) {
        ESP_LOGI(TAG, "level of station %08lx: nudge %+d dB kept", (unsigned long)s_level_key, nudge_db);
    } else {
        ESP_LOGW(TAG, "could not save %s", STATION_LEVELS_PATH);
    }
    return true;
}

esp_err_t internet_radio_init(void)
{
    if (s_radio.initialized) return ESP_OK;
    /* A non-blocking stream socket (radio_http_stop_blocking) makes every
     * partly arrived TLS record a "read error" to esp-tls's transport and a
     * warning to the HTTP client - several a second on a healthy stream. Both
     * are said again where they matter: a real read failure by esp-tls under
     * its own tag and by this file, a failed request by its caller. */
    esp_log_level_set("transport_base", ESP_LOG_NONE);
    esp_log_level_set("HTTP_CLIENT", ESP_LOG_ERROR);
    // Without it a dropped station reconnects in line, as it always did.
    s_radio.stream_url = heap_caps_calloc(1, STATION_CATALOG_URL_MAX_LEN + 1U,
                                          MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    // Without it a track is picked up through a fresh link every time.
    s_radio.track_direct_url = heap_caps_calloc(1, RADIO_HLS_URL_MAX,
                                                MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_radio.direct_done = xSemaphoreCreateBinary();
    if (s_radio.direct_done == NULL) {
        return ESP_ERR_NO_MEM;
    }
    s_radio.direct_io_mutex = xSemaphoreCreateMutex();
    if (s_radio.direct_io_mutex == NULL) {
        vSemaphoreDelete(s_radio.direct_done);
        s_radio.direct_done = NULL;
        return ESP_ERR_NO_MEM;
    }
    s_radio.catalog = heap_caps_calloc(1U, sizeof(station_catalog_t),
                                       MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (s_radio.catalog == NULL) {
        // A board without PSRAM, or one that has run out of it. The table is
        // the whole station list, so there is nothing to fall back to.
        s_radio.catalog = heap_caps_calloc(1U, sizeof(station_catalog_t),
                                           MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }
    if (s_radio.catalog == NULL) {
        vSemaphoreDelete(s_radio.direct_io_mutex);
        s_radio.direct_io_mutex = NULL;
        vSemaphoreDelete(s_radio.direct_done);
        s_radio.direct_done = NULL;
        ESP_LOGE(TAG, "station catalog allocation failed (%u bytes)",
                 (unsigned int)sizeof(station_catalog_t));
        return ESP_ERR_NO_MEM;
    }
    taskENTER_CRITICAL(&s_status_lock);
    s_radio.status.state = INTERNET_RADIO_STATE_STOPPED;
    s_radio.status.station_index = SIZE_MAX;
    /* Empty rather than a placeholder: before the first station there is
     * nothing to name, and a non-empty string here was handed to everyone who
     * reads the status as if it were a station - the page showed it as the
     * title while the panel was showing the list. */
    s_radio.status.station[0] = '\0';
    taskEXIT_CRITICAL(&s_status_lock);
    radio_load_catalog(&s_radio);
    s_levels = heap_caps_malloc(sizeof(*s_levels), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (s_levels != NULL) station_levels_load(s_levels, STATION_LEVELS_PATH);
    ESP_RETURN_ON_ERROR(radio_sync_output(&s_radio), TAG, "disable idle I2S output failed");
    s_radio.initialized = true;
    return ESP_OK;
}

esp_err_t internet_radio_start(void)
{
    if (s_radio.catalog->count == 0U) return ESP_ERR_NOT_FOUND;
    return internet_radio_start_station_index(0U) ? ESP_OK : ESP_FAIL;
}

bool internet_radio_start_saved_station(void)
{
    size_t index;
    /* The top of the catalogue when nothing was saved, rather than nothing at
     * all. That is what ui_autoplay.c already promises - "with none, the radio
     * starts at the top of the catalogue" - and what this refused to do, in
     * silence, to a caller that discards the answer.
     *
     * There is no saved station on a device whose settings.csv has just been
     * replaced by a data flash, nor on one whose saved station has since been
     * removed from the list. On both, autoplay opened the player screen and
     * left it saying "stopped", and every press of the encoder after that
     * decided START_SAVED and died here: the press reached the command, the
     * command reached the executor, and the executor had nothing to start. A
     * control that means "play" has to play something. */
    if (!internet_radio_saved_station_index(&index)) {
        if (!s_radio.initialized || s_radio.catalog->count == 0U) return false;
        index = 0U;
    }
    return internet_radio_start_station_index(index);
}

bool internet_radio_saved_station_index(size_t *index)
{
    char url[STATION_CATALOG_URL_MAX_LEN];
    return index != NULL && s_radio.initialized && s_radio.catalog->count > 0U &&
           station_resume_load_last_url(STATION_SETTINGS_PATH, url, sizeof(url)) &&
           station_catalog_find_by_url(s_radio.catalog, url, index);
}

/* Brings whatever was playing to a halt before something else starts. Both
 * branches exist because a source can be stopped without its task ever having
 * been created - a station that failed to open leaves the state machine out of
 * STOPPED with nothing running. */
static bool radio_stop_previous(void)
{
    taskENTER_CRITICAL(&s_status_lock);
    const bool have_direct_task = s_radio.direct_task != NULL;
    taskEXIT_CRITICAL(&s_status_lock);
    if (have_direct_task) {
        const esp_err_t stop_result = internet_radio_stop();
        if (stop_result != ESP_OK) {
            ESP_LOGE(TAG, "cannot start: previous decoder did not stop (%s)",
                     esp_err_to_name(stop_result));
            return false;
        }
        return true;
    }
    internet_radio_status_t previous_status;
    internet_radio_get_status(&previous_status);
    if (previous_status.state != INTERNET_RADIO_STATE_STOPPED) {
        if (internet_radio_stop() != ESP_OK) {
            ESP_LOGE(TAG, "cannot start: previous stream did not stop");
            return false;
        }
    }
    return true;
}

/* The half of starting that is the same for a catalog station and for a chain
 * of tracks: open the URL, create the decoder the answer calls for, and hand
 * both to the decode task.
 *
 * `station_index` is SIZE_MAX for a chain, which has no place in the catalog -
 * and that is also what keeps radio_direct_reconnect() from trying to reopen a
 * chain by index. */
static bool radio_start_stream(const char *url, const char *name, size_t station_index,
                               bool track_chain)
{
    const radio_stream_format_t stream_format = radio_stream_format_from_url(url);
    // Cut on a letter: snprintf() cut a chain's long Russian name mid-letter
    // and the screen drew the half as a stray glyph.
    char station[sizeof(s_radio.status.station)];
    (void)icy_metadata_text_to_utf8(name, station, sizeof(station));
    taskENTER_CRITICAL(&s_status_lock);
    const bool started = internet_radio_state_apply(&s_radio.status.state,
                                                     INTERNET_RADIO_EVENT_START);
    if (started) {
        s_radio.status.station_index = station_index;
        memcpy(s_radio.status.station, station, sizeof(station));
        s_radio.status.title[0] = '\0';
        s_radio.cover_url[0] = '\0';
    }
    taskEXIT_CRITICAL(&s_status_lock);
    if (!started) return false;
    radio_level_begin(url, track_chain);
    s_radio.track_chain = track_chain;
    atomic_store_explicit(&s_radio.skip_requested, false, memory_order_release);
    taskENTER_CRITICAL(&s_status_lock);
    s_radio.seek_pending = false;
    taskEXIT_CRITICAL(&s_status_lock);
    s_radio.stream_format = stream_format;
    if (s_radio.stream_url != NULL) {
        snprintf(s_radio.stream_url, STATION_CATALOG_URL_MAX_LEN + 1U, "%s", url);
    }
    // Clear the stop flag before opening, not after. internet_radio_stop() has
    // already waited for the previous task to exit, so what is left here is a
    // stale true - and opening an HLS station reads a playlist over the
    // network, which honours the flag and would abort every attempt.
    atomic_store_explicit(&s_radio.direct_stop_requested, false, memory_order_release);
    atomic_store_explicit(&s_radio.direct_paused, false, memory_order_release);
    esp_err_t err = ESP_FAIL;
    for (unsigned int attempt = 0U; attempt < RADIO_HTTP_CONNECT_RETRIES; ++attempt) {
        const int64_t began_us = esp_timer_get_time();
        err = radio_stream_open(&s_radio, url);
        if (err == ESP_OK) break;
        /* The retries are for a failure that came back at once - a reset, a
         * 5xx, a server that dropped the request - not for a host that did
         * not answer at all. This runs on the player's own task, and three
         * attempts at a dead host were thirty seconds during which no press
         * and no other station got through; the second and third attempts
         * ran after the listener had already chosen something else. An
         * attempt that spent its whole timeout waiting is the answer. */
        const int64_t spent_ms = (esp_timer_get_time() - began_us) / 1000;
        if (spent_ms >= RADIO_HTTP_CONNECT_GIVE_UP_MS) {
            ESP_LOGW(TAG, "HTTP connect took %lld ms and failed with %s; not retrying",
                     (long long)spent_ms, esp_err_to_name(err));
            break;
        }
        if (attempt + 1U < RADIO_HTTP_CONNECT_RETRIES) {
            ESP_LOGW(TAG, "HTTP connect retry %u/%u after %s",
                     attempt + 1U, RADIO_HTTP_CONNECT_RETRIES, esp_err_to_name(err));
            vTaskDelay(pdMS_TO_TICKS(500));
        }
    }
    if (err != ESP_OK) {
        (void)radio_status_apply(&s_radio, INTERNET_RADIO_EVENT_FATAL);
        (void)radio_sync_output(&s_radio);
        return false;
    }
    // radio_stream_open() has seen the response headers - or, for HLS, the
    // segment names - so the format may no longer be the one guessed from the
    // station URL. The decoder must follow that, not the guess.
    const radio_stream_format_t open_format = s_radio.stream_format;
    if (s_radio.direct_done != NULL) {
        (void)xSemaphoreTake(s_radio.direct_done, 0);
    }
    s_radio.decoder = radio_decoder_create(open_format);
    if (s_radio.decoder == NULL) {
        ESP_LOGE(TAG, "failed to create %s decoder",
                 radio_stream_format_codec_name(open_format));
        (void)radio_status_apply(&s_radio, INTERNET_RADIO_EVENT_FATAL);
        (void)radio_sync_output(&s_radio);
        radio_stream_close(&s_radio);
        return false;
    }
    ESP_LOGI(TAG, "decoder created: internal_free=%u largest_block=%u",
             (unsigned int)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
             (unsigned int)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL |
                                                            MALLOC_CAP_8BIT));
    TaskHandle_t direct_task_handle = NULL;
    /* 10 KB rather than 8: a chain source resolves its next track on this very
     * task, and that is three TLS handshakes deep inside the decode loop.
     * Measured least-seen headroom fell from 5660 to 2676 bytes the first time
     * a chain advanced, and a stack overflow here is a reboot, not a glitch.
     *
     * 16 KB rather than 10 since Opus: the Opus decoder keeps its working set
     * on the caller's stack, and the first Opus station overflowed 10 KB
     * within a frame of being named - a reboot loop, because the device comes
     * back up on the station it was playing. FLAC leaves about 4.9 KB free of
     * the 10, so the extra 6 KB is what Opus needs on top of the deepest path
     * anything else here takes.
     *
     * In PSRAM, like the cover decoder's stack, since 2026-09-19: on the
     * ILI9488 the panel driver's RGB666 band buffer leaves the largest free
     * internal block at 11 KB, and a 16 KB stack that has to be one piece of
     * internal RAM failed here on every station - "failed to create direct
     * decoder task", with the HTTP side already connected. Nothing on this task
     * writes flash (the resume point and the catalogue are written on the
     * control side), which is the one thing an external stack may not do. */
    if (xTaskCreatePinnedToCoreWithCaps(radio_direct_task, "radio_decode", 16384, &s_radio,
                                        6, &direct_task_handle, 1,
                                        MALLOC_CAP_SPIRAM) != pdPASS) {
        ESP_LOGE(TAG, "failed to create direct decoder task");
        radio_decoder_destroy(s_radio.decoder);
        s_radio.decoder = NULL;
        (void)radio_status_apply(&s_radio, INTERNET_RADIO_EVENT_FATAL);
        (void)radio_sync_output(&s_radio);
        radio_stream_close(&s_radio);
        return false;
    }
    taskENTER_CRITICAL(&s_status_lock);
    s_radio.direct_task = direct_task_handle;
    taskEXIT_CRITICAL(&s_status_lock);
    return true;
}

bool internet_radio_skip_track(void)
{
    if (!s_radio.initialized || !s_radio.track_chain) return false;
    internet_radio_status_t status;
    internet_radio_get_status(&status);
    /* Only while something is running. A skip on a stopped or failed chain
     * would set a flag no task is left to read, and the next start would then
     * throw away its own first track. */
    if (status.state != INTERNET_RADIO_STATE_PLAYING &&
        status.state != INTERNET_RADIO_STATE_PAUSED) {
        return false;
    }
    atomic_store_explicit(&s_radio.skip_requested, true, memory_order_release);
    return true;
}

bool internet_radio_track_seekable(void)
{
    if (!s_radio.initialized || !s_radio.track_chain || s_radio.track_reopen == NULL) {
        return false;
    }
    /* Formats that pick up at any byte: the decoder is reset at the landing
     * and finds the next frame by its sync word. FLAC and Ogg need their
     * headers first, which a byte in the middle does not have. */
    if (s_radio.stream_format != RADIO_STREAM_FORMAT_MP3 &&
        s_radio.stream_format != RADIO_STREAM_FORMAT_AAC) {
        return false;
    }
    taskENTER_CRITICAL(&s_status_lock);
    const internet_radio_state_t state = s_radio.status.state;
    const size_t total_bytes = s_radio.track_total_bytes;
    taskEXIT_CRITICAL(&s_status_lock);
    // Paused, the stream is closed and the resume has its own byte to go to.
    return state == INTERNET_RADIO_STATE_PLAYING && total_bytes > 0U;
}

bool internet_radio_seek_track(uint32_t seconds, uint32_t total_seconds)
{
    if (total_seconds == 0U || !internet_radio_track_seekable()) return false;
    taskENTER_CRITICAL(&s_status_lock);
    s_radio.seek_pending = true;
    s_radio.seek_seconds = seconds;
    s_radio.seek_total_seconds = total_seconds;
    taskEXIT_CRITICAL(&s_status_lock);
    return true;
}

bool internet_radio_start_track_chain(const char *display_name,
                                      internet_radio_track_source_fn source,
                                      internet_radio_track_reopen_fn reopen)
{
    if (!s_radio.initialized || source == NULL) return false;
    if (!radio_stop_previous()) return false;

    /* Claimed here, by the caller that is starting, every time. Whoever plays
     * last owns the seam; nothing is left installed from boot or from the
     * source before. */
    s_radio.track_source = source;
    s_radio.track_reopen = reopen;

    /* The first link is fetched before anything is opened, so a station that
     * cannot produce a track fails here rather than after the screen has
     * already switched to a player that will never start. */
    char title[INTERNET_RADIO_TITLE_MAX_LEN];
    title[0] = '\0';
    const char *url = s_radio.track_source(title, sizeof(title));
    if (url == NULL) {
        ESP_LOGE(TAG, "station %s produced no first track", display_name);
        return false;
    }
    if (!radio_start_stream(url, display_name, SIZE_MAX, true)) return false;
    radio_set_title(&s_radio, title);
    return true;
}

bool internet_radio_start_station_index(size_t index)
{
    if (!s_radio.initialized) return false;
    if (index >= s_radio.catalog->count) return false;
    if (!radio_stop_previous()) return false;
    if (!radio_start_stream(s_radio.catalog->entries[index].url,
                            s_radio.catalog->entries[index].name, index, false)) {
        return false;
    }
    (void)station_resume_save_last_url(STATION_SETTINGS_PATH,
                                       s_radio.catalog->entries[index].url);
    return true;
}

/* A URL that is in no catalogue, played once. The station index stays
 * SIZE_MAX, which is what keeps a reconnect from trying to reopen it by index
 * and what tells everything above that this is not one of the saved stations;
 * the resume point is left alone, so a test does not become what PLAY brings
 * back after a reboot. */
/* Whether any station names this picture. Asked when the playlist is saved,
 * to find the files nothing refers to any more. */
bool internet_radio_icon_in_use(const char *icon)
{
    if (!s_radio.initialized || icon == NULL || icon[0] == '\0') return false;
    bool used = false;
    for (size_t index = 0U; index < s_radio.catalog->count && !used; ++index) {
        used = strcmp(s_radio.catalog->entries[index].icon, icon) == 0;
    }
    return used;
}

bool internet_radio_test_stream(const char *url, const char *name)
{
    if (!s_radio.initialized || url == NULL || url[0] == '\0') return false;
    if (!radio_stop_previous()) return false;
    return radio_start_stream(url, name == NULL ? "" : name, SIZE_MAX, false);
}

esp_err_t internet_radio_stop(void)
{
    if (!s_radio.initialized) return ESP_ERR_INVALID_STATE;
    taskENTER_CRITICAL(&s_status_lock);
    const bool have_direct_task = s_radio.direct_task != NULL;
    taskEXIT_CRITICAL(&s_status_lock);
    if (have_direct_task) {
        atomic_store_explicit(&s_radio.direct_stop_requested, true, memory_order_release);
        atomic_store_explicit(&s_radio.direct_paused, false, memory_order_release);
        if (s_radio.direct_done == NULL ||
            xSemaphoreTake(s_radio.direct_done, pdMS_TO_TICKS(RADIO_DIRECT_STOP_TIMEOUT_MS)) != pdTRUE) {
            ESP_LOGW(TAG, "timed out waiting for direct decoder task to stop");
            return ESP_ERR_TIMEOUT;
        }
    }
    taskENTER_CRITICAL(&s_status_lock);
    (void)internet_radio_state_apply(&s_radio.status.state, INTERNET_RADIO_EVENT_STOP);
    s_radio.status.station_index = SIZE_MAX;
    /* What the stream called itself, and what it was playing, belong to the
     * stream that just ended. Left behind, they are what the rotor and the
     * file player would be labelled with after a source switch, since both
     * fall back on these fields when they have nothing of their own yet. A
     * station stopped on its own still shows its name - that one comes from
     * the playlist, not from here. */
    s_radio.status.station[0] = '\0';
    s_radio.status.title[0] = '\0';
    s_radio.cover_url[0] = '\0';
    /* Cleared only here, and only once the task has confirmed it is gone -
     * including when it had already ended on its own, in which case the
     * semaphore was waiting and the take above returned at once. */
    s_radio.direct_task = NULL;
    taskEXIT_CRITICAL(&s_status_lock);
    radio_level_keep();
    board_audio_level_offer_nudge(false, 0);
    const esp_err_t output_result = radio_sync_output(&s_radio);
    radio_http_close(&s_radio);
    return output_result;
}

esp_err_t internet_radio_pause(void)
{
    internet_radio_status_t status;
    internet_radio_get_status(&status);
    if (!s_radio.initialized || status.state != INTERNET_RADIO_STATE_PLAYING) {
        return ESP_ERR_INVALID_STATE;
    }
    taskENTER_CRITICAL(&s_status_lock);
    const bool direct_path = s_radio.direct_task != NULL;
    taskEXIT_CRITICAL(&s_status_lock);
    if (direct_path) {
        atomic_store_explicit(&s_radio.direct_paused, true, memory_order_release);
        xSemaphoreTake(s_radio.direct_io_mutex, portMAX_DELAY);
    } else {
        return ESP_ERR_INVALID_STATE;
    }
    const bool applied = radio_status_apply(&s_radio, INTERNET_RADIO_EVENT_PAUSE);
    const esp_err_t result = applied ? radio_sync_output(&s_radio) : ESP_ERR_INVALID_STATE;
    if (!applied) {
        atomic_store_explicit(&s_radio.direct_paused, false, memory_order_release);
    }
    if (direct_path) {
        xSemaphoreGive(s_radio.direct_io_mutex);
    }
    return result;
}

esp_err_t internet_radio_resume(void)
{
    internet_radio_status_t status;
    internet_radio_get_status(&status);
    if (!s_radio.initialized || status.state != INTERNET_RADIO_STATE_PAUSED) {
        return ESP_ERR_INVALID_STATE;
    }
    taskENTER_CRITICAL(&s_status_lock);
    const bool direct_path = s_radio.direct_task != NULL;
    taskEXIT_CRITICAL(&s_status_lock);
    if (direct_path) {
        xSemaphoreTake(s_radio.direct_io_mutex, portMAX_DELAY);
        s_radio.output_started = false;
        const bool applied = radio_status_apply(&s_radio, INTERNET_RADIO_EVENT_RESUME);
        if (applied) {
            atomic_store_explicit(&s_radio.direct_paused, false, memory_order_release);
        }
        xSemaphoreGive(s_radio.direct_io_mutex);
        return applied ? ESP_OK : ESP_ERR_INVALID_STATE;
    } else {
        return ESP_ERR_INVALID_STATE;
    }
}

void internet_radio_get_cover_url(char *url, size_t size)
{
    if (url == NULL || size == 0U) return;
    taskENTER_CRITICAL(&s_status_lock);
    snprintf(url, size, "%s", s_radio.cover_url);
    taskEXIT_CRITICAL(&s_status_lock);
}

void internet_radio_get_status(internet_radio_status_t *status)
{
    if (status == NULL) {
        return;
    }
    taskENTER_CRITICAL(&s_status_lock);
    *status = s_radio.status;
    taskEXIT_CRITICAL(&s_status_lock);
    status->buffer_percent = (uint8_t)atomic_load_explicit(&s_radio.input_fill_percent,
                                                           memory_order_relaxed);
}

bool internet_radio_track_elapsed(uint32_t *seconds)
{
    if (seconds == NULL) return false;
    taskENTER_CRITICAL(&s_status_lock);
    const internet_radio_state_t state = s_radio.status.state;
    const uint64_t bytes = s_radio.track_pcm_bytes;
    const uint32_t rate = s_radio.output_sample_rate;
    taskEXIT_CRITICAL(&s_status_lock);
    if (rate == 0U ||
        (state != INTERNET_RADIO_STATE_PLAYING && state != INTERNET_RADIO_STATE_PAUSED)) {
        return false;
    }
    *seconds = (uint32_t)(bytes / ((uint64_t)rate * AUDIO_CHANNEL_COUNT *
                                   (AUDIO_BITS_PER_SAMPLE / 8U)));
    return true;
}

size_t internet_radio_station_count(void)
{
    return s_radio.catalog->count;
}

const station_catalog_entry_t *internet_radio_station_at(size_t index)
{
    return index < s_radio.catalog->count ? &s_radio.catalog->entries[index] : NULL;
}

size_t internet_radio_current_station_index(void)
{
    size_t station_index;
    taskENTER_CRITICAL(&s_status_lock);
    station_index = s_radio.status.station_index;
    taskEXIT_CRITICAL(&s_status_lock);
    return station_index;
}
