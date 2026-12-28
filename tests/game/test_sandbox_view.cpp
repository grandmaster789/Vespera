#include "vespera/sandbox.h"
#include "vespera/sandbox_view.h"

#include <clean-core/common/assert.hh>
#include <clean-core/container/span.hh>
#include <clean-core/container/vector.hh>
#include <typed-geometry/scalar/constants.hh>

#include <cmath>
#include <utility>

namespace {
    using vespera::game::ChaseCamera;
    using vespera::game::Sandbox;
    using vespera::game::SandboxView;
    using vespera::input::Actions;
    using vespera::game::beat_pulse;

    constexpr float k_dt = 1.0f / 120.0f;

    Sandbox make_sandbox() {
        // just make a circle
        cc::vector<tg::pos3f> points;
        for (int i = 0; i < 16; ++i) {
            const float angle = 2.0f * tg::pi<float> * static_cast<float>(i) / 16.0f;

            points.push_back(
                tg::pos3f(
                    200.0f * std::cos(angle),
                    20.0f,
                    200.0f * std::sin(angle)
                )
            );
        }

        auto sandbox_result = Sandbox::create(cc::span<const tg::pos3f>(points));
        CC_ASSERT_ALWAYS(sandbox_result.has_value(), "The circle should make a valid sandbox");

        return std::move(sandbox_result.value());
    }

    bool is_finite(const tg::mat4f& m) {
        for (int c = 0; c < 4; ++c)
            for (int r = 0; r < 4; ++r)
                if (!std::isfinite(m[c, r])) // tg's mat takes a two-argument subscript
                    return false;

        return true;
    }

    bool is_finite(const tg::ray3f& ray) {
        for (int i = 0; i < 3; ++i)
            if (!std::isfinite(ray.origin[i]) ||
                !std::isfinite(ray.dir[i])
            )
                return false;

        return true;
    }
}

int main() {
    auto        sandbox = make_sandbox();
    ChaseCamera camera;
    SandboxView view(k_dt);

    // do 1 sec's worth of steps
    for (int i = 0; i < 120; ++i)
        sandbox.step(
            Actions(),
            tg::ray3f(
                tg::pos3f(0, 0, 0),
                tg::vec3f(0, 0, 1)
            ),
            i * 174.0 / 60.0 / 120.0,
            k_dt
        );

    // a normal window: the center of the screen looks ahead, every live bullet is drawn
    {
        const tg::vec2i size(1280, 720);
        const auto&     packet = view.build(sandbox, camera, 0.5f, size, nullptr);

        CC_ASSERT_ALWAYS(is_finite(packet.m_View.m_ViewProjection),            "The view-projection should be finite");
        CC_ASSERT_ALWAYS(packet.m_Bullets.size() == sandbox.bullets().count(), "Every live bullet should be drawn");
        CC_ASSERT_ALWAYS(!packet.m_Lines.empty(),                              "The ship, the field and the reticule should be drawn");

        const auto ray = view.cursor_ray_in_play_field(tg::pos2i(640, 360), size);
        CC_ASSERT_ALWAYS(is_finite(ray), "The cursor ray should be finite");
        CC_ASSERT_ALWAYS(ray.dir[2] > 0.9f, "The centre of the screen should look ahead along the rail");
    }

    // a minimised window (Review Focus 2)
    {
        const tg::vec2i size(0, 0);
        const auto&     packet = view.build(sandbox, camera, 0.5f, size, nullptr);

        CC_ASSERT_ALWAYS(is_finite(packet.m_View.m_ViewProjection), "A zero-size window should still give a finite view-projection");
        CC_ASSERT_ALWAYS(is_finite(view.cursor_ray_in_play_field(tg::pos2i(0, 0), size)), "A zero-size window should still give a finite cursor ray");
    }

    // beat -> pulse conversion
    {
        float pulse_1        = beat_pulse(0.0);
        float pulse_8        = beat_pulse(8.0);
        float pulse_8a       = beat_pulse(8.25);
        float pulse_8b       = beat_pulse(8.5);
        float pulse_neg_half = beat_pulse(-0.5);

        CC_ASSERT_ALWAYS(pulse_1 == 1.0f, "The first pulse starts at 0.0");
        CC_ASSERT_ALWAYS(pulse_8 == 1.0f, "Whole beats result in a new pulse");
        CC_ASSERT_ALWAYS(
            pulse_8  > pulse_8a &&
            pulse_8a > pulse_8b,
            "Pulses fade between beats"
        );
        CC_ASSERT_ALWAYS(pulse_neg_half == 0.0f, "Negative numbers result in no beat");

        auto is_valid = [](float val) {
            return
                val >= 0.0f &&
                val <= 1.0f;
        };

        for (double beat = -2.0; beat <= 10.0; beat += 1.0 / 64.0)
            CC_ASSERT_ALWAYS(is_valid(beat_pulse(beat)), "Pulse values should be between 0.0 and 1.0");
    }

    return 0;
}
