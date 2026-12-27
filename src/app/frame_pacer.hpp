#pragma once

#include <chrono>

#include "core/types.hpp"

namespace mapperbus::app {

/// Deadlines are anchored to the region clock, including time spent rendering.
/// Reset after a long stall instead of replaying a backlog of stale input.
class FramePacer {
  public:
    using Clock = std::chrono::steady_clock;

    Clock::time_point advance(Clock::time_point start, core::Region region, bool refill) {
        const auto period = std::chrono::duration_cast<Clock::duration>(
            std::chrono::nanoseconds(core::timing_for_region(region).frame_duration_ns()));
        if (refill) {
            reset();
            return start;
        }
        if (period != period_ || start >= next_ + period)
            next_ = start;
        period_ = period;
        next_ += period;
        return next_;
    }

    void reset() {
        period_ = {};
    }

  private:
    Clock::time_point next_{};
    Clock::duration period_{};
};

} // namespace mapperbus::app
