#ifndef VESPERA_AUDIO_AUDIO_FORMAT_INL
#define VESPERA_AUDIO_AUDIO_FORMAT_INL

#include "audio_format.h"

namespace vespera::audio {
    [[nodiscard]] constexpr double frames_per_beat(Tempo t) {
        return k_sample_rate * 60.0 / t.m_BeatsPerMinute;
    }
}

#endif

