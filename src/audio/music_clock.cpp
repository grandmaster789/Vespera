#include "music_clock.h"

#include <cmath>

namespace {
    constexpr double k_max_error_secs = 0.050; // above this, apply jumps instead of smoothing
    constexpr double k_smoothing_secs = 0.100; // the error shrinks to 37% in this time
}

namespace vespera::audio {
    MusicClock::MusicClock(
        Tempo  tempo,
        double start_host_secs
    ):
        m_Tempo(tempo),
        m_OriginSecs(start_host_secs)
    {
    }

    void MusicClock::update(
        double stream_origin_secs,
        double elapsed_secs
    ) {
        m_ErrorSecs = stream_origin_secs - m_OriginSecs;

        // use smoothing to compensate for drift; if the difference is too big, jump instead
        // jitter should average out
        if (std::abs(m_ErrorSecs) > k_max_error_secs)
            m_OriginSecs = stream_origin_secs;
        else
            m_OriginSecs += m_ErrorSecs * (1.0 - std::exp(-elapsed_secs / k_smoothing_secs));
    }

    void MusicClock::set_offset_secs(double offset) {
        m_OffsetSecs = offset;
    }

    double MusicClock::beats_at(double host_secs) const {
        return (host_secs - m_OffsetSecs - m_OriginSecs) * m_Tempo.m_BeatsPerMinute / 60.0;
    }

    double MusicClock::error_secs() const {
        return m_ErrorSecs;
    }

    double step_end_secs(
        double now_secs,
        double alpha,
        int    i,
        int    num_steps,
        double step_secs
    ) {
        return now_secs - (alpha + num_steps - 1 - i) * step_secs;
    }
}