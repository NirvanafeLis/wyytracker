#include "wt_core.h"
#include "wt_logger.h"

/* Phase 04 will run the upload/heartbeat task on a background thread. */
WT_Result wt_scheduler_start(int interval_sec, void (*task)(void *), void *userdata) {
    (void)interval_sec;
    (void)task;
    (void)userdata;
    WT_LOG_W("scheduler not implemented yet (phase 04)");
    return WT_ERR_NOT_IMPLEMENTED;
}

void wt_scheduler_stop(void) {
}
