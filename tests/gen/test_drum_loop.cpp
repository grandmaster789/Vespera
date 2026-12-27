#include "audio/audio_format.h"
#include "gen/drum_loop.h"
#include "io/wav.h"

#include <clean-core/common/assert.hh>
#include <clean-core/container/span.hh>

#include <cmath>
#include <cstdint>

namespace {
    using vespera::audio::Loop;
    using vespera::gen::DrumBar;

    constexpr double k_bpm = 174.0;

    //         0  1  2  3  4  5  6  7  8  9 10 11 12 13 14 15
    // kick    x                             x
    // snare               x                       x
    // hat     x     x     x     x     x     x     x     x
    DrumBar make_bar() {
        using vespera::gen::k_bar_subdivision;

        DrumBar result;

        result.m_Kick[0]   = 1.0f;
        result.m_Kick[10]  = 1.0f;
        result.m_Snare[4]  = 1.0f;
        result.m_Snare[12] = 1.0f;

        for (int i = 0; i < k_bar_subdivision; i += 2)
            result.m_Hat[i] = 1.0f;

        return result;
    }

    Loop make_loop(
        std::uint64_t           seed,
        cc::span<const DrumBar> bars
    ) {
        using vespera::gen::generate_drum_loop;
        using vespera::audio::Tempo;

        return generate_drum_loop(
            seed,
            Tempo { .m_BeatsPerMinute = k_bpm },
            bars
        );
    }

    bool equal_samples(
        const Loop& a,
        const Loop& b
    ) {
        if (a.m_Samples.size() != b.m_Samples.size())
            return false;

        for (cc::isize i = 0; i < a.m_Samples.size(); ++i)
            if (a.m_Samples[i] != b.m_Samples[i])
                return false;

        return true;
    }
}

int main() {
    using vespera::audio::k_default_bpm;
    using vespera::audio::k_sample_rate;
    using vespera::audio::k_beats_per_bar;

    const cc::fixed_array<DrumBar, 2> bars = { make_bar(), make_bar() };
    const Loop                        loop = make_loop(1, bars);

    // Length
    {
        constexpr double expected_length = bars.size() * k_beats_per_bar * k_sample_rate * 60.0 / k_bpm;

        CC_ASSERT_ALWAYS(std::abs(loop.m_LengthFrames - expected_length) < 1e-6, "Two bars should last 8 beats");
        CC_ASSERT_ALWAYS(loop.m_Samples.size() == 132'414,                       "The buffer should hold the length rounded up");
    }

    // Generator reproducibility
    {
        CC_ASSERT_ALWAYS( equal_samples(loop, make_loop(1, bars)), "The same seed should yield the same loop");
        CC_ASSERT_ALWAYS(!equal_samples(loop, make_loop(2, bars)), "A different seed should yield a different loop");
    }

    // Range
    {
        for (const float sample: loop.m_Samples)
            CC_ASSERT_ALWAYS(
                std::isfinite(sample) &&
                sample >= -1.0f &&
                sample <= 1.0f,
                "Samples should be in [-1, 1]"
            );
    }

    // Fade at end of loop
    {
        DrumBar bar;
        bar.m_Kick[15] = 1.0f; // should still be active at the end of the loop

        const DrumBar single[] = { bar };
        const Loop    kick     = make_loop(1, single);

        const float threshold = 1e-3f;

        CC_ASSERT_ALWAYS(std::abs(kick.m_Samples[kick.m_Samples.size() - 1]) < threshold, "The loop should end in silence");
    }

    // Timing
    {
        DrumBar bar;
        bar.m_Kick[8] = 1.0f;

        const DrumBar single[] = { bar };
        const Loop    kick     = make_loop(1, single);

        // align everything to second scale
        // 174 bpm                  == 2.9 beats per second
        // 4 beats per bar          == 1.3793 seconds per bar
        // 16 positions per bar     == 0.0862 seconds per bar position
        // 8th bar position         == 0.689655 seconds into the loop
        // round(0.689655 x 48'000) == sample position 33'103
        constexpr cc::isize k_start  = 33'103;
        constexpr cc::isize k_window = k_sample_rate * 50 / 1000; // 50ms

        for (cc::isize i = 0; i < k_start; ++i)
            CC_ASSERT_ALWAYS(kick.m_Samples[i] == 0.0f, "Nothing should sound before the first hit");

        CC_ASSERT_ALWAYS(kick.m_Samples[k_start] != 0.0f, "The kick should start on step 8");

        float peak = 0.0f;
        for (cc::isize i = 0; i < k_start + k_window; ++i)
            peak = std::fmax(peak, std::abs(kick.m_Samples[i]));

        CC_ASSERT_ALWAYS(peak > 0.1f, "The kick should be audible");
    }

    // Silence
    {
        const DrumBar silent[] = { DrumBar() };
        const Loop    silence  = make_loop(1, silent);

        for (const float sample: silence.m_Samples)
            CC_ASSERT_ALWAYS(sample == 0.0f, "A default constructed loop should be silent");
    }

    // I/O
    {
        using vespera::io::encode_wav;

        encode_wav(loop, "test_drum_loop.wav");
    }

    return 0;
}