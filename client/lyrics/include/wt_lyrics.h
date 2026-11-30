#ifndef WT_LYRICS_H
#define WT_LYRICS_H

#include <stddef.h>
#include <stdint.h>

#include "wt_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int64_t time_ms;
    char *text;
    char *translation; /* optional, may be NULL */
} WT_LyricLine;

typedef struct {
    WT_LyricLine *lines;
    size_t count;
} WT_Lyrics;

/* Parse LRC text into a sorted list of lines. Caller frees with wt_lyrics_free. */
WT_Result wt_lrc_parse(const char *text, WT_Lyrics *out);
void wt_lyrics_free(WT_Lyrics *lyrics);

/* Attach translation text (from a tlyric LRC) to matching lines by timestamp. */
WT_Result wt_lyrics_merge_translation(WT_Lyrics *lyrics, const char *tlyric_text);

/* Index of the lyric line active at position_ms, or SIZE_MAX if none. */
size_t wt_lyrics_find(const WT_Lyrics *lyrics, int64_t position_ms);

/* Fetch and parse lyrics for a NetEase song id (blocking HTTP). */
WT_Result wt_lyrics_fetch_netease(const char *song_id, WT_Lyrics *out);

#ifdef __cplusplus
}
#endif

#endif /* WT_LYRICS_H */
