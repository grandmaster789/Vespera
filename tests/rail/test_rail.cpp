#include "rail/rail.h"

#include <clean-core/common/assert.hh>
#include <clean-core/container/span.hh>
#include <clean-core/container/vector.hh>
#include <typed-geometry/linalg/vec_ops.hh>
#include <typed-geometry/geometry/query/distance.hh>
#include <typed-geometry/scalar/constants.hh>

#include <cmath>

namespace {
    bool is_near(
        float a,
        float b,
        float tolerance
    ) {
        return std::abs(a - b) <= tolerance;
    }

    bool is_near(
        tg::vec3f a,
        tg::vec3f b,
        float tolerance
    ) {
        return (a - b).length() <= tolerance;
    }

    bool is_near(
        tg::pos3f a,
        tg::pos3f b,
        float tolerance
    ) {
        return (a - b).length() <= tolerance;
    }

    // create points on a horizontal circle, counter-clockwise
    cc::vector<tg::pos3f> make_points_on_circle(
        int num_points,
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
}

int main() {
    using vespera::rail::Rail;
    using vespera::rail::RailFrame;
    using vespera::rail::lerp_wrapped;

    // going straight ahead
    {
        auto ahead = RailFrame::from_forward(
            tg::pos3f(0.0f, 0.0f, 0.0f),
            tg::vec3f(0.0f, 0.0f, 1.0f)
        );
        CC_ASSERT_ALWAYS(is_near(ahead.m_Right,                      tg::vec3f(1, 0, 0), 1e-6f), "Right should be +x when looking along +z");
        CC_ASSERT_ALWAYS(is_near(ahead.m_Up,                         tg::vec3f(0, 1, 0), 1e-6f), "Up should be +y when looking along +z");
        CC_ASSERT_ALWAYS(is_near(ahead.to_world(tg::pos3f(1, 2, 3)), tg::pos3f(1, 2, 3), 1e-6f), "Local x/y/z should be right/up/forward");
    }

    // flat circle loop
    {
        constexpr float k_radius = 200.0f;
        const auto points = make_points_on_circle(16, k_radius, 20.0f);

        auto circle_rail_result = Rail::create(cc::span<const tg::pos3f>(points));
        CC_ASSERT_ALWAYS(circle_rail_result.has_value(), "The point set should make a valid rail");
        const auto& rail = circle_rail_result.value();

        constexpr float circumference = 2.0f * tg::pi<float> * k_radius;
        CC_ASSERT_ALWAYS(
            is_near(
                rail.length(),
                circumference,
                0.01f * circumference
            ),
            "The loop should be close to the circle"
        );
        CC_ASSERT_ALWAYS(
            is_near(
                rail.frame_at(rail.length() - 0.5f)
                    .m_Position
                    .distance_to(rail.frame_at(0.5f).m_Position),
                1.0f,
                0.02f
            ),
            "The rail should close smoothly: 1 m across the seam should be 1 m"
        );

        // test at several segments in the loop
        for (float s = 0.0f; s < rail.length(); s += 7.3f) {
            const auto a = rail.frame_at(s);
            const auto b = rail.frame_at(s + 1.0f);

            CC_ASSERT_ALWAYS(is_near(a.m_Position.distance_to(b.m_Position), 1.0f, 0.02f), "1 distance along the rail should move approximately 1 metre");

            CC_ASSERT_ALWAYS(is_near(a.m_Forward.length(), 1.0f, 1e-4f), "Forward should be unit length");
            CC_ASSERT_ALWAYS(is_near(a.m_Right.length(),   1.0f, 1e-4f), "Right should be unit length");
            CC_ASSERT_ALWAYS(is_near(a.m_Up.length(),      1.0f, 1e-4f), "Up should be unit length");

            CC_ASSERT_ALWAYS(is_near(tg::dot(a.m_Forward, a.m_Right), 0.0f, 1e-4f), "Forward and right should be perpendicular");
            CC_ASSERT_ALWAYS(is_near(tg::dot(a.m_Forward, a.m_Up),    0.0f, 1e-4f), "Forward and up should be perpendicular");
            CC_ASSERT_ALWAYS(is_near(tg::dot(a.m_Right, a.m_Up),      0.0f, 1e-4f), "Right and up should be perpendicular");

            CC_ASSERT_ALWAYS(is_near(a.m_Right[1], 0.0f,               1e-4f), "Right should be horizontal; the rail should not roll");
            CC_ASSERT_ALWAYS(is_near(a.m_Up,       tg::vec3f(0, 1, 0), 1e-3f), "On a flat loop, up should be world-aligned");
        }
    }

    // triangle is insufficient
    {
        constexpr float k_radius = 200.0f;
        const auto triangle_points = make_points_on_circle(3, k_radius, 0.0f);

        CC_ASSERT_ALWAYS(!Rail::create(cc::span<const tg::pos3f>(triangle_points)).has_value(), "A rail needs at least 4 points");
    }

    // vertical square is too steep
    {
        cc::vector<tg::pos3f> wall;
        wall.push_back(tg::pos3f(  0,   0, 0));
        wall.push_back(tg::pos3f(  0, 100, 0));
        wall.push_back(tg::pos3f(100, 100, 0));
        wall.push_back(tg::pos3f(100,   0, 0));

        CC_ASSERT_ALWAYS(!Rail::create(cc::span<const tg::pos3f>(wall)).has_value(), "A rail too steep for a level horizon should be refused");
    }

    // blending distances across the loop's end goes the shortest way
    {
        CC_ASSERT_ALWAYS(is_near(lerp_wrapped(990.0f, 10.0f, 0.5f, 1000.0f), 0.0f,  1e-3f), "Blending across the end should take the shortest path");
        CC_ASSERT_ALWAYS(is_near(lerp_wrapped( 10.0f, 20.0f, 0.5f, 1000.0f), 15.0f, 1e-3f), "Blending inside the loop should be a plain lerp");
    }
}
