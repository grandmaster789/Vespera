#include "core/engine.h"
#include "vespera/bullet_pool.h"

#include <clean-core/common/assert.hh>
#include <clean-core/record/log.hh>
#include <clean-core/container/fixed_array.hh>
#include <clean-core/common/time.hh>

#include <cmath>

namespace {
    constexpr float                     k_dt = 1.0f / 120.0f; // 120 Hz
    constexpr tg::vec2f                 k_ship(0.0f, 0.0f);
    constexpr vespera::game::PlayBounds k_bounds = {
        .m_HalfWidth  = 20.0f,
        .m_HalfHeight = 12.0f,
        .m_Behind     = 5.0f,
        .m_Ahead      = 100.0f,
        .m_MaxAge     = 1.0f    // in seconds
    };

    bool is_near(
        tg::pos3f a,
        tg::pos3f b
    ) {
        return (a - b).length() < 1e-5f;
    }
}

int main() {
    using vespera::game::BulletPool;
    using vespera::core::Engine;

    Engine engine;

    // integration
    {
        BulletPool pool;

        cc::fixed_array<tg::pos3f, 3> positions = {
            tg::pos3f( 0, 0, 10),
            tg::pos3f( 1, 2, 20),
            tg::pos3f(-3, 4, 30)
        };

        cc::fixed_array<tg::vec3f, 3> velocities = {
            tg::vec3f( 0, 0, -6),
            tg::vec3f( 6, 0,  0),
            tg::vec3f( 0, 0, 12)
        };

        for (int i = 0; i < 3; ++i)
            CC_ASSERT_ALWAYS(pool.spawn(positions[i], velocities[i]), "An empty pool should be able to spawn bullets");

        CC_ASSERT_ALWAYS(pool.step(k_dt, k_ship, 0.5f, k_bounds) == 0, "Nothing should be hit");
        CC_ASSERT_ALWAYS(pool.count() == 3,                            "All 3 bullets should still be alive");

        for (int i = 0; i < 3; ++i)
            CC_ASSERT_ALWAYS(
                is_near(pool.get_position(i), positions[i] + velocities[i] * k_dt),
                "Bullets should move with velocity x dt"
            );
    }

    // capacity checks
    {
        BulletPool pool;

        for (int i = 0; i < BulletPool::k_capacity; ++i)
            CC_ASSERT_ALWAYS(
                pool.spawn(
                    tg::pos3f(0, 0, 50),
                    tg::vec3f(0, 0,  0)
                ),
                "The pool should be able to spawn bullets up to its capacity"
            );

        CC_ASSERT_ALWAYS(!pool.spawn(tg::pos3f(0, 0, 50), tg::vec3f(0, 0, 0)), "A full pool should refuse to spawn");
        CC_ASSERT_ALWAYS(pool.dropped() == 1,                                  "Dropped bullets should be counted");
        CC_ASSERT_ALWAYS(pool.count() == BulletPool::k_capacity,               "Refused bullets should not change the count");
    }

    // crossing collision test
    {
        BulletPool pool;
        pool.spawn(
            tg::pos3f(0.5f, 0, 0.05f),
            tg::vec3f(-24, 0, -12)
        );

        // should hit at x=0.4, and z=0 if the hitbox is large enough

        CC_ASSERT_ALWAYS(pool.step(k_dt, k_ship, 0.45f, k_bounds) == 1, "Crossing should hit a 0.45 hitbox");
        CC_ASSERT_ALWAYS(pool.count() == 0,                             "A bullet that hit should be removed");

        pool.spawn(
            tg::pos3f(0.5f, 0, 0.05f),
            tg::vec3f(-24, 0, -12)
        );

        CC_ASSERT_ALWAYS(pool.step(k_dt, k_ship, 0.35f, k_bounds) == 0, "Crossing should miss a 0.35 hitbox");
        CC_ASSERT_ALWAYS(pool.count() == 1,                             "A bullet that misses should remain");
    }

    // not-crossing (directly in front of the ship and moving towards it, but not reaching it in time)
    {
        BulletPool pool;
        pool.spawn(
            tg::pos3f(0, 0, 0.5f),
            tg::vec3f(0, 0, -1)
        );

        CC_ASSERT_ALWAYS(pool.step(k_dt, k_ship, 0.45f, k_bounds) == 0, "A bullet that hasn't reached the ship yet should not hit");
        CC_ASSERT_ALWAYS(pool.count() == 1,                             "This bullet should still be alive");
    }

    // Hit radius 0 should never hit
    {
        BulletPool pool;
        pool.spawn(tg::pos3f(0, 0, 0.05f), tg::vec3f(0, 0, -12));

        CC_ASSERT_ALWAYS(pool.step(k_dt, k_ship, 0.0f, k_bounds) == 0, "A hit radius of 0 should never hit");
    }

    // bullets that don't move should still die of old age
    {
        BulletPool pool;
        pool.spawn(tg::pos3f(0, 0, 10), tg::vec3f(0, 0, 0));

        for (int i = 0; i < 119; ++i)
            pool.step(k_dt, k_ship, 0.5f, k_bounds);
        CC_ASSERT_ALWAYS(pool.count() == 1, "Bullets younger than the maximum age should stay");

        for (int i = 0; i < 3; ++i)
            pool.step(k_dt, k_ship, 0.5f, k_bounds);
        CC_ASSERT_ALWAYS(pool.count() == 0, "Bullets older than the maximum age should be removed");
    }

    // bullet removals swaps the last bullet to that position
    {
        BulletPool pool;

        const tg::pos3f a(0, 0, 10);
        const tg::pos3f b(0, 0, -k_bounds.m_Behind - 1.0f);
        const tg::pos3f c(5, 5, 50);
        const tg::vec3f va( 1,  2,  3);
        const tg::vec3f vb( 0,  0,  0);
        const tg::vec3f vc(-1, -2, -3);

        pool.spawn(a, va);
        pool.spawn(b, vb);
        pool.spawn(c, vc);

        pool.step(k_dt, k_ship, 0.5f, k_bounds);

        CC_ASSERT_ALWAYS(pool.count() == 2,                            "The bullet behind the ship should have been removed");
        CC_ASSERT_ALWAYS(is_near(pool.get_position(0), a + va * k_dt), "First bullet should stay in its slot");
        CC_ASSERT_ALWAYS(pool.get_velocity(0) == va,                   "First bullet should retain its velocity");
        CC_ASSERT_ALWAYS(is_near(pool.get_position(1), c + vc * k_dt), "Last bullet should have moved to the second slot");
        CC_ASSERT_ALWAYS(pool.get_velocity(1) == vc,                   "Last bullet should keep its velocity");
    }

    // timing budget: 10k bullets should just work in about 1ms per step
    {
        BulletPool pool;

        constexpr int k_num_bullets = 10'000; // == 100 * 100
        constexpr int k_num_steps   = 120;

        constexpr float k_half_field_width  = 19.0f;
        constexpr float k_half_field_height = 11.0f;
        constexpr float k_minimum_distance  = 20.0f;
        constexpr float k_distance_scalar   = 79.0f;

        auto relaxed = k_bounds;
        relaxed.m_MaxAge = 10.0f;

        // spread over the play field, all in front of the ship and moving towards it
        for (int i = 0; i < k_num_bullets; ++i) {
            const auto u = static_cast<float>(i % 100) / 99.0f;
            const auto v = static_cast<float>(i / 100) / 99.0f;

            pool.spawn(
                tg::pos3f(
                    (u * 2.0f - 1.0f) * k_half_field_width,  // rescale to [-1, 1]
                    (v * 2.0f - 1.0f) * k_half_field_height, // rescale to [-1, 1]
                    k_minimum_distance + k_distance_scalar * u * v
                ),
                tg::vec3f(0.0f, 0.0f, -10.0f)
            );
        }

        auto start = cc::current_time_steady_secs();


        int num_hits = 0;
        for (int i = 0; i < k_num_steps; ++i)
            num_hits += pool.step(k_dt, k_ship, 0.5f, relaxed);

        constexpr float k_microsecs_per_sec = 1'000'000.0f;
        auto elapsed = cc::current_time_steady_secs() - start;
        auto average = elapsed * k_microsecs_per_sec / k_num_steps;

        CC_ASSERT_ALWAYS(pool.count() == k_num_bullets && num_hits == 0, "None of the bullets should reach the ship within a second");

        CC_LOG_INFO("Bullet pool: {} bullets, {:.1f} us per step", k_num_bullets, average);
    }

    return 0;
}