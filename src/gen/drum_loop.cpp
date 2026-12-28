#include "drum_loop.h"
#include "hash.h"

#include <cmath>
#include <algorithm>

#include <clean-core/common/utility.hh>

#include <typed-geometry/scalar/constants.hh>

namespace {
    // voice generators for kick, snare and hat
    //
    //      sample(t) = source(t) * exp(-t / tau)
    //
    //      after 7x tau, only 0.1% of the source is left
    //
    // NOTE there are some magic constants here


    // one past the last sample of a hit
    cc::isize hit_end(
        cc::isize start,
        double    tau,
        cc::isize size
    ) {
        using vespera::audio::k_sample_rate;

        return std::min(
            size,
            start + static_cast<cc::isize>(7.0 * tau * k_sample_rate)
        );
    }

    // noise in [-1, 1)
    float audio_noise(
        cc::isize     index, // position in the loop
        int           voice, // 1 == snare, 2 == hat
        std::uint64_t seed
    ) {
        using vespera::gen::hash_to_unit;
        using vespera::gen::hash;
        using std::int32_t;

        return hash_to_unit(
            hash(static_cast<int32_t>(index), voice, seed)
        ) * 2.0f - 1.0f; // rescale from [0, 1) to [-1, 1)
    }

    // A sine whose pitch drops quickly from 150 to 50 Hz
    void generate_kick(
        cc::span<float>& out,
        cc::isize        start,
        float            velocity
    ) {
        using vespera::audio::k_sample_rate;

        constexpr double k_tau   = 0.060;
        constexpr double k_decay = 0.020;

        const auto end = hit_end(start, k_tau, out.size());
        double phase = 0.0;

        for (auto i = start; i < end; ++i) {
            const double t        = static_cast<double>(i - start) / k_sample_rate;
            const double freq     = 50.0 + 100 * std::exp(-t / k_decay);
            const double envelope = std::exp(-t / k_tau);

            phase  += 2.0 * tg::pi<double> * freq / k_sample_rate;
            out[i] += static_cast<float>(
                0.7 * std::sin(phase) * envelope
            ) * velocity;
        }
    }

    // a sine with constant pitch, and added noise rattle
    void generate_snare(
        cc::span<float>& out,
        cc::isize        start,
        float            velocity,
        std::uint64_t    seed
    ) {
        using vespera::audio::k_sample_rate;

        constexpr double k_tau   = 0.045;

        const auto end = hit_end(start, k_tau, out.size());

        for (auto i = start; i < end; ++i) {
            const double t           = static_cast<double>(i - start) / k_sample_rate;
            const double envelope    = std::exp(-t / k_tau);
            const double snare_noise = audio_noise(i, 1, seed);

            out[i] += static_cast<float>(
                0.5 * (0.5 * std::sin(2.0 * tg::pi<double> * 180.0 * t) + 0.5 * snare_noise)
                * envelope
            ) * velocity;
        }
    }

    // take two noise samples and remove low frequencies, retain hiss
    void generate_hat(
        cc::span<float>& out,
        cc::isize        start,
        float            velocity,
        std::uint64_t    seed
    ) {
        using vespera::audio::k_sample_rate;

        constexpr double k_tau   = 0.012;

        const auto end = hit_end(start, k_tau, out.size());

        float  previous_sample = 0.0;

        for (auto i = start; i < end; ++i) {
            const double t         = static_cast<double>(i - start) / k_sample_rate;
            const double envelope  = std::exp(-t / k_tau);
            const float  hat_noise = audio_noise(i, 2, seed);

            out[i] += static_cast<float>(
                0.15 * (hat_noise - previous_sample)
                * envelope
            ) * velocity;

            previous_sample = hat_noise;
        }
    }
}

namespace vespera::gen {
    audio::Loop generate_drum_loop(
        std::uint64_t           seed,
        audio::Tempo            tempo,
        cc::span<const DrumBar> bars
    ) {
        using audio::Loop;
        using audio::frames_per_beat;
        using audio::k_beats_per_bar;
        using audio::k_sample_rate;
        using cc::isize;
        using cc::clamp;
        using std::ceil;

        Loop result;

        // allocate the buffer

        const double beat_frames = frames_per_beat(tempo);
        result.m_LengthFrames    = bars.size() * k_beats_per_bar * beat_frames;
        result.m_Samples         = cc::vector<float>::create_filled(
            isize(ceil(result.m_LengthFrames)),
            0.0f
        );

        // fill the bar with samples

        const double    step_frames = beat_frames * k_beats_per_bar / k_bar_subdivision;
        cc::span<float> out(result.m_Samples);

        for (isize i = 0; i < bars.size() * k_bar_subdivision; ++i) {
            const auto& bar   = bars[i / k_bar_subdivision];
            const isize step  = i % k_bar_subdivision;
            const isize start = std::llround(static_cast<double>(i) * step_frames);

            if (bar.m_Kick[step] > 0.0f)
                generate_kick(out, start, bar.m_Kick[step]);
            if (bar.m_Snare[step] > 0.0f)
                generate_snare(out, start, bar.m_Snare[step], seed);
            if (bar.m_Hat[step] > 0.0f)
                generate_hat(out, start, bar.m_Hat[step], seed);
        }

        // clamp the samples to [-1, 1]
        for (auto& x: result.m_Samples)
            x = clamp(x, -1.0f, 1.0f);

        // fade the last 5ms to prevent clicking
        constexpr isize k_fade_period_ms = 5;
        constexpr isize k_fade_samples   = k_sample_rate * k_fade_period_ms / 1'000;

        for (isize i = std::max<isize>(0, out.size() - k_fade_samples); i < out.size(); ++i)
            out[i] *= static_cast<float>(out.size() - 1 - i) / k_fade_samples;

        return result;
    }
}