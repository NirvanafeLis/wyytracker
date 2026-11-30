#ifndef WT_CONFIG_H
#define WT_CONFIG_H

#include "wt_types.h"

#ifdef __cplusplus
extern "C" {
#endif

void wt_config_defaults(WT_Config *config);
WT_Result wt_config_load(WT_Config *config, const char *path);
WT_Result wt_config_save(const WT_Config *config, const char *path);

#ifdef __cplusplus
}
#endif

#endif /* WT_CONFIG_H */
