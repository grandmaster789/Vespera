#ifndef VESPERA_INPUT_MOUSE_H
#define VESPERA_INPUT_MOUSE_H

#include <cstdint>

#include <typed-geometry/linalg/vec.hh>
#include <typed-geometry/linalg/pos.hh>
#include <clean-core/string/formatter.hh>
#include <clean-core/container/fixed_array.hh>
#include <clean-core/function/unique_function.hh>

#include "button.h"

namespace vespera::input {
    enum class e_MouseButton:
        std::uint8_t
    {
        left, right, middle,
        count
    };

    struct MouseState {
        using MouseButtonList     = cc::fixed_array<ButtonState, static_cast<std::size_t>(e_MouseButton::count)>;
        using MouseButtonCallback = cc::unique_function<void(e_MouseButton, const ButtonState&)>;

        void clear_deltas();
        void clear_edges();
        void release_all();

        [[nodiscard]] bool all_buttons_are_released() const;

        [[nodiscard]]       ButtonState& operator[](e_MouseButton button);
        [[nodiscard]] const ButtonState& operator[](e_MouseButton button) const;

        void for_all_buttons(MouseButtonCallback callback) const;

        tg::pos2i m_Position;       // client pixels, origin is top-left
        tg::vec2i m_Delta;          // summed since last end_step
        float     m_WheelDelta = 0; // notches, summed since last end_step

        MouseButtonList m_ButtonStates;
    };
}

template <>
struct cc::custom::formatter<vespera::input::e_MouseButton> {
    static consteval void validate(string_view spec) {
        if (!spec.empty())
            throw "e_MouseButton takes no format spec";
    }

    static void format(
        format_sink                   out,
        string_view                   spec,
        vespera::input::e_MouseButton mb
    );
};

#endif