#include "audio/mixer.h"

#include <clean-core/common/assert.hh>
#include <clean-core/container/span.hh>
#include <clean-core/container/vector.hh>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace {
    using vespera::audio::k_channels;
    using vespera::audio::Loop;
    using vespera::audio::Mixer;

    // single click, repeated every 3.4 frames
    Loop make_loop(float click) {
        Loop result;

        result.m_Samples      = cc::vector<float>::create_filled(4, 0.0f);
        result.m_Samples[0]   = click;
        result.m_LengthFrames = 3.4;

        return result;
    }

    // renders in chunks of at most chunk_frames
    cc::vector<float> render(
        Mixer&    mixer,
        cc::isize frames,
        cc::isize chunk_frames
    ) {
        auto result = cc::vector<float>::create_filled(frames * k_channels, -9.0f);

        for (cc::isize i = 0; i < frames; i += chunk_frames) {
            const cc::isize count = std::min(chunk_frames, frames - i);

            mixer.render(
                cc::span<float>(
                    result.data() + i * k_channels,
                    count * k_channels
                )
            );
        }

        return result;
    }
}

int main() {
    // Loop starts - clicks must land on exactly rounded frames (and nowhere else)
    {
        Mixer mix(make_loop(1.0f));
        mix.set_volume(1.0f);

        const auto out = render(mix, 3'400, 3'400);

        std::int64_t repeat = 0;

        for (cc::isize frame = 0; frame < 3'400; ++frame) {
            const bool is_start = frame == std::llround(static_cast<double>(repeat) * 3.4);
            if (is_start)
                ++repeat;

            const float expected = is_start ? 1.0f : 0.0f;
            CC_ASSERT_ALWAYS(out[frame * k_channels]     == expected, "Each repeat should start on its rounded grid frame");
            CC_ASSERT_ALWAYS(out[frame * k_channels + 1] == expected, "Left and right channels should be equal");
        }

        CC_ASSERT_ALWAYS(repeat == 1'000, "3400 frames should hold 1000 repeats");
    }

    // Buffer size - devices can ask for different amounts, which must not change the actual sound produced
    {
        Mixer whole_mixer(make_loop(1.0f));
        const auto whole = render(whole_mixer, 10'000, 10'000);

        for (const cc::isize chunk : { 1, 7, 480, 1'056 }) {
            Mixer mix(make_loop(1.0f));
            const auto chunked = render(mix, 10'000, chunk);

            for (cc::isize i = 0; i < whole.size(); ++i)
                CC_ASSERT_ALWAYS(whole[i] == chunked[i], "The buffer size should not change the output");
        }
    }

    // Volume and clamping
    {
        const auto first_sample = [](float click, float volume) {
            Mixer m(make_loop(click));
            m.set_volume(volume);

            return render(m, 1, 1)[0];
        };

        CC_ASSERT_ALWAYS(first_sample(1.0f,  0.5f) == 0.5f, "Half volume should halve the output");
        CC_ASSERT_ALWAYS(first_sample(1.0f,  0.0f) == 0.0f, "Volume 0 should be silent");
        CC_ASSERT_ALWAYS(first_sample(1.0f, -1.0f) == 0.0f, "Volume should be clamped to 0");
        CC_ASSERT_ALWAYS(first_sample(0.5f,  2.0f) == 0.5f, "Volume should be clamped to 1");
        CC_ASSERT_ALWAYS(first_sample(3.0f,  1.0f) == 1.0f, "The output should be clamped to 1");
    }

    // Empty buffer
    {
        Mixer m(make_loop(1.0f));
        m.set_volume(1.0f);
        m.render({});

        CC_ASSERT_ALWAYS(render(m, 1, 1)[0] == 1.0f, "An empty buffer should not advance the loop");
    }

    return 0;
}