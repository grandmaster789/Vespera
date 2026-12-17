#include "vespera/sandbox.h"

#include <clean-core/common/assert.hh>
#include <clean-core/container/vector.hh>
#include <typed-geometry/scalar/constants.hh>

#include <cmath>
#include <cstdlib>

#include "input/actions.h"

namespace {
    using vespera::game::Sandbox;
    using vespera::game::SandboxSettings;
    using vespera::input::Actions;
    using vespera::input::e_AimSource;

    const float k_dt         = 1.0f / 120.0f;
    const int   k_steps_1sec = 120;

    // any ray will do when the aim source isn't the cursor
    const tg::ray3f k_no_ray(
        tg::pos3f(0, 0, 0),
        tg::vec3f(0, 0, 1)
    );

    bool is_near(
        tg::pos3f a,
        tg::pos3f b
    ) {
        return (a - b).length() < 1e-4f;
    }

    // the circle rail from test_rail.cpp
    cc::vector<tg::pos3f> make_points_on_circle(
        int   num_points,
        float radius,
        float height
    ) {
        cc::vector<tg::pos3f> points;

        for (int i = 0; i < num_points; ++i) {
            const float angle = 2.0f * tg::pi<float> * static_cast<float>(i) / static_cast<float>(num_points);
            points.push_back(tg::pos3f(radius * std::cos(angle), height, radius * std::sin(angle)));
        }

        return points;
    }

    Sandbox make_sandbox() {
        const auto points = make_points_on_circle(16, 200.0f, 20.0f);

        auto sandbox_result = Sandbox::create(cc::span<const tg::pos3f>(points));
        CC_ASSERT_ALWAYS(sandbox_result.has_value(), "The circle should make a valid sandbox");

        return std::move(sandbox_result.value());
    }

    void run(
        Sandbox&       sandbox,
        const Actions& actions,
        int            num_steps
    ) {
        for (int i = 0; i < num_steps; ++i)
            sandbox.step(actions, k_no_ray, k_dt);
    }
}

int main() {
    using vespera::game::resolve_aim;

    // aim
    {
        const SandboxSettings settings;
        const tg::pos2f       ship(2, 1);

        Actions stick;
        stick.m_AimSource = e_AimSource::stick;

        stick.m_AimStick  = tg::vec2f(1, 0);
        CC_ASSERT_ALWAYS(is_near(resolve_aim(stick, ship, k_no_ray, settings), tg::pos3f(22, 1, 60)), "Full stick should aim the radius away from the ship");

        stick.m_AimStick  = tg::vec2f(0, 0);
        CC_ASSERT_ALWAYS(is_near(resolve_aim(stick, ship, k_no_ray, settings), tg::pos3f(2, 1, 60)), "Released stick should aim straight ahead");

        const Actions none;
        CC_ASSERT_ALWAYS(is_near(resolve_aim(none, ship, k_no_ray, settings), tg::pos3f(2, 1, 60)), "No aim source should aim straight ahead");

        Actions cursor;
        cursor.m_AimSource = e_AimSource::cursor;

        CC_ASSERT_ALWAYS(is_near(resolve_aim(cursor, ship, k_no_ray, settings), tg::pos3f(0, 0, 60)), "The cursor should aim where its ray meets the aim plane");

        const tg::ray3f parallel(
            tg::pos3f(0, 0, 0),
            tg::vec3f(1, 0, 0)
        );
        CC_ASSERT_ALWAYS(is_near(resolve_aim(cursor, ship, parallel, settings), tg::pos3f(2, 1, 60)), "A ray parallel to the aim plane should aim straight ahead");

        const tg::ray3f away(
            tg::pos3f(0, 0, 0),
            tg::vec3f(0, 0, -1)
        );
        CC_ASSERT_ALWAYS(is_near(resolve_aim(cursor, ship, away, settings), tg::pos3f(2, 1, 60)), "A ray pointing away from the aim plane should aim straight ahead");
    }

    // the rail and the ship
    {
        auto sandbox = make_sandbox();

        run(
            sandbox,
            Actions(),
            k_steps_1sec
        );
        CC_ASSERT_ALWAYS(
            std::abs(
                sandbox.state().m_RailDistance -
                sandbox.settings().m_RailSpeed
            ) < 1e-3f,
            "One second should advance the rail speed in meters"
        );
        CC_ASSERT_ALWAYS(
            is_near(
                tg::pos3f(
                    sandbox.state().m_Ship[0],
                    sandbox.state().m_Ship[1],
                    0
                ),
                tg::pos3f(0, 0, 0)
            ),
            "Without input, the ship should stay in the center"
        );

        Actions right;
        right.m_Move = tg::vec2f(1, 0);
        run(
            sandbox,
            right,
            10 * k_steps_1sec
        );
        CC_ASSERT_ALWAYS(
            sandbox.state().m_Ship[0] ==
            sandbox.settings().m_HalfWidth,
            "The ship should stop at the edge of the playfield"
        );

        // running around the loop wraps around
        const float length = sandbox.rail().length();
        run(
            sandbox,
            Actions(),
            static_cast<int>(length / sandbox.settings().m_RailSpeed * 120.0f) + 1
        );
        CC_ASSERT_ALWAYS(
            sandbox.state().m_RailDistance >= 0.0f &&
            sandbox.state().m_RailDistance < length,
            "The rail distance should wrap into [0, length)"
        );
    }

    // the bullet pattern
    {
        auto        sandbox  = make_sandbox();
        const auto& settings = sandbox.settings();

        run(
            sandbox,
            Actions(),
            k_steps_1sec
        );

        // fired from z=60 at 22 m/s
        const int expected_bullet_count = settings.m_BulletsPerRing * static_cast<int>(settings.m_RingsPerSec);

        CC_ASSERT_ALWAYS(
            std::abs(
                sandbox.bullets().count() -
                expected_bullet_count
            ) <= settings.m_BulletsPerRing,
            "One second should fire the rings per second, within one ring"
        );
        CC_ASSERT_ALWAYS(sandbox.state().m_Hits == 0, "No bullet should reach the ship within a second");
    }

    // the pattern has no safe spot in the center
    {
        auto sandbox = make_sandbox();
        run(sandbox, Actions(), 20 * k_steps_1sec);
        CC_ASSERT_ALWAYS(sandbox.state().m_Hits > 0, "A ship that stays in the center should get hit");
    }

    // an enormous ring is clamped
    {
        auto sandbox = make_sandbox();
        sandbox.settings().m_BulletsPerRing = 100'000;

        run(sandbox, Actions(), 1); // the first ring fires on the first step
        CC_ASSERT_ALWAYS(sandbox.bullets().count() == 512, "Bullets per ring should be clamped to 512");
    }

    // shots: the rate, then the enemy's health, death and respawn
    {
        auto sandbox = make_sandbox();
        sandbox.settings().m_EnemyWeave  = 0.0f;   // the enemy sits straight ahead
        sandbox.settings().m_RingsPerSec = 0.0f;   // no pattern
        sandbox.settings().m_EnemyZ      = 200.0f; // out of reach for the first second

        Actions fire;
        fire.m_Fire = true; // aim none: straight ahead

        run(sandbox, fire, k_steps_1sec);
        CC_ASSERT_ALWAYS(
            std::abs(
                sandbox.shots().count() -
                static_cast<int>(sandbox.settings().m_ShotsPerSec)
            ) <= 1,
            "Holding fire for a second should fire the shots per second, within one"
        );

        sandbox.settings().m_EnemyZ = 60.0f; // in reach

        const float full_health = sandbox.state().m_EnemyHealth;
        int         num_steps   = 0;

        while (
            sandbox.state().m_RespawnTimer <= 0.0f &&
            num_steps < 10 * k_steps_1sec
        ) {
            sandbox.step(fire, k_no_ray, k_dt);
            ++num_steps;
        }

        CC_ASSERT_ALWAYS(full_health == sandbox.settings().m_EnemyHealth, "The enemy should start at full health");
        CC_ASSERT_ALWAYS(sandbox.state().m_RespawnTimer > 0.0f,           "Shots should bring the enemy to 0 health");
        CC_ASSERT_ALWAYS(sandbox.state().m_EnemyHealth == 0.0f,           "A dead enemy should have no health");

        // gone for its respawn time, then back at full health
        const int respawn_steps = static_cast<int>(sandbox.settings().m_RespawnSecs * 120.0f);

        run(sandbox, Actions(), respawn_steps - 2);
        CC_ASSERT_ALWAYS(sandbox.state().m_RespawnTimer > 0.0f, "The enemy should stay gone for its respawn time");

        run(sandbox, Actions(), 4);
        CC_ASSERT_ALWAYS(sandbox.state().m_RespawnTimer <= 0.0f,                            "The enemy should come back after its respawn time");
        CC_ASSERT_ALWAYS(sandbox.state().m_EnemyHealth == sandbox.settings().m_EnemyHealth, "The enemy should come back at full health");
    }

    return 0;
}