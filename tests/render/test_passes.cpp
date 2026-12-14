#include "core/engine.h"
#include "render/camera.h"
#include "render/line_pass.h"
#include "render/render_packet.h"
#include "render/renderer.h"
#include "render/bullet_pass.h"

#include <clean-core/container/vector.hh>
#include <clean-core/platform/environment.hh>
#include <clean-core/thread/async_thread_pool.hh>
#include <clean-core/thread/async.hh>
#include <clean-core/string/format.hh>

#include <shaped-graphics/backends/vulkan/vulkan_context.hh>
#include <shaped-graphics/command_list/command_list.hh>
#include <shaped-graphics/command_list/raster.hh>
#include <shaped-graphics/context/context.hh>
#include <shaped-shader-library/shader_library.hh>
#include <shaped-shader-library/compiler/available_compilers.hh>

#include <typed-geometry/camera/view_projection.hh>

#include <cstdlib>
#include <vector>

static constexpr int k_PixelTolerance = 2;

struct Pixel {
    bool approximates(const Pixel& p) {
        return
            std::abs(static_cast<int>(b) - static_cast<int>(p.b)) < k_PixelTolerance &&
            std::abs(static_cast<int>(g) - static_cast<int>(p.g)) < k_PixelTolerance &&
            std::abs(static_cast<int>(r) - static_cast<int>(p.r)) < k_PixelTolerance &&
            std::abs(static_cast<int>(a) - static_cast<int>(p.a)) < k_PixelTolerance;
    }

    std::byte b;
    std::byte g;
    std::byte r;
    std::byte a;
};

int main() {
    using vespera::core::Engine;
    using vespera::render::LinePass;
    using vespera::render::LineVertex;
    using vespera::render::BulletInstance;
    using vespera::render::BulletPass;
    using vespera::render::View;

    Engine engine; // enable logging
    const cc::scoped_async_homes homes; // gpu readback needs the scheduler

    // this test requires the GPU; if none is available skip it
    const auto require_gpu = cc::environment_variable("VESPERA_REQUIRE_GPU");
    int no_gpu_exit_flag = 77;
    if (require_gpu.has_value() &&
        require_gpu.value() == "1"
    )
        no_gpu_exit_flag = 1;

    // create vulkan context
    sg::backend::vulkan::vulkan_config vk_config;
    vk_config.enable_validation_layers = true; // always enabled for tests

    auto ctx_result = sg::create_vulkan_context(vk_config);
    if (!ctx_result.has_value()) {
        CC_LOG_ERROR("Failed to create vulkan context: {}", ctx_result.error());
        return no_gpu_exit_flag;
    }

    auto ctx = std::move(ctx_result.value());

    // set up validation error callbacks and counter
    static int s_num_validation_errors = 0;
    auto& vk = static_cast<sg::backend::vulkan::vulkan_context&>(*ctx);

    vk.set_message_callback([](auto severity, cc::string_view message) {
        if (severity == sg::backend::vulkan::vulkan_message_severity::error) {
            ++s_num_validation_errors;
            CC_LOG_ERROR("{}", message);
        }
    });

    // confirm the layer is active
    {
        uint32_t num_instance_layer_properties = 0;
        vkEnumerateInstanceLayerProperties(
            &num_instance_layer_properties,
            nullptr
        );

        std::vector<VkLayerProperties> instance_layer_properties(num_instance_layer_properties);
        vkEnumerateInstanceLayerProperties(
            &num_instance_layer_properties,
            instance_layer_properties.data()
        );

        bool found_validation_layer = false;
        constexpr cc::string_view k_validation_layer_name = "VK_LAYER_KHRONOS_validation";
        for (const auto& layer: instance_layer_properties) {
            if (layer.layerName == k_validation_layer_name) {
                found_validation_layer = true;
                break;
            }
        }

        if (!found_validation_layer) {
            CC_LOG_ERROR("Failed to enable vulkan validation layer");
            return 1;
        }
    }

    slib::shader_library shader_lib;
    slib::add_available_compilers(shader_lib);

    vespera::render::add_shader_packages(shader_lib);

    auto render_target = ctx->persistent.create_texture_2d(
        {
            .format     = sg::pixel_format::bgra8_unorm,
            .width      = 64,
            .height     = 64,
            .mip_levels = 1,
            .usage      =
                sg::texture_usage::render_target |
                sg::texture_usage::copy_src
        }
    );

    auto line_pass_result = LinePass::create(
        *ctx,
        sg::pixel_format::bgra8_unorm
    );

    if (!line_pass_result.has_value()) {
        CC_LOG_ERROR("Failed to create line pass: {}", line_pass_result.error());
        return 1;
    }

    auto line_pass = std::move(line_pass_result.value());

    auto bullet_pass_result = BulletPass::create(
        *ctx,
        sg::pixel_format::bgra8_unorm
    );

    if (!bullet_pass_result.has_value()) {
        CC_LOG_ERROR("Failed to create bullet pass: {}", bullet_pass_result.error());
        return 1;
    }

    auto bullet_pass = std::move(bullet_pass_result.value());

    // one vertical red line through the origin
    const tg::vec4f k_red  (1, 0, 0, 1); // NOTE colors are RGBA in the shader; the bgra8 target stores then as BGRA
    const tg::vec4f k_green(0, 1, 0, 1);
    const tg::vec4f k_clear_color(0.1f, 0.2f, 0.3f, 1.0f);
    const float     k_clear_depth = 1.0f;

    // set up test camera: 5m behind the origin, looking at the origin with y-axis up
    const View view = {
        .m_ViewProjection = vespera::render::make_view_projection(
            tg::pos3f(0, 0, -5), // camera position
            tg::pos3f(0, 0,  0), // camera target position
            tg::vec3f(0, 1,  0), // camera up vector
            60.0f,               // fov_y in degrees
            1.0f,                // aspect ratio
            0.1f,                // near clipping plane
            100.0f               // far clipping plane
        ).world_to_clip().to_mat(),
        .m_CameraRight = tg::vec3f(1, 0, 0),
        .m_CameraUp   =  tg::vec3f(0, 1, 0)
    };

    // renders one frame and reads it back
    auto render = [&](
        const sg::buffer<LineVertex>&     lines,
        const sg::buffer<BulletInstance>* bullets
    ) {
        auto cmd = ctx->create_command_list();
        {
            auto depth_target = ctx->transient.create_texture_2d(
                {
                    .format     = sg::pixel_format::depth32_float,
                    .width      = 64,
                    .height     = 64,
                    .mip_levels = 1,
                    .usage      = sg::texture_usage::depth_stencil
                }
            );

            sg::rendering_info info;
            info.color_targets = {
                render_target
                    .as_render_target_view()
                    .cleared(k_clear_color)
            };
            info.depth_stencil_target = {
                depth_target
                    .as_depth_stencil_view()
                    .cleared(k_clear_depth)
            };

            auto pass = cmd->raster.render_to(info);
            line_pass.draw(pass, view.m_ViewProjection, lines);

            if (bullets)
                bullet_pass.draw(pass, view, *bullets);
        }

        auto future = cmd->download.bytes_from_texture(render_target.raw());
        ctx->submit_command_list(std::move(cmd));

        return cc::async_blocking_get(future.bytes());
    };

    auto get_pixel = [](const auto& pixels, int x, int y) {
        return Pixel {
            .b = pixels[(y * 64 + x) * 4 + 0],
            .g = pixels[(y * 64 + x) * 4 + 1],
            .r = pixels[(y * 64 + x) * 4 + 2],
            .a = pixels[(y * 64 + x) * 4 + 3]
        };
    };

    const Pixel expected_red = {
        .b = std::byte {   0 },
        .g = std::byte {   0 },
        .r = std::byte { 255 },
        .a = std::byte { 255 }
    };

    const Pixel expected_green = {
        .b = std::byte {   0 },
        .g = std::byte { 255 },
        .r = std::byte {   0 },
        .a = std::byte { 255 }
    };

    const Pixel expected_background = {
        .b = std::byte {  76 }, // 0.3 x 255
        .g = std::byte {  51 }, // 0.2 x 255
        .r = std::byte {  25 }, // 0.1 x 255
        .a = std::byte { 255 }
    };

    // frame 1: vertical red line through the origin
    {
        cc::vector<LineVertex> lines;
        lines.push_back({ .m_Position = tg::pos3f(0, -1, 0), .m_Color = k_red });
        lines.push_back({ .m_Position = tg::pos3f(0,  1, 0), .m_Color = k_red });

        const auto line_buffer = ctx->persistent.create_buffer_from_data(lines, sg::buffer_usage::vertex_buffer);
        const auto pixels      = render(line_buffer, nullptr);

        // x = 0 is the boundary between columns 31 and 32; the rasterizer picks one
        auto row_has_line = [&](int y) {
            return
                get_pixel(pixels, 31, y).approximates(expected_red) ||
                get_pixel(pixels, 32, y).approximates(expected_red);
        };

        CC_ASSERT_ALWAYS(row_has_line(24), "Row 24 should have a line crossing");
        CC_ASSERT_ALWAYS(row_has_line(40), "Row 40 should have a line crossing");
        CC_ASSERT_ALWAYS(get_pixel(pixels,  0,  0).approximates(expected_background), "The corner should be a background pixel");
        CC_ASSERT_ALWAYS(get_pixel(pixels, 63,  0).approximates(expected_background), "The corner should be a background pixel");
        CC_ASSERT_ALWAYS(get_pixel(pixels,  0, 63).approximates(expected_background), "The corner should be a background pixel");
        CC_ASSERT_ALWAYS(get_pixel(pixels, 63, 63).approximates(expected_background), "The corner should be a background pixel");
    }

    // frame 2: green bullet at the origin behind a red horizontal line; bullets should be visible, ignoring depth
    {
        cc::vector<LineVertex> lines;
        lines.push_back({ .m_Position = tg::pos3f(-1, 0, -1), .m_Color = k_red });
        lines.push_back({ .m_Position = tg::pos3f( 1, 0, -1), .m_Color = k_red });

        cc::vector<BulletInstance> bullets;
        bullets.push_back({ .m_Position = tg::pos3f(0, 0, 0), .m_Size = 1.0f, .m_Color = k_green });

        const auto line_buffer   = ctx->persistent.create_buffer_from_data(lines,   sg::buffer_usage::vertex_buffer);
        const auto bullet_buffer = ctx->persistent.create_buffer_from_data(bullets, sg::buffer_usage::vertex_buffer);
        const auto pixels        = render(line_buffer, &bullet_buffer);

        CC_ASSERT_ALWAYS(get_pixel(pixels, 32, 31).approximates(expected_green), "Bullet should be drawn over the line");
        CC_ASSERT_ALWAYS(get_pixel(pixels, 32, 32).approximates(expected_green), "Bullet should be drawn over the line");
        CC_ASSERT_ALWAYS(
            get_pixel(pixels, 20, 31).approximates(expected_red) ||
            get_pixel(pixels, 20, 32).approximates(expected_red),
            "The line should still be drawn"
        );
    }

    auto completion_result = cc::async_blocking_get(ctx->idle_completion());
    (void)completion_result;

    if (s_num_validation_errors > 0) {
        CC_LOG_ERROR("{} validation error(s)", s_num_validation_errors);
        return 1;
    }

    return 0;
}