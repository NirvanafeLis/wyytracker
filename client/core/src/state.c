#include "wt_internal.h"
#include <windows.h>
#include <string.h>
static WT_PlaybackState g_state;
static SRWLOCK g_state_lock = SRWLOCK_INIT;
void wt_state_reset(void) {
    AcquireSRWLockExclusive(&g_state_lock);
    memset(&g_state, 0, sizeof(g_state));
    g_state.struct_version = WT_STRUCT_VERSION;
    g_state.status = WT_STATUS_UNKNOWN;
    ReleaseSRWLockExclusive(&g_state_lock);
}
void wt_state_set(const WT_PlaybackState *state) {
    if (!state) return;
    AcquireSRWLockExclusive(&g_state_lock); g_state = *state; ReleaseSRWLockExclusive(&g_state_lock);
}
void wt_state_get(WT_PlaybackState *state) {
    if (!state) return;
    AcquireSRWLockShared(&g_state_lock); *state = g_state; ReleaseSRWLockShared(&g_state_lock);
}