#ifndef WT_EVENTS_H
#define WT_EVENTS_H

#include "wt_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    WT_EVENT_NONE = 0,
    WT_EVENT_TRACK_CHANGED,
    WT_EVENT_PLAYBACK_STARTED,
    WT_EVENT_PLAYBACK_PAUSED,
    WT_EVENT_PLAYBACK_RESUMED,
    WT_EVENT_PLAYBACK_STOPPED,
    WT_EVENT_POSITION_UPDATED,
    WT_EVENT_NETWORK_STATE_CHANGED,
    WT_EVENT_LOG
} WT_EventType;

typedef void (*WT_EventCallback)(WT_EventType type, const void *data, void *userdata);

WT_Result wt_event_subscribe(WT_EventCallback cb, void *userdata);
WT_Result wt_event_unsubscribe(WT_EventCallback cb);
WT_Result wt_event_emit(WT_EventType type, const void *data);

#ifdef __cplusplus
}
#endif

#endif /* WT_EVENTS_H */
