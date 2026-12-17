#include "bullet_pool.h"

#include <clean-core/common/assert.hh>

#include <cmath>

namespace vespera::game {
    BulletPool::BulletPool():
        m_X  (cc::vector<float>::create_filled(k_capacity, 0.0f)),
        m_Y  (cc::vector<float>::create_filled(k_capacity, 0.0f)),
        m_Z  (cc::vector<float>::create_filled(k_capacity, 0.0f)),
        m_VX (cc::vector<float>::create_filled(k_capacity, 0.0f)),
        m_VY (cc::vector<float>::create_filled(k_capacity, 0.0f)),
        m_VZ (cc::vector<float>::create_filled(k_capacity, 0.0f)),
        m_Age(cc::vector<float>::create_filled(k_capacity, 0.0f))
    {
    }

    bool BulletPool::spawn(
        tg::pos3f position,
        tg::vec3f velocity
    ) {
        if (m_Count == k_capacity) {
            ++m_Dropped;
            return false;
        }

        int idx = m_Count++;

        m_X[idx] = position[0];
        m_Y[idx] = position[1];
        m_Z[idx] = position[2];

        m_VX[idx] = velocity[0];
        m_VY[idx] = velocity[1];
        m_VZ[idx] = velocity[2];

        m_Age[idx] = 0.0f;

        return true;
    }

    int BulletPool::step(
        float             dt,
        tg::vec2f         ship_xy,
        float             hit_radius,
        const PlayBounds& bounds
    ) {
        // move and age everything - branchless approach so it should be vectorized by the compiler
        for (int i = 0; i < m_Count; ++i) {
            m_X[i]   += m_VX[i] * dt;
            m_Y[i]   += m_VY[i] * dt;
            m_Z[i]   += m_VZ[i] * dt;
            m_Age[i] += dt;
        }

        int   num_hits      = 0;
        float sq_hit_radius = hit_radius * hit_radius;

        // test for removal; iterate backwards so we swap around as little as possible
        for (int i = m_Count - 1; i >= 0; --i) {
            float current_z  = m_Z[i];
            float previous_z = current_z - m_VZ[i] * dt; // bullets move in straight lines

            // the ship exists in the z=0 plane - only test if this plane was crossed in this step
            if (previous_z > 0.0f && current_z <= 0.0f) {
                float t  = previous_z / (previous_z - current_z); // determine time fraction where the collision occurred
                float dx = m_X[i] - m_VX[i] * dt * (1.0f - t) - ship_xy[0];
                float dy = m_Y[i] - m_VY[i] * dt * (1.0f - t) - ship_xy[1];

                if (dx * dx + dy * dy < sq_hit_radius) {
                    ++num_hits;
                    remove(i);
                    continue;
                }
            }

            // remove bullet if it's out of bounds
            if (
                std::abs(m_X[i]) > bounds.m_HalfWidth  ||
                std::abs(m_Y[i]) > bounds.m_HalfHeight ||
                current_z        < -bounds.m_Behind    ||
                current_z        > bounds.m_Ahead      ||
                m_Age[i]         > bounds.m_MaxAge
            )
                remove(i);
        }

        return num_hits;
    }

    int BulletPool::remove_within(
        tg::pos3f center,
        float     radius
    ) {
        const float sq_radius = radius * radius;
        int         num_hits  = 0;

        // backwards iteration, similar to what is done in step(...)
        for (int i = m_Count - 1; i >= 0; --i) {
            const float dx = m_X[i] - center[0];
            const float dy = m_Y[i] - center[1];
            const float dz = m_Z[i] - center[2];

            if (dx * dx +
                dy * dy +
                dz * dz
                < sq_radius
            ) {
                ++num_hits;
                remove(i);
            }
        }

        return num_hits;
    }

    int BulletPool::count() const {
        return m_Count;
    }

    int BulletPool::dropped() const {
        return m_Dropped;
    }

    tg::pos3f BulletPool::get_position(int idx) const {
        CC_ASSERT(idx >= 0 && idx < m_Count, "Bullet index out of range");

        return tg::pos3f(
            m_X[idx],
            m_Y[idx],
            m_Z[idx]
        );
    }

    tg::vec3f BulletPool::get_velocity(int idx) const {
        CC_ASSERT(idx >= 0 && idx < m_Count, "Bullet index out of range");

        return tg::vec3f(
            m_VX[idx],
            m_VY[idx],
            m_VZ[idx]
        );
    }

    void BulletPool::remove(int idx) {
        int last = --m_Count;

        m_X[idx]   = m_X[last];
        m_Y[idx]   = m_Y[last];
        m_Z[idx]   = m_Z[last];
        m_VX[idx]  = m_VX[last];
        m_VY[idx]  = m_VY[last];
        m_VZ[idx]  = m_VZ[last];
        m_Age[idx] = m_Age[last];
    }
}
