#include "triangle_pass.h"
#include <utility>
#include <cstdint>
#include <vespera_shaders.hh> // generated from SGL; see top-level CMakeLists.txt

#include "clean-core/record/log.hh"
#include "clean-core/string/string.hh"
#include "clean-core/string/format.hh"
#include "clean-core/thread/async.hh"

#include "shaped-graphics/command_list/command_list.hh"
#include "shaped-graphics/command_list/raster.hh"
#include "shaped-graphics/context/context.hh"

#include "shaped-shader-library/shader_library.hh"

namespace {
    std::uint64_t stage_generation(const sg::context& ctx) {
        using namespace vespera::shaders::triangle;

        (void)main_vs->acquire(ctx);
        (void)main_ps->acquire(ctx);

        return
            main_vs->generation() +
            main_ps->generation();
    }
}

namespace vespera::render {
    void add_shader_packages(slib::shader_library& shader_lib) {
        shader_lib.add_package(shaders::package());
    }

    cc::result<TrianglePass> TrianglePass::create(
        sg::context&     ctx,
        sg::pixel_format target_format
    ) {
        using shaders::triangle::pipeline;

        const auto generation = stage_generation(ctx);

        // compile SGL to SPIR-V on first use, or load it from the blob cache
        auto built = cc::try_async_blocking_get(
            ctx.cached.acquire_raster_pipeline(
                pipeline,
                {
                    .m_Color = target_format
                }
            )
        );

        if (built.has_error())
            return cc::error(
                cc::format(
                    "triangle pipeline: {}",
                    built
                        .error()
                        .underlying()
                        .to_string()
                )
            );

        return TrianglePass(built.value(), target_format, generation);
    }

    void TrianglePass::refresh(sg::context& ctx) {
        const auto generation = stage_generation(ctx);

        if (generation != m_BuildGeneration) {
            m_BuildGeneration = generation;

            auto rebuilt = create(ctx, m_Format);
            if (rebuilt.has_value()) {
                m_PipelineHandle = rebuilt.value().m_PipelineHandle;
                CC_LOG_INFO("Triangle.sgl reloaded");
            }
            else
                CC_LOG_ERROR("Failed to rebuild triangle.sgl: {}", rebuilt.error());
        }

        cc::string error_string;
        for (const auto* stage: {
            shaders::triangle::main_vs.asset.get(),
            shaders::triangle::main_ps.asset.get()
        })
            if (auto e = stage->last_error(); e.has_value() && !error_string.contains(e.value()))
                error_string += e.value() + "\n";

        if (error_string != m_ReportedError) {
            if (!error_string.empty())
                CC_LOG_ERROR("Triangle.sgl doesn't build, keeping the last good shader:\n{}", error_string);

            m_ReportedError = error_string;
        }
    }

    void TrianglePass::record(
        sg::command_list&             cmd,
        const sg::render_target_view& target
    ) const {
        sg::rendering_info info;
        info.color_targets = {
            target.cleared(tg::vec4f(0.1f, 0.2f, 0.3f, 1.0f))
        };

        auto pass = cmd.raster.render_to(info);

        pass.bind_pipeline(*m_PipelineHandle);
        pass.draw({
            .vertex_range = {
                .offset = 0,
                .size   = 3   // 3 vertices; positions from @vertex_index
            }
        });
    }

    TrianglePass::TrianglePass(
        sg::raster_pipeline_handle pipelineHandle,
        sg::pixel_format           targetFormat,
        std::uint64_t              generation
    ):
        m_PipelineHandle(std::move(pipelineHandle)),
        m_Format(targetFormat),
        m_BuildGeneration(generation)
    {
    }
}
