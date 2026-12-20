#include "renderer.h"
#include "line_pass.h"
#include "bullet_pass.h"

#include <vespera_shaders.hh> // generated from SGL; see top-level CMakeLists.txt

#include <shaped-graphics/context/context.hh>
#include <shaped-graphics/present/swapchain.hh>
#include <shaped-graphics/command_list/command_list.hh>
#include <shaped-graphics/command_list/raster.hh>
#include <shaped-graphics/resource/buffer.hh>

#include <shaped-rendering/imgui_routine.hh>
#include <shaped-rendering/shaders.hh>

#include <shaped-shader-library/shader_library.hh>
#include <shaped-shader-library/compiler/available_compilers.hh>

#include <clean-core/thread/async.hh>
#include <clean-core/string/format.hh>
#include <clean-core/error/optional.hh>

#include <platform/window.h>

namespace {
    const tg::vec4f k_clear_color(0.1f, 0.2f, 0.3f, 1.0f);
    const float     k_clear_depth = 1.0f;
}

namespace vespera::render {
    void add_shader_packages(slib::shader_library& shader_lib) {
        shader_lib.add_package(shaders::package());
    }

    struct Renderer::Impl {
        ~Impl() {
            if (!m_Context)
                return; // moved-from guard

            m_Context->advance_epoch();
            auto x = cc::async_blocking_get(m_Context->idle_completion()); // wait until the GPU has finished everything submitted
            (void)x;
        }

        // NOTE member order is important here
        sg::context_handle   m_Context;       // declared first so it's destroyed last
        slib::shader_library m_ShaderLibrary; // pipelines' shaders are kept here
        sg::swapchain_handle m_Swapchain;     // std::shared_ptr<sg::swapchain>

        cc::optional<LinePass>               m_LinePass;
        cc::optional<BulletPass>             m_BulletPass;
        cc::optional<sg::buffer<LineVertex>> m_StaticLines;

        // Set while an async upload may still be pending that the next frame reads; that frame then waits for idle
        // before its submit (docs/upstream/bug-sg-vulkan-present-holds-queue-lock.md). Starts set for the first frame,
        // which reads ImGui's font atlas.
        bool m_DrainBeforeSubmit = true;
    };

    cc::result<Renderer> Renderer::create(
        sg::context_handle      ctx,
        const platform::Window& window
    ) {
        // construct sg::native_window
        auto native = window.native();

        sg::native_window nw;

        switch (native.m_Discriminator) {
            case platform::NativeWindow::e_Discriminator::windows:
                nw = sg::native_window::from_win32(native.m_Hwnd);
            break;

            case platform::NativeWindow::e_Discriminator::linux_xcb:
                nw = sg::native_window({
                    .platform    = sg::window_platform::xcb,
                    .display     = native.m_XcbConnection,
                    .window_id   = native.m_XcbWindow,
                    .client_size = window.client_size()
                });
            break;
            case platform::NativeWindow::e_Discriminator::unknown:
                return cc::error("Unknown native window type");
        }

        CC_ASSERT_ALWAYS(nw.is_valid(), "Expected a sg::NativeWindow to be constructed");

        // create swapchain
        // 3 back buffers: render_frame waits until at most buffer_count - 1 frames are in flight
        // (see bug-sg-vulkan-acquire-semaphore-reuse), so 3 keeps the CPU one frame ahead of the GPU
        sg::swapchain_description sc_desc = {
            .window       = nw,
            .buffer_count = 3
        };

        auto swapchain = ctx->try_create_swapchain(sc_desc);

        if (!swapchain.has_value())
            return cc::error(cc::format("Failed to create swapchain: {}", swapchain.error()));

        // build the Impl
        auto impl = cc::make_unique<Impl>();
        impl->m_Swapchain = std::move(swapchain.value());
        impl->m_Context   = ctx;

        slib::add_available_compilers(impl->m_ShaderLibrary);
        add_shader_packages(impl->m_ShaderLibrary);
        sr::add_shader_packages(impl->m_ShaderLibrary);

        impl->m_ShaderLibrary.start_hot_reload();

        auto line_pass_result = LinePass::create(*ctx, impl->m_Swapchain->format());
        if (!line_pass_result.has_value())
            return cc::error(cc::format("Failed to create line pass: {}", line_pass_result.error()));

        impl->m_LinePass = std::move(line_pass_result.value());

        auto bullet_pass_result = BulletPass::create(*ctx, impl->m_Swapchain->format());
        if (!bullet_pass_result.has_value())
            return cc::error(cc::format("Failed to create bullet pass: {}", bullet_pass_result.error()));

        impl->m_BulletPass = std::move(bullet_pass_result.value());

        return Renderer(std::move(impl));
    }

    Renderer::Renderer(cc::unique_ptr<Impl>&& impl):
        m_Impl(std::move(impl))
    {
    }

    Renderer::~Renderer()                              = default;
    Renderer::Renderer           (Renderer&&) noexcept = default;
    Renderer& Renderer::operator=(Renderer&&) noexcept = default;

    void Renderer::set_static_lines(cc::span<const LineVertex> lines) {
        if (lines.empty()) {
            m_Impl->m_StaticLines = cc::nullopt;
            return;
        }

        // the upload copies the span, so the caller may free it right away
        m_Impl->m_StaticLines = m_Impl->m_Context->persistent.create_buffer_from_data(
            lines,
            sg::buffer_usage::vertex_buffer
        );

        // the upload is async and the next frame reads it
        m_Impl->m_DrainBeforeSubmit = true;
    }

    bool Renderer::render_frame(
        tg::vec2i           client_size,
        const RenderPacket& packet
    ) {
        auto& ctx       = *m_Impl->m_Context;
        auto& swapchain = *m_Impl->m_Swapchain;

        (void)ctx.routines.tick(); // start render routines (ImGui)

        if (client_size[0] <= 0 ||
            client_size[1] <= 0
        )
            return false;

        // hot-reload shaders when appropriate
        auto& line_pass   = m_Impl->m_LinePass.value();
        auto& bullet_pass = m_Impl->m_BulletPass.value();

        line_pass.refresh(ctx);
        bullet_pass.refresh(ctx);

        auto render_target = swapchain.acquire_backbuffer();
        auto cmd           = ctx.create_command_list();

        // per-frame buffers are filled before any scope opens
        cc::optional<sg::buffer<LineVertex>> dynamic_lines;
        if (!packet.m_Lines.empty())
            dynamic_lines = ctx.transient.create_buffer_from_data(
                *cmd,
                packet.m_Lines,
                sg::buffer_usage::vertex_buffer
            );

        cc::optional<sg::buffer<BulletInstance>> bullets;
        if (!packet.m_Bullets.empty())
            bullets = ctx.transient.create_buffer_from_data(
                *cmd,
                packet.m_Bullets,
                sg::buffer_usage::vertex_buffer
            );

        // render the scene
        // NOTE: Vulkan splits this scope at the first draw of each buffer uploaded above: sg can't yet
        //       declare a buffer's access before a scope opens (shaped-core feat-sg-declare-scope-accesses-up-front).
        {
            // use transient depth texture creation so resize needs no special handling
            // (recycled with the epoch)
            auto depth = ctx.transient.create_texture_2d(
                {
                    .format     = sg::pixel_format::depth32_float,
                    .width      = render_target.width(),
                    .height     = render_target.height(),
                    .mip_levels = 1,
                    .usage      = sg::texture_usage::depth_stencil
                }
            );

            sg::rendering_info info;
            info.color_targets = {
                render_target.cleared(k_clear_color)
            };
            info.depth_stencil_target = depth
                .as_depth_stencil_view()
                .cleared(k_clear_depth);

            auto pass = cmd->raster.render_to(info);

            const auto& view_projection = packet.m_View.m_ViewProjection;

            if (m_Impl->m_StaticLines.has_value())
                line_pass.draw(pass, view_projection, m_Impl->m_StaticLines.value());

            if (dynamic_lines.has_value())
                line_pass.draw(pass, view_projection, dynamic_lines.value());

            if (bullets.has_value())
                bullet_pass.draw(pass, packet.m_View, bullets.value());
        }

        // render the overlay in its own scope

        // shortcut: sg's present deadlocks against a still-pending async upload (docs/upstream/bug-sg-vulkan-present-holds-queue-lock.md).
        // The static lines and any new ImGui texture upload asynchronously and this frame waits on them, so drain before submit. Drop when sg fixes it.
        bool drain = m_Impl->m_DrainBeforeSubmit;
        if (packet.m_Overlay && packet.m_Overlay->Textures)
            for (const ImTextureData* tex : *packet.m_Overlay->Textures)
                drain |= tex->Status == ImTextureStatus_WantCreate;

        if (packet.m_Overlay) {
            const auto frame = sr::imgui_routine::prepare(*cmd, packet.m_Overlay);

            sg::rendering_info info;
            info.color_targets = {
                render_target.preserved() // keep the scene
            };

            auto pass = cmd->raster.render_to(info);
            (void)sr::imgui_routine::execute(pass, frame); // declines while its shaders are still compiling
        }

        if (drain) {
            (void)cc::async_blocking_get(ctx.idle_completion());
            m_Impl->m_DrainBeforeSubmit = false;
        }

        ctx.submit_command_list_and_present(
            swapchain,
            std::move(cmd)
        );

        ctx.advance_epoch();

        auto x = cc::async_blocking_get(
            ctx.epochs_in_flight_completion(
            swapchain.buffer_count() - 1 // -1: sg reuses acquire  semaphores per frame; see bug-sg-vulkan-acquire-semaphore-reuse
            )
        );

        (void)x;

        return true;
    }
}