#ifndef WT_TYPES_H
#define WT_TYPES_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define WT_STRUCT_VERSION 1u

typedef enum {
    WT_STATUS_UNKNOWN = 0,
    WT_STATUS_PLAYING,
    WT_STATUS_PAUSED,
    WT_STATUS_STOPPED
} WT_PlaybackStatus;

typedef struct {
    uint32_t struct_version;
    char title[256];
    char artist[256];
    char album[256];
    char cover_url[512];
    char song_id[32];
    char source[32];

    int64_t position_ms;
    int64_t duration_ms;

    WT_PlaybackStatus status;
    int64_t updated_at;
} WT_PlaybackState;

typedef enum {
    WT_OK = 0,
    WT_ERR_INVALID_ARG = -1,
    WT_ERR_NOT_INITIALIZED = -2,
    WT_ERR_OUT_OF_MEMORY = -3,
    WT_ERR_IO = -4,
    WT_ERR_NETWORK = -5,
    WT_ERR_NOT_IMPLEMENTED = -6
} WT_Result;

typedef enum {
    WT_STARTUP_OFF = 0,
    WT_STARTUP_FOREGROUND,
    WT_STARTUP_BACKGROUND
} WT_StartupMode;

typedef struct {
    uint32_t struct_version;
    char device_id[64];
    char device_name[128];
    char worker_url[256];
    char device_token[128];
    char proxy[128];
    int upload_interval_sec;
    WT_StartupMode startup_mode;
    bool use_smtc;
} WT_Config;

#ifdef __cplusplus
}
#endif

#endif /* WT_TYPES_H */
