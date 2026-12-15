#include "gen/city.h"
#include "gen/corridor.h"
#include "gen/terrain.h"
#include "rail/rail.h"

#include <clean-core/common/assert.hh>
#include <clean-core/container/span.hh>
#include <clean-core/container/vector.hh>
#include <typed-geometry/scalar/constants.hh>

#include <cmath>

namespace {
    constexpr float k_rail_radius = 200.0f;
    constexpr float k_rail_height = 20.0f;
    constexpr float k_tolerance   = 0.5f;  // meters the spline may stray from the circle
    constexpr float k_corridor    = 20.0f;

    // create points on a horizontal circle, counter-clockwise (same as test_rail.cpp)
    cc::vector<tg::pos3f> make_points_on_circle(
        int   num_points,
        float radius,
        float height
    ) {
        cc::vector<tg::pos3f> points;

        for (int i = 0; i < num_points; ++i) {
            const float angle = 2.0f * tg::pi<float> * static_cast<float>(i) / static_cast<float>(num_points);

            points.push_back(tg::pos3f(
                radius * std::cos(angle),
                height,
                radius * std::sin(angle)
            ));
        }

        return points;
    }

    // horizontal distance to the rail circle
    float distance_to_circle(tg::pos3f p) {
        return std::abs(
            std::sqrt(
                p[0] * p[0] +
                p[2] * p[2]
            ) - k_rail_radius
        );
    }

    bool same_vertices(
        const cc::vector<vespera::render::LineVertex>& a,
        const cc::vector<vespera::render::LineVertex>& b
    ) {
        if (a.size() != b.size())
            return false;

        for (cc::isize i = 0; i < a.size(); ++i)
            if (a[i] != b[i])
                return false;

        return true;
    }
}

int main() {
    using namespace vespera;

    const auto points      = make_points_on_circle(16, k_rail_radius, k_rail_height);
    auto       rail_result = rail::Rail::create(cc::span<const tg::pos3f>(points));
    CC_ASSERT_ALWAYS(rail_result.has_value(), "The circle should make a valid rail");
    const auto& rail = rail_result.value();

    for (float s = 0.0f; s < rail.length(); s += 0.5f)
        CC_ASSERT_ALWAYS(distance_to_circle(rail.frame_at(s).m_Position) < k_tolerance, "The rail should stay close to the circle");

    const gen::Corridor corridor(rail, k_corridor);

    {
        const gen::Corridor coarse(rail, k_corridor, 10.0f); // sag of a 10m chord on a 200m radius should be about 6cm

        for (float s = 0.0f; s < rail.length(); s += 0.37f) {
            const auto p       = rail.frame_at(s).m_Position;
            const auto nearest = coarse.nearest(tg::pos2f(p[0], p[2]));

            CC_ASSERT_ALWAYS(
                nearest.m_Distance < 0.1f,
                "The corridor should measure its segments instead of its samples"
            );
        }
    }

    const gen::TerrainParams terrain_params = {
        .m_Seed          = 1,
        .m_Min           = tg::pos2f(-300, -300),
        .m_Max           = tg::pos2f( 300,  300),
        .m_CellsPerSide  = 60,
        .m_Amplitude     = 40.0f,
        .m_Wavelength    = 150.0f,
        .m_Octaves       = 4,
        .m_RailClearance = 5.0f,
        .m_Color         = tg::vec4f(0, 1, 0, 1)
    };

    const gen::CityParams city_params = {
        .m_Seed        = 1,
        .m_Min         = tg::pos2f(-300, -300),
        .m_Max         = tg::pos2f( 300,  300),
        .m_BlockSize   = 30.0f,
        .m_StreetWidth = 10.0f,
        .m_MinHeight   = 10.0f,
        .m_MaxHeight   = 60.0f,
        .m_MaxSlope    = 0.3f,
        .m_Color       = tg::vec4f(0, 1, 1, 1)
    };

    // check the terrain
    {
        const auto vertices = gen::generate_terrain(terrain_params, corridor);

        CC_ASSERT_ALWAYS(vertices.size() == 4 * 60 * 61, "We expect 61 rows and 61 columns to have 60 segments");
        CC_ASSERT_ALWAYS(same_vertices(vertices, gen::generate_terrain(terrain_params, corridor)), "The same seed should give the same terrain");

        auto other_terrain_params = terrain_params;
        other_terrain_params.m_Seed = 2;
        CC_ASSERT_ALWAYS(!same_vertices(vertices, gen::generate_terrain(other_terrain_params, corridor)), "Different seeds yield different terrains");

        const float limit = k_rail_height - terrain_params.m_RailClearance;

        bool rises_above_limit_outside = false;
        for (const auto& v: vertices) {
            auto distance = distance_to_circle(v.m_Position);

            if (distance < k_corridor - k_tolerance)
                CC_ASSERT_ALWAYS(v.m_Position[1] <= limit + 1e-3f, "The ground inside the corridor should stay the clearance below the rail");
            else if (v.m_Position[1] > limit)
                rises_above_limit_outside = true;
        }

        CC_ASSERT_ALWAYS(rises_above_limit_outside, "Outside the corridor the ground rises above the rail's clearance");
    }

    // check the city; ensure there's a clear path through it
    {
        const auto vertices = gen::generate_city(city_params, terrain_params, corridor);

        CC_ASSERT_ALWAYS(!vertices.empty(),         "The city should have blocks");
        CC_ASSERT_ALWAYS(vertices.size() % 24 == 0, "Each block should have 12 edges");
        CC_ASSERT_ALWAYS(same_vertices(vertices, gen::generate_city(city_params, terrain_params, corridor)), "The same seed should give the same city");

        auto other_city_params = city_params;
        other_city_params.m_Seed = 2;
        CC_ASSERT_ALWAYS(!same_vertices(vertices, gen::generate_city(other_city_params, terrain_params, corridor)), "Different seeds yield different cities");

        for (const auto& v: vertices)
            CC_ASSERT_ALWAYS(distance_to_circle(v.m_Position) > k_corridor - k_tolerance, "No building should stand in the corridor");
    }

    return 0;
}