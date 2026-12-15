#include "terrain.h"
#include "corridor.h"
#include "hash.h"

#include <algorithm>
#include <cmath>

namespace {
    constexpr float k_valley_slope = 0.5f; // rise per meter of the valley walls outside of the corridor

    float lattice_value(
        std::int32_t  x,
        std::int32_t  z,
        std::uint64_t seed
    ) {
        // rescale from [0, 1) to [-1, 1)
        return vespera::gen::hash_to_unit(
            vespera::gen::hash(x, z, seed)
        ) * 2.0f - 1.0f;
    }

    // smoothly interpolate lattice values, in [-1, 1]
    float value_noise(
        float         x,
        float         z,
        std::uint64_t seed
    ) {
        float x0 = std::floor(x);
        float z0 = std::floor(z);
        auto ix = static_cast<std::int32_t>(x0);
        auto iz = static_cast<std::int32_t>(z0);

        // 3 * t^2 - 2 * t^3
        auto smooth = [](float t) {
            return t * t * (3.0f - 2.0f * t);
        };

        float u = smooth(x - x0);
        float v = smooth(z - z0);

        float near_row = std::lerp(lattice_value(ix, iz,     seed), lattice_value(ix + 1, iz,     seed), u);
        float far_row  = std::lerp(lattice_value(ix, iz + 1, seed), lattice_value(ix + 1, iz + 1, seed), u);

        return std::lerp(near_row, far_row, v);
    }

    // octaves at doubling frequency and halving amplitude, normalized to [-1, 1]
    float fractal_noise(
        const vespera::gen::TerrainParams& params,
        tg::pos2f                          xz
    ) {
        float frequency = 1.0f / params.m_Wavelength;
        float amplitude = 1.0f;
        float sum       = 0.0f;
        float total     = 0.0f;

        for (int octave = 0; octave < params.m_Octaves; octave++) {
            std::uint64_t octave_seed = params.m_Seed + static_cast<std::uint64_t>(octave);

            sum   += amplitude * value_noise(xz[0] * frequency, xz[1] * frequency, octave_seed);
            total += amplitude;

            frequency *= 2.0f;
            amplitude *= 0.5f;
        }

        if (total > 0.0f)
            return sum / total;

        return 0.0f;
    }
}

namespace vespera::gen {
    float calc_terrain_height(
        const TerrainParams& params,
        const Corridor&      corridor,
        tg::pos2f            xz
    ) {
        auto  nearest = corridor.nearest(xz);
        float ceiling =
            nearest.m_RailHeight -
            params.m_RailClearance +
            std::max(
                0.0f,
                nearest.m_Distance - corridor.get_radius()
            ) * k_valley_slope;

        return std::min(
            params.m_Amplitude * fractal_noise(params, xz),
            ceiling
        );
    }

    cc::vector<render::LineVertex> generate_terrain(
        const TerrainParams& params,
        const Corridor&      corridor
    ) {
        int num_cells = params.m_CellsPerSide;
        if (num_cells <= 0)
            return {};

        float cell_x = (params.m_Max[0] - params.m_Min[0]) / static_cast<float>(num_cells);
        float cell_z = (params.m_Max[1] - params.m_Min[1]) / static_cast<float>(num_cells);

        // first establish heights at grid intersections - points are shared by up to 4 line segments
        cc::vector<tg::pos3f> points;
        points.reserve((num_cells + 1) * (num_cells + 1));

        for (int j = 0; j <= num_cells; ++j) {
            for (int i = 0; i <= num_cells; ++i) {
                const tg::pos2f xz(
                    params.m_Min[0] + cell_x * static_cast<float>(i),
                    params.m_Min[1] + cell_z * static_cast<float>(j)
                );

                float y = calc_terrain_height(params, corridor, xz);

                points.push_back(tg::pos3f(xz[0], y, xz[1]));
            }
        }

        auto get_point = [&](int i, int j) {
            return points[j * (num_cells + 1) + i];
        };

        // convert grid points into line segments
        cc::vector<render::LineVertex> vertices;
        vertices.reserve(4 * num_cells * (num_cells + 1));

        auto add_segment = [&](tg::pos3f a, tg::pos3f b) {
            vertices.push_back({ .m_Position = a, .m_Color = params.m_Color });
            vertices.push_back({ .m_Position = b, .m_Color = params.m_Color });
        };

        for (int j = 0; j <= num_cells; ++j) {
            for (int i = 0; i < num_cells; ++i) {
                auto x0 = get_point(i, j);
                auto x1 = get_point(i + 1, j);
                auto z0 = get_point(j, i);
                auto z1 = get_point(j, i + 1);


                add_segment(x0, x1); // along the x-axis
                add_segment(z0, z1); // along the z-axis
            }
        }

        return vertices;
    }
}