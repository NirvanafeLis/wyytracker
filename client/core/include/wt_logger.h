#ifndef WT_LOGGER_H
#define WT_LOGGER_H

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    WT_LOG_DEBUG = 0,
    WT_LOG_INFO,
    WT_LOG_WARN,
    WT_LOG_ERROR
} WT_LogLevel;

typedef void (*WT_LogCallback)(WT_LogLevel level, const char *message);

void wt_log_set_level(WT_LogLevel level);
WT_LogLevel wt_log_get_level(void);
void wt_log(WT_LogLevel level, const char *fmt, ...);
void wt_log_set_file(const char *path);
void wt_log_set_callback(WT_LogCallback cb);

#define WT_LOG_D(...) wt_log(WT_LOG_DEBUG, __VA_ARGS__)
#define WT_LOG_I(...) wt_log(WT_LOG_INFO, __VA_ARGS__)
#define WT_LOG_W(...) wt_log(WT_LOG_WARN, __VA_ARGS__)
#define WT_LOG_E(...) wt_log(WT_LOG_ERROR, __VA_ARGS__)

#ifdef __cplusplus
}
#endif

#endif /* WT_LOGGER_H */
