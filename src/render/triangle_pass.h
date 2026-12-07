#ifndef VESPERA_RENDER_TRIANGLE_PASS_H
#define VESPERA_RENDER_TRIANGLE_PASS_H

#include <shaped-graphics/fwd.hh>
#include <clean-core/error/result.hh>

namespace slib {
    class shader_library;
}

namespace vespera::render {
    // Adds Vespera's generated shader package to the library. Call once, before creating any pass.
    // The generated header is private to vespera_engine; this is the way in for code outside it (tests)
    void add_shader_packages(slib::shader_library& shader_lib);

    class TrianglePass {
    public:
        static cc::result<TrianglePass> create(
            sg::context&     ctx,
            sg::pixel_format target_format
        );

        void refresh(sg::context& ctx); // on-demand rebuild of the pipeline when triangle.sgl is reloaded

        // clear the target, then draw a triangle into it
        void record(
            sg::command_list&             cmd,
            const sg::render_target_view& target
        ) const;

    private:
        explicit TrianglePass(
            sg::raster_pipeline_handle pipeline,
            sg::pixel_format           target_format,
            std::uint64_t              build_generation
        );

        sg::raster_pipeline_handle m_PipelineHandle;
        sg::pixel_format           m_Format;
        std::uint64_t              m_BuildGeneration;
        cc::string                 m_ReportedError;
    };
}

#endif
