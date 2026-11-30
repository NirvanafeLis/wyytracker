#ifndef WT_NETWORK_H
#define WT_NETWORK_H

#include "wt_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int status_code;
    char body[131072];
    size_t body_len;
} WT_HttpResponse;

typedef enum {
    WT_NET_NOT_CONFIGURED = 0,
    WT_NET_CONNECTED,
    WT_NET_DISCONNECTED
} WT_NetworkStatus;

typedef struct {
    WT_NetworkStatus status;
    int forced;
    char error[256];
    int phase;
    int http_status;
    unsigned config_version;
} WT_NetworkEvent;

/* HTTP helpers */
WT_Result wt_http_post(const char *url, const char *auth_token, const char *body,
                       WT_HttpResponse *resp);
WT_Result wt_http_get(const char *url, const char *auth_token, WT_HttpResponse *resp);
const char *wt_http_last_error(void);

/* Build the upload JSON body for a playback state. Caller frees with free(). */
char *wt_upload_build_json(const WT_PlaybackState *state, const char *device_id);

/*
 * Uploader: subscribes to core events and pushes the latest state to the
 * configured worker. Immediate upload on change + periodic heartbeat.
 */
WT_Result wt_network_init(const char *worker_url, const char *device_token,
                          const char *device_id);
WT_Result wt_network_start(void);
void wt_network_stop(void);
WT_Result wt_network_upload_now(const WT_PlaybackState *state); /* synchronous */
/* Wake the uploader to re-attempt the backend connection immediately. */
void wt_network_retry(void);
void wt_network_set_interval(int seconds);
WT_NetworkStatus wt_network_status(void);
const char *wt_network_last_error(void);
/* Optional manual proxy (e.g. "127.0.0.1:7890"); empty = auto-detect system proxy. */
void wt_network_set_proxy(const char *proxy);

#ifdef __cplusplus
}
#endif

#endif /* WT_NETWORK_H */
