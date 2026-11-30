#ifndef WT_INTERNAL_H
#define WT_INTERNAL_H

#include "wt_types.h"

/* state.c */
void wt_state_reset(void);
void wt_state_set(const WT_PlaybackState *state);
void wt_state_get(WT_PlaybackState *state);

#endif /* WT_INTERNAL_H */
