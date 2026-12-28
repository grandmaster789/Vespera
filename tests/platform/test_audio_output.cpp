#include <platform/audio_output.h>
#include <audio/audio_format.h>
#include <core/engine.h>

#include <clean-core/common/assert.hh>
#include <clean-core/common/time.hh>
#include <clean-core/record/log.hh>
#include <clean-core/thread/atomic.hh>
#include <clean-core/thread/thread.hh>

#include <algorithm>
#include <cmath>
#include <cstdint>

int main() {
    using vespera::audio::k_channels;
    using vespera::core::Engine;
    using vespera::platform::AudioOutput;

    Engine engine;

    // declared in main so it outlives every AudioOutput below
    cc::atomic<std::int64_t> frames{0};

    auto start_output = [&]() {
        return AudioOutput::start([&](cc::span<float> buf) {
            for (auto& s : buf)
                s = 0.0f;
            frames.fetch_add(static_cast<std::int64_t>(buf.size()) / k_channels);
        });
    };

    // 1. an origin arrives, and 2. it is stable; 3. audio actually played
    {
        auto out = start_output();
        if (!out.has_value()) {
            CC_LOG_WARNING("no audio device: {}", out.error());
            return 77;
        }
        auto output = std::move(out.value());

        const double origin_deadline = cc::current_time_steady_secs() + 1.0;
        while (!output.stream_origin_secs().has_value() && cc::current_time_steady_secs() < origin_deadline)
            cc::this_thread_sleep_secs(0.010);

        CC_ASSERT_ALWAYS(output.stream_origin_secs().has_value(), "An origin should arrive within 1 s");
        const double first_origin = output.stream_origin_secs().value();

        double min_origin = first_origin;
        double max_origin = first_origin;

        const double stability_end = cc::current_time_steady_secs() + 2.0;
        while (cc::current_time_steady_secs() < stability_end) {
            cc::this_thread_sleep_secs(0.010);

            const auto origin = output.stream_origin_secs();
            CC_ASSERT_ALWAYS(origin.has_value(), "Origin should remain available");
            min_origin = std::min(min_origin, origin.value());
            max_origin = std::max(max_origin, origin.value());

            CC_ASSERT_ALWAYS(std::abs(origin.value() - first_origin) < 0.050, "Origin should stay within 50 ms of the first reading");
        }

        CC_LOG_INFO("origin spread: {:.3f} ms, underruns: {}", (max_origin - min_origin) * 1000.0, output.underruns());

        CC_ASSERT_ALWAYS(frames.load() > 72'000, "More than 1.5 s of frames should have been rendered");
        CC_ASSERT_ALWAYS(!output.lost(), "Audio output should not be lost");
    }

    // 4. the audio thread is really gone after destruction
    {
        const std::int64_t after_destroy = frames.load();
        cc::this_thread_sleep_secs(0.100);
        CC_ASSERT_ALWAYS(frames.load() == after_destroy, "Frame count must not change after AudioOutput destruction");
    }

    // 5. starting and stopping in quick succession must not hang
    for (int i = 0; i < 10; ++i) {
        auto out = start_output();
        CC_ASSERT_ALWAYS(out.has_value(), "Quick successive start should succeed");
    } // destroyed right here, joining the thread before the next iteration

    return 0;
}
