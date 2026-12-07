#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "audio_source.h"

/* The way back from a media server that is not there. Choosing DLNA stops
 * what plays before the search can say whether a server answers, and with
 * none the screen used to sit on "not found" until another source was
 * chosen by hand - the remote's DLNA key left the radio silent (forum,
 * 2026-12-07). Now the notice stays up for a moment and the source that was
 * playing is started again, the way its own key would start it.
 *
 * Armed only when something was playing: with nothing to go back to, the
 * notice is the answer, as it was. Pure, and tested on the host. */

#define UI_DLNA_FALLBACK_MS 3000U

typedef enum {
    UI_DLNA_FALLBACK_NOTHING = 0,
    // No server answered the search.
    UI_DLNA_FALLBACK_NOT_FOUND,
    // One answered the search and then not the browse - switched off since.
    UI_DLNA_FALLBACK_NOT_ANSWERING,
} ui_dlna_fallback_failure_t;

typedef struct {
    audio_source_t back_to;
    // The listing revision at the select: see ui_dlna_fallback_note().
    unsigned int revision;
    ui_dlna_fallback_failure_t failure;
    uint32_t failed_ms;
} ui_dlna_fallback_t;

void ui_dlna_fallback_init(ui_dlna_fallback_t *fallback);

/* At the select of DLNA, before it is posted: `active` and `playing` are what
 * the snapshot says plays now, `revision` the controller's listing revision. */
void ui_dlna_fallback_arm(ui_dlna_fallback_t *fallback, audio_source_t active, bool playing,
                          unsigned int revision);

void ui_dlna_fallback_cancel(ui_dlna_fallback_t *fallback);

bool ui_dlna_fallback_armed(const ui_dlna_fallback_t *fallback);

/* Every pass, with the snapshot's source and the server's state. Judged only
 * once the controller has bumped the revision twice - at the select, and
 * again when the search and the first browse are over: before that, "not
 * searching and not open" is the moment between the two, not an answer.
 * Returns the failure on the pass it is found, NOTHING otherwise; a server
 * that answered, or another source chosen meanwhile, disarms it. */
ui_dlna_fallback_failure_t ui_dlna_fallback_note(ui_dlna_fallback_t *fallback,
                                                 audio_source_t active, unsigned int revision,
                                                 bool searching, bool open, bool at_root,
                                                 size_t entry_count, uint32_t now_ms);

/* The source to start again, once UI_DLNA_FALLBACK_MS has passed since the
 * failure; AUDIO_SOURCE_NONE until then, and after (it disarms). A source
 * chosen during the wait - `active` no longer DLNA - disarms it instead:
 * whoever chose it is at the controls. */
audio_source_t ui_dlna_fallback_due(ui_dlna_fallback_t *fallback, audio_source_t active,
                                    uint32_t now_ms);
