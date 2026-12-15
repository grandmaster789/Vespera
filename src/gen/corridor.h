#ifndef VESPERA_GEN_CORRIDOR_H
#define VESPERA_GEN_CORRIDOR_H

#include <clean-core/container/vector.hh>
#include <typed-geometry/linalg/pos.hh>

#include <rail/rail.h>

namespace vespera::gen {
    // 2d projection of the rail as seen from above
    // a closed polyline for horizontal distance queries
    class Corridor {
    public:
        struct Nearest {
            float m_Distance;   // horizontal distance to the nearest point of the rail
            float m_RailHeight; // the rails' height at that point
        };

        Corridor(
            const rail::Rail& rail,
            float             radius,
            float             sample_spacing = 2.0f
        );

        [[nodiscard]] Nearest nearest(tg::pos2f xz) const;
        [[nodiscard]] float   get_radius() const;

    private:
        cc::vector<tg::pos3f> m_Samples; // closed loop - the last one connects to the first
        float                 m_Radius;
    };
}

#endif
