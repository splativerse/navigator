#include "clock_playback.h"
#include <chrono>
#include <cstdio>

int main() {
    using namespace std::chrono_literals;
    const ClockPlayback::Instant start{};
    ClockPlayback clock;
    int bad = 0;
    const auto check = [&](bool ok, const char* message) {
        if (!ok) ++bad, printf("%s\n", message);
    };
    check(!clock.request(start), "paused clock sampled");
    clock.play(-4, start);
    check(clock.setSpeed(2, start + 2s) && clock.requested(start + 3s) == 0, "rate change displaced time");
    const auto first = clock.request(start + 3s).value();
    check(!clock.request(start + 4s), "did not coalesce slow work");
    check(!clock.acknowledge({first.id, 2}), "accepted a different epoch");
    check(clock.acknowledge(first) && !clock.acknowledge(first), "receipt was lost or accepted twice");
    const auto second = clock.request(start + 5s).value();
    check(second.seconds == 4, "replayed missed ticks");
    clock.pause();
    clock.play(4, start + 6s);
    const auto third = clock.request(start + 6s).value();
    check(!clock.acknowledge(second) && clock.acknowledge(third), "accepted an obsolete receipt at the same instant");
    check(clock.setSpeed(-2, start + 7s) && clock.requested(start + 7s) == 6, "reversal displaced time");
    check(clock.requested(start + 11s) == -2, "reverse playback did not cross zero");
    check(!clock.setSpeed(-1e7) && clock.speed() == -2, "invalid speed changed direction");
    return bad ? 1 : 0;
}
