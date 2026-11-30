#include "wt_core.h"
#include "wt_events.h"
#include "wt_logger.h"
#include "wt_internal.h"

#include <string.h>

#define WT_VERSION_STRING "0.1.0"

static bool g_initialized = false;
static bool g_running = false;

const char *wt_core_version(void) {
    return WT_VERSION_STRING;
}

WT_Result wt_core_init(const WT_Config *config) {
    if (!config) {
        return WT_ERR_INVALID_ARG;
    }
    wt_state_reset();
    wt_log_set_level(WT_LOG_INFO);
    g_initialized = true;
    WT_LOG_I("core initialized (version %s)", WT_VERSION_STRING);
    return WT_OK;
}

WT_Result wt_core_start(void) {
    if (!g_initialized) {
        return WT_ERR_NOT_INITIALIZED;
    }
    g_running = true;
    WT_LOG_I("core started");
    return WT_OK;
}

void wt_core_stop(void) {
    if (g_running) {
        g_running = false;
        WT_LOG_I("core stopped");
    }
}

void wt_core_shutdown(void) {
    wt_core_stop();
    g_initialized = false;
    WT_LOG_I("core shutdown");
}

WT_Result wt_core_update_state(const WT_PlaybackState *state) {
    if (!g_initialized) {
        return WT_ERR_NOT_INITIALIZED;
    }
    if (!state) {
        return WT_ERR_INVALID_ARG;
    }

    WT_PlaybackState old;
    wt_state_get(&old);
    wt_state_set(state);

    WT_EventType event = WT_EVENT_NONE;
    const bool has_old = old.title[0] != '\0';
    const bool has_new = state->title[0] != '\0';

    if (has_new && (!has_old || strcmp(old.title, state->title) != 0 ||
                    strcmp(old.song_id, state->song_id) != 0 ||
                    strcmp(old.artist, state->artist) != 0)) {
        event = WT_EVENT_TRACK_CHANGED;
    } else if (old.status != state->status) {
        switch (state->status) {
        case WT_STATUS_PLAYING:
            event = (old.status == WT_STATUS_PAUSED)
                        ? WT_EVENT_PLAYBACK_RESUMED
                        : WT_EVENT_PLAYBACK_STARTED;
            break;
        case WT_STATUS_PAUSED:
            event = WT_EVENT_PLAYBACK_PAUSED;
            break;
        case WT_STATUS_STOPPED:
            event = WT_EVENT_PLAYBACK_STOPPED;
            break;
        default:
            break;
        }
    }

    if (event == WT_EVENT_NONE && has_new && state->position_ms != old.position_ms) {
        int64_t delta = state->position_ms - old.position_ms;
        int64_t elapsed = state->updated_at - old.updated_at;
        if (elapsed < 0) elapsed = 0;
        if (state->status == WT_STATUS_PAUSED || delta < -250 || delta > elapsed + 1500) {
            event = WT_EVENT_POSITION_UPDATED;
        }
    }

    if (event != WT_EVENT_NONE) {
        wt_event_emit(event, state);
        WT_LOG_I("playback event %d: title='%s' status=%d", event,
                 state->title, (int)state->status);
    }

    return WT_OK;
}

WT_Result wt_core_get_state(WT_PlaybackState *state_out) {
    if (!g_initialized) {
        return WT_ERR_NOT_INITIALIZED;
    }
    if (!state_out) {
        return WT_ERR_INVALID_ARG;
    }
    wt_state_get(state_out);
    return WT_OK;
}
