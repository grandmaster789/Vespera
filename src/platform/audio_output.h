#ifndef VESPERA_PLATFORM_AUDIO_OUTPUT_H
#define VESPERA_PLATFORM_AUDIO_OUTPUT_H

#include <clean-core/container/span.hh>
#include <clean-core/error/result.hh>
#include <clean-core/error/optional.hh>
#include <clean-core/memory/unique_ptr.hh>
#include <clean-core/function/unique_function.hh>

namespace vespera::platform {
    using AudioRender = cc::unique_function<void(cc::span<float>)>; // interleaved; audio thread

    class AudioOutput {
    public:
        static cc::result<AudioOutput> start(AudioRender render); // error without a device
        ~AudioOutput(); // stops the stream and joins the thread

        AudioOutput             (AudioOutput&&) noexcept;
        AudioOutput& operator = (AudioOutput&&) noexcept;
        AudioOutput             (const AudioOutput&) = delete;
        AudioOutput& operator = (const AudioOutput&) = delete;

        // host time at which frame 0 is heard; empty until the first reading
        [[nodiscard]] cc::optional<double> stream_origin_secs() const;
        [[nodiscard]] bool                 lost() const;
        [[nodiscard]] int                  underruns() const;

    private:
        struct Impl;
        explicit AudioOutput(cc::unique_ptr<Impl>&& impl);
        cc::unique_ptr<Impl> m_Impl;
    };
}

#endif
