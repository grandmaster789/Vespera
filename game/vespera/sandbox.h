#ifndef VESPERA_GAME_SANDBOX_H
#define VESPERA_GAME_SANDBOX_H

#include <clean-core/container/span.hh>
#include <clean-core/error/result.hh>
#include <typed-geometry/geometry/primitives/ray.hh>
#include <typed-geometry/linalg/pos.hh>

#include "input/actions.h"
#include "rail/rail.h"

#include "bullet_pool.h"

namespace vespera::game {
    // game variables we can tweak in imgui later
    struct SandboxSettings {
        float m_RailSpeed        = 40.0f;  // m/s
        float m_HalfWidth        = 12.0f;  // play field in meters
        float m_HalfHeight       = 7.0f;
        float m_ShipSpeed        = 18.0f;  // m/s across the plane
        float m_HitRadius        = 0.35f;
        float m_EnemyZ           = 60.0f;
        float m_EnemyWeave       = 0.5f;   // fraction of the half width/height the enemy weaves across
        float m_AimDistance      = 60.0f;  // the aim plane's Z
        float m_AimRadius        = 20.0f;  // stick aim: full deflection reaches this far
        float m_ShotSpeed        = 120.0f;
        float m_ShotsPerSec      = 12.0f;  // clamped to [0, 120], at most one per step
        int   m_BulletsPerRing   = 256;    // clamped to [1, 512]
        int   m_BulletsPerAccent = 512;    // The ring on each beat, clamped to [1, 512]
        int   m_RingsPerBeat     = 4;      // clamped to [0, 4]; 0 stops firing
        float m_RingTurnDeg      = 7.5f;
        float m_BulletSpeed      = 21.75f; // 60m in exactly 8 beats at 174 BPM
        float m_Spread           = 0.2f;   // sideways meters per meter traveled; 0.2 covers the field at the ship
        float m_EnemyHealth      = 40.0f;  // one shot takes 1
        float m_RespawnSecs      = 2.0f;
    };

    // given to the presentation; play-field coordinates
    struct SandboxState {
        float     m_RailDistance         = 0.0f;
        float     m_PreviousRailDistance = 0.0f;
        tg::pos2f m_Ship;
        tg::pos2f m_PreviousShip;
        tg::pos3f m_Enemy;
        float     m_EnemyHealth          = 0.0f;
        float     m_RespawnTimer         = 0.0f; // number of seconds until the enemy is back
        tg::pos3f m_AimPoint;
        int       m_Hits                 = 0;    // number of times the ship was hit
        float     m_SecondsSinceHit      = 1e9f; // used to create a hit flash
        float     m_Time                 = 0.0f; // simulated seconds
        float     m_BulletStepSecs       = 0.0f; // wall-clock time of the last step(...) call for the bullets
        double    m_Beats                = -1.0; // latest musical position (ignores steps back of up to 1 beat)
    };

    // the aim point in play-field coordinates, on the plane z (settings.m_AimDistance)
    [[nodiscard]] tg::pos3f resolve_aim(
        const input::Actions&  actions,
        tg::pos2f              ship_xy,
        const tg::ray3f&       cursor_ray_in_playfield,
        const SandboxSettings& settings
    );

    class Sandbox {
    public:
        static cc::result<Sandbox> create(cc::span<const tg::pos3f> rail_points);

        void step(
            const input::Actions& actions,
            const tg::ray3f&      cursor_ray_in_playfield,
            double                beats, // musical position at the end of this step
            float                 dt
        );

        [[nodiscard]]       SandboxSettings& settings();
        [[nodiscard]] const SandboxSettings& settings() const;
        [[nodiscard]] const SandboxState&    state() const;
        [[nodiscard]] const rail::Rail&      rail() const;
        [[nodiscard]] const BulletPool&      bullets() const;
        [[nodiscard]] const BulletPool&      shots() const;

    private:
        explicit Sandbox(rail::Rail rail);

        void fire_rings(double beats);
        void fire_shots(const input::Actions& actions, float dt);

        rail::Rail      m_Rail;
        SandboxSettings m_Settings;
        SandboxState    m_State;
        BulletPool      m_Bullets;
        BulletPool      m_Shots;

        float m_RingAngle = 0.0f; // in degrees
        float m_RingScale = 1.0f; // in [0, 1]; this ring's share of the disc, varied per ring
        float m_ShotTimer = 0.0f; // cooldown in seconds
    };
}

#endif
