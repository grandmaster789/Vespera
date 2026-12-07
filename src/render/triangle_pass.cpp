#include "triangle_pass.h"
#include <utility>
#include <vespera_shaders.hh> // not part of the regular solution, generated from SGL; see top-level CMakeLists.txt

#include "shaped-graphics/command_list/command_list.hh"
#include "shaped-graphics/command_list/raster.hh"
#include "shaped-graphics/context/context.hh"
#include "shaped-shader-library/shader_library.hh"

namespace vespera::render {
    void add_shader_packages(slib::shader_library& shader_lib) {
        shader_lib.add_package(shaders::package());
    }

    cc::result<TrianglePass> TrianglePass::create(
        sg::context&     ctx,
        sg::pixel_format target_format
    ) {
        using shaders::triangle::pipeline;

        // compile SGL to SPIR-V on first use, or load it from the blob cache
        auto built = cc::try_async_blocking_get(
            ctx.cached.acquire_raster_pipeline(
                pipeline,
                {
                    .color = target_format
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

        return TrianglePass(built.value());
    }

    void TrianglePass::record(
        sg::command_list&             cmd,
        const sg::render_target_view& target
    ) const {
        sg::rendering_info info;
        info.color_targets = {
            target.cleared(tg::vec4f(0.1f, 0.2f, 0.3f, 1.0f))
        };

        auto pipeline = cmd.raster.render_to(info);

        pipeline.bind_pipeline(*m_PipelineHandle);
        pipeline.draw({
            .vertex_range = {
                .offset = 0,
                .size   = 3   // 3 vertices; positions from @vertex_index
            }
        });
    }

    TrianglePass::TrianglePass(sg::raster_pipeline_handle pipelineHandle):
        m_PipelineHandle(std::move(pipelineHandle))
    {
    }
}
