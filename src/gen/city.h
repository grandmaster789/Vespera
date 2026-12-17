#ifndef VESPERA_GEN_CITY_H
#define VESPERA_GEN_CITY_H

#include <cstdint>

#include <clean-core/container/vector.hh>
#include <typed-geometry/linalg/pos.hh>
#include <typed-geometry/linalg/vec.hh>

#include "render/render_packet.h"

namespace vespera::gen {
    class Corridor;
    struct TerrainParams;

    struct CityParams {
        std::uint64_t m_Seed;
        tg::pos2f     m_Min;         // world x/z extent
        tg::pos2f     m_Max;
        float         m_BlockSize;   // in meters - square blocks
        float         m_StreetWidth; // meters between blocks
        float         m_MinHeight;   // in meters
        float         m_MaxHeight;
        float         m_MaxSlope;    // when the ground below it rises more than this, a block gets skipped
        tg::vec4f     m_Color;
    };

    // single box per block, standing on the terrain at its lowest corner
    // makes sure not to place blocks in the corridor
    [[nodiscard]] cc::vector<render::LineVertex> generate_city(
        const CityParams&    params,
        const TerrainParams& terrain,
        const Corridor&      corridor
    );
}

#endif
