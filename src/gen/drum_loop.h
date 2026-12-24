#ifndef VESPERA_GEN_DRUM_LOOP_H
#define VESPERA_GEN_DRUM_LOOP_H

#include "audio/audio_format.h"

#include <cstdint>

#include <clean-core/container/fixed_array.hh>
#include <clean-core/container/span.hh>

namespace vespera::gen {
    constexpr int k_bar_subdivision = 16;

    // the values indicate sample velocities (may vary per voice within each bar)
    struct DrumBar {
        cc::fixed_array<float, k_bar_subdivision> m_Kick  = {};
        cc::fixed_array<float, k_bar_subdivision> m_Snare = {};
        cc::fixed_array<float, k_bar_subdivision> m_Hat   = {};
    };

    [[nodiscard]] audio::Loop generate_drum_loop(
        std::uint64_t           seed,
        audio::Tempo            tempo,
        cc::span<const DrumBar> bars
    );

}

#endif
