#include "smtc_bridge.h"

#include "wt_logger.h"
#include "wt_types.h"

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Control.h>

#include <windows.h>

#include <atomic>
#include <chrono>
#include <cstring>
#include <ctime>
#include <thread>

using namespace winrt;
using namespace winrt::Windows::Media::Control;

namespace {

WT_SMTC_Callback g_cb = nullptr;
void *g_userdata = nullptr;
std::atomic<bool> g_running{false};
std::thread g_thread;

void to_utf8(const hstring &h, char *dst, size_t dstsz) {
    if (dstsz == 0) {
        return;
    }
    if (h.empty()) {
        dst[0] = '\0';
        return;
    }
    int n = WideCharToMultiByte(CP_UTF8, 0, h.c_str(), -1, dst, (int)dstsz,
                                nullptr, nullptr);
    if (n <= 0) {
        dst[0] = '\0';
    } else {
        dst[dstsz - 1] = '\0';
    }
}

WT_PlaybackStatus map_status(GlobalSystemMediaTransportControlsSessionPlaybackStatus s) {
    switch (s) {
    case GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing:
        return WT_STATUS_PLAYING;
    case GlobalSystemMediaTransportControlsSessionPlaybackStatus::Paused:
        return WT_STATUS_PAUSED;
    case GlobalSystemMediaTransportControlsSessionPlaybackStatus::Stopped:
        return WT_STATUS_STOPPED;
    default:
        return WT_STATUS_UNKNOWN;
    }
}

void push(const WT_PlaybackState &st) {
    if (g_cb) {
        g_cb(&st, g_userdata);
    }
}

void run() {
    init_apartment(apartment_type::multi_threaded);

    GlobalSystemMediaTransportControlsSessionManager manager{nullptr};
    try {
        manager = GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
        WT_LOG_I("smtc: session manager acquired");
    } catch (const hresult_error &e) {
        WT_LOG_E("smtc: failed to get session manager (0x%08x)",
                 (unsigned)e.code().value);
        return;
    }

    GlobalSystemMediaTransportControlsSession session{nullptr};
    GlobalSystemMediaTransportControlsSessionMediaProperties props{nullptr};
    WT_PlaybackState last;
    std::memset(&last, 0, sizeof(last));

    while (g_running.load()) {
        WT_PlaybackState st;
        std::memset(&st, 0, sizeof(st));
        st.struct_version = WT_STRUCT_VERSION;

        try {
            auto cur = manager.GetCurrentSession();

            bool session_changed =
                winrt::get_abi(cur) != winrt::get_abi(session);
            if (session_changed) {
                session = cur;
                props = nullptr;
                WT_LOG_I("smtc: current session changed");
            }

            if (session) {
                auto info = session.GetPlaybackInfo();
                st.status = map_status(info.PlaybackStatus());

                if (props == nullptr) {
                    props = session.TryGetMediaPropertiesAsync().get();
                }
                if (props) {
                    to_utf8(props.Title(), st.title, sizeof(st.title));
                    to_utf8(props.Artist(), st.artist, sizeof(st.artist));
                    to_utf8(props.AlbumTitle(), st.album, sizeof(st.album));
                }

                auto tl = session.GetTimelineProperties();
                st.position_ms = tl.Position().count() / 10000;
                st.duration_ms = tl.EndTime().count() / 10000;
            } else {
                st.status = WT_STATUS_STOPPED;
            }
        } catch (const hresult_error &) {
            session = nullptr;
            props = nullptr;
            st.status = WT_STATUS_UNKNOWN;
        }

        st.updated_at = (int64_t)time(nullptr);

        bool changed = st.status != last.status ||
                       std::strcmp(st.title, last.title) != 0 ||
                       std::strcmp(st.artist, last.artist) != 0 ||
                       std::strcmp(st.album, last.album) != 0;
        if (!changed && st.status == WT_STATUS_PLAYING &&
            (st.position_ms - last.position_ms) > 1000) {
            changed = true;
        }

        if (changed) {
            last = st;
            push(st);
        }

        for (int i = 0; i < 10 && g_running.load(); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }

    uninit_apartment();
}

} // namespace

extern "C" {

WT_Result wt_smtc_init(WT_SMTC_Callback cb, void *userdata) {
    g_cb = cb;
    g_userdata = userdata;
    WT_LOG_I("smtc bridge initialized");
    return WT_OK;
}

WT_Result wt_smtc_start(void) {
    if (g_running.load()) {
        return WT_OK;
    }
    g_running = true;
    g_thread = std::thread(run);
    WT_LOG_I("smtc bridge started");
    return WT_OK;
}

WT_Result wt_smtc_stop(void) {
    if (!g_running.load()) {
        return WT_OK;
    }
    g_running = false;
    if (g_thread.joinable()) {
        g_thread.join();
    }
    WT_LOG_I("smtc bridge stopped");
    return WT_OK;
}

} // extern "C"
