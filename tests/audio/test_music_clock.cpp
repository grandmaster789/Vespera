#include "audio/music_clock.h"

#include <clean-core/common/assert.hh>

#include <cmath>

namespace {
    using vespera::audio::MusicClock;
    using vespera::audio::Tempo;

    constexpr Tempo k_tempo = { .m_BeatsPerMinute = 120.0 }; // exactly 2 beats per second

    bool is_near(
        double a,
        double b,
        double tolerance
    ) {
        return std::abs(a - b) < tolerance;
    }

    void settle(
        MusicClock& clock,
        double      origin,
        double      secs,
        int         updates_per_sec
    ) {
        const int num_updates = static_cast<int>(std::lround(secs * updates_per_sec));

        for (int i = 0; i < num_updates; ++i)
            clock.update(origin, 1.0 / updates_per_sec);
    }
}

int main() {
    // without updates
    {
        const MusicClock mc(k_tempo, 100.0);

        CC_ASSERT_ALWAYS(
            is_near(
                mc.beats_at(100.0),
                0.0,
                1e-9
            ), "First beat should be heard at the start"
        );
        CC_ASSERT_ALWAYS(
            is_near(
                mc.beats_at(103.0),
                6.0,
                1e-9
            ),
            "3 seconds should last 6 beats exactly"
        );
    }

    {
        MusicClock mc(k_tempo, 100.0);

        settle(mc, 100.010, 2.0, 60);

        CC_ASSERT_ALWAYS(
            is_near(
                mc.beats_at(103.0),
                6.0 - 0.02,
                1e-6
            ),
            "A later origin should give fewer beats"
        );

        MusicClock shifted(k_tempo, 100.0);

        shifted.set_offset_secs(0.1);

        CC_ASSERT_ALWAYS(
            is_near(
                shifted.beats_at(103.0),
                6.0 - 0.2,
                1e-9
            ),
            "A positive offset should give fewer beats"
        );

        shifted.set_offset_secs(-0.1);

        CC_ASSERT_ALWAYS(
            is_near(
                shifted.beats_at(103.0),
                6.0 + 0.2,
                1e-9
            ),
            "A negative offset should give more beats"
        );
    }

    // jitter in both directions should smooth towards the average
    {
        MusicClock mc(k_tempo, 100.0);

        for (int i = 0; i < 5 * 60; ++i) {
            if (i % 2)
                mc.update(100.0 + 0.003, 1.0 / 60.0); // 3ms positive
            else
                mc.update(100.0 - 0.003, 1.0 / 60.0); // 3ms negative

            const double now = 100.0 + (i + 1) / 60.0;

            CC_ASSERT_ALWAYS(
                is_near(
                    mc.beats_at(now),
                    (now - 100.0) * 2.0,
                    0.002
                ),
                "Jitter of 3 ms should be smoothed to under 1 ms"
            );
        }
    }

    // 30 and 240 updates per second should give the same result
    {
        MusicClock slow(k_tempo, 100.0);
        MusicClock fast(k_tempo, 100.0);

        settle(slow, 100.020, 0.5, 30);  // 30 fps
        settle(fast, 100.020, 0.5, 240); // 240 fps

        CC_ASSERT_ALWAYS(
            is_near(
                slow.beats_at(103.0),
                fast.beats_at(103.0),
                1e-9
            ),
            "The frame rate should not affect the smoothing"
        );

        CC_ASSERT_ALWAYS(
            !is_near(
                slow.beats_at(103.0),
                6.0 - 0.04,
                1e-6
            ),
            "The clock should still be settling"
        );
    }

    // Drift: a device running 0.01% fast for 10 minutes:
    {
        MusicClock clock(k_tempo, 100.0);

        for (int i = 1; i <= 10 * 60 * 60; ++i) {
            const double secs   = i / 60.0;
            const double origin = 100.0 - secs * 100e-6;

            clock.update(origin, 1.0 / 60.0);

            const double now = 100.0 + secs;
            CC_ASSERT_ALWAYS(is_near(clock.beats_at(now), (now - origin) * 2.0, 0.0002), "The clock should follow a slow drift within 0.1 ms");
        }
    }

    // A large error, and updates that stop:
    {
        MusicClock clock(k_tempo, 100.0);
        clock.update(100.2, 1.0 / 60.0);

        CC_ASSERT_ALWAYS(is_near(clock.error_secs(),    0.2,       1e-9), "The error should be the device's origin minus the clock's");
        CC_ASSERT_ALWAYS(is_near(clock.beats_at(103.0), 6.0 - 0.4, 1e-9), "A large error should be taken over at once");
    }
    {
        MusicClock clock(k_tempo, 100.0);
        settle(clock, 100.020, 0.1, 60); // halfway through a correction

        const double before = clock.beats_at(103.0);
        CC_ASSERT_ALWAYS(is_near(clock.beats_at(104.0), before + 2.0, 1e-9), "The clock should continue without a jump");
    }

    // Step times, including the step from one frame to the next:
    {
        using vespera::audio::step_end_secs;

        constexpr double k_step = 1.0 / 120.0;
        constexpr double k_now  = 50.0;

        // 3 steps, a quarter of a step left over
        const double first  = step_end_secs(k_now, 0.25, 0, 3, k_step);
        const double second = step_end_secs(k_now, 0.25, 1, 3, k_step);
        const double third  = step_end_secs(k_now, 0.25, 2, 3, k_step);

        CC_ASSERT_ALWAYS(is_near(second - first, k_step, 1e-9), "Steps should be one step apart");
        CC_ASSERT_ALWAYS(is_near(third - second, k_step, 1e-9), "Steps should be one step apart");
        CC_ASSERT_ALWAYS(is_near(third, k_now - 0.25 * k_step, 1e-9), "The last step should end alpha before now");

        // the next frame is 2.25 steps later: 0.25 + 2.25 = 2 steps, half a step left over
        const double next = step_end_secs(k_now + 2.25 * k_step, 0.5, 0, 2, k_step);
        CC_ASSERT_ALWAYS(is_near(next - third, k_step, 1e-9), "Steps should stay one step apart across frames");
    }

    return 0;
}