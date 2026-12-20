#include "input/actions.h"

#include <clean-core/common/assert.hh>

using vespera::input::ActionMapper;
using vespera::input::Actions;
using vespera::input::CaptureState;
using vespera::input::InputState;
using vespera::input::e_AimSource;
using vespera::input::e_Key;
using vespera::input::e_MouseButton;

namespace {
    bool is_near(
        tg::vec2f a,
        tg::vec2f b
    ) {
        return (a - b).length() <= 1e-5f;
    }
}

int main() {
    // Nothing pressed should be a neutral state
    {
        ActionMapper mapper;
        InputState   input;

        const auto actions = mapper.map(input, {});
        CC_ASSERT_ALWAYS(actions.m_Move == tg::vec2f::zero,        "No input should not move");
        CC_ASSERT_ALWAYS(actions.m_AimSource == e_AimSource::none, "No input should not aim");
        CC_ASSERT_ALWAYS(!actions.m_Fire,                          "No input should not fire");
    }

    // keyboard input should lie on a unit circle
    {
        ActionMapper mapper;
        InputState   input;

        // simulate up-right keypresses
        input.m_Keyboard[e_Key::d].press();
        input.m_Keyboard[e_Key::w].press();

        const auto actions = mapper.map(input, {});
        CC_ASSERT_ALWAYS(is_near(actions.m_Move, tg::vec2f(1, 1).normalized()), "D+W should move up-right at full speed, not faster");
    }

    // keyboard and gamepad inputs combined should still be clamped to a unit circle
    {
        ActionMapper mapper;
        InputState   input;

        input.m_Gamepad.m_Connected = true;
        input.m_Gamepad.m_LeftStick = tg::vec2f(1, 0);
        input.m_Keyboard[e_Key::d].press();

        const auto actions = mapper.map(input, {});
        CC_ASSERT_ALWAYS(is_near(actions.m_Move, tg::vec2f(1, 0)), "Stick+D should not move faster than either alone");
    }

    // right stick, mouse aims
    {
        ActionMapper mapper;
        InputState   input;

        input.m_Gamepad.m_Connected = true;

        // NOTE a light push and a hard push is somewhat arbitrarily set using threshold k_stick_fire_threshold
        input.m_Gamepad.m_RightStick = tg::vec2f(0.3f, 0.0f);
        auto actions = mapper.map(input, {});
        CC_ASSERT_ALWAYS(actions.m_AimSource == e_AimSource::stick,          "Pushed right stick should take aim");
        CC_ASSERT_ALWAYS(is_near(actions.m_AimStick, tg::vec2f(0.3f, 0.0f)), "Aim should follow the stick");
        CC_ASSERT_ALWAYS(!actions.m_Fire,                                    "Slight push should not fire yet");
        input.end_step();

        input.m_Gamepad.m_RightStick = tg::vec2f(0.8f, 0.0f);
        actions = mapper.map(input, {});
        CC_ASSERT_ALWAYS(actions.m_Fire, "A hard push should fire");
        input.end_step();

        input.m_Gamepad.m_RightStick = tg::vec2f::zero;
        input.m_Mouse.m_Position     = tg::pos2i(100, 50);
        input.m_Mouse.m_Delta        = tg::vec2i(4, 0);
        actions = mapper.map(input, {});
        CC_ASSERT_ALWAYS(actions.m_AimSource == e_AimSource::cursor, "Moving the mouse should take aim");
        CC_ASSERT_ALWAYS(actions.m_AimCursor == tg::pos2i(100, 50),  "The aim should be at the cursor");
        input.end_step();

        actions = mapper.map(input, {});
        CC_ASSERT_ALWAYS(actions.m_AimSource == e_AimSource::cursor, "Still mouse should keep aim");

        input.m_Gamepad.m_RightStick = tg::vec2f(0.8f, 0.0f);
        actions = mapper.map(input, {});
        CC_ASSERT_ALWAYS(actions.m_AimSource == e_AimSource::stick, "Touching the stick should retake aim");
    }

    // a click that went down and up between two polls still fires
    {
        ActionMapper mapper;
        InputState   input;
        input.m_Mouse[e_MouseButton::left].press();
        input.m_Mouse[e_MouseButton::left].release();

        auto actions = mapper.map(input, {});
        CC_ASSERT_ALWAYS(actions.m_Fire, "A tap within one poll should fire");
        input.end_step();

        actions = mapper.map(input, {});
        CC_ASSERT_ALWAYS(!actions.m_Fire, "A tap should fire for one step only");
    }

    // ImGui holding the mouse prevents fire/aim
    {
        ActionMapper mapper;
        InputState   input;
        input.m_Mouse[e_MouseButton::left].press();
        input.m_Mouse.m_Delta = tg::vec2i(4, 0);

        auto actions = mapper.map(input, CaptureState { .m_Mouse = true });
        CC_ASSERT_ALWAYS(!actions.m_Fire,                          "A click on a panel should not fire");
        CC_ASSERT_ALWAYS(actions.m_AimSource == e_AimSource::none, "Mouse use on the panel should not take aim");
    }

    // ImGui holding the keyboard prevents movement
    {
        ActionMapper mapper;
        InputState   input;
        input.m_Keyboard[e_Key::w].press();

        auto actions = mapper.map(input, CaptureState { .m_Keyboard = true });
        CC_ASSERT_ALWAYS(actions.m_Move == tg::vec2f::zero, "Typing in the panel should not move the ship");
    }

    // Gamepad unplug should stop aim/fire
    {
        ActionMapper mapper;
        InputState   input;
        input.m_Gamepad.m_Connected = true;
        input.m_Gamepad.m_RightStick = tg::vec2f(0.8f, 0.0f);
        (void)mapper.map(input, {});
        input.end_step();

        input.m_Gamepad.disconnect();
        auto actions = mapper.map(input, {});
        CC_ASSERT_ALWAYS(actions.m_AimStick == tg::vec2f::zero, "Unplugging the gamepad should stop aim");
        CC_ASSERT_ALWAYS(!actions.m_Fire,                       "Unplugging the gamepad should stop fire");
    }
}