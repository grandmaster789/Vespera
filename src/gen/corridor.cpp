#include "corridor.h"

#include <typed-geometry/linalg/vec_ops.hh>

#include <algorithm>
#include <cmath>
#include <limits>

namespace vespera::gen {
    Corridor::Corridor(
        const rail::Rail& rail,
        float             radius,
        float             sample_spacing
    ):
        m_Radius(radius)
    {
        float length      = rail.length();
        int   num_samples = static_cast<int>(std::ceil(length / sample_spacing));

        if (num_samples < 3)
            num_samples = 3;

        m_Samples.reserve(num_samples);

        for (int i = 0; i < num_samples; ++i) {
            m_Samples.push_back(
                rail.frame_at(
                    length * static_cast<float>(i) /
                    static_cast<float>(num_samples)
                ).m_Position
            );
        }
    }

    // linear search the samples for the closest one
    // NOTE if this gets too slow, we can take a look at spatial acceleration structures
    Corridor::Nearest Corridor::nearest(tg::pos2f xz) const {
        Nearest result = {
            .m_Distance   = std::numeric_limits<float>::max(),
            .m_RailHeight =  0.0f
        };

        int num_samples = static_cast<int>(m_Samples.size());

        for (int i = 0; i < num_samples; ++i) {
            const auto a = m_Samples[i];
            const auto b = m_Samples[(i + 1) % num_samples];

            // project in x/z and clamp to its ends
            const tg::vec2f ab( b[0] - a[0],  b[2] - a[2]);
            const tg::vec2f ap(xz[0] - a[0], xz[1] - a[2]);

            const float ab_sq_length = tg::dot(ab, ab);

            float t = 0.0f;
            if (ab_sq_length <= 0.0f) {
                t = tg::dot(ap, ab) / ab_sq_length;
                t = std::clamp(t, 0.0f, 1.0f);
            }

            float distance = (ap - ab * t).length();

            if (distance < result.m_Distance) {
                result = {
                    .m_Distance   = distance,
                    .m_RailHeight = a[1] + (b[1] - a[1]) * t
                };
            }
        }

        return result;
    }

    float Corridor::get_radius() const {
        return m_Radius;
    }
}