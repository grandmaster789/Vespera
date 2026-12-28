#include "sandbox.h"

#include <clean-core/string/format.hh>
#include <clean-core/common/time.hh>

#include <typed-geometry/linalg/vec_ops.hh>
#include <typed-geometry/scalar/constants.hh>

#include <algorithm>
#include <cmath>
#include <utility>

namespace {
    constexpr float k_enemy_radius       = 2.0f;      // in meters
    constexpr float k_max_per_sec        = 120.0f;    // only for shots; at most one per 120hz step
    constexpr int   k_max_rings_per_beat = 4;
    constexpr int   k_max_ring_bullets   = 512;
    constexpr float k_bounds_scale       = 2.0f;      // bullets live in twice the ship's rectangle
    constexpr float k_bounds_behind      = 5.0f;      // meters behind the ship
    constexpr float k_bounds_beyond      = 20.0f;     // meters beyond the enemy
    constexpr float k_max_age            = 10.0f;     // in seconds; slow bullets will still die
    constexpr float k_weave_rate_x       = 0.7f;      // radians per second (NOTE most angular constants so far have been in degrees)
    constexpr float k_weave_rate_y       = 0.45f;
    constexpr float k_ring_scale_step    = 0.618034f; // golden ratio - successive rings spread evenly over the disc

    float deg2rad(float degrees) {
        return degrees * tg::pi<float> / 180.0f;
    }
}

namespace vespera::game {
    tg::pos3f resolve_aim(
        const input::Actions&  actions,
        tg::pos2f              ship_xy,
        const tg::ray3f&       cursor_ray_in_playfield,
        const SandboxSettings& settings
    ) {
        const float     distance = settings.m_AimDistance;
        const tg::pos3f straight_ahead(ship_xy[0], ship_xy[1], distance);

        switch (actions.m_AimSource) {
            case input::e_AimSource::stick:
                return tg::pos3f(
                    ship_xy[0] + actions.m_AimStick[0] * settings.m_AimRadius,
                    ship_xy[1] + actions.m_AimStick[1] * settings.m_AimRadius,
                    distance
                );

            case input::e_AimSource::cursor: {
                const auto& ray = cursor_ray_in_playfield;
                if (std::abs(ray.dir[2]) < 1e-6f)
                    return straight_ahead; // parallel to the aim plane

                const float t = (distance - ray.origin[2]) / ray.dir[2];
                if (t < 0.0f)
                    return straight_ahead;

                return ray.at(t);
            }

            case input::e_AimSource::none:
                break;
        }

        return straight_ahead;
    }

    cc::result<Sandbox> Sandbox::create(cc::span<const tg::pos3f> rail_points) {
        auto rail_result = rail::Rail::create(rail_points);
        if (!rail_result.has_value())
            return cc::error(cc::format("Failed to create the rail: {}", rail_result.error()));

        return Sandbox(std::move(rail_result.value()));
    }

    Sandbox::Sandbox(rail::Rail rail):
        m_Rail(std::move(rail))
    {
        m_State.m_EnemyHealth = m_Settings.m_EnemyHealth;
    }

    void Sandbox::step(
        const input::Actions& actions,
        const tg::ray3f&      cursor_ray_in_playfield,
        double                beats,
        float                 dt
    ) {
        const auto& settings = m_Settings;
        auto&       state    = m_State;

        state.m_Time += dt;

        // update rail distance, looping around
        const float length = m_Rail.length();

        state.m_PreviousRailDistance = state.m_RailDistance;
        state.m_RailDistance         = std::fmod(state.m_RailDistance + settings.m_RailSpeed * dt, length); // wraps at the end of the loop
        if (state.m_RailDistance < 0.0f)
            state.m_RailDistance += length;

        // update ship position, clamped to rectangle
        state.m_PreviousShip = state.m_Ship;
        state.m_Ship = tg::pos2f(
            cc::clamp(
                state.m_Ship[0] + actions.m_Move[0] * settings.m_ShipSpeed * dt,
                -settings.m_HalfWidth,
                settings.m_HalfWidth
            ),
            cc::clamp(
                state.m_Ship[1] + actions.m_Move[1] * settings.m_ShipSpeed * dt,
                -settings.m_HalfHeight,
                settings.m_HalfHeight
            )
        );

        // update enemy position, slowly weaving; after respawning comes back with full health
        if (state.m_RespawnTimer > 0.0f) {
            state.m_RespawnTimer -= dt;
            if (state.m_RespawnTimer <= 0.0f)
                state.m_EnemyHealth = settings.m_EnemyHealth;
        }

        state.m_Enemy = tg::pos3f(
            settings.m_EnemyWeave * settings.m_HalfWidth  * std::sin(k_weave_rate_x * state.m_Time),
            settings.m_EnemyWeave * settings.m_HalfHeight * std::sin(k_weave_rate_y * state.m_Time),
            settings.m_EnemyZ
        );

        // resolve bullets
        state.m_AimPoint = resolve_aim(
            actions,
            state.m_Ship,
            cursor_ray_in_playfield,
            settings
        );

        fire_rings(beats);
        fire_shots(actions, dt);

        const PlayBounds bounds = {
            .m_HalfWidth  = k_bounds_scale * settings.m_HalfWidth,
            .m_HalfHeight = k_bounds_scale * settings.m_HalfHeight,
            .m_Behind     = k_bounds_behind,
            .m_Ahead      = k_bounds_beyond + settings.m_EnemyZ,
            .m_MaxAge     = k_max_age
        };

        const tg::vec2f ship_xy(
            state.m_Ship[0],
            state.m_Ship[1]
        );

        // this is the most likely bottleneck, so keep a profile of this step
        const double step_start = cc::current_time_steady_secs();
        const int hits = m_Bullets.step(
            dt,
            ship_xy,
            settings.m_HitRadius,
            bounds
        );
        state.m_BulletStepSecs = static_cast<float>(cc::current_time_steady_secs() - step_start);

        state.m_Hits += hits;
        if (hits == 0)
            state.m_SecondsSinceHit += dt;
        else
            state.m_SecondsSinceHit = 0.0f;

        m_Shots.step(
            dt,
            ship_xy,
            0.0f,     // radius is set to 0 - these shots never hit the player
            bounds
        );

        // if the enemy is alive, see if it's hit by the players' shots
        if (state.m_RespawnTimer <= 0.0f) {
            state.m_EnemyHealth -= static_cast<float>(m_Shots.remove_within(state.m_Enemy, k_enemy_radius));

            // if the enemy's dead, start the respawn timer
            if (state.m_EnemyHealth <= 0.0f) {
                state.m_EnemyHealth  = 0.0f;
                state.m_RespawnTimer = std::max(settings.m_RespawnSecs, dt); // make the timer last at least one step (in case m_RespawnSecs is 0)
            }
        }
    }

    void Sandbox::fire_rings(double beats) {
        const auto&  settings = m_Settings;
        const double previous = m_State.m_Beats;

        if (beats <= previous) {
            if (beats < previous - 1.0)
                m_State.m_Beats = beats; // if a large jump back is needed, continue from there

            return; // a small jump back can be a clock correction, just wait until the music catches up
        }

        m_State.m_Beats = beats;

        const int rings_per_beat = cc::clamp(settings.m_RingsPerBeat, 0, k_max_rings_per_beat);
        if (rings_per_beat == 0 || m_State.m_RespawnTimer > 0.0f)
            return;

        // fire when this step() call crossed a grid line
        // line numbers the 16ths - ie. beat 2.6 * 4 = 10.4 ~> line 10. If the previous step was line 9 this step crossed
        const double line = std::floor(beats * rings_per_beat);
        if (line < 0.0 || line <= std::floor(previous * rings_per_beat))
            return;

        const bool is_accent   = std::fmod(line, rings_per_beat) == 0.0; // NOTE line comes from std::floor so it's ok to compare exactly here
        const int  num_bullets = cc::clamp(
            is_accent ?
                settings.m_BulletsPerAccent :
                settings.m_BulletsPerRing,
            1,
            k_max_ring_bullets
        );
        const float spread = settings.m_Spread * std::sqrt(m_RingScale); // evenly spread by area

        for (int i = 0; i < num_bullets; ++i) {
            const float angle = deg2rad(
                m_RingAngle +
                360.0f * static_cast<float>(i) /
                static_cast<float>(num_bullets)
            );

            const tg::vec3f direction = tg::normalize(
                tg::vec3f(
                    std::cos(angle) * spread,
                    std::sin(angle) * spread,
                    -1.0f
                )
            );

            m_Bullets.spawn(
                m_State.m_Enemy,
                direction * settings.m_BulletSpeed
            ); // if the pool is full, extra bullets are quietly dropped
        }

        m_RingAngle = std::fmod(m_RingAngle + settings.m_RingTurnDeg, 360.0f);
        m_RingScale = std::fmod(m_RingScale + k_ring_scale_step, 1.0f);
    }

    // shots from the ship towards the aimpoint
    void Sandbox::fire_shots(
        const input::Actions& actions,
        float                 dt
    ) {
        const auto& settings = m_Settings;
        const float rate     = cc::clamp(settings.m_ShotsPerSec, 0.0f, k_max_per_sec);

        m_ShotTimer -= dt;
        if (!actions.m_Fire || rate <= 0.0f) {
            m_ShotTimer = std::max(m_ShotTimer, 0.0f); // fire once it's pressed again
            return;
        }

        const tg::pos3f origin(m_State.m_Ship[0], m_State.m_Ship[1], 0.0f);
        const tg::vec3f direction = tg::normalize(m_State.m_AimPoint - origin);

        while (m_ShotTimer <= 0.0f) {
            m_Shots.spawn(origin, direction * settings.m_ShotSpeed);
            m_ShotTimer += 1.0f / rate;
        }
    }

    SandboxSettings& Sandbox::settings() {
        return m_Settings;
    }

    const SandboxSettings& Sandbox::settings() const {
        return m_Settings;
    }

    const SandboxState& Sandbox::state() const {
        return m_State;
    }

    const rail::Rail& Sandbox::rail() const {
        return m_Rail;
    }

    const BulletPool& Sandbox::bullets() const {
        return m_Bullets;
    }

    const BulletPool& Sandbox::shots() const {
        return m_Shots;
    }
}
