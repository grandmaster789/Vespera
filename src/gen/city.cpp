#include "city.h"
#include "corridor.h"
#include "hash.h"
#include "terrain.h"

#include <clean-core/container/fixed_array.hh>

#include <algorithm>
#include <cmath>

namespace vespera::gen {
    cc::vector<render::LineVertex> generate_city(
        const CityParams&    city_params,
        const TerrainParams& terrain_params,
        const Corridor&      corridor
    ) {
        cc::vector<render::LineVertex> vertices;

        float pitch =
            city_params.m_BlockSize +
            city_params.m_StreetWidth;

        if (pitch <= 0.0f)
            return vertices;

        int num_x = static_cast<int>((city_params.m_Max[0] - city_params.m_Min[0] + city_params.m_StreetWidth) / pitch);
        int num_z = static_cast<int>((city_params.m_Max[1] - city_params.m_Min[1] + city_params.m_StreetWidth) / pitch);

        float half_diagonal = city_params.m_BlockSize * std::sqrt(0.5f);

        auto add_edge = [&](tg::pos3f a, tg::pos3f b) {
            vertices.push_back({ .m_Position = a, .m_Color = city_params.m_Color });
            vertices.push_back({ .m_Position = b, .m_Color = city_params.m_Color });
        };

        for (int z = 0; z < num_z; ++z) {
            for (int x = 0; x < num_x; ++x) {
                float x0 = city_params.m_Min[0] + pitch * static_cast<float>(x);
                float z0 = city_params.m_Min[1] + pitch * static_cast<float>(z);
                float x1 = x0 + city_params.m_BlockSize;
                float z1 = z0 + city_params.m_BlockSize;

                tg::pos2f center(
                    0.5f * (x0 + x1),
                    0.5f * (z0 + z1)
                );

                // skip if this would interrupt the corridor
                if (corridor.nearest(center).m_Distance < corridor.get_radius() + half_diagonal)
                    continue;

                // figure out terrain positions
                float h00 = calc_terrain_height(terrain_params, corridor, tg::pos2f(x0, z0));
                float h10 = calc_terrain_height(terrain_params, corridor, tg::pos2f(x1, z0));
                float h01 = calc_terrain_height(terrain_params, corridor, tg::pos2f(x0, z1));
                float h11 = calc_terrain_height(terrain_params, corridor, tg::pos2f(x1, z1));

                float ground_min = std::min({ h00, h10, h01, h11 });
                float ground_max = std::max({ h00, h10, h01, h11 });

                // skip if the slope is too high
                if (ground_max - ground_min > city_params.m_MaxSlope * city_params.m_BlockSize)
                    continue;

                float height = std::lerp(
                    city_params.m_MinHeight,
                    city_params.m_MaxHeight,
                    hash_to_unit(
                        hash(x, z, city_params.m_Seed)
                    )
                );

                float y0 = ground_min;
                float y1 = ground_max + height;

                // make a block
                cc::fixed_array<float, 4> xs = { x0, x1, x1, x0 };
                cc::fixed_array<float, 4> zs = { z0, z0, z1, z1 };

                for (int i = 0; i < 4; ++i) {
                    int next = (i + 1) % 4;

                    // bottom edge
                    add_edge(
                        tg::pos3f(xs[i],    y0, zs[i]),
                        tg::pos3f(xs[next], y0, zs[next])
                    );

                    // top edge
                    add_edge(
                        tg::pos3f(xs[i],    y1, zs[i]),
                        tg::pos3f(xs[next], y1, zs[next])
                    );

                    // vertical edge
                    add_edge(
                        tg::pos3f(xs[i], y0, zs[i]),
                        tg::pos3f(xs[i], y1, zs[i])
                    );
                }
            }
        }

        return vertices;
    }
}