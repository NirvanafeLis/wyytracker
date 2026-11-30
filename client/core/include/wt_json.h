#ifndef WT_JSON_H
#define WT_JSON_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    WT_JSON_NULL = 0,
    WT_JSON_BOOL,
    WT_JSON_NUM,
    WT_JSON_STR,
    WT_JSON_ARR,
    WT_JSON_OBJ
} WT_JsonType;

typedef struct WT_Json WT_Json;

WT_Json *wt_json_parse(const char *text);
void wt_json_free(WT_Json *j);

WT_JsonType wt_json_type(const WT_Json *j);

const char *wt_json_str(const WT_Json *j); /* WT_JSON_STR */
double wt_json_num(const WT_Json *j);      /* WT_JSON_NUM */
bool wt_json_bool(const WT_Json *j);       /* WT_JSON_BOOL */

const WT_Json *wt_json_get(const WT_Json *obj, const char *key); /* WT_JSON_OBJ */
size_t wt_json_len(const WT_Json *arr);                          /* WT_JSON_ARR */
const WT_Json *wt_json_at(const WT_Json *arr, size_t i);         /* WT_JSON_ARR */

#ifdef __cplusplus
}
#endif

#endif /* WT_JSON_H */
