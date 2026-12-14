#include "line_pass.h"

#include <cstddef>
#include <utility>
#include <vespera_shaders.hh> // generated from SGL; see top-level CMakeLists.txt

#include <clean-core/record/log.hh>
#include <clean-core/string/format.hh>
#include <clean-core/thread/async.hh>

#include <shaped-graphics/command_list/command_list.hh>
#include <shaped-graphics/command_list/raster.hh>
#include <shaped-graphics/context/context.hh>
#include <shaped-graphics/resource/buffer.hh>

#include <shaped-shader-library/shader_library.hh>

// make sure that we're describing the same struct as the one in the shader
static_assert(sizeof(  vespera::render::LineVertex)          == sizeof(  vespera::shaders::lines::LineVertex));
static_assert(offsetof(vespera::render::LineVertex, m_Color) == offsetof(vespera::shaders::lines::LineVertex, m_Color));

namespace {
    std::uint64_t stage_generation(const sg::context& ctx) {
        using namespace vespera::shaders::lines;

        (void)main_vs->acquire(ctx);
        (void)main_ps->acquire(ctx);

        return
            main_vs->generation() +
            main_ps->generation();
    }
}

namespace vespera::render {
    cc::result<LinePass> LinePass::create(
        sg::context&     ctx,
        sg::pixel_format color_format
    ) {
        using shaders::lines::pipeline;

        const auto generation = stage_generation(ctx);

        // we use a fixed depth format (see lines.sgl), but color format comes from the host
        auto built = cc::try_async_blocking_get(
            ctx.cached.acquire_raster_pipeline(
                pipeline,
                {
                    .m_Color = color_format
                }
            )
        );

        if (built.has_error())
            return cc::error(
                cc::format(
                    "lines pipeline: {}",
                    built
                        .error()
                        .underlying()
                        .to_string()
                )
            );

        return LinePass(
            built.value(),
            color_format,
            generation
        );
    }

    void LinePass::refresh(sg::context& ctx) {
        const auto generation = stage_generation(ctx);

        if (generation != m_BuildGeneration) {
            m_BuildGeneration = generation;

            auto rebuilt = create(ctx, m_ColorFormat);
            if (rebuilt.has_value()) {
                m_PipelineHandle = rebuilt.value().m_PipelineHandle;
                CC_LOG_INFO("lines.sgl reloaded");
            }
            else
                CC_LOG_ERROR("Failed to rebuild lines.sgl: {}", rebuilt.error());
        }

        cc::string error_string;
        for (const auto* stage: {
            shaders::lines::main_vs.asset.get(),
            shaders::lines::main_ps.asset.get()
        })
            if (auto e = stage->last_error(); e.has_value() && !error_string.contains(e.value()))
                error_string += e.value() + "\n";

        if (error_string != m_ReportedError) {
            if (!error_string.empty())
                CC_LOG_ERROR("Failed to compile lines.sgl, keeping the last good shader:\n{}", error_string);

            m_ReportedError = error_string;
        }
    }

    void LinePass::draw(
        sg::rendering_scope&          pass,
        const tg::mat4f&              view_projection,
        const sg::buffer<LineVertex>& vertices
    ) const {
        const auto num_vertices = vertices.element_count();
        if (num_vertices == 0)
            return; // nothing to draw

        pass.bind_pipeline(*m_PipelineHandle);
        pass.bind_vertex_buffer(vertices.as_vertex_buffer());
        pass.set_inline_constants(
            shaders::lines::Constants {
                .m_ViewProjection = view_projection
            }.to_block()
        );
        pass.draw({
            .vertex_range = {
                .offset = 0,
                .size   = num_vertices
            }
        });
    }

    LinePass::LinePass(
        sg::raster_pipeline_handle pipeline,
        sg::pixel_format           color_format,
        std::uint64_t              build_generation
    ):
        m_PipelineHandle(std::move(pipeline)),
        m_ColorFormat(color_format),
        m_BuildGeneration(build_generation)
    {
    }
}