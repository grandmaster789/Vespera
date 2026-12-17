#ifndef VESPERA_RENDER_CAMERA_H
#define VESPERA_RENDER_CAMERA_H

// the aabb.hh include must come before view_projection.hh - currently there is an include cycle in typed-geometry
// (see docs/upstream/bug-tg-hexahedron-include-cycle.md for details)
#include <typed-geometry/geometry/primitives/aabb.hh>
#include <typed-geometry/geometry/primitives/ray.hh>
#include <typed-geometry/camera/view_projection.hh>
#include <typed-geometry/linalg/pos.hh>
#include <typed-geometry/linalg/vec.hh>

namespace vespera::render {
    // left-handed, forward is [0, 1] depth.
    // GPU takes .world_to_clip().to_mat()
    // invalid aspects are treated as an aspect of 1
    [[nodiscard]] tg::view_projection_f make_view_projection(
        tg::pos3f eye,
        tg::pos3f target,
        tg::vec3f up,
        float     fov_y_degrees,
        float     aspect_ratio,
        float     near_plane,
        float     far_plane
    );

    // ray through the center of a client pixel (origin top-left)
    // unit direction
    // starts on the near plane
    // (a client size without area always yields the center ray)
    [[nodiscard]] tg::ray3f screen_ray(
        const tg::view_projection_f& view_projection,
        tg::pos2i                    pixel,
        tg::vec2i                    client_size
    );
}

#endif
