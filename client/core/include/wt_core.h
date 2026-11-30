#ifndef WT_CORE_H
#define WT_CORE_H

#include "wt_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Lifecycle */
WT_Result wt_core_init(const WT_Config *config);
WT_Result wt_core_start(void);
void wt_core_stop(void);
void wt_core_shutdown(void);

/* Playback state */
WT_Result wt_core_update_state(const WT_PlaybackState *state);
WT_Result wt_core_get_state(WT_PlaybackState *state_out);

/* Periodic scheduler (phase 04: upload heartbeat) */
WT_Result wt_scheduler_start(int interval_sec, void (*task)(void *), void *userdata);
void wt_scheduler_stop(void);

const char *wt_core_version(void);

#ifdef __cplusplus
}
#endif

#endif /* WT_CORE_H */
