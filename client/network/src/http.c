#include "wt_network.h"

#include "wt_logger.h"

#include <windows.h>
#include <winhttp.h>

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#pragma comment(lib, "winhttp.lib")

/* Splits a https URL into host, port and path. Returns 0 on success. */
static int split_url(const char *url, char *host, size_t hostsz, INTERNET_PORT *port,
                     wchar_t *path, size_t pathsz) {
    if (!url || strncmp(url, "https://", 8) != 0) {
        return -1;
    }
    const char *p = url + 8;
    const char *host_start = p;
    const char *slash = strchr(p, '/');
    const char *colon = strchr(p, ':');
    const char *host_end = slash ? slash : (p + strlen(p));

    if (colon && (!slash || colon < slash)) {
        host_end = colon;
    }

    size_t hlen = (size_t)(host_end - host_start);
    if (hlen == 0 || hlen >= hostsz) {
        return -1;
    }
    memcpy(host, host_start, hlen);
    host[hlen] = '\0';

    *port = INTERNET_DEFAULT_HTTPS_PORT;
    if (colon && (!slash || colon < slash)) {
        *port = (INTERNET_PORT)atoi(colon + 1);
    }

    const char *path_start = slash ? slash : "/";
    int n = MultiByteToWideChar(CP_UTF8, 0, path_start, -1, path, (int)pathsz);
    if (n <= 0) {
        return -1;
    }
    return 0;
}

/* The user's system (IE) proxy, e.g. a local Clash/v2ray proxy. WinHTTP's
   default is "direct", which often can't reach overseas services from China. */
static wchar_t g_proxy[512] = L"";
static int g_proxy_loaded = 0;

/* Manually configured proxy (overrides auto-detection). */
static wchar_t g_manual_proxy[512] = L"";

static SRWLOCK g_proxy_lock = SRWLOCK_INIT;
static __declspec(thread) char g_http_error[256] = "";

void wt_network_set_proxy(const char *proxy) {
    AcquireSRWLockExclusive(&g_proxy_lock);
    g_manual_proxy[0] = '\0';
    if (proxy && proxy[0]) {
        MultiByteToWideChar(CP_UTF8, 0, proxy, -1, g_manual_proxy, 512);
    }
    g_proxy_loaded = 0;
    ReleaseSRWLockExclusive(&g_proxy_lock);
}

const char *wt_http_last_error(void) {
    return g_http_error;
}

/* Mark the cached system proxy as stale so the next request re-detects it
   (e.g. after Clash restarts on a different port). */
static void mark_proxy_stale(void) {
    AcquireSRWLockExclusive(&g_proxy_lock);
    g_proxy_loaded = 0;
    ReleaseSRWLockExclusive(&g_proxy_lock);
}

static void load_system_proxy(void) {
    if (g_proxy_loaded) {
        return;
    }
    g_proxy_loaded = 1;
    g_proxy[0] = 0;

    WINHTTP_CURRENT_USER_IE_PROXY_CONFIG cfg;
    memset(&cfg, 0, sizeof(cfg));
    if (!WinHttpGetIEProxyConfigForCurrentUser(&cfg)) {
        return;
    }
    if (cfg.lpszProxy && cfg.lpszProxy[0]) {
        char buf[512];
        WideCharToMultiByte(CP_UTF8, 0, cfg.lpszProxy, -1, buf, sizeof(buf), NULL, NULL);
        const char *v = buf;
        const char *h = strstr(buf, "https=");
        if (!h) {
            h = strstr(buf, "http=");
        }
        if (h) {
            v = strchr(h, '=') + 1;
        }
        const char *end = strchr(v, ';');
        size_t len = end ? (size_t)(end - v) : strlen(v);
        if (len > 0 && len < 511) {
            char tmp[512];
            memcpy(tmp, v, len);
            tmp[len] = '\0';
            MultiByteToWideChar(CP_UTF8, 0, tmp, -1, g_proxy, 512);
        }
    }
    if (cfg.lpszProxy) GlobalFree(cfg.lpszProxy);
    if (cfg.lpszProxyBypass) GlobalFree(cfg.lpszProxyBypass);
    if (cfg.lpszAutoConfigUrl) GlobalFree(cfg.lpszAutoConfigUrl);
}

/* Generic request. body may be NULL for GET. */
static WT_Result do_request(const wchar_t *method, const char *url, const char *auth_token,
                            const char *body, WT_HttpResponse *resp) {
    if (!url || !resp) {
        return WT_ERR_INVALID_ARG;
    }
    memset(resp, 0, sizeof(*resp));

    char host[256];
    INTERNET_PORT port = INTERNET_DEFAULT_HTTPS_PORT;
    wchar_t path[1024];
    if (split_url(url, host, sizeof(host), &port, path, sizeof(path) / sizeof(path[0])) != 0) {
        WT_LOG_E("http: invalid url '%s'", url);
        snprintf(g_http_error, sizeof(g_http_error), "地址格式错误");
        return WT_ERR_INVALID_ARG;
    }

    wchar_t whost[256];
    MultiByteToWideChar(CP_UTF8, 0, host, -1, whost, 256);

    g_http_error[0] = 0;
    wchar_t proxy_snapshot[512];
    AcquireSRWLockExclusive(&g_proxy_lock);
    load_system_proxy();
    wcscpy(proxy_snapshot, g_manual_proxy[0] ? g_manual_proxy : g_proxy);
    ReleaseSRWLockExclusive(&g_proxy_lock);
    DWORD access = WINHTTP_ACCESS_TYPE_DEFAULT_PROXY;
    const wchar_t *proxy = WINHTTP_NO_PROXY_NAME;
    if (proxy_snapshot[0]) {
        access = WINHTTP_ACCESS_TYPE_NAMED_PROXY;
        proxy = proxy_snapshot;
    }

    HINTERNET session = WinHttpOpen(L"wyytracker/0.1", access, proxy, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) {
        snprintf(g_http_error, sizeof(g_http_error), "网络初始化失败");
        return WT_ERR_NETWORK;
    }
    WinHttpSetTimeouts(session, 5000, 5000, 5000, 8000);

    HINTERNET conn = WinHttpConnect(session, whost, port, 0);
    if (!conn) {
        snprintf(g_http_error, sizeof(g_http_error), "无法连接服务器（域名解析失败？）");
        WinHttpCloseHandle(session);
        mark_proxy_stale();
        return WT_ERR_NETWORK;
    }

    HINTERNET req = WinHttpOpenRequest(conn, method, path, NULL, WINHTTP_NO_REFERER,
                                       WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!req) {
        snprintf(g_http_error, sizeof(g_http_error), "创建请求失败");
        WinHttpCloseHandle(conn);
        WinHttpCloseHandle(session);
        return WT_ERR_NETWORK;
    }

    wchar_t headers[512];
    headers[0] = '\0';
    if (auth_token && auth_token[0]) {
        _snwprintf(headers, 512,
                   L"Authorization: Bearer %hs\r\nUser-Agent: wyytracker/0.1\r\n"
                   L"Content-Type: application/json",
                   auth_token);
    } else {
        wcscpy(headers, L"User-Agent: wyytracker/0.1\r\nContent-Type: application/json");
    }

    const char *payload = body ? body : "";
    DWORD payload_len = body ? (DWORD)strlen(body) : 0;

    BOOL ok = WinHttpSendRequest(req, headers, headers[0] ? (DWORD)-1L : 0,
                                 (LPVOID)payload, payload_len,
                                 payload_len, 0);
    if (!ok) {
        snprintf(g_http_error, sizeof(g_http_error),
                 "连接/发送失败（网络不可达、代理问题或超时）");
        WinHttpCloseHandle(req);
        WinHttpCloseHandle(conn);
        WinHttpCloseHandle(session);
        mark_proxy_stale();
        return WT_ERR_NETWORK;
    }

    ok = WinHttpReceiveResponse(req, NULL);
    if (!ok) {
        snprintf(g_http_error, sizeof(g_http_error), "接收响应超时");
        WinHttpCloseHandle(req);
        WinHttpCloseHandle(conn);
        WinHttpCloseHandle(session);
        mark_proxy_stale();
        return WT_ERR_NETWORK;
    }

    DWORD status = 0;
    DWORD status_size = sizeof(status);
    WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_size,
                        WINHTTP_NO_HEADER_INDEX);
    resp->status_code = (int)status;

    DWORD read = 0;
    size_t total = 0;
    BOOL read_ok = TRUE;
    for (;;) {
        char overflow;
        size_t capacity = sizeof(resp->body) - 1 - total;
        read_ok = WinHttpReadData(req, capacity ? resp->body + total : &overflow,
                                 capacity ? (DWORD)capacity : 1, &read);
        if (!read_ok || !read) break;
        if (!capacity) { read_ok = FALSE; break; }
        total += read;
    }
    resp->body[total] = '\0';
    resp->body_len = total;

    WinHttpCloseHandle(req);
    WinHttpCloseHandle(conn);
    WinHttpCloseHandle(session);

    if (!read_ok) {
        snprintf(g_http_error, sizeof(g_http_error), "接收响应超时");
        return WT_ERR_NETWORK;
    }
    WT_LOG_D("http: %ls %s -> %d", method, host, resp->status_code);
    return WT_OK;
}

WT_Result wt_http_post(const char *url, const char *auth_token, const char *body,
                       WT_HttpResponse *resp) {
    if (!body) {
        return WT_ERR_INVALID_ARG;
    }
    return do_request(L"POST", url, auth_token, body, resp);
}

WT_Result wt_http_get(const char *url, const char *auth_token, WT_HttpResponse *resp) {
    return do_request(L"GET", url, auth_token, NULL, resp);
}
