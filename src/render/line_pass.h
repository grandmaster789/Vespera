#ifndef VESPERA_RENDER_LINE_PASS_H
#define VESPERA_RENDER_LINE_PASS_H

#include <cstdint>

#include <clean-core/error/result.hh>
#include <clean-core/string/string.hh>
#include <shaped-graphics/fwd.hh>
#include <typed-geometry/linalg/mat.hh>

#include "render_packet.h"

namespace vespera::render {
    class LinePass {
    public:
        static cc::result<LinePass> create(
            sg::context&     ctx,
            sg::pixel_format color_format
        );

        void refresh(sg::context& ctx); // on-demand rebuild of the pipeline when lines.sgl is reloaded

        // Draw a line list into a scope that was opened by the caller.
        // The scope must have a depth32_float target
        void draw(
            sg::rendering_scope&          pass,
            const tg::mat4f&              view_projection,
            const sg::buffer<LineVertex>& vertices
        ) const;

    private:
        explicit LinePass(
            sg::raster_pipeline_handle pipeline,
            sg::pixel_format           color_format,
            std::uint64_t              build_generation
        );

        sg::raster_pipeline_handle m_PipelineHandle;
        sg::pixel_format           m_ColorFormat;
        std::uint64_t              m_BuildGeneration;
        cc::string                 m_ReportedError;
    };
}

#endif
