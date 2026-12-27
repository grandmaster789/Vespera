#include "mixer.h"

#include <cmath>
#include <utility>

#include <clean-core/common/utility.hh>

namespace {
    // Currently a Loop lasts 132'413.793 frames, but a repeat can only start on a whole frame
    // Here we calculate each start from the repeat number by rounding to the nearest frame.
    // Because it is calculated from a repeat number, the error never exceeds over half a frame.
    std::int64_t repeat_start(
        std::int64_t repeat,
        double       length_frames
    ) {
        return std::llround(static_cast<double>(repeat) * length_frames);
    }
}

namespace vespera::audio {
    Mixer::Mixer(Loop loop):
        m_Loop(std::move(loop))
    {
        m_NextStart = repeat_start(1, m_Loop.m_LengthFrames);
    }

    void Mixer::render(cc::span<float> interleaved_frame_out) {
        const float volume = m_Volume.load(cc::memory_order_relaxed);

        // A frame is one moment in time in stereo - interleaved floats for left and right channels
        // the Loop is mono; here we apply volume and convert it to stereo
        for (cc::isize i = 0; i < interleaved_frame_out.size(); i += k_channels) {
            if (m_Frame == m_NextStart) {
                ++m_Repeat;
                m_RepeatStart = m_NextStart;
                m_NextStart   = repeat_start(m_Repeat + 1, m_Loop.m_LengthFrames);
            }

            const float sample = cc::clamp(
                m_Loop.m_Samples[m_Frame - m_RepeatStart] * volume,
                -1.0f,
                1.0f
            );

            for (int channel = 0; channel < k_channels; ++channel)
                interleaved_frame_out[i + channel] = sample;

            ++m_Frame;
        }
    }

    void Mixer::set_volume(float value) {
        m_Volume.store(
            cc::clamp(value, 0.0f, 1.0f),
            cc::memory_order_relaxed // no other data depends on the volume, so relaxed is enough
        );
    }
}
