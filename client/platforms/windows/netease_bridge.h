#ifndef NETEASE_BRIDGE_H
#define NETEASE_BRIDGE_H

#include "wt_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * NetEase Cloud Music bridge.
 *
 * NetEase's desktop client does not integrate with Windows SMTC and obfuscates
 * its window title. This bridge instead reads the local `playingList` file
 * that NetEase writes when the current track changes, and detects whether the
 * client process is running. Playback pause state and live position are not
 * reliably exposed by NetEase, so they are reported as best effort.
 */

typedef void (*WT_NETEASE_Callback)(const WT_PlaybackState *state, void *userdata);

WT_Result wt_netease_init(WT_NETEASE_Callback cb, void *userdata);
WT_Result wt_netease_start(void);
WT_Result wt_netease_stop(void);

#ifdef __cplusplus
}
#endif

#endif /* NETEASE_BRIDGE_H */
