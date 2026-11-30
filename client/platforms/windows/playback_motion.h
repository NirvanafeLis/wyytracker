#pragma once
#include <cstdint>

// The player's progress value can update less often than our 250 ms polling.
// Require sustained inactivity before declaring a pause.
class PlaybackMotion {
    bool sampled_ = false;
    bool playing_ = false;
    double anchor_ = 0;
    std::int64_t last_motion_ = 0;
public:
    void reset() { sampled_ = false; playing_ = false; }
    bool update(double seconds, std::int64_t monotonic_ms, bool track_changed = false) {
        if (!sampled_ || track_changed) {
            sampled_ = true; playing_ = true; anchor_ = seconds; last_motion_ = monotonic_ms;
            return playing_;
        }
        const double delta = seconds - anchor_;
        if (delta > 0.02) {
            playing_ = true; anchor_ = seconds; last_motion_ = monotonic_ms;
        } else if (delta < -0.02) {
            anchor_ = seconds; last_motion_ = monotonic_ms;
        } else if (monotonic_ms - last_motion_ >= 1500) {
            playing_ = false;
        }
        return playing_;
    }
};
