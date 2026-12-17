#include "rail.h"

#include <clean-core/algorithm/search.hh>
#include <typed-geometry/linalg/cross.hh>
#include <typed-geometry/linalg/vec_ops.hh>
#include <typed-geometry/geometry/query/distance.hh>

#include <cmath>

namespace {
    constexpr float k_max_slope   = 0.95f; // |forward.y| if it's beyond this it's too steep for a level horizon
    constexpr float k_param_delta = 1e-3f; // half the span of the finite difference that gives forward

    float wrap(
        float value,
        float length
    ) {
        float result = std::fmod(value, length);

        if (result < 0.0f)
            result += length;

        return result;
    }

    // Catmull-rom segment evaluation in the Barry-Goldman style
    // https://en.wikipedia.org/wiki/Catmull%E2%80%93Rom_spline
    // https://splines.readthedocs.io/en/latest/euclidean/catmull-rom-barry-goldman.html
    tg::pos3f catmull_rom(
        tg::pos3f p0,
        tg::pos3f p1,
        tg::pos3f p2,
        tg::pos3f p3,
        float u
    ) {
        auto knot = [](tg::pos3f a, tg::pos3f b) {
            return std::sqrt(a.distance_to(b));
        };

        const float t0 = 0.0f;
        const float t1 = t0 + knot(p0, p1);
        const float t2 = t1 + knot(p1, p2);
        const float t3 = t2 + knot(p2, p3);
        const float t  = t1 + (t2 - t1) * u;

        auto blend = [t](tg::pos3f a, tg::pos3f b, float ta, float tb) {
            return a + (b - a) * ((t - ta) / (tb - ta));
        };

        const auto a1 = blend(p0, p1, t0, t1);
        const auto a2 = blend(p1, p2, t1, t2);
        const auto a3 = blend(p2, p3, t2, t3);
        const auto b1 = blend(a1, a2, t0, t2);
        const auto b2 = blend(a2, a3, t1, t3);

        return blend(b1, b2, t1, t2);
    }
}

namespace vespera::rail {
    RailFrame RailFrame::from_forward(
        tg::pos3f position,
        tg::vec3f forward
    ) {
        static constexpr tg::vec3f k_world_up(0, 1, 0);

        RailFrame result;

        result.m_Position = position;
        result.m_Forward  = forward;
        result.m_Right    = tg::normalize(tg::dual(tg::cross(k_world_up, forward)));
        result.m_Up       = tg::dual(tg::cross(forward, result.m_Right));

        return result;
    }

    tg::pos3f RailFrame::to_world(tg::pos3f local) const {
        return m_Position + to_world_direction(
            tg::vec3f(
                local[0],
                local[1],
                local[2]
            )
        );
    }

    tg::vec3f RailFrame::to_world_direction(tg::vec3f local) const {
        return
            m_Right   * local[0] +
            m_Up      * local[1] +
            m_Forward * local[2];
    }

    cc::result<Rail> Rail::create(
        cc::span<const tg::pos3f> control_points,
        int                       num_samples_per_segment
    ) {
        const int num_points = static_cast<int>(control_points.size());

        if (num_samples_per_segment < 1)
            return cc::error("A rail needs at least 1 sample per segment");

        if (num_points < 4)
            return cc::error("A rail needs at least 4 control points");

        for (int i = 0; i < num_points; ++i)
            if (control_points[i].distance_to(control_points[(i + 1) % num_points]) < 1e-3)
                return cc::error("Consecutive points may not coincide");

        Rail result;

        result.m_Points               = cc::vector<tg::pos3f>::create_copy_of(control_points);
        result.m_NumSamplesPerSegment = num_samples_per_segment;

        // set up the arc-length table
        const int num_samples = num_points * num_samples_per_segment;
        result.m_Distances.reserve(num_samples + 1);
        result.m_Distances.push_back(0.0f);

        float travelled = 0.0f;
        tg::pos3f previous = result.position_at_param(0.0f);

        for (int i = 1; i <= num_samples; ++i) {
            const auto current = result.position_at_param(
                static_cast<float>(i) /
                static_cast<float>(num_samples_per_segment)
            );

            travelled += previous.distance_to(current);
            result.m_Distances.push_back(travelled);

            previous = current;
        }

        // check that the rail isn't too steep
        for (int i = 0; i < num_samples; ++i)
            if (std::abs(
                result.forward_at_param(
                    static_cast<float>(i) /
                    static_cast<float>(num_samples_per_segment)
                )[1]) > k_max_slope
            )
                return cc::error("The rail is too steep for a level horizon");

        return result;
    }

    float Rail::length() const {
        return m_Distances.back();
    }

    RailFrame Rail::frame_at(float distance) const {
        const float param = param_at(distance);

        return RailFrame::from_forward(
            position_at_param(param),
            forward_at_param(param)
        );
    }

    tg::pos3f Rail::position_at_param(float param) const {
        const int num_points = static_cast<int>(m_Points.size());

        param = wrap(param, static_cast<float>(num_points));

        int segment = static_cast<int>(param);
        if (segment >= num_points)
            segment = num_points - 1; // this may happen because of float rounding at the end

        const float fraction = param - static_cast<float>(segment);

        return catmull_rom(
            m_Points[(segment - 1 + num_points) % num_points],
            m_Points[segment],
            m_Points[(segment + 1) % num_points],
            m_Points[(segment + 2) % num_points],
            fraction
        );
    }

    tg::vec3f Rail::forward_at_param(float param) const {
        return tg::normalize(
            position_at_param(param + k_param_delta) -
            position_at_param(param - k_param_delta)
        );
    }

    float Rail::param_at(float distance) const {
        const float step = wrap(distance, length());

        // determine the appropriate table step
        auto k = cc::first_greater_in_sorted(m_Distances, step) - 1;
        if (k < 0)
            k = 0;
        if (k > m_Distances.size() - 2)
            k = m_Distances.size() - 2;

        const float distance0 = m_Distances[k];
        const float distance1 = m_Distances[k + 1];
        const float fraction  = (distance1 > distance0) ? (step - distance0) / (distance1 - distance0) : 0.0f;

        return (static_cast<float>(k) + fraction) / static_cast<float>(m_NumSamplesPerSegment);
    }

    float lerp_wrapped(
        float a,
        float b,
        float t,
        float length
    ) {
        float delta = b - a;

        if (delta > 0.5f * length)
            delta -= length;
        else if (delta < -0.5f * length)
            delta += length;

        return wrap(a + delta * t, length);
    }
}
