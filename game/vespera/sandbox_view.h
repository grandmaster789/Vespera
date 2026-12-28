#ifndef VESPERA_GAME_SANDBOX_VIEW_H
#define VESPERA_GAME_SANDBOX_VIEW_H

#include <clean-core/container/vector.hh>
#include <typed-geometry/geometry/primitives/ray.hh>
#include <typed-geometry/linalg/pos.hh>
#include <typed-geometry/linalg/vec.hh>

#include "rail/rail.h"
#include "render/camera.h"
#include "render/render_packet.h"

struct ImDrawData;

namespace vespera::game {
    class Sandbox;

    // live data in ImGui
    struct ChaseCamera {
        float m_Behind    = 9.0f;
        float m_Above     = 3.5f;
        float m_LookAhead = 30.0f;
        float m_Follow    = 0.35f; // fraction of the ship's x/y the camera follows
        float m_FovY      = 70.0f; // degrees
    };

    // NOTE once warm, this does no allocations
    class SandboxView {
    public:
        explicit SandboxView(float step_secs);

        // the render packet's spans point into this view and are valid until the next build() call
        const render::RenderPacket& build(
            const Sandbox&     sandbox,
            const ChaseCamera& camera,
            float              alpha,
            tg::vec2i          client_size,
            ImDrawData*        overlay
        );

        // ray through the center of client pixel in play field-coordinates from the last build
        [[nodiscard]] tg::ray3f cursor_ray_in_play_field(
            tg::pos2i cursor,
            tg::vec2i client_size
        ) const;

    private:
        // a and b are in playfield space
        void add_line(
            tg::pos3f a,
            tg::pos3f b,
            tg::vec4f color
        );

        float                              m_StepSecs;
        rail::RailFrame                    m_Frame = {};     // the playfield frame of the last build
        tg::view_projection_f              m_ViewProjection;
        cc::vector<render::LineVertex>     m_Lines;
        cc::vector<render::BulletInstance> m_Bullets;
        render::RenderPacket               m_Packet;
    };

    // what the panel shows and edits; main applies the edits to the mixer and the clock
    struct AudioPanel {
        float  m_Volume       = 0.5f;
        float  m_OffsetMs     = 0.0f;  // -300 to 300
        bool   m_DeviceClock  = false; // false: running on system time
        double m_ClockErrorMs = 0.0;
        int    m_Underruns    = 0;
    };

    void draw_sandbox_panel(
        Sandbox&     sandbox,
        ChaseCamera& camera,
        AudioPanel&  audio_panel,
        double       frame_secs,
        int          steps_this_frame
    );

    // 1 on the beat, falling to 0 before the next (0 before the first beat)
    [[nodiscard]] float beat_pulse(double beats);
}

#endif
