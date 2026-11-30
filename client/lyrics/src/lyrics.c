#include "wt_lyrics.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

size_t wt_lyrics_find(const WT_Lyrics *lyrics, int64_t position_ms) {
    if (!lyrics || lyrics->count == 0) {
        return SIZE_MAX;
    }
    size_t lo = 0;
    size_t hi = lyrics->count;
    /* Find the last line with time_ms <= position_ms. */
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (lyrics->lines[mid].time_ms <= position_ms) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    if (lo == 0) {
        return SIZE_MAX;
    }
    return lo - 1;
}

WT_Result wt_lyrics_merge_translation(WT_Lyrics *lyrics, const char *tlyric_text) {
    if (!lyrics || !tlyric_text) {
        return WT_ERR_INVALID_ARG;
    }
    WT_Lyrics tly;
    WT_Result r = wt_lrc_parse(tlyric_text, &tly);
    if (r != WT_OK) {
        return r;
    }
    for (size_t i = 0; i < lyrics->count; ++i) {
        if (lyrics->lines[i].translation) {
            continue;
        }
        for (size_t j = 0; j < tly.count; ++j) {
            if (tly.lines[j].time_ms == lyrics->lines[i].time_ms &&
                tly.lines[j].text[0] != '\0') {
                lyrics->lines[i].translation = strdup(tly.lines[j].text);
                break;
            }
        }
    }
    wt_lyrics_free(&tly);
    return WT_OK;
}
