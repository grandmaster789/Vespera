#include "camera.h"

#include <typed-geometry/camera/camera.hh>

#include <cmath>

namespace vespera::render {
    tg::view_projection_f make_view_projection(
        tg::pos3f eye,
        tg::pos3f target,
        tg::vec3f up,
        float     fov_y_degrees,
        float     aspect_ratio,
        float     near_plane,
        float     far_plane
    ) {
        if (!std::isfinite(aspect_ratio) ||
            aspect_ratio <= 0.0f
        )
            aspect_ratio = 1.0f;

        const auto projection = tg::perspective_lh_zero_to_one(
            tg::angle_f::make_from_degree(fov_y_degrees),
            aspect_ratio,
            near_plane,
            far_plane
        );

        return tg::view_projection_f::make(
            tg::look_at(eye, target, up),
            projection,
            tg::clip_depth::zero_to_one
        );
    }

    tg::ray3f screen_ray(
        const tg::view_projection_f& view_projection,
        tg::pos2i                    pixel,
        tg::vec2i                    client_size
    ) {
        if (client_size[0] <= 0 ||
            client_size[1] <= 0
        )
            return view_projection.unproject(tg::pos2f(0.0f, 0.0f));

        // ndc from pixel center
        const auto ndc = tg::ndc_from_pixel(
            tg::pos2f(
                static_cast<float>(pixel[0]) + 0.5f,
                static_cast<float>(pixel[1]) + 0.5f
            ),
            tg::vec2f(
                static_cast<float>(client_size[0]),
                static_cast<float>(client_size[1])
            )
        );

        return view_projection.unproject(ndc);
    }
}
