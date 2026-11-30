#ifndef VESPERA_INPUT_GAMEPAD_H
#define VESPERA_INPUT_GAMEPAD_H

#include <cstdint>

#include <typed-geometry/linalg/vec.hh>
#include <clean-core/string/formatter.hh>
#include <clean-core/container/fixed_array.hh>
#include <clean-core/function/unique_function.hh>

#include "button.h"

namespace vespera::input {
    enum class e_GamepadButton:
            std::uint8_t
    {
        a, b, x, y,
        left_shoulder, right_shoulder,
        back, start,
        left_thumb, right_thumb,
        dpad_up, dpad_down, dpad_left, dpad_right,
        count
    };

    struct GamepadState {
        using ButtonList     = cc::fixed_array<ButtonState, static_cast<std::size_t>(e_GamepadButton::count)>;
        using ButtonCallback = cc::unique_function<void(e_GamepadButton, const ButtonState&)>;

        void connect();
        void disconnect();
        void clear_edges();
        void reset();

        [[nodiscard]]       ButtonState& operator[](e_GamepadButton button);
        [[nodiscard]] const ButtonState& operator[](e_GamepadButton button) const;

        // remap the value to [-1..1]
        [[nodiscard]]
        static float normalize_axis(
            int32_t value,
            int32_t minimum,
            int32_t maximum
        );

        // remap the value to [0..1]
        [[nodiscard]]
        static float normalize_trigger(
            int32_t value,
            int32_t minimum,
            int32_t maximum
        );

        [[nodiscard]]
        static tg::vec2f apply_radial_deadzone(
            tg::vec2f stick,
            float     deadzone
        );

        void for_all_buttons(ButtonCallback callback) const;

        // XInput's documented values, also used on Linux
        static constexpr float k_LeftStickDeadzone  = 7'849.0f / 32'767.0f;
        static constexpr float k_RightStickDeadzone = 8'689.0f / 32'767.0f;

        bool m_Connected = false;

        tg::vec2f m_LeftStick;        // [-1, 1] +y is up, deadzone applied
        tg::vec2f m_RightStick;       // [-1, 1] +y is up, deadzone applied
        float     m_LeftTrigger  = 0; // [0, 1]
        float     m_RightTrigger = 0; // [0, 1]

        ButtonList m_Buttons;
    };
}

template <>
struct cc::custom::formatter<vespera::input::e_GamepadButton> {
    static consteval void validate(string_view spec) {
        if (!spec.empty())
            throw "e_GamepadButton takes no format spec";
    }

    static void format(
        format_sink                     out,
        string_view                     spec,
        vespera::input::e_GamepadButton gb
    );
};

#endif
