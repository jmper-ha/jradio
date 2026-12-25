#include "yandex_search.h"

#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "yandex_api.h"

static const char *TAG = "yandex_search";

#define YANDEX_SEARCH_URL_MAX 640U

esp_err_t yandex_search_tracks(const char *text, char *response, size_t response_size)
{
    if (text == NULL || response == NULL || response_size == 0U) return ESP_ERR_INVALID_ARG;
    static const char k_hex[] = "0123456789ABCDEF";
    char url[YANDEX_SEARCH_URL_MAX];
    int at = snprintf(url, sizeof(url), "https://" YANDEX_API_HOST "/search?text=");
    for (const unsigned char *c = (const unsigned char *)text; *c != '\0'; ++c) {
        if ((size_t)at + 4U >= sizeof(url)) return ESP_ERR_INVALID_ARG;
        const bool plain = (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') ||
                           (*c >= '0' && *c <= '9') || *c == '-' || *c == '_' || *c == '.';
        if (plain) {
            url[at++] = (char)*c;
        } else {
            url[at++] = '%';
            url[at++] = k_hex[*c >> 4];
            url[at++] = k_hex[*c & 0x0FU];
        }
    }
    static const char k_tail[] = "&type=track&page=0&nocorrect=true";
    if ((size_t)at + sizeof(k_tail) > sizeof(url)) return ESP_ERR_INVALID_ARG;
    memcpy(url + at, k_tail, sizeof(k_tail));
    int status = 0;
    const esp_err_t err = yandex_api_get_url_with_token(url, response, response_size, &status);
    if (err != ESP_OK) return err;
    if (status != 200) {
        ESP_LOGW(TAG, "search answered HTTP %d", status);
        return ESP_FAIL;
    }
    return ESP_OK;
}
