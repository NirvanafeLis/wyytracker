#include "wt_lyrics.h"

#include "wt_json.h"
#include "wt_logger.h"
#include "wt_network.h"

#include <stdio.h>
#include <string.h>

WT_Result wt_lyrics_fetch_netease(const char *song_id, WT_Lyrics *out) {
    if (!song_id || !out) {
        return WT_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));

    char url[256];
    snprintf(url, sizeof(url),
             "https://music.163.com/api/song/lyric?id=%s&lv=1&kv=1&tv=-1", song_id);

    WT_HttpResponse resp;
    WT_Result r = wt_http_get(url, NULL, &resp);
    if (r != WT_OK || resp.status_code < 200 || resp.status_code >= 300) {
        return WT_ERR_NETWORK;
    }

    WT_Json *root = wt_json_parse(resp.body);
    if (!root) {
        return WT_ERR_NETWORK;
    }

    const WT_Json *lrc = wt_json_get(root, "lrc");
    const WT_Json *lyric = lrc ? wt_json_get(lrc, "lyric") : NULL;
    const char *text = wt_json_str(lyric);

    /* Empty/absent lyric (pure music) is a valid "no lyrics" result. */
    WT_Result parse_r = WT_OK;
    if (text && text[0] != '\0') {
        parse_r = wt_lrc_parse(text, out);

        const WT_Json *tlrc = wt_json_get(root, "tlyric");
        const WT_Json *tlyric = tlrc ? wt_json_get(tlrc, "lyric") : NULL;
        const char *ttext = wt_json_str(tlyric);
        if (parse_r == WT_OK && ttext && ttext[0] != '\0') {
            wt_lyrics_merge_translation(out, ttext);
        }
    }

    wt_json_free(root);
    return parse_r;
}
