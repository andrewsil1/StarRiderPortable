#include "timing.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>

void check(bool value, const char *message) {
    if (!value)
        throw std::runtime_error(message);
}
int main() {
    try {
        sr::DiscAudioCadence cadence;
        unsigned long long total = 0;
        for (int field = 0; field < 60000; ++field) {
            auto count = cadence.next(true);
            check(count == 800 || count == 801, "Field sample block length");
            total += count;
        }
        check(total == 48000ull * 1001, "Field sample cadence drift");
        for (int speed = 1; speed <= 4; ++speed) {
            sr::DiscSampleClock clock;
            sr::DiscAudioCadence samples;
            sr::DiscAudioField field{true, true, false};
            double expected = 48000;
            for (int n = 0; n < 60000; ++n) {
                auto count = samples.next(true);
                auto interval = clock.begin_field(100 + (n / 2) * speed, n % 2 ? 0 : speed,
                                                 10000000, count, field);
                check(std::abs(interval.start - expected) < 1e-7 && interval.rate == speed,
                      "Forward audio must span command-free fields without sample drift");
                expected += count * speed;
            }
            check(clock.begin_field(100, 0, 0, 800, field).rate == 0,
                  "Unbounded command-free hold must mute");
        }
        for (int reason = 0; reason < 3; ++reason) {
            sr::DiscSampleClock clock;
            sr::DiscAudioField field{true, true, false};
            clock.begin_field(100, 1, 10000000, 800, field);
            field.transport_enabled = reason != 0;
            field.seek = reason == 1;
            auto interval = clock.begin_field(101, reason == 2 ? -1 : 0, 0, 801, field);
            check(interval.rate == 0, "Gate closure / seek / reverse must cancel the pending half");
            field = {true, true, false};
            check(clock.begin_field(100, 0, 0, 801, field).rate == 0,
                  "Reopening gate must not resurrect stale forward audio");
            interval = clock.begin_field(100, 1, 20000000, 800, field);
            check(std::abs(interval.start - 96000) < 1e-7 && interval.rate == 1,
                  "Resume must re-anchor at source frame");
        }
        sr::DiscSampleClock clock;
        const sr::DiscAudioField field{true, true, false};
        clock.begin_field(100, 1, 10000000, 800, field);
        auto speed = clock.begin_field(104, 4, 20000000, 801, field);
        check(std::abs(speed.start - 96000) < 1e-7 && speed.rate == 4, "Speed changes must re-anchor");
        auto seek = clock.begin_field(200, 4, 30000000, 800, field);
        check(std::abs(seek.start - 144000) < 1e-7, "Discontinuous movement must re-anchor");
        std::cout << "Disc field cadence and transport checks passed\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
