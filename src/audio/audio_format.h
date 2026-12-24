#ifndef VESPERA_AUDIO_AUDIO_FORMAT_H
#define VESPERA_AUDIO_AUDIO_FORMAT_H

#include <clean-core/container/vector.hh>

namespace vespera::audio {
    constexpr int    k_sample_rate   = 48'000; // Hz
    constexpr int    k_channels      = 2;
    constexpr int    k_beats_per_bar = 4;
    constexpr double k_default_bpm   = 174.0;

    struct Tempo {
        double m_BeatsPerMinute = k_default_bpm;
    };

    [[nodiscard]] constexpr double frames_per_beat(Tempo t);

    struct Loop {
        cc::vector<float> m_Samples;            // mono, ceil(m_LengthFrames) of them
        double            m_LengthFrames = 0.0; // exact musical length, usually not a whole number
    };
}

#include "audio_format.inl"

#endif

