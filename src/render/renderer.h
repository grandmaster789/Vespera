#ifndef VESPERA_RENDER_RENDERER_H
#define VESPERA_RENDER_RENDERER_H

#include <clean-core/memory/unique_ptr.hh>
#include <clean-core/error/result.hh>
#include <typed-geometry/linalg/fwd.hh>
#include <shaped-graphics/fwd.hh>

#include "render_packet.h"

namespace slib {
    class shader_library;
}

namespace vespera::platform {
    class Window;
}

namespace vespera::render {
    void add_shader_packages(slib::shader_library& shader_lib);

    class Renderer {
    public:
        static cc::result<Renderer> create(
            sg::context_handle      ctx,
            const platform::Window& window
        );

        ~Renderer(); // waits for the GPU to go idle before releasing anything

        Renderer           (Renderer&&) noexcept; // needed by cc::result, as in Window
        Renderer& operator=(Renderer&&) noexcept;

        // Renders a frame:
        // - Acquire
        // - Record
        // - Submit
        // - Present
        // - (wait) until at most (buffer_count - 1) frames are in flight
        //
        // The loop is paced by the wait
        //
        // When client_size has no area, this returns false
        bool render_frame(tg::vec2i client_size, const RenderPacket& packet);

        // Persistent lines (for the landscape)
        // Drawn every frame, replacing the previous set
        // Only call this outside of a frame; the next frame waits for the GPU to go idle before its submit
        void set_static_lines(cc::span<const LineVertex> lines);

    private:
        struct Impl;
        explicit Renderer(cc::unique_ptr<Impl>&& impl);
        cc::unique_ptr<Impl> m_Impl;
    };
}

#endif