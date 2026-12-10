#include "core/engine.h"
#include "render/triangle_pass.h"

#include "clean-core/platform/environment.hh"
#include "clean-core/thread/async_thread_pool.hh"
#include "clean-core/thread/async.hh"
#include "clean-core/string/format.hh"

#include "shaped-graphics/backends/vulkan/vulkan_context.hh"
#include "shaped-shader-library/shader_library.hh"
#include "shaped-shader-library/compiler/available_compilers.hh"

#include <cstdlib>
#include <vector>

struct Pixel {
    bool approximates(const Pixel& p) const {
        return
            std::abs(static_cast<int>(b) - static_cast<int>(p.b)) < 2 &&
            std::abs(static_cast<int>(g) - static_cast<int>(p.g)) < 2 &&
            std::abs(static_cast<int>(r) - static_cast<int>(p.r)) < 2 &&
            std::abs(static_cast<int>(a) - static_cast<int>(p.a)) < 2;
    }

    std::byte b;
    std::byte g;
    std::byte r;
    std::byte a;
};

int main() {
    using vespera::core::Engine;

    Engine engine; // enable logging
    const cc::scoped_async_homes homes; // readback needs the scheduler

    // see if we should skip this test
    const auto require_gpu = cc::environment_variable("VESPERA_REQUIRE_GPU");
    int no_gpu_exit_flag = 77;
    if (require_gpu.has_value() &&
        require_gpu.value() == "1"
    )
        no_gpu_exit_flag = 1;

    // create a vulkan context
    sg::backend::vulkan::vulkan_config vk_config;
    vk_config.enable_validation_layers = true; // always enable validation for tests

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

    auto render_pass_result = vespera::render::TrianglePass::create(
        *ctx,
        sg::pixel_format::bgra8_unorm
    );

    if (!render_pass_result.has_value()) {
        CC_LOG_ERROR("Failed to create render pass: {}", render_pass_result.error());
        return 1;
    }

    auto render_pass = std::move(render_pass_result.value());

    auto cmd = ctx->create_command_list();
    render_pass.record(
        *cmd,
        render_target.as_render_target_view()
    );

    auto future = cmd->download.bytes_from_texture(render_target.raw());
    ctx->submit_command_list(std::move(cmd));

    auto pixels = cc::async_blocking_get(future.bytes()); // 64 x 64 x 4 bytes, BGRA per pixel

    auto get_pixel = [&pixels](int x, int y) {
        return Pixel {
            .b = pixels[(y * 64 + x) * 4 + 0],
            .g = pixels[(y * 64 + x) * 4 + 1],
            .r = pixels[(y * 64 + x) * 4 + 2],
            .a = pixels[(y * 64 + x) * 4 + 3]
        };
    };

    // expecting a solid color within the triangle
    Pixel expected_centre = {
        .b = std::byte {   0 },
        .g = std::byte { 127 },
        .r = std::byte { 255 },
        .a = std::byte { 255 }
    };

    // expecting the background color at the corners
    Pixel expected_corner = {
        .b = std::byte {  76 }, // 0.3 x 255
        .g = std::byte {  51 }, // 0.2 x 255
        .r = std::byte {  25 }, // 0.1 x 255
        .a = std::byte { 255 }
    };

    CC_ASSERT_ALWAYS(get_pixel(32, 32).approximates(expected_centre), "The center should be a triangle pixel");
    CC_ASSERT_ALWAYS(get_pixel( 0,  0).approximates(expected_corner), "The corner should be a background pixel");
    CC_ASSERT_ALWAYS(get_pixel(63,  0).approximates(expected_corner), "The corner should be a background pixel");
    CC_ASSERT_ALWAYS(get_pixel( 0, 63).approximates(expected_corner), "The corner should be a background pixel");
    CC_ASSERT_ALWAYS(get_pixel(63, 63).approximates(expected_corner), "The corner should be a background pixel");

    auto completion_result = cc::async_blocking_get(ctx->idle_completion());
    (void)completion_result;

    if (s_num_validation_errors > 0) {
        CC_LOG_ERROR("{} validation error(s)", s_num_validation_errors);
        return 1;
    }

    return 0;
}
