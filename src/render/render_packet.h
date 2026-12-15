#ifndef VESPERA_RENDER_RENDER_PACKET_H
#define VESPERA_RENDER_RENDER_PACKET_H

#include <clean-core/container/span.hh>

#include <typed-geometry/linalg/mat.hh>
#include <typed-geometry/linalg/pos.hh>
#include <typed-geometry/linalg/vec.hh>

struct ImDrawData; // from ImGui

namespace vespera::render {
    // two vertices per segment
    // the layout is lines.sgl's line_vertex
    struct LineVertex {
        friend bool operator==(const LineVertex& a, const LineVertex& b) = default;

        tg::pos3f m_Position;
        tg::vec4f m_Color;
    };

    struct BulletInstance {
        friend bool operator==(const BulletInstance& a, const BulletInstance& b) = default;

        tg::pos3f m_Position;
        float     m_Size;
        tg::vec4f m_Color;
    };

    struct View {
        tg::mat4f m_ViewProjection;

        // camera directions in worldspace; needed for billboards
        tg::vec3f m_CameraRight;
        tg::vec3f m_CameraUp;
    };

    // A collection of everything the game hands the renderer for one frame
    // The spans only need to live until render_frame returns
    struct RenderPacket {
        View                           m_View;
        cc::span<const LineVertex>     m_Lines;
        cc::span<const BulletInstance> m_Bullets;
        ImDrawData*                    m_Overlay = nullptr;
    };
}

#endif