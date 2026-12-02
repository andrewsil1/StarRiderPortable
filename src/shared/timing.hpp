#pragma once
#include <chrono>
#include <cstdint>
#include "disc_audio.hpp"

namespace sr {
// Exact 30000/1001 frames or 60000/1001 fields. Carry fractional nanoseconds.
struct FrameCadence {
    unsigned remainder = 0;
    bool fields = false;
    explicit FrameCadence(bool field_rate = false) : fields(field_rate) {}
    std::chrono::nanoseconds next() {
        // One field is 16,683,333 + 1/3 ns; a full picture is twice that.
        // Carry the fraction into the next deadline rather than rounding
        // each interval independently.
        constexpr unsigned whole_ns_per_field = 16'683'333;
        constexpr unsigned fractional_ns_per_field = 1;
        constexpr unsigned fractional_ns_denominator = 3;
        const unsigned span = fields ? 1 : fields_per_picture;
        unsigned ns = span * whole_ns_per_field;
        remainder += span * fractional_ns_per_field;
        if (remainder >= fractional_ns_denominator) {
            ++ns;
            remainder -= fractional_ns_denominator;
        }
        return std::chrono::nanoseconds(ns);
    }
};

// Host clock only. The first prepared output establishes a presentation release
// epoch; due is a target submission time, never a claim about display completion.
// Adapters may enqueue early and wait on their owner, or wait synchronously.
// Subsequent fields retain rational deadlines despite isolated overruns. Recovery
// changes no board time, field count or audio sample count.
class FieldPacer {
    using Clock=std::chrono::steady_clock;
    FrameCadence cadence;
    // Host recovery cutoff only. A prolonged scheduling pause can discard
    // overdue presentation deadlines without rolling back the emulated board.
    static constexpr auto default_recovery = std::chrono::milliseconds(250);
    std::chrono::milliseconds recovery;
    Clock::time_point next=Clock::now();
    bool started=false;
public:
    explicit FieldPacer(bool fields=true,std::chrono::milliseconds recovery_delay=default_recovery)
        :cadence(fields),recovery(recovery_delay) {}
    struct Schedule {Clock::time_point due;bool primed,rebased;};
    Clock::time_point due() const {return next;}
    Schedule schedule(Clock::time_point ready) {
        const bool primed=!started;
        const bool rebased=started && ready-next>recovery;
        auto deadline=primed || rebased?ready:next;
        started=true;next=deadline+cadence.next();
        return {deadline,primed,rebased};
    }
    // Retained measurement probes used output return as their explicit boundary.
    // Keep that API so historical probe reproduction retains its old semantics.
    Schedule complete(Clock::time_point ready) {return schedule(ready);}
};

// A continuous forward run consumes regularly spaced source samples. Resampling
// each 1601/1602-sample block independently introduces a tiny repeating rate change.
// Seek, hold, reverse or speed changes establish a new source position.
struct DiscSampleClock {
    bool active = false;
    int next_frame = -1, previous_step = 0;
    double cursor = 0;
    unsigned remaining_fields = 0;
    // A movement command spans a complete disc frame (two fields). Permit only
    // that one intervening command-free field: prolonged absence is a hold, not
    // permission to keep playing through a collision or stalled transport.
    DiscAudioInterval begin_field(int frame, int step, std::int64_t timestamp,
                                 unsigned samples, const DiscAudioField &field) {
        if (!field.transport_enabled || field.seek || step < 0) {
            active = false;
            remaining_fields = 0;
            return {};
        }
        if (step > 0) {
            if (!active || remaining_fields != 0 || frame != next_frame || step != previous_step)
                cursor = timestamp * (double(disc_audio_sample_rate_hz) / media_timestamp_ticks_per_second);
            active = true;
            previous_step = step;
            next_frame = frame + step;
            remaining_fields = fields_per_picture;
        }
        if (!active || remaining_fields == 0) {
            active = false;
            return {};
        }
        DiscAudioInterval result{cursor, previous_step};
        cursor += double(samples) * previous_step;
        --remaining_fields;
        return result;
    }
    double begin(int frame, int step, std::int64_t timestamp, unsigned samples) {
        remaining_fields = 0;
        if (step <= 0) {
            active = false;
            return 0;
        }
        if (!active || frame != next_frame || step != previous_step)
            cursor = timestamp * (double(disc_audio_sample_rate_hz) / media_timestamp_ticks_per_second);
        double start = cursor;
        cursor += double(samples) * step;
        next_frame = frame + step;
        previous_step = step;
        active = true;
        return start;
    }
};
} // namespace sr
