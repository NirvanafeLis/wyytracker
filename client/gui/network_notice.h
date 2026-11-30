#pragma once
#include "wt_network.h"

class NetworkNoticeGate {
    bool notified_ = false;
public:
    void reset() { notified_ = false; }
    bool accept(const WT_NetworkEvent &event) {
        if (event.status == WT_NET_CONNECTED) reset();
        if (event.status != WT_NET_DISCONNECTED || !event.error[0] || (notified_ && !event.forced)) return false;
        notified_ = true;
        return true;
    }
};
