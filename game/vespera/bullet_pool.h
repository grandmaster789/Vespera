#ifndef VESPERA_GAME_BULLET_POOL_H
#define VESPERA_GAME_BULLET_POOL_H

#include <clean-core/container/vector.hh>
#include <typed-geometry/linalg/vec.hh>
#include <typed-geometry/linalg/pos.hh>

namespace vespera::game {
    // play-field coordinates:
    //   X right
    //   Y up
    //   Z forward along the rail
    //
    // The ship flies in the z=0 plane
    //
    struct PlayBounds {
        float m_HalfWidth;  // bullets with |x| beyond this get removed
        float m_HalfHeight; // bullets with |y| beyond this get removed
        float m_Behind;     // bullets with z < -m_Behind get removed
        float m_Ahead;      // bullets with z > m_Ahead get removed
        float m_MaxAge;     // in seconds; bullets surviving beyond this age get removed
    };

    // Fixed-capacity SoA, no allocations after construction
    //
    class BulletPool {
    public:
        static constexpr int k_capacity = 16'384;

        BulletPool();

        bool spawn(tg::pos3f position, tg::vec3f velocity); // returns false when the pool is full, counted in dropped()

        // performs a simulation step, does basic collision detection, removes out-of-bounds and old bullets
        // returns the number of hits this step
        int step(
            float             dt,         // in seconds
            tg::vec2f         ship_xy,
            float             hit_radius,
            const PlayBounds& bounds
        );

        // remove and count bullets within a sphere
        int remove_within(
            tg::pos3f center,
            float     radius
        );

        [[nodiscard]] int       count() const;
        [[nodiscard]] int       dropped() const;
        [[nodiscard]] tg::pos3f get_position(int idx) const;
        [[nodiscard]] tg::vec3f get_velocity(int idx) const;

    private:
        void remove(int idx); // moves the last live bullet into slot idx

        cc::vector<float> m_X;
        cc::vector<float> m_Y;
        cc::vector<float> m_Z;
        cc::vector<float> m_VX;
        cc::vector<float> m_VY;
        cc::vector<float> m_VZ;
        cc::vector<float> m_Age;

        int m_Count   = 0;
        int m_Dropped = 0;
    };
}

#endif
