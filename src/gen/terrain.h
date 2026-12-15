#ifndef VESPERA_GEN_TERRAIN_H
#define VESPERA_GEN_TERRAIN_H

#include <cstdint>

#include <clean-core/container/vector.hh>
#include <typed-geometry/linalg/pos.hh>
#include <typed-geometry/linalg/vec.hh>

#include "render/render_packet.h"

namespace vespera::gen {
    class Corridor;

    // fBm terrain generation
    // https://iquilezles.org/articles/fbm/
    struct TerrainParams {
        std::uint64_t m_Seed;
        tg::pos2f     m_Min;           // world x/z extents
        tg::pos2f     m_Max;
        int           m_CellsPerSide;  // grid resolution
        float         m_Amplitude;     // in meters; noise stays within +- this value
        float         m_Wavelength;    // in meters, of the largest octave
        int           m_Octaves;
        float         m_RailClearance; // the ground stays this far below the rail inside the corridor
        tg::vec4f     m_Color;
    };

    [[nodiscard]] float calc_terrain_height(
        const TerrainParams& params,
        const Corridor&      corridor,
        tg::pos2f            xz
    );

    // grid lines over the extent
    [[nodiscard]] cc::vector<render::LineVertex> generate_terrain(
        const TerrainParams& params,
        const Corridor&      corridor
    );
}

#endif
