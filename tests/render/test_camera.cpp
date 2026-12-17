#include "render/camera.h"

#include <clean-core/common/assert.hh>
#include <typed-geometry/camera/view_projection.hh>
#include <typed-geometry/linalg/vec_ops.hh>

#include <cmath>
#include <limits>

using vespera::render::make_view_projection;
using vespera::render::screen_ray;

namespace {
    bool is_near(
        tg::vec3f a,
        tg::vec3f b,
        float tolerance
    ) {
        return (a - b).length() <= tolerance;
    }

    bool all_finite(const tg::mat4f& m) {
        for (int c = 0; c < 4; ++c)
            for (int r = 0; r < 4; ++r)
                if (!std::isfinite(m[c, r]))
                    return false;

        return true;
    }

    tg::view_projection_f test_view(float aspect) {
        return make_view_projection(
            tg::pos3f(0, 0, -5),     // camera position 5m behind origin
            tg::pos3f(0, 0, 0),      // looking at the origin
            tg::vec3f(0, 1, 0),      // up vector is y-aligned
            60.0f,                   // fov_y in degrees
            aspect,                  // aspect ratio
            0.1f,                    // near plane
            100.0f                   // far plane
        );
    }
}

int main() {
    const auto view = test_view(1.0f);

    const auto origin = view.project(tg::pos3f(0, 0, 0));
    CC_ASSERT_ALWAYS(
        std::abs(origin[0]) < 1e-5f &&
        std::abs(origin[1]) < 1e-5f,
        "The target should project to the center"
    );
    CC_ASSERT_ALWAYS(
        origin[2] > 0.0f &&
        origin [2] < 1.0f,
        "Target should be in [0, 1] depth range"
    );

    // screen_rays - with a screen of 65x65,  a ray (32, 32) is through the center
    const tg::vec2i client_pixels(65, 65);
    CC_ASSERT_ALWAYS(
        is_near(
            screen_ray(view, tg::pos2i(32, 32), client_pixels).dir,
            tg::vec3f(0, 0, 1),
            1e-3f
        ),
        "Through the center pixel should be straight ahead"
    );
    CC_ASSERT_ALWAYS(screen_ray(view, tg::pos2i(0, 32), client_pixels).dir[0] < 0.0f, "The left edge should look left");
    CC_ASSERT_ALWAYS(screen_ray(view, tg::pos2i(32, 0), client_pixels).dir[1] > 0.0f, "The top edge should look up");

    // minimized window should still give valid numbers, no NaN or division by zero
    CC_ASSERT_ALWAYS(all_finite(test_view(0.0f)                                   .world_to_clip().to_mat()), "Aspect 0 should still yield a finite matrix");
    CC_ASSERT_ALWAYS(all_finite(test_view(std::numeric_limits<float>::quiet_NaN()).world_to_clip().to_mat()), "Aspect NaN should still yield a finite matrix");

    CC_ASSERT_ALWAYS(
        is_near(
            screen_ray(view, tg::pos2i(10, 10), tg::vec2i(0, 0)).dir,
            tg::vec3f(0, 0, 1),
            1e-3f
        ),
        "Client without area should give the center ray"
    );
}