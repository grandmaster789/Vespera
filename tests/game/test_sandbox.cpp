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

    double next_beats(const Sandbox& sandbox) {
        const double beats = sandbox.state().m_Beats;

        if (beats < 0.0)
            return 0.0;

        return beats + 174.0 / 60.0 / 120.0; // 174 bpm
    }

    void run(
        Sandbox&       sandbox,
        const Actions& actions,
        int            num_steps
    ) {
        for (int i = 0; i < num_steps; ++i)
            sandbox.step(actions, k_no_ray, next_beats(sandbox), k_dt);
    }

    int fired_at(Sandbox& sandbox, double beats) {
        const int before = sandbox.bullets().count();

        sandbox.step(Actions(), k_no_ray, beats, k_dt);

        const int after  = sandbox.bullets().count();

        return after - before;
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

        run(
            sandbox,
            Actions(),
            k_steps_1sec
        );

        // fired from z=60 at 22 m/s
        // 2.9 beats: 16ths 0 to 11, with accents on 0, 4 and 8
        CC_ASSERT_ALWAYS(sandbox.bullets().count() == 3 * 512 + 9 * 256, "One second should fire 3 accents and 9 other rings");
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
        sandbox.settings().m_BulletsPerRing   = 100'000;
        sandbox.settings().m_BulletsPerAccent = 100'000;

        run(sandbox, Actions(), 12);
        CC_ASSERT_ALWAYS(sandbox.bullets().count() == 2 * 512, "Both ring types should be clamped to 512");
    }

    // shots: the rate, then the enemy's health, death and respawn
    {
        auto sandbox = make_sandbox();
        sandbox.settings().m_EnemyWeave   = 0.0f;   // the enemy sits straight ahead
        sandbox.settings().m_RingsPerBeat = 0;      // no rings
        sandbox.settings().m_EnemyZ       = 200.0f; // out of reach for the first second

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
            run(sandbox, fire, 1);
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

    // One bar
    {
        auto sandbox   = make_sandbox();
        int  num_rings = 0;
        int  num_fired = 0;

        for (int i = 0; i < 4 * 32; ++i) {
            const int fired = fired_at(sandbox, i / 32.0);

            num_rings += fired > 0 ? 1 : 0;
            num_fired += fired;
        }

        CC_ASSERT_ALWAYS(num_rings == 16,                 "A bar should have 16 rings");
        CC_ASSERT_ALWAYS(num_fired == 4 * 512 + 12 * 256, "Every fourth ring should be an accent");
    }

    // Small step back, stall, large step back
    {
        auto sandbox = make_sandbox();

        CC_ASSERT_ALWAYS(fired_at(sandbox, 1.0)  == 512, "Beat 1 should fire an accent");
        CC_ASSERT_ALWAYS(fired_at(sandbox, 0.99) == 0,   "A small step back should not fire");
        CC_ASSERT_ALWAYS(fired_at(sandbox, 1.0)  == 0,   "The same beat should not fire twice");
        CC_ASSERT_ALWAYS(fired_at(sandbox, 1.01) == 0,   "The same beat should not fire twice");
    }
    {
        auto sandbox = make_sandbox();

        CC_ASSERT_ALWAYS(fired_at(sandbox, 0.0) == 512, "Beat 0 should fire an accent");
        CC_ASSERT_ALWAYS(fired_at(sandbox, 5.0) == 512, "A stall should fire one ring, not all that were missed");
        CC_ASSERT_ALWAYS(fired_at(sandbox, 5.3) == 256, "Firing should continue after a stall");
    }
    {
        auto sandbox = make_sandbox();

        for (int i = -50; i < 0; ++i)
            CC_ASSERT_ALWAYS(fired_at(sandbox, i / 100.0) == 0, "Nothing should fire before beat 0");
    }
    {
        auto sandbox = make_sandbox();

        CC_ASSERT_ALWAYS(fired_at(sandbox, 10.0) == 512, "Beat 10 should fire an accent");
        CC_ASSERT_ALWAYS(fired_at(sandbox, 5.0)  == 0,   "A large step back should not fire");
        CC_ASSERT_ALWAYS(fired_at(sandbox, 5.3)  == 256, "Firing should continue from the new position");
    }

    // Enemy dies and returns
    {
        auto sandbox = make_sandbox();
        sandbox.settings().m_EnemyWeave  = 0.0f; // straight ahead, so the shots hit
        sandbox.settings().m_BulletSpeed = 0.0f;
        sandbox.settings().m_EnemyHealth = 1.0f;
        sandbox.settings().m_RespawnSecs = 0.5f;

        Actions fire;
        fire.m_Fire = true;

        bool was_gone = false;
        bool returned = false;

        for (int i = 0; i < 10 * k_steps_1sec && !returned; ++i) {
            const double previous = sandbox.state().m_Beats;
            const int    before   = sandbox.bullets().count();

            run(sandbox, was_gone ? Actions() : fire, 1);

            const bool fired = sandbox.bullets().count() > before;

            // the enemy dies after this step's rings, so look one step later
            if (was_gone && sandbox.state().m_RespawnTimer > 0.0f)
                CC_ASSERT_ALWAYS(!fired, "No ring should fire while the enemy is gone");

            if (was_gone && fired) {
                CC_ASSERT_ALWAYS(std::floor(sandbox.state().m_Beats * 4.0) > std::floor(previous * 4.0), "The first ring back should be on the grid");
                returned = true;
            }

            was_gone = was_gone || sandbox.state().m_RespawnTimer > 0.0f;
        }

        CC_ASSERT_ALWAYS(returned, "The enemy should die, return and fire again");
    }

    // 10k live bullets
    {
        auto sandbox = make_sandbox();
        run(sandbox, Actions(), 10 * k_steps_1sec);

        for (int i = 0; i < 10 * k_steps_1sec; ++i) {
            run(sandbox, Actions(), 1);
            CC_ASSERT_ALWAYS(sandbox.bullets().count() >= 10'000, "The defaults should keep 10000 bullets alive");
        }

        CC_ASSERT_ALWAYS(sandbox.bullets().dropped() == 0, "The pool should have room for all of them");
    }

    return 0;
}