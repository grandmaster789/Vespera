#ifndef VESPERA_RENDER_BULLET_PASS_H
#define VESPERA_RENDER_BULLET_PASS_H

#include <cstdint>

#include <clean-core/error/result.hh>
#include <clean-core/string/string.hh>
#include <shaped-graphics/fwd.hh>

#include "render_packet.h"

namespace vespera::render {
    class BulletPass {
    public:
        static cc::result<BulletPass> create(
            sg::context&     ctx,
            sg::pixel_format color_format
        );

        void refresh(sg::context& ctx); // on-demand rebuild of the pipeline when bullets.sgl is reloaded

        // draw a billboard per bullet instance, ignoring depth (but expecting a depth buffer)
        void draw(
            sg::rendering_scope&              pass,
            const View&                       view,
            const sg::buffer<BulletInstance>& instances
        ) const;

    private:
        explicit BulletPass(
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
