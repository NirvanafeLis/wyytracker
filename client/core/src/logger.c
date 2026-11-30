#include "wt_logger.h"

#include <stdarg.h>
#include <stdio.h>
#include <time.h>

static WT_LogLevel g_level = WT_LOG_INFO;
static FILE *g_file = NULL;
static WT_LogCallback g_cb = NULL;

void wt_log_set_file(const char *path) {
    if (g_file) {
        fclose(g_file);
        g_file = NULL;
    }
    if (path && path[0]) {
        g_file = fopen(path, "a");
    }
}

void wt_log_set_callback(WT_LogCallback cb) {
    g_cb = cb;
}

static const char *level_name(WT_LogLevel level) {
    switch (level) {
    case WT_LOG_DEBUG: return "DEBUG";
    case WT_LOG_INFO:  return "INFO";
    case WT_LOG_WARN:  return "WARN";
    case WT_LOG_ERROR: return "ERROR";
    default:           return "????";
    }
}

void wt_log_set_level(WT_LogLevel level) {
    g_level = level;
}

WT_LogLevel wt_log_get_level(void) {
    return g_level;
}

void wt_log(WT_LogLevel level, const char *fmt, ...) {
    if (level < g_level) {
        return;
    }

    char line[2048];
    va_list args;
    va_start(args, fmt);
    vsnprintf(line, sizeof(line), fmt, args);
    va_end(args);

    time_t now = time(NULL);
    struct tm tm_now;
    localtime_s(&tm_now, &now);

    char stamp[32];
    strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", &tm_now);

    fprintf(stderr, "[%s] [%s] %s\n", stamp, level_name(level), line);
    if (g_file) {
        fprintf(g_file, "[%s] [%s] %s\n", stamp, level_name(level), line);
        fflush(g_file);
    }
    if (g_cb) {
        g_cb(level, line);
    }
}
