#include "renderer.h"

#include <shaped-graphics/context/context.hh>
#include <shaped-graphics/present/swapchain.hh>
#include <shaped-graphics/command_list/command_list.hh>
#include <shaped-graphics/command_list/raster.hh>
#include <clean-core/thread/async.hh>
#include <clean-core/string/format.hh>

#include <platform/window.h>

namespace vespera::render {
    struct Renderer::Impl {
        ~Impl() {
            if (!m_Context)
                return; // moved-from guard

            m_Context->advance_epoch();
            auto x = cc::async_blocking_get(m_Context->idle_completion()); // wait until the GPU has finished everything submitted
            (void)x;
        }

        // NOTE member order is important here
        sg::context_handle   m_Context;   // declared first so it's destroyed last
        sg::swapchain_handle m_Swapchain; // std::shared_ptr<sg::swapchain>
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
        sg::swapchain_description sc_desc = {
            .window = nw
        };

        auto swapchain = ctx->try_create_swapchain(sc_desc);

        if (!swapchain.has_value())
            return cc::error(cc::format("Failed to create swapchain: {}", swapchain.error()));

        // build the Impl
        auto impl = cc::make_unique<Impl>();
        impl->m_Swapchain = std::move(swapchain.value());
        impl->m_Context   = ctx;

        return Renderer(std::move(impl));
    }

    Renderer::Renderer(cc::unique_ptr<Impl>&& impl):
        m_Impl(std::move(impl))
    {
    }

    Renderer::~Renderer()                              = default;
    Renderer::Renderer           (Renderer&&) noexcept = default;
    Renderer& Renderer::operator=(Renderer&&) noexcept = default;

    bool Renderer::render_frame(
        tg::vec2i   client_size,
        ImDrawData* overlay
    ) {
        (void) overlay;

        if (client_size[0] <= 0 ||
            client_size[1] <= 0
        )
            return false;

        auto render_target = m_Impl->m_Swapchain->acquire_backbuffer();
        auto cmd = m_Impl->m_Context->create_command_list();
        {
            float r = 0.1f;
            float g = 0.2f;
            float b = 0.3f;

            auto pass = cmd->raster.render_to({
                .color_targets = {
                    render_target.cleared(tg::vec4f(r, g, b, 1.0f))
                },
                .depth_stencil_target = {},
                .viewport             = {},
                .scissor              = {},
                .target_set           = {},
            });
        }
        m_Impl->m_Context->submit_command_list_and_present(
            *m_Impl->m_Swapchain,
            std::move(cmd)
        );

        m_Impl->m_Context->advance_epoch();

        auto x = cc::async_blocking_get(
            m_Impl->m_Context->epochs_in_flight_completion(
            m_Impl->m_Swapchain->buffer_count() - 1 // -1: sg reuses acquire  semaphores per back buffer; see bug-sg-vulkan-acquire-semaphore-reuse
            )
        );

        (void)x;

        return true;
    }
}