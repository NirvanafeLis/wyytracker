#ifndef SMTC_BRIDGE_H
#define SMTC_BRIDGE_H

#include "wt_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Windows SMTC (System Media Transport Controls) bridge.
 *
 * Phase 02 will enumerate the current media session via C++/WinRT and push
 * playback state into the C core through the callback below.
 */

typedef void (*WT_SMTC_Callback)(const WT_PlaybackState *state, void *userdata);

WT_Result wt_smtc_init(WT_SMTC_Callback cb, void *userdata);
WT_Result wt_smtc_start(void);
WT_Result wt_smtc_stop(void);

#ifdef __cplusplus
}
#endif

#endif /* SMTC_BRIDGE_H */
