#pragma once

#include <stddef.h>

#include "esp_err.h"

/* A catalogue search on the listener's Yandex account, for radio covers
 * (radio_cover.h): Deezer and iTunes lack much Russian music - Агутин's
 * "Песня о шофёре" was in neither on 2026-12-25 - and Yandex has it. The
 * API refuses a search without a token (HTTP 451 from outside Russia even
 * with one, so it is no use behind a VPN), so this works only once an
 * account is linked: ESP_ERR_INVALID_STATE otherwise.
 *
 * `text` is the words to look for; the answer's JSON goes into `response`,
 * for yandex_search_parse_tracks(). ESP_FAIL for an answer that is not a 200.
 * Blocking, with a TLS handshake: the caller needs the stack for one. */
esp_err_t yandex_search_tracks(const char *text, char *response, size_t response_size);
