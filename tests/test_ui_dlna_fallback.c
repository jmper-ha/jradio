#include <assert.h>
#include <stdio.h>

#include "ui_dlna_fallback.h"

static void test_nothing_playing_arms_nothing(void)
{
    ui_dlna_fallback_t f;
    ui_dlna_fallback_arm(&f, AUDIO_SOURCE_INTERNET_RADIO, false, 7U);
    assert(!ui_dlna_fallback_armed(&f));
    ui_dlna_fallback_arm(&f, AUDIO_SOURCE_NONE, true, 7U);
    assert(!ui_dlna_fallback_armed(&f));
    ui_dlna_fallback_arm(&f, AUDIO_SOURCE_DLNA, true, 7U);
    assert(!ui_dlna_fallback_armed(&f));
}

static void test_no_server_goes_back_after_the_notice(void)
{
    ui_dlna_fallback_t f;
    ui_dlna_fallback_arm(&f, AUDIO_SOURCE_YANDEX, true, 10U);
    // The select bumped the revision once; the search has not even started.
    assert(ui_dlna_fallback_note(&f, AUDIO_SOURCE_DLNA, 11U, false, false, true, 0U, 100U) ==
           UI_DLNA_FALLBACK_NOTHING);
    // Searching.
    assert(ui_dlna_fallback_note(&f, AUDIO_SOURCE_DLNA, 12U, true, false, true, 0U, 200U) ==
           UI_DLNA_FALLBACK_NOTHING);
    // Over, nobody answered: said once.
    assert(ui_dlna_fallback_note(&f, AUDIO_SOURCE_DLNA, 12U, false, false, true, 0U, 300U) ==
           UI_DLNA_FALLBACK_NOT_FOUND);
    assert(ui_dlna_fallback_note(&f, AUDIO_SOURCE_DLNA, 12U, false, false, true, 0U, 400U) ==
           UI_DLNA_FALLBACK_NOTHING);
    assert(ui_dlna_fallback_due(&f, AUDIO_SOURCE_DLNA, 300U + UI_DLNA_FALLBACK_MS - 1U) == AUDIO_SOURCE_NONE);
    assert(ui_dlna_fallback_due(&f, AUDIO_SOURCE_DLNA, 300U + UI_DLNA_FALLBACK_MS) == AUDIO_SOURCE_YANDEX);
    assert(!ui_dlna_fallback_armed(&f));
    assert(ui_dlna_fallback_due(&f, AUDIO_SOURCE_DLNA, 900000U) == AUDIO_SOURCE_NONE);
}

static void test_a_server_that_stopped_answering(void)
{
    ui_dlna_fallback_t f;
    ui_dlna_fallback_arm(&f, AUDIO_SOURCE_USB, true, 0xFFFFFFFFU);
    // The revision wraps; found, and its root came back empty.
    assert(ui_dlna_fallback_note(&f, AUDIO_SOURCE_DLNA, 1U, false, true, true, 0U, 50U) ==
           UI_DLNA_FALLBACK_NOT_ANSWERING);
    assert(ui_dlna_fallback_due(&f, AUDIO_SOURCE_DLNA, 50U + UI_DLNA_FALLBACK_MS) == AUDIO_SOURCE_USB);
}

static void test_a_server_that_answered_disarms(void)
{
    ui_dlna_fallback_t f;
    ui_dlna_fallback_arm(&f, AUDIO_SOURCE_INTERNET_RADIO, true, 0U);
    assert(ui_dlna_fallback_note(&f, AUDIO_SOURCE_DLNA, 2U, false, true, true, 4U, 10U) ==
           UI_DLNA_FALLBACK_NOTHING);
    assert(!ui_dlna_fallback_armed(&f));
    // Resumed straight into a container deeper down: that answered too.
    ui_dlna_fallback_arm(&f, AUDIO_SOURCE_INTERNET_RADIO, true, 0U);
    assert(ui_dlna_fallback_note(&f, AUDIO_SOURCE_DLNA, 2U, false, true, false, 0U, 10U) ==
           UI_DLNA_FALLBACK_NOTHING);
    assert(!ui_dlna_fallback_armed(&f));
}

static void test_another_source_chosen_meanwhile_disarms(void)
{
    ui_dlna_fallback_t f;
    ui_dlna_fallback_arm(&f, AUDIO_SOURCE_INTERNET_RADIO, true, 0U);
    assert(ui_dlna_fallback_note(&f, AUDIO_SOURCE_FM, 3U, false, false, true, 0U, 10U) ==
           UI_DLNA_FALLBACK_NOTHING);
    assert(!ui_dlna_fallback_armed(&f));
    ui_dlna_fallback_arm(&f, AUDIO_SOURCE_INTERNET_RADIO, true, 0U);
    ui_dlna_fallback_cancel(&f);
    assert(ui_dlna_fallback_due(&f, AUDIO_SOURCE_DLNA, 100000U) == AUDIO_SOURCE_NONE);
    // Failed, and then the radio key during the notice: no going back over it.
    ui_dlna_fallback_arm(&f, AUDIO_SOURCE_YANDEX, true, 0U);
    assert(ui_dlna_fallback_note(&f, AUDIO_SOURCE_DLNA, 2U, false, false, true, 0U, 10U) ==
           UI_DLNA_FALLBACK_NOT_FOUND);
    assert(ui_dlna_fallback_due(&f, AUDIO_SOURCE_INTERNET_RADIO, 20U) == AUDIO_SOURCE_NONE);
    assert(ui_dlna_fallback_due(&f, AUDIO_SOURCE_DLNA, 10U + UI_DLNA_FALLBACK_MS) ==
           AUDIO_SOURCE_NONE);
}

int main(void)
{
    test_nothing_playing_arms_nothing();
    test_no_server_goes_back_after_the_notice();
    test_a_server_that_stopped_answering();
    test_a_server_that_answered_disarms();
    test_another_source_chosen_meanwhile_disarms();
    puts("ui_dlna_fallback tests passed");
    return 0;
}
