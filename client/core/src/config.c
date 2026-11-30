#include "wt_config.h"

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void wt_config_defaults(WT_Config *config) {
    if (!config) {
        return;
    }
    memset(config, 0, sizeof(*config));
    config->struct_version = WT_STRUCT_VERSION;
    strncpy(config->device_id, "desktop-001", sizeof(config->device_id) - 1);
    strncpy(config->device_name, "wyytracker", sizeof(config->device_name) - 1);
    config->worker_url[0] = '\0';
    config->device_token[0] = '\0';
    config->proxy[0] = '\0';
    config->upload_interval_sec = 5;
    config->startup_mode = WT_STARTUP_OFF;
    config->use_smtc = false;
}

static char *trim(char *s) {
    while (*s == ' ' || *s == '\t') s++;
    char *end = s + strlen(s);
    while (end > s && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r' || end[-1] == '\n')) {
        *--end = '\0';
    }
    return s;
}

static bool parse_bool(const char *s) {
    return strcmp(s, "true") == 0 || strcmp(s, "1") == 0 || strcmp(s, "yes") == 0;
}

static void apply_field(WT_Config *config, const char *key, const char *value) {
    if (strcmp(key, "worker_url") == 0) {
        strncpy(config->worker_url, value, sizeof(config->worker_url) - 1);
    } else if (strcmp(key, "device_token") == 0) {
        strncpy(config->device_token, value, sizeof(config->device_token) - 1);
    } else if (strcmp(key, "proxy") == 0) {
        strncpy(config->proxy, value, sizeof(config->proxy) - 1);
    } else if (strcmp(key, "device_id") == 0) {
        strncpy(config->device_id, value, sizeof(config->device_id) - 1);
    } else if (strcmp(key, "device_name") == 0) {
        strncpy(config->device_name, value, sizeof(config->device_name) - 1);
    } else if (strcmp(key, "upload_interval_sec") == 0) {
        config->upload_interval_sec = atoi(value);
    } else if (strcmp(key, "autostart") == 0) {
        config->startup_mode = parse_bool(value) ? WT_STARTUP_BACKGROUND : WT_STARTUP_OFF;
    } else if (strcmp(key, "startup_mode") == 0) {
        config->startup_mode = strcmp(value, "foreground") == 0 ? WT_STARTUP_FOREGROUND : strcmp(value, "background") == 0 ? WT_STARTUP_BACKGROUND : WT_STARTUP_OFF;
    } else if (strcmp(key, "use_smtc") == 0) {
        config->use_smtc = parse_bool(value);
    }
}

static FILE *open_utf8(const char *path, const wchar_t *mode) {
    wchar_t wide[32768];
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wide, 32768)) return NULL;
    return _wfopen(wide, mode);
}

WT_Result wt_config_load(WT_Config *config, const char *path) {
    if (!config || !path) {
        return WT_ERR_INVALID_ARG;
    }
    wt_config_defaults(config);

    FILE *f = open_utf8(path, L"r");
    if (!f) {
        return WT_ERR_IO;
    }

    char line[512];
    while (fgets(line, sizeof(line), f)) {
        char *p = trim(line);
        if (*p == '\0' || *p == ';' || *p == '#') {
            continue; /* blank or comment */
        }
        char *eq = strchr(p, '=');
        if (!eq) {
            continue;
        }
        *eq = '\0';
        char *key = trim(p);
        char *value = trim(eq + 1);
        apply_field(config, key, value);
    }
    fclose(f);
    return WT_OK;
}

WT_Result wt_config_save(const WT_Config *config, const char *path) {
    if (!config || !path) {
        return WT_ERR_INVALID_ARG;
    }
    wchar_t target[32768], temp[32768];
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, target, 32768) || wcslen(target) + 5 >= 32768) return WT_ERR_IO;
    swprintf(temp, 32768, L"%ls.tmp", target);
    FILE *f = _wfopen(temp, L"w");
    if (!f) {
        return WT_ERR_IO;
    }

    fprintf(f, "; ===== wyytracker 配置 =====\n");
    fprintf(f, "; 修改后保存，重新打开程序即可生效。\n\n");
    fprintf(f, "; 云端 Worker 地址（Cloudflare 部署后填写，例如 https://xxx.workers.dev）\n");
    fprintf(f, "worker_url = %s\n\n", config->worker_url);
    fprintf(f, "; 设备令牌（与 server/wrangler.toml 里的 AUTH_TOKEN 保持一致）\n");
    fprintf(f, "device_token = %s\n\n", config->device_token);
    fprintf(f, "; 代理地址（可选，例如 127.0.0.1:7890；留空则自动用系统代理）\n");
    fprintf(f, "proxy = %s\n\n", config->proxy);
    fprintf(f, "; 设备标识（网页读取时用，一般不用改）\n");
    fprintf(f, "device_id = %s\n", config->device_id);
    fprintf(f, "; 设备显示名\n");
    fprintf(f, "device_name = %s\n\n", config->device_name);
    fprintf(f, "; 上传心跳间隔（秒）\n");
    fprintf(f, "upload_interval_sec = %d\n", config->upload_interval_sec);
    fprintf(f, "startup_mode = %s\n", config->startup_mode == WT_STARTUP_FOREGROUND ? "foreground" : config->startup_mode == WT_STARTUP_BACKGROUND ? "background" : "off");
    fprintf(f, "; 使用 SMTC 桥接（预留，用于 Spotify 等播放器）\n");
    fprintf(f, "use_smtc = %s\n", config->use_smtc ? "true" : "false");

    int failed = ferror(f);
    if (fflush(f) != 0) failed = 1;
    if (fclose(f) != 0) failed = 1;
    if (failed || !MoveFileExW(temp, target, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(temp);
        return WT_ERR_IO;
    }
    return WT_OK;
}
