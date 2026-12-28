#ifndef VESPERA_AUDIO_MIXER_H
#define VESPERA_AUDIO_MIXER_H

#include "audio_format.h"
#include <cstdint>

#include <clean-core/container/span.hh>
#include <clean-core/thread/atomic.hh>

namespace vespera::audio {
    //
    // NOTE this should not allocate/lock/log
    //      If the mixer is late, pops and crackles will be audible
    class Mixer {
    public:
        explicit Mixer(Loop loop);

        void render(cc::span<float> interleaved_frame_out); // called by the audio thread, overwrites k_channels per frame
        void set_volume(float value);                       // clamped to [0, 1]. Threadsafe

    private:
        Loop              m_Loop;

        std::int64_t      m_Frame       = 0; // next frame to render
        std::int64_t      m_Repeat      = 0;
        std::int64_t      m_RepeatStart = 0; // first frame of this repeat
        std::int64_t      m_NextStart   = 0; // first frame of the next one

        cc::atomic<float> m_Volume { 0.5f }; // NOTE implicitly this becomes immovable because of the atomic
    };
}

#endif
