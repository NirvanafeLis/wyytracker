#include "wt_json.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

struct WT_Json {
    WT_JsonType type;
    char *str;           /* WT_JSON_STR value, or OBJ member key */
    double num;
    bool boolean;
    WT_Json **children;  /* ARR elements, or OBJ key/value pairs (2*n) */
    size_t nchildren;
    size_t cap;
};

static const char *skip_ws(const char *p) {
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
        p++;
    }
    return p;
}

static WT_Json *json_new(WT_JsonType type) {
    WT_Json *j = (WT_Json *)calloc(1, sizeof(WT_Json));
    if (j) {
        j->type = type;
    }
    return j;
}

static int json_add_child(WT_Json *parent, WT_Json *child) {
    if (!parent || !child) {
        return -1;
    }
    if (parent->nchildren >= parent->cap) {
        size_t ncap = parent->cap ? parent->cap * 2 : 8;
        WT_Json **nc = (WT_Json **)realloc(parent->children,
                                            ncap * sizeof(WT_Json *));
        if (!nc) {
            return -1;
        }
        parent->children = nc;
        parent->cap = ncap;
    }
    parent->children[parent->nchildren++] = child;
    return 0;
}

/* Parses a UTF-8 string literal (caller positioned at opening quote). */
static int hex4(const char **cursor, unsigned *value) {
    const char *p = *cursor;
    *value = 0;
    for (int i = 0; i < 4; ++i) {
        unsigned digit;
        if (*p >= '0' && *p <= '9') digit = *p - '0';
        else if (*p >= 'a' && *p <= 'f') digit = *p - 'a' + 10;
        else if (*p >= 'A' && *p <= 'F') digit = *p - 'A' + 10;
        else return 0;
        *value = (*value << 4) | digit;
        ++p;
    }
    *cursor = p;
    return 1;
}

static char *parse_string_raw(const char **pp) {
    const char *p = *pp;
    if (*p++ != '"') return NULL;
    size_t capacity = 32, length = 0;
    char *buf = (char *)malloc(capacity);
    if (!buf) return NULL;
    while (*p && *p != '"') {
        if (length + 5 >= capacity) {
            capacity *= 2;
            char *next = (char *)realloc(buf, capacity);
            if (!next) goto invalid;
            buf = next;
        }
        unsigned char c = (unsigned char)*p++;
        if (c < 0x20) goto invalid;
        if (c != '\\') { buf[length++] = (char)c; continue; }
        switch (*p++) {
        case '"': buf[length++] = '"'; break;
        case '\\': buf[length++] = '\\'; break;
        case '/': buf[length++] = '/'; break;
        case 'b': buf[length++] = '\b'; break;
        case 'f': buf[length++] = '\f'; break;
        case 'n': buf[length++] = '\n'; break;
        case 'r': buf[length++] = '\r'; break;
        case 't': buf[length++] = '\t'; break;
        case 'u': {
            unsigned cp;
            if (!hex4(&p, &cp) || !cp) goto invalid;
            if (cp >= 0xD800 && cp <= 0xDBFF) {
                if (p[0] != '\\' || p[1] != 'u') goto invalid;
                p += 2;
                unsigned low;
                if (!hex4(&p, &low) || low < 0xDC00 || low > 0xDFFF) goto invalid;
                cp = 0x10000 + ((cp - 0xD800) << 10) + low - 0xDC00;
            } else if (cp >= 0xDC00 && cp <= 0xDFFF) goto invalid;
            if (cp < 0x80) buf[length++] = (char)cp;
            else if (cp < 0x800) {
                buf[length++] = (char)(0xC0 | (cp >> 6));
                buf[length++] = (char)(0x80 | (cp & 63));
            } else if (cp < 0x10000) {
                buf[length++] = (char)(0xE0 | (cp >> 12));
                buf[length++] = (char)(0x80 | ((cp >> 6) & 63));
                buf[length++] = (char)(0x80 | (cp & 63));
            } else {
                buf[length++] = (char)(0xF0 | (cp >> 18));
                buf[length++] = (char)(0x80 | ((cp >> 12) & 63));
                buf[length++] = (char)(0x80 | ((cp >> 6) & 63));
                buf[length++] = (char)(0x80 | (cp & 63));
            }
            break;
        }
        default: goto invalid;
        }
    }
    if (*p != '"') goto invalid;
    buf[length] = 0;
    *pp = p + 1;
    return buf;
invalid:
    free(buf);
    return NULL;
}

static WT_Json *parse_value(const char **pp, unsigned depth);

static WT_Json *parse_array(const char **pp, unsigned depth) {
    const char *p = *pp;
    WT_Json *arr = json_new(WT_JSON_ARR);
    if (!arr) return NULL;
    p++; /* '[' */
    p = skip_ws(p);
    if (*p == ']') {
        p++;
        *pp = p;
        return arr;
    }
    for (;;) {
        p = skip_ws(p);
        WT_Json *v = parse_value(&p, depth + 1);
        if (!v || json_add_child(arr, v) != 0) {
            wt_json_free(v);
            wt_json_free(arr);
            return NULL;
        }
        p = skip_ws(p);
        if (*p == ',') {
            p++;
        } else if (*p == ']') {
            p++;
            break;
        } else {
            wt_json_free(arr);
            return NULL;
        }
    }
    *pp = p;
    return arr;
}

static WT_Json *parse_object(const char **pp, unsigned depth) {
    const char *p = *pp;
    WT_Json *obj = json_new(WT_JSON_OBJ);
    if (!obj) return NULL;
    p++; /* '{' */
    p = skip_ws(p);
    if (*p == '}') {
        p++;
        *pp = p;
        return obj;
    }
    for (;;) {
        p = skip_ws(p);
        char *key = parse_string_raw(&p);
        if (!key) {
            wt_json_free(obj);
            return NULL;
        }
        WT_Json *knode = json_new(WT_JSON_STR);
        if (!knode) { free(key); wt_json_free(obj); return NULL; }
        knode->str = key;
        if (json_add_child(obj, knode) != 0) { wt_json_free(knode); wt_json_free(obj); return NULL; }

        p = skip_ws(p);
        if (*p != ':') {
            wt_json_free(obj);
            return NULL;
        }
        p++;
        p = skip_ws(p);
        WT_Json *v = parse_value(&p, depth + 1);
        if (!v || json_add_child(obj, v) != 0) {
            wt_json_free(v);
            wt_json_free(obj);
            return NULL;
        }
        p = skip_ws(p);
        if (*p == ',') {
            p++;
        } else if (*p == '}') {
            p++;
            break;
        } else {
            wt_json_free(obj);
            return NULL;
        }
    }
    *pp = p;
    return obj;
}

static WT_Json *parse_value(const char **pp, unsigned depth) {
    if (depth > 128) return NULL;
    const char *p = skip_ws(*pp);
    WT_Json *j = NULL;
    if (*p == '"') {
        j = json_new(WT_JSON_STR);
        if (j) {
            j->str = parse_string_raw(&p);
            if (!j->str) { free(j); j = NULL; }
        }
    } else if (*p == '{') {
        j = parse_object(&p, depth);
    } else if (*p == '[') {
        j = parse_array(&p, depth);
    } else if (*p == '-' || (*p >= '0' && *p <= '9')) {
        const char *start = p;
        if (*p == '-') ++p;
        if (*p == '0') ++p;
        else {
            if (*p < '1' || *p > '9') return NULL;
            while (*p >= '0' && *p <= '9') ++p;
        }
        if (*p == '.') {
            ++p;
            if (*p < '0' || *p > '9') return NULL;
            while (*p >= '0' && *p <= '9') ++p;
        }
        if (*p == 'e' || *p == 'E') {
            ++p;
            if (*p == '+' || *p == '-') ++p;
            if (*p < '0' || *p > '9') return NULL;
            while (*p >= '0' && *p <= '9') ++p;
        }
        double value = strtod(start, NULL);
        if (!isfinite(value)) return NULL;
        j = json_new(WT_JSON_NUM);
        if (j) j->num = value;
    } else if (strncmp(p, "true", 4) == 0) {
        j = json_new(WT_JSON_BOOL); if (j) j->boolean = true; p += 4;
    } else if (strncmp(p, "false", 5) == 0) {
        j = json_new(WT_JSON_BOOL); if (j) j->boolean = false; p += 5;
    } else if (strncmp(p, "null", 4) == 0) {
        j = json_new(WT_JSON_NULL); p += 4;
    }
    *pp = p;
    return j;
}

WT_Json *wt_json_parse(const char *text) {
    if (!text) {
        return NULL;
    }
    const char *p = text;
    WT_Json *j = parse_value(&p, 0);
    if (!j) {
        return NULL;
    }
    p = skip_ws(p);
    if (*p != '\0') {
        wt_json_free(j);
        return NULL;
    }
    return j;
}

void wt_json_free(WT_Json *j) {
    if (!j) {
        return;
    }
    for (size_t i = 0; i < j->nchildren; ++i) {
        wt_json_free(j->children[i]);
    }
    free(j->children);
    free(j->str);
    free(j);
}

WT_JsonType wt_json_type(const WT_Json *j) {
    return j ? j->type : WT_JSON_NULL;
}

const char *wt_json_str(const WT_Json *j) {
    return (j && j->type == WT_JSON_STR) ? j->str : NULL;
}

double wt_json_num(const WT_Json *j) {
    return (j && j->type == WT_JSON_NUM) ? j->num : 0.0;
}

bool wt_json_bool(const WT_Json *j) {
    return j && j->type == WT_JSON_BOOL && j->boolean;
}

const WT_Json *wt_json_get(const WT_Json *obj, const char *key) {
    if (!obj || obj->type != WT_JSON_OBJ || !key) {
        return NULL;
    }
    for (size_t i = 0; i + 1 < obj->nchildren; i += 2) {
        const WT_Json *k = obj->children[i];
        if (k && k->str && strcmp(k->str, key) == 0) {
            return obj->children[i + 1];
        }
    }
    return NULL;
}

size_t wt_json_len(const WT_Json *arr) {
    return (arr && arr->type == WT_JSON_ARR) ? arr->nchildren : 0;
}

const WT_Json *wt_json_at(const WT_Json *arr, size_t i) {
    if (arr && arr->type == WT_JSON_ARR && i < arr->nchildren) {
        return arr->children[i];
    }
    return NULL;
}
