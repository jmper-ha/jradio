#include "ui_dlna_fallback.h"

#include <string.h>

void ui_dlna_fallback_init(ui_dlna_fallback_t *fallback)
{
    memset(fallback, 0, sizeof(*fallback));
    fallback->back_to = AUDIO_SOURCE_NONE;
}

void ui_dlna_fallback_arm(ui_dlna_fallback_t *fallback, audio_source_t active, bool playing,
                          unsigned int revision)
{
    ui_dlna_fallback_init(fallback);
    if (!playing || active == AUDIO_SOURCE_NONE || active == AUDIO_SOURCE_DLNA) return;
    fallback->back_to = active;
    fallback->revision = revision;
}

void ui_dlna_fallback_cancel(ui_dlna_fallback_t *fallback)
{
    ui_dlna_fallback_init(fallback);
}

bool ui_dlna_fallback_armed(const ui_dlna_fallback_t *fallback)
{
    return fallback->back_to != AUDIO_SOURCE_NONE;
}

ui_dlna_fallback_failure_t ui_dlna_fallback_note(ui_dlna_fallback_t *fallback,
                                                 audio_source_t active, unsigned int revision,
                                                 bool searching, bool open, bool at_root,
                                                 size_t entry_count, uint32_t now_ms)
{
    if (!ui_dlna_fallback_armed(fallback) || fallback->failure != UI_DLNA_FALLBACK_NOTHING) {
        return UI_DLNA_FALLBACK_NOTHING;
    }
    if ((unsigned int)(revision - fallback->revision) < 2U || searching) {
        return UI_DLNA_FALLBACK_NOTHING;
    }
    if (active != AUDIO_SOURCE_DLNA) {
        // Chosen past it - the web, another key: not ours to undo.
        ui_dlna_fallback_cancel(fallback);
        return UI_DLNA_FALLBACK_NOTHING;
    }
    ui_dlna_fallback_failure_t failure = UI_DLNA_FALLBACK_NOTHING;
    if (!open) {
        failure = UI_DLNA_FALLBACK_NOT_FOUND;
    } else if (at_root && entry_count == 0U) {
        failure = UI_DLNA_FALLBACK_NOT_ANSWERING;
    }
    if (failure == UI_DLNA_FALLBACK_NOTHING) {
        ui_dlna_fallback_cancel(fallback);
        return UI_DLNA_FALLBACK_NOTHING;
    }
    fallback->failure = failure;
    fallback->failed_ms = now_ms;
    return failure;
}

audio_source_t ui_dlna_fallback_due(ui_dlna_fallback_t *fallback, audio_source_t active,
                                    uint32_t now_ms)
{
    if (!ui_dlna_fallback_armed(fallback) || fallback->failure == UI_DLNA_FALLBACK_NOTHING) {
        return AUDIO_SOURCE_NONE;
    }
    if (active != AUDIO_SOURCE_DLNA) {
        ui_dlna_fallback_cancel(fallback);
        return AUDIO_SOURCE_NONE;
    }
    if ((uint32_t)(now_ms - fallback->failed_ms) < UI_DLNA_FALLBACK_MS) return AUDIO_SOURCE_NONE;
    const audio_source_t back_to = fallback->back_to;
    ui_dlna_fallback_cancel(fallback);
    return back_to;
}
