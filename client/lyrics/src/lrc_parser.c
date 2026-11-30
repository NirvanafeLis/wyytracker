#include "wt_lyrics.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int cmp_line(const void *a, const void *b) {
    const WT_LyricLine *la = (const WT_LyricLine *)a;
    const WT_LyricLine *lb = (const WT_LyricLine *)b;
    if (la->time_ms < lb->time_ms) return -1;
    if (la->time_ms > lb->time_ms) return 1;
    return 0;
}

/* Parses one [mm:ss.xx] timestamp. Returns chars consumed, or 0 if not a
   timestamp. Accepts [mm:ss], [mm:ss.x], [mm:ss.xx], [mm:ss.xxx]. */
static int parse_timestamp(const char *s, int64_t *ms_out) {
    if (!s || s[0] != '[') {
        return 0;
    }
    const char *p = s + 1;
    long min = 0;
    while (*p >= '0' && *p <= '9') {
        min = min * 10 + (*p - '0');
        p++;
    }
    if (*p != ':' || p == s + 1) {
        return 0;
    }
    p++;
    long sec = 0;
    while (*p >= '0' && *p <= '9') {
        sec = sec * 10 + (*p - '0');
        p++;
    }
    long frac = 0;
    int frac_digits = 0;
    /* Accept both "mm:ss.xx" (dot) and "mm:ss:xx" (colon) fraction separators. */
    if (*p == '.' || *p == ':') {
        p++;
        while (*p >= '0' && *p <= '9' && frac_digits < 3) {
            frac = frac * 10 + (*p - '0');
            frac_digits++;
            p++;
        }
    }
    if (*p != ']') {
        return 0;
    }
    /* Normalize fraction to milliseconds. */
    while (frac_digits < 3) {
        frac *= 10;
        frac_digits++;
    }
    *ms_out = min * 60000LL + sec * 1000LL + frac;
    return (int)(p + 1 - s);
}

WT_Result wt_lrc_parse(const char *text, WT_Lyrics *out) {
    if (!text || !out) {
        return WT_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));

    size_t cap = 0;
    const char *p = text;
    while (*p) {
        /* Skip to start of a line. */
        const char *line_start = p;
        const char *line_end = strchr(p, '\n');
        size_t line_len = line_end ? (size_t)(line_end - p) : strlen(p);

        /* Strip trailing \r. */
        if (line_len > 0 && line_start[line_len - 1] == '\r') {
            line_len--;
        }

        /* Extract one or more leading timestamps. */
        int64_t times[16];
        int ntimes = 0;
        size_t off = 0;
        while (off < line_len && ntimes < 16) {
            int64_t ms = 0;
            int consumed = parse_timestamp(line_start + off, &ms);
            if (consumed == 0) {
                break;
            }
            times[ntimes++] = ms;
            off += (size_t)consumed;
        }

        /* Text after timestamps. */
        const char *text_start = line_start + off;
        size_t text_len = line_len - off;

        /* Allocate a line for each timestamp. */
        if (ntimes > 0) {
            for (int i = 0; i < ntimes; ++i) {
                if (out->count >= cap) {
                    size_t ncap = cap ? cap * 2 : 32;
                    WT_LyricLine *nl = (WT_LyricLine *)realloc(
                        out->lines, ncap * sizeof(WT_LyricLine));
                    if (!nl) {
                        wt_lyrics_free(out);
                        return WT_ERR_OUT_OF_MEMORY;
                    }
                    out->lines = nl;
                    cap = ncap;
                }
                char *txt = (char *)malloc(text_len + 1);
                if (!txt) {
                    wt_lyrics_free(out);
                    return WT_ERR_OUT_OF_MEMORY;
                }
                memcpy(txt, text_start, text_len);
                txt[text_len] = '\0';
                out->lines[out->count].time_ms = times[i];
                out->lines[out->count].text = txt;
                out->lines[out->count].translation = NULL;
                out->count++;
            }
        }

        if (!line_end) {
            break;
        }
        p = line_end + 1;
    }

    if (out->count > 0) {
        qsort(out->lines, out->count, sizeof(WT_LyricLine), cmp_line);
    }
    return WT_OK;
}

void wt_lyrics_free(WT_Lyrics *lyrics) {
    if (!lyrics) {
        return;
    }
    for (size_t i = 0; i < lyrics->count; ++i) {
        free(lyrics->lines[i].text);
        free(lyrics->lines[i].translation);
    }
    free(lyrics->lines);
    memset(lyrics, 0, sizeof(*lyrics));
}
