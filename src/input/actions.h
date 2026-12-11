#ifndef VESPERA_INPUT_ACTIONS_H
#define VESPERA_INPUT_ACTIONS_H

#include <cstdint>

#include <clean-core/string/formatter.hh> // cc::custom::formatter, cc::format_sink
#include <typed-geometry/linalg/pos.hh>
#include <typed-geometry/linalg/vec.hh>

#include "input.h"

namespace vespera::input {
    enum class e_AimSource:
        std::uint8_t
    {
        none,
        stick,
        cursor
    };

    // what the player wants to do this step, independent of input device
    struct Actions {
        tg::vec2f   m_Move;                          // clamped to length of 1. +y is up
        e_AimSource m_AimSource = e_AimSource::none;
        tg::vec2f   m_AimStick;                      // only valid when source is stick; length clamped to 1, +y is up
        tg::pos2i   m_AimCursor;                     // only valid when source is cursor; client pixels
        bool        m_Fire = false;
    };

    // ImGui capture state for a given step
    struct CaptureState {
        bool m_Mouse    = false;
        bool m_Keyboard = false;
    };

    constexpr float k_stick_fire_threshold = 0.5f;

    class ActionMapper {
    public:
        [[nodiscard]] Actions map(
            const InputState& input,
            CaptureState      capture_state
        );

    private:
        e_AimSource m_LastAim = e_AimSource::none; // last device wins
    };
}

template <>
struct cc::custom::formatter<vespera::input::e_AimSource> {
    static consteval void validate(string_view spec) {
        if (!spec.empty())
            throw "e_AimSource takes no format spec";
    }

    static void format(
        format_sink                 out,
        string_view                 spec,
        vespera::input::e_AimSource aim
    );
};

#endif
