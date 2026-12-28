#ifndef VESPERA_AUDIO_MUSIC_CLOCK_H
#define VESPERA_AUDIO_MUSIC_CLOCK_H

#include "audio_format.h"

namespace vespera::audio {
    // convert host time to the beat that is heard at that time
    class MusicClock {
    public:
        MusicClock(
            Tempo  tempo,
            double start_host_secs
        );

        // update once per frame (relevant only when a sound device is active)
        void update(
            double stream_origin_secs,
            double elapsed_secs
        );
        void set_offset_secs(double offset); // when the offset is positive, the sound arrives later than what the OS reports

        [[nodiscard]] double beats_at(double host_secs) const;
        [[nodiscard]] double error_secs() const; // device origin minus the clock's, at the last update

    private:
        Tempo  m_Tempo;
        double m_OriginSecs; // host time at which the first beat is heard
        double m_OffsetSecs = 0.0;
        double m_ErrorSecs  = 0.0;
    };

    [[nodiscard]] double step_end_secs(
        double now_secs,
        double alpha,     // the part left over from FixedStep
        int    i,
        int    num_steps,
        double step_secs
    );
}

#endif
