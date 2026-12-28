#include "sandbox_view.h"
#include "sandbox.h"

#include <clean-core/container/span.hh>
#include <clean-core/container/fixed_array.hh>
#include <typed-geometry/linalg/vec_ops.hh>

#include <imgui/imgui.h>

#include <algorithm>
#include <cmath>

namespace {
    constexpr float k_near_plane   = 0.5f;     // in meters
    constexpr float k_far_plane    = 4'000.0f; // the landscape is about 2km across at the time of writing
    constexpr float k_flash_secs   = 0.15f;
    constexpr float k_bullet_size  = 0.25f;    // in meters
    constexpr float k_ship_size    = 0.8f;
    constexpr float k_enemy_radius = 2.0f;     // the hit sphere's radius
    constexpr float k_reticle_size = 1.5f;
    constexpr float k_shot_length  = 1.5f;

    const tg::vec4f k_ship_color   (0.3f, 1.0f, 0.4f, 1.0f);
    const tg::vec4f k_flash_color  (1.0f, 0.2f, 0.2f, 1.0f);
    const tg::vec4f k_enemy_color  (1.0f, 0.5f, 0.1f, 1.0f);
    const tg::vec4f k_shot_color   (0.6f, 0.9f, 1.0f, 1.0f);
    const tg::vec4f k_reticle_color(1.0f, 1.0f, 1.0f, 1.0f);
    const tg::vec4f k_field_color  (0.3f, 0.3f, 0.5f, 1.0f);
    const tg::vec4f k_bullet_color (1.0f, 0.3f, 0.8f, 1.0f);
}

namespace vespera::game {
    SandboxView::SandboxView(float step_secs):
        m_StepSecs(step_secs)
    {
        m_Lines.reserve(1024);
        m_Bullets.reserve(2 * BulletPool::k_capacity); // both player and enemy bullets
    }

    const render::RenderPacket& SandboxView::build(
        const Sandbox&     sandbox,
        const ChaseCamera& camera,
        float              alpha,
        tg::vec2i          client_size,
        ImDrawData*        overlay
    ) {
        const auto& state    = sandbox.state();
        const auto& settings = sandbox.settings();
        const auto& rail     = sandbox.rail();
        const auto& shots    = sandbox.shots();

        // the interpolated play-field frame
        const float distance = rail::lerp_wrapped(
            state.m_PreviousRailDistance,
            state.m_RailDistance,
            alpha,
            rail.length()
        );
        m_Frame = rail.frame_at(distance);

        const tg::vec2f ship(
            state.m_PreviousShip[0] + (state.m_Ship[0] - state.m_PreviousShip[0]) * alpha,
            state.m_PreviousShip[1] + (state.m_Ship[1] - state.m_PreviousShip[1]) * alpha
        );

        // the camera partly follows the ship's x/y, letting the ship move on screen
        const tg::vec2f follow = ship * camera.m_Follow;
        const tg::pos3f eye    = m_Frame.to_world(tg::pos3f(follow[0], follow[1] + camera.m_Above, -camera.m_Behind));
        const tg::pos3f target = m_Frame.to_world(tg::pos3f(follow[0], follow[1], camera.m_LookAhead));

        const float aspect =
            static_cast<float>(client_size[0]) /
            static_cast<float>(client_size[1]); // NOTE NaN and inf are correctly handled by make_view_projection
        m_ViewProjection = render::make_view_projection(
            eye,
            target,
            m_Frame.m_Up,
            camera.m_FovY,
            aspect,
            k_near_plane,
            k_far_plane
        );

        // billboard axes use the same convention as the rail frame
        const tg::vec3f look         = tg::normalize(target - eye);
        const tg::vec3f camera_right = tg::normalize(tg::dual(tg::cross(m_Frame.m_Up, look)));
        const tg::vec3f camera_up    = tg::dual(tg::cross(look, camera_right));

        // bullets and shots
        const float back_secs = (alpha - 1.0f) * m_StepSecs;

        m_Bullets.clear();
        const auto& bullets = sandbox.bullets();
        for (int i = 0; i < bullets.count(); ++i) {
            const auto& pos = bullets.get_position(i) + bullets.get_velocity(i) * back_secs;
            m_Bullets.push_back({
                m_Frame.to_world(pos),
                k_bullet_size,
                k_bullet_color
            });
        }

        // lines
        m_Lines.clear();

        // play-field rectangle at z=0
        const float w = settings.m_HalfWidth;
        const float h = settings.m_HalfHeight;
        add_line(tg::pos3f(-w, -h, 0), tg::pos3f( w, -h, 0), k_field_color);
        add_line(tg::pos3f( w, -h, 0), tg::pos3f( w,  h, 0), k_field_color);
        add_line(tg::pos3f( w,  h, 0), tg::pos3f(-w,  h, 0), k_field_color);
        add_line(tg::pos3f(-w,  h, 0), tg::pos3f(-w, -h, 0), k_field_color);

        // the player ship
        // a dart with the tip facing forward
        // flashing red after a hit
        {
            const tg::vec4f player_color = state.m_SecondsSinceHit < k_flash_secs ? k_flash_color : k_ship_color;
            const float     s            = k_ship_size;
            const auto      center       = tg::pos3f(ship[0], ship[1], 0.0f);
            const tg::pos3f nose         = center + tg::vec3f( 0,        0, 2.0f * s);
            const tg::pos3f left         = center + tg::vec3f(-s,        0,       -s);
            const tg::pos3f right        = center + tg::vec3f( s,        0,       -s);
            const tg::pos3f top          = center + tg::vec3f( 0, 0.5f * s,       -s);

            add_line(nose,  left,  player_color);
            add_line(nose,  right, player_color);
            add_line(nose,  top,   player_color);
            add_line(left,  right, player_color);
            add_line(left,  top,   player_color);
            add_line(right, top,   player_color);
        }

        // the enemy
        // an octahedron
        if (state.m_RespawnTimer <= 0.0f) {
            const tg::pos3f                     center  = state.m_Enemy;
            const float                         r       = k_enemy_radius * (1.0f + 0.35f * beat_pulse(state.m_Beats));
            const cc::fixed_array<tg::pos3f, 6> corners = {
                center + tg::vec3f( r,  0,  0),
                center + tg::vec3f( 0,  r,  0),
                center + tg::vec3f(-r,  0,  0),
                center + tg::vec3f( 0, -r,  0),
                center + tg::vec3f( 0,  0,  r),
                center + tg::vec3f( 0,  0, -r)
            };

            for (int i = 0; i < 4; ++i) {
                add_line(corners[i], corners[(i + 1) % 4], k_enemy_color); // equator

                add_line(corners[i], corners[4], k_enemy_color);
                add_line(corners[i], corners[5], k_enemy_color);
            }
        }

        // shots
        // short streaks along their velocity
        for (int i = 0; i < shots.count(); ++i) {
            const auto v = shots.get_velocity(i);
            const auto p = shots.get_position(i) + v * back_secs;
            add_line(p, p - tg::normalize(v) * k_shot_length, k_shot_color);
        }

        // aim reticule
        // a diamond on the aim plane
        {
            const auto p = state.m_AimPoint;
            const auto r = k_reticle_size;

            add_line(p + tg::vec3f(-r,  0, 0), p + tg::vec3f( 0,  r, 0), k_reticle_color); // left   -> top
            add_line(p + tg::vec3f( 0,  r, 0), p + tg::vec3f( r,  0, 0), k_reticle_color); // top    -> right
            add_line(p + tg::vec3f( r,  0, 0), p + tg::vec3f( 0, -r, 0), k_reticle_color); // right  -> bottom
            add_line(p + tg::vec3f( 0, -r, 0), p + tg::vec3f(-r,  0, 0), k_reticle_color); // bottom -> left
        }

        m_Packet.m_View.m_ViewProjection = m_ViewProjection.world_to_clip().to_mat();
        m_Packet.m_View.m_CameraRight    = camera_right;
        m_Packet.m_View.m_CameraUp       = camera_up;
        m_Packet.m_Lines                 = cc::span<const render::LineVertex>(m_Lines);
        m_Packet.m_Bullets               = cc::span<const render::BulletInstance>(m_Bullets);
        m_Packet.m_Overlay               = overlay;

        return m_Packet;
    }

    tg::ray3f SandboxView::cursor_ray_in_play_field(
        tg::pos2i cursor,
        tg::vec2i client_size
    ) const {
        const auto world = render::screen_ray(m_ViewProjection, cursor, client_size);

        // world to playfield
        // The frame's axes are orthonormal, so the inverse is three dot products
        const auto offset = world.origin - m_Frame.m_Position;
        const auto to_local = [this](tg::vec3f v) {
            return tg::vec3f(
                tg::dot(v, m_Frame.m_Right),
                tg::dot(v, m_Frame.m_Up),
                tg::dot(v, m_Frame.m_Forward)
            );
        };

        const tg::vec3f origin = to_local(offset);

        return tg::ray3f(
            tg::pos3f(origin[0], origin[1], origin[2]),
            to_local(world.dir)
        );
    }

    void SandboxView::add_line(
        tg::pos3f a,
        tg::pos3f b,
        tg::vec4f color
    ) {
        m_Lines.push_back({ m_Frame.to_world(a), color });
        m_Lines.push_back({ m_Frame.to_world(b), color });
    }

    void draw_sandbox_panel(
        Sandbox&     sandbox,
        ChaseCamera& camera,
        AudioPanel&  audio_panel,
        double       frame_secs,
        int          steps_this_frame
    ) {
        const auto& state    = sandbox.state();
        auto&       settings = sandbox.settings();

        ImGui::SetNextWindowSize(ImVec2(420, 0), ImGuiCond_FirstUseEver);
        ImGui::Begin("Sandbox");
        ImGui::PushItemWidth(-160); // leave room for the labels

        ImGui::Text("frame: %.2f ms",       frame_secs * 1000.0);
        ImGui::Text("steps this frame: %d", steps_this_frame);
        ImGui::Text("bullet step: %.3f ms", static_cast<double>(state.m_BulletStepSecs) * 1000.0);
        ImGui::Text("live bullets: %d",     sandbox.bullets().count());
        ImGui::Text("dropped spawns: %d",   sandbox.bullets().dropped());
        ImGui::Text("hits: %d",             state.m_Hits);
        ImGui::Text("enemy health: %.0f",   static_cast<double>(state.m_EnemyHealth));

        if (ImGui::CollapsingHeader("Play field", ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::SliderFloat("rail speed (m/s)",  &settings.m_RailSpeed,  0.0f, 120.0f);
            ImGui::SliderFloat("half width",        &settings.m_HalfWidth,  2.0f,  30.0f);
            ImGui::SliderFloat("half height",       &settings.m_HalfHeight, 2.0f,  20.0f);
            ImGui::SliderFloat("ship speed (m/s)",  &settings.m_ShipSpeed,  1.0f,  60.0f);
            ImGui::SliderFloat("hit radius",        &settings.m_HitRadius,  0.05f,  2.0f);
        }

        if (ImGui::CollapsingHeader("Enemy and pattern", ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::SliderFloat("enemy z",            &settings.m_EnemyZ,           20.0f, 150.0f);
            ImGui::SliderFloat("enemy weave",        &settings.m_EnemyWeave,       0.0f,    1.0f);
            ImGui::SliderFloat("enemy health",       &settings.m_EnemyHealth,      1.0f,  200.0f);
            ImGui::SliderFloat("respawn (s)",        &settings.m_RespawnSecs,      0.0f,   10.0f);
            ImGui::SliderInt  ("bullets per ring",   &settings.m_BulletsPerRing,   1,        512);
            ImGui::SliderInt  ("bullets per accent", &settings.m_BulletsPerAccent, 1,        512);
            ImGui::SliderInt  ("rings per beat",     &settings.m_RingsPerBeat,     0,          4);
            ImGui::SliderFloat("ring turn (deg)",    &settings.m_RingTurnDeg,      0.0f,   45.0f);
            ImGui::SliderFloat("bullet speed",       &settings.m_BulletSpeed,      0.0f,   80.0f);
            ImGui::SliderFloat("spread",             &settings.m_Spread,           0.0f,    1.0f);
        }

        if (ImGui::CollapsingHeader("Aim and shots", ImGuiTreeNodeFlags_DefaultOpen)) {
            // NOTE the minimum aim distance must remain positive, to ensure that the aim plane is ahead of the ship
            ImGui::SliderFloat("aim distance",      &settings.m_AimDistance,  5.0f,  200.0f);
            ImGui::SliderFloat("aim radius",        &settings.m_AimRadius,    0.0f,   60.0f);
            ImGui::SliderFloat("shot speed",        &settings.m_ShotSpeed,   10.0f,  300.0f);
            ImGui::SliderFloat("shots per second",  &settings.m_ShotsPerSec,  0.0f,   60.0f);
        }

        if (ImGui::CollapsingHeader("Camera", ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::SliderFloat("behind",            &camera.m_Behind,      0.0f,  40.0f);
            ImGui::SliderFloat("above",             &camera.m_Above,     -10.0f,  20.0f);
            ImGui::SliderFloat("look ahead",        &camera.m_LookAhead,   1.0f, 200.0f);
            ImGui::SliderFloat("follow",            &camera.m_Follow,      0.0f,   1.0f);
            ImGui::SliderFloat("fov y (deg)",       &camera.m_FovY,       30.0f, 110.0f);
        }

        if (ImGui::CollapsingHeader("Music", ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::SliderFloat("volume",      &audio_panel.m_Volume,      0.0f,   1.0f);
            ImGui::SliderFloat("offset (ms)", &audio_panel.m_OffsetMs, -300.0f, 300.0f);

            float p = beat_pulse(state.m_Beats);
            ImGui::ColorButton("##beat", ImVec4(p, p, p, 1), ImGuiColorEditFlags_NoTooltip, ImVec2(20, 20));

            if (state.m_Beats >= 0.0) {
                const int n = static_cast<int>(std::floor(state.m_Beats));
                ImGui::Text("bar %d, beat %d", n / 4 + 1, n % 4 + 1);
            }
            else
                ImGui::Text("bar -, beat - ");

            if (audio_panel.m_DeviceClock)
                ImGui::Text("clock: device");
            else
                ImGui::Text("clock: system time");

            ImGui::Text("clock error: %.2f ms, underruns: %d", audio_panel.m_ClockErrorMs, audio_panel.m_Underruns);
        }

        ImGui::PopItemWidth();
        ImGui::End();
    }

    float beat_pulse(double beats) {
        if (beats < 0.0)
            return 0.0f;

        const double t = 1.0 - (beats - std::floor(beats));

        return static_cast<float>(t * t * t * t);
    }
}
