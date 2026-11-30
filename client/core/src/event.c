#include "wt_events.h"

#include <windows.h>

static SRWLOCK g_lock = SRWLOCK_INIT;

#define WT_MAX_SUBSCRIBERS 16

typedef struct {
    WT_EventCallback cb;
    void *userdata;
} Subscriber;

static Subscriber g_subs[WT_MAX_SUBSCRIBERS];
static int g_count = 0;

WT_Result wt_event_subscribe(WT_EventCallback cb, void *userdata) {
    if (!cb) {
        return WT_ERR_INVALID_ARG;
    }
    AcquireSRWLockExclusive(&g_lock);
    if (g_count >= WT_MAX_SUBSCRIBERS) {
        ReleaseSRWLockExclusive(&g_lock);
        return WT_ERR_OUT_OF_MEMORY;
    }
    g_subs[g_count].cb = cb;
    g_subs[g_count].userdata = userdata;
    g_count++;
    ReleaseSRWLockExclusive(&g_lock);
    return WT_OK;
}

WT_Result wt_event_unsubscribe(WT_EventCallback cb) {
    AcquireSRWLockExclusive(&g_lock);
    for (int i = 0; i < g_count; ++i) {
        if (g_subs[i].cb == cb) {
            g_subs[i] = g_subs[g_count - 1];
            g_count--;
            ReleaseSRWLockExclusive(&g_lock);
            return WT_OK;
        }
    }
    ReleaseSRWLockExclusive(&g_lock);
    return WT_ERR_INVALID_ARG;
}

WT_Result wt_event_emit(WT_EventType type, const void *data) {
    Subscriber subs[WT_MAX_SUBSCRIBERS];
    AcquireSRWLockShared(&g_lock);
    int count = g_count;
    for (int i = 0; i < count; ++i) subs[i] = g_subs[i];
    ReleaseSRWLockShared(&g_lock);
    for (int i = 0; i < count; ++i) subs[i].cb(type, data, subs[i].userdata);
    return WT_OK;
}
