#pragma once
#include "session_clock.h"
#include <chrono>
#include <cstdint>

// Playback belongs to the session. Only completed samples become the
// SessionClock passed to observers, site queries and scene preparation.
class ClockPlayback {
  public:
    using Time = std::chrono::steady_clock;
    using Instant = Time::time_point;
    struct Ticket {
        std::uint64_t id;
        double seconds;
        bool operator==(const Ticket&) const = default;
    };

    bool running() const { return origin.has_value(); }
    double speed() const { return rate; }

    void play(double seconds, Instant now = Time::now()) {
        origin = now;
        start = seconds;
    }
    void pause() {
        pending.reset();
        origin.reset();
    }
    double requested(Instant now = Time::now()) const {
        return start + std::chrono::duration<double>(now - *origin).count() * rate;
    }
    bool setSpeed(double next, Instant now = Time::now()) {
        if (!std::isfinite(next) || next == 0 || std::abs(next) > 1e6) return false;
        if (running()) play(requested(now), now);
        rate = next;
        return true;
    }
    std::optional<Ticket> request(Instant now = Time::now()) {
        if (!running() || pending) return {};
        return pending = Ticket{++serial, requested(now)};
    }
    // The browser acknowledges a complete provider result. A future live
    // sink must wait for the matching rendered sample before this point.
    bool acknowledge(Ticket applied) {
        if (!pending || *pending != applied || !SessionClock::valid(applied.seconds)) return false;
        pending.reset();
        return true;
    }

  private:
    std::optional<Instant> origin;
    double rate = 1, start = 0;
    std::uint64_t serial = 0;
    std::optional<Ticket> pending;
};
