#include "wt_network.h"

#include "wt_core.h"
#include "wt_events.h"
#include "wt_logger.h"
#include "wt_types.h"

#include <windows.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static DWORD g_interval_ms = 5000;
static unsigned g_config_version = 0;

static char g_url[256];
static char g_token[128];
static char g_device_id[64];

static WT_PlaybackState g_pending;
static int g_pending_set = 0;

static volatile LONG g_status = WT_NET_NOT_CONFIGURED;
static char g_last_error[256] = "";

static HANDLE g_wake_event = NULL;
static HANDLE g_thread = NULL;
static volatile LONG g_running = 0;
static volatile LONG g_force_retry = 0;
static SRWLOCK g_lock = SRWLOCK_INIT;
static __declspec(thread) char g_error_snapshot[256];

static const char *status_str(WT_PlaybackStatus s) {
    switch (s) {
    case WT_STATUS_PLAYING: return "playing";
    case WT_STATUS_PAUSED:  return "paused";
    case WT_STATUS_STOPPED: return "stopped";
    default:                return "unknown";
    }
}

static void json_escape(const char *src, char *dst, size_t dstsz) {
    static const char hex[] = "0123456789abcdef";
    size_t o = 0;
    for (const unsigned char *p = (const unsigned char *)src; *p && o + 6 < dstsz; ++p) {
        if (*p == '"' || *p == '\\') { dst[o++] = '\\'; dst[o++] = (char)*p; }
        else if (*p < 0x20) {
            dst[o++] = '\\'; dst[o++] = 'u'; dst[o++] = '0'; dst[o++] = '0';
            dst[o++] = hex[*p >> 4]; dst[o++] = hex[*p & 15];
        } else dst[o++] = (char)*p;
    }
    dst[o] = '\0';
}

char *wt_upload_build_json(const WT_PlaybackState *state, const char *device_id) {
    if (!state) return NULL;
    char title[1537], artist[1537], album[1537], cover[3073], song_id[193], source[193], device[385];
    json_escape(state->title, title, sizeof(title));
    json_escape(state->artist, artist, sizeof(artist));
    json_escape(state->album, album, sizeof(album));
    json_escape(state->cover_url, cover, sizeof(cover));
    json_escape(state->song_id, song_id, sizeof(song_id));
    json_escape(state->source, source, sizeof(source));
    json_escape(device_id ? device_id : "", device, sizeof(device));
    size_t cap = strlen(title)+strlen(artist)+strlen(album)+strlen(cover)+strlen(song_id)+strlen(source)+strlen(device)+512;
    char *buf = (char *)malloc(cap);
    if (!buf) return NULL;
    int written = snprintf(buf, cap,
             "{\"device_id\":\"%s\",\"song_id\":\"%s\",\"title\":\"%s\",\"artist\":\"%s\","
             "\"album\":\"%s\",\"cover_url\":\"%s\",\"source\":\"%s\",\"status\":\"%s\","
             "\"position_ms\":%lld,\"duration_ms\":%lld,\"updated_at\":%lld}",
             device, song_id, title, artist, album, cover, source,
             status_str(state->status), (long long)state->position_ms,
             (long long)state->duration_ms, (long long)state->updated_at);
    if (written < 0 || (size_t)written >= cap) { free(buf); return NULL; }
    return buf;
}
static WT_Result do_upload(const WT_PlaybackState *state, int forced) {
    char current_url[sizeof(g_url)], current_token[sizeof(g_token)], current_device[sizeof(g_device_id)];
    AcquireSRWLockExclusive(&g_lock);
    unsigned version = g_config_version;
    memcpy(current_url, g_url, sizeof(g_url)); memcpy(current_token, g_token, sizeof(g_token)); memcpy(current_device, g_device_id, sizeof(g_device_id));
    ReleaseSRWLockExclusive(&g_lock);
    if (current_url[0] == '\0') {
        WT_LOG_D("network: no worker url configured, skipping upload");
        return WT_ERR_NETWORK;
    }
    char *body = wt_upload_build_json(state, current_device);
    if (!body) {
        return WT_ERR_OUT_OF_MEMORY;
    }

    /* POST to <worker_url>/update (strip a trailing slash first). */
    char url[512];
    size_t ulen = strlen(current_url);
    while (ulen > 0 && current_url[ulen - 1] == '/') {
        ulen--;
    }
    snprintf(url, sizeof(url), "%.*s/update", (int)ulen, current_url);

    WT_NetworkEvent started = {0};
    started.status = wt_network_status();
    started.forced = forced;
    started.phase = 1;
    started.config_version = version;
    wt_event_emit(WT_EVENT_NETWORK_STATE_CHANGED, &started);
    WT_HttpResponse resp;
    WT_Result r = wt_http_post(url, current_token, body, &resp);
    AcquireSRWLockExclusive(&g_lock);
    if (version != g_config_version) {
        ReleaseSRWLockExclusive(&g_lock);
        free(body);
        return r;
    }
    if (r != WT_OK) {
        WT_LOG_E("network: upload failed");
        snprintf(g_last_error, sizeof(g_last_error), "%s", wt_http_last_error());
        InterlockedExchange(&g_status, WT_NET_DISCONNECTED);
    } else if (resp.status_code == 401) {
        WT_LOG_E("network: unauthorized (401)");
        snprintf(g_last_error, sizeof(g_last_error), "认证失败（token 不正确）");
        InterlockedExchange(&g_status, WT_NET_DISCONNECTED);
        r = WT_ERR_NETWORK;
    } else if (resp.status_code == 404) {
        WT_LOG_E("network: not found (404)");
        snprintf(g_last_error, sizeof(g_last_error), "地址错误（404，检查 worker_url）");
        InterlockedExchange(&g_status, WT_NET_DISCONNECTED);
        r = WT_ERR_NETWORK;
    } else if (resp.status_code < 200 || resp.status_code >= 300) {
        WT_LOG_E("network: upload rejected (HTTP %d): %s", resp.status_code, resp.body);
        snprintf(g_last_error, sizeof(g_last_error), "服务器返回 HTTP %d", resp.status_code);
        InterlockedExchange(&g_status, WT_NET_DISCONNECTED);
        r = WT_ERR_NETWORK;
    } else {
        WT_LOG_D("network: uploaded '%s' by '%s'", state->title, state->artist);
        g_last_error[0] = '\0';
        InterlockedExchange(&g_status, WT_NET_CONNECTED);
    }
    WT_NetworkEvent event = {0};
    event.config_version = version;
    event.http_status = resp.status_code;
    event.status = (WT_NetworkStatus)g_status;
    event.forced = forced;
    memcpy(event.error, g_last_error, sizeof(event.error));
    ReleaseSRWLockExclusive(&g_lock);
    wt_event_emit(WT_EVENT_NETWORK_STATE_CHANGED, &event);
    free(body);
    return r;
}

WT_Result wt_network_upload_now(const WT_PlaybackState *state) {
    if (!state) {
        return WT_ERR_INVALID_ARG;
    }
    return do_upload(state, 0);
}

void wt_network_retry(void) {
    InterlockedExchange(&g_force_retry, 1);
    if (g_wake_event) {
        SetEvent(g_wake_event);
    }
}

static void on_event(WT_EventType type, const void *data, void *userdata) {
    (void)userdata;
    if (type == WT_EVENT_TRACK_CHANGED || type == WT_EVENT_PLAYBACK_STARTED ||
        type == WT_EVENT_PLAYBACK_PAUSED || type == WT_EVENT_PLAYBACK_RESUMED ||
        type == WT_EVENT_PLAYBACK_STOPPED || type == WT_EVENT_POSITION_UPDATED) {
        const WT_PlaybackState *st = (const WT_PlaybackState *)data;
        if (!st || !g_running) {
            return;
        }
        AcquireSRWLockExclusive(&g_lock);
        g_pending = *st;
        g_pending_set = 1;
        ReleaseSRWLockExclusive(&g_lock);
        if (g_wake_event) SetEvent(g_wake_event);
    }
}

static DWORD WINAPI uploader_thread(LPVOID param) {
    (void)param;
    while (g_running) {
        AcquireSRWLockShared(&g_lock);
        DWORD interval = g_interval_ms;
        ReleaseSRWLockShared(&g_lock);
        DWORD wait = WaitForSingleObject(g_wake_event, interval);
        if (!g_running) break;

        WT_PlaybackState st;
        int have = 0;
        AcquireSRWLockExclusive(&g_lock);
        if (g_pending_set) {
            st = g_pending;
            have = 1;
        }
        ReleaseSRWLockExclusive(&g_lock);

        int force = InterlockedExchange(&g_force_retry, 0);
        if (!have && force) {
            /* Explicit retry (settings saved / retry button): upload even with
               an empty title so connectivity is re-verified. */
            if (wt_core_get_state(&st) == WT_OK) {
                have = 1;
            }
        }
        if (!have && !force && wait == WAIT_TIMEOUT) {
            /* Heartbeat: pull the current core state (with live position). */
            if (wt_core_get_state(&st) == WT_OK) {
                have = 1;
            }
        }

        if (have) {
            do_upload(&st, force);
            AcquireSRWLockExclusive(&g_lock);
            if (g_pending_set && memcmp(&g_pending, &st, sizeof(st)) == 0) {
                g_pending_set = 0;
            }
            ReleaseSRWLockExclusive(&g_lock);
        }
        (void)wait;
    }
    return 0;
}

WT_Result wt_network_init(const char *worker_url, const char *device_token,
                          const char *device_id) {
    AcquireSRWLockExclusive(&g_lock);
    strncpy(g_url, worker_url ? worker_url : "", sizeof(g_url) - 1);
    g_url[sizeof(g_url) - 1] = '\0';
    strncpy(g_token, device_token ? device_token : "", sizeof(g_token) - 1);
    g_token[sizeof(g_token) - 1] = '\0';
    strncpy(g_device_id, device_id ? device_id : "desktop-001", sizeof(g_device_id) - 1);
    g_device_id[sizeof(g_device_id) - 1] = '\0';
    ++g_config_version;
    g_last_error[0] = 0;
    InterlockedExchange(&g_status,
                        g_url[0] ? WT_NET_DISCONNECTED : WT_NET_NOT_CONFIGURED);
    ReleaseSRWLockExclusive(&g_lock);
    return WT_OK;
}

WT_NetworkStatus wt_network_status(void) {
    return (WT_NetworkStatus)InterlockedCompareExchange(&g_status, 0, 0);
}

const char *wt_network_last_error(void) {
    AcquireSRWLockShared(&g_lock);
    memcpy(g_error_snapshot, g_last_error, sizeof(g_error_snapshot));
    ReleaseSRWLockShared(&g_lock);
    return g_error_snapshot;
}

WT_Result wt_network_start(void) {
    if (g_running) {
        return WT_OK;
    }
    g_wake_event = CreateEvent(NULL, FALSE, FALSE, NULL);
    if (!g_wake_event) return WT_ERR_NETWORK;
    g_pending_set = 0;
    g_force_retry = 0;
    g_running = 1;
    wt_event_subscribe(on_event, NULL);
    g_thread = CreateThread(NULL, 0, uploader_thread, NULL, 0, NULL);
    if (!g_thread) {
        g_running = 0;
        wt_event_unsubscribe(on_event);
        CloseHandle(g_wake_event);
        g_wake_event = NULL;
        return WT_ERR_NETWORK;
    }
    WT_LOG_I("network uploader started (url=%s)", g_url[0] ? g_url : "(none)");
    return WT_OK;
}

void wt_network_stop(void) {
    if (!g_running) {
        return;
    }
    g_running = 0;
    wt_event_unsubscribe(on_event);
    if (g_wake_event) {
        SetEvent(g_wake_event);
    }
    if (g_thread) {
        WaitForSingleObject(g_thread, INFINITE);
        CloseHandle(g_thread);
        g_thread = NULL;
    }
    if (g_wake_event) {
        CloseHandle(g_wake_event);
        g_wake_event = NULL;
    }
    WT_LOG_I("network uploader stopped");
}

void wt_network_set_interval(int seconds) {
    if (seconds < 1 || seconds > 3600) seconds = 5;
    AcquireSRWLockExclusive(&g_lock);
    g_interval_ms = (DWORD)seconds * 1000;
    ReleaseSRWLockExclusive(&g_lock);
}
