#ifndef VESPERA_RAIL_RAIL_H
#define VESPERA_RAIL_RAIL_H

#include <clean-core/container/span.hh>
#include <clean-core/container/vector.hh>
#include <clean-core/error/result.hh>
#include <typed-geometry/linalg/pos.hh>
#include <typed-geometry/linalg/vec.hh>

namespace vespera::rail {
    struct RailFrame {
        // Right and up from world up (0, 1, 0) so the frame never rolls
        // forward must be unit length
        [[nodiscard]] static RailFrame from_forward(
            tg::pos3f position,
            tg::vec3f forward
        );
        [[nodiscard]] tg::pos3f to_world(tg::pos3f local) const; // local position (right, up, forward)
        [[nodiscard]] tg::vec3f to_world_direction(tg::vec3f local) const;

        tg::pos3f m_Position;
        tg::vec3f m_Forward;
        tg::vec3f m_Right;
        tg::vec3f m_Up;
    };

    // a closed Catmull-Rom spline (centripetal) walked by distance at constant speed
    class Rail {
    public:
        // at least 4 points required; no consecutive points should be on top of each other,
        // and nowhere should be super steep
        static cc::result<Rail> create(
            cc::span<const tg::pos3f> control_points,
            int                       num_samples_per_segment = 64
        );

        [[nodiscard]] float     length() const;
        [[nodiscard]] RailFrame frame_at(float distance) const; // distance wraps

    private:
        Rail() = default;

        [[nodiscard]] tg::pos3f position_at_param(float param) const; // param = segment index + fraction, wraps around
        [[nodiscard]] tg::vec3f forward_at_param(float param) const;  // param = segment index + fraction, wraps around
        [[nodiscard]] float     param_at(float distance) const;

        cc::vector<tg::pos3f> m_Points;
        cc::vector<float>     m_Distances; // arclength at param k/m_NumSamplesPerSegment; starts at 0
        int                   m_NumSamplesPerSegment = 0;
    };

    // lerp along a loop of a given length, taking the shortest way across the wrap
    [[nodiscard]] float lerp_wrapped(
        float a,
        float b,
        float t,
        float length
    );
}

#endif
