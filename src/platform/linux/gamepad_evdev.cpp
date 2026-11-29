#include "platform/platform.h"

#if VESPERA_PLATFORM == VESPERA_PLATFORM_LINUX

#include "input/gamepad.h"
#include "platform/gamepad.h"

#include <linux/input.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <string>
#include <unordered_set>
#include <utility>

#include "clean-core/record/log.hh"

namespace vespera::platform {
    namespace {
        constexpr std::size_t k_BitsPerWord = sizeof(unsigned long) * 8;
        constexpr std::size_t k_KeyWordCount = (KEY_CNT + k_BitsPerWord - 1) / k_BitsPerWord;

        using KeyBits = std::array<unsigned long, k_KeyWordCount>;

        constexpr std::array k_AxisCodes {
            ABS_X,
            ABS_Y,
            ABS_RX,
            ABS_RY,
            ABS_Z,
            ABS_RZ,
            ABS_HAT0X,
            ABS_HAT0Y
        };

        using input::e_GamepadButton;
        using input::GamepadState;

        constexpr std::array<std::pair<std::uint16_t, e_GamepadButton>, 10> k_ButtonMappings {{
            { BTN_SOUTH,  e_GamepadButton::a },
            { BTN_EAST,   e_GamepadButton::b },
            { BTN_NORTH,  e_GamepadButton::x },
            { BTN_WEST,   e_GamepadButton::y },
            { BTN_TL,     e_GamepadButton::left_shoulder },
            { BTN_TR,     e_GamepadButton::right_shoulder },
            { BTN_SELECT, e_GamepadButton::back },
            { BTN_START,  e_GamepadButton::start },
            { BTN_THUMBL, e_GamepadButton::left_thumb },
            { BTN_THUMBR, e_GamepadButton::right_thumb }
        }};

        bool bit_is_set(const KeyBits& bits, std::uint16_t code) {
            const auto word = code / k_BitsPerWord;
            const auto bit  = code % k_BitsPerWord;

            return
                word < bits.size() &&
                ((bits[word] >> bit) & 1UL) != 0;
        }

        e_GamepadButton button_from_code(std::uint16_t code) {
            for (const auto& [button_code, button] : k_ButtonMappings) {
                if (code == button_code)
                    return button;
            }

            return e_GamepadButton::count;
        }

        void update_button(
            GamepadState&   state,
            e_GamepadButton button,
            bool            pressed
        ) {
            if (pressed)
                state[button].press();
            else
                state[button].release();
        }

        bool is_gamepad(int fd) {
            KeyBits key_capabilities {};

            if (::ioctl(
                fd,
                EVIOCGBIT(EV_KEY, sizeof(key_capabilities)),
                key_capabilities.data()
            ) != 0)
                return false;

            return bit_is_set(key_capabilities, BTN_GAMEPAD);
        }
    }

    struct Gamepad::Impl {
        using GamepadState = input::GamepadState;

        ~Impl() {
            close_device();
        }

        void poll(
            GamepadState& state,
            double        now_secs
        ) {
            if (m_Fd < 0) {
                try_connect(state, now_secs);

                if (m_Fd < 0)
                    return;
            }

            for (;;) {
                input_event event {};
                const auto result = ::read(m_Fd, &event, sizeof(event));

                if (result < 0) {
                    if (errno == EINTR)
                        continue;

                    if (errno == EAGAIN || errno == EWOULDBLOCK)
                        break;

                    if (errno == ENODEV)
                        disconnect(state);

                    return;
                }

                if (result != static_cast<ssize_t>(sizeof(event))) {
                    refresh_state(state);
                    break;
                }

                if (m_DiscardEvents) {
                    if (event.type == EV_SYN &&
                        event.code == SYN_REPORT
                    )
                        m_DiscardEvents = false;

                    continue;
                }

                handle_event(event, state);
            }
        }

        void handle_event(
            const input_event& event,
            GamepadState&      state
        ) {
            switch (event.type) {
            case EV_KEY: {
                const auto button = button_from_code(event.code);
                if (button != e_GamepadButton::count)
                    update_button(state, button, event.value != 0);

                break;
            }

            case EV_ABS: {
                if (event.code >= m_AxisInfo.size())
                    break;

                m_AxisInfo[event.code].value = event.value;

                if (event.code == ABS_HAT0X ||
                    event.code == ABS_HAT0Y
                )
                    update_dpad(state);
                else
                    update_axes(state);

                break;
            }

            case EV_SYN:
                if (event.code == SYN_DROPPED) {
                    refresh_state(state);
                    m_DiscardEvents = true;
                }
                break;

            default:
                break;
            }
        }

        void try_connect(GamepadState& state, double now_secs) {
            if (now_secs - m_LastAttempt < 1.0)
                return;

            m_LastAttempt = now_secs;

            std::error_code error;
            const std::filesystem::directory_iterator end;
            auto iterator = std::filesystem::directory_iterator("/dev/input", error);
            if (error)
                return;

            for (; !error && iterator != end; iterator.increment(error)) {
                const auto path = iterator->path();
                if (
                    path
                        .filename()
                        .string()
                        .rfind("event", 0)
                    != 0
                )
                    continue;

                const int fd = ::open(
                    path.c_str(),
                    O_RDONLY |
                    O_NONBLOCK |
                    O_CLOEXEC
                );

                if (fd < 0) {
                    const int open_error = errno;

                    if (open_error == EACCES &&
                        m_DeniedPaths
                            .insert(path.string())
                            .second
                    )
                        CC_LOG_INFO("Cannot access gamepad device {}: {}", path.string(), std::strerror(open_error));

                    continue;
                }

                if (!is_gamepad(fd)) {
                    ::close(fd);
                    continue;
                }

                m_Fd   = fd;
                m_Path = path.string();
                m_DiscardEvents = false;

                initialize_axis_info();
                state.connect();
                refresh_state(state);

                CC_LOG_INFO("Connected gamepad at {}", m_Path);
                return;
            }
        }

        void disconnect(input::GamepadState& state) {
            CC_LOG_INFO("Disconnected gamepad at {}", m_Path);
            close_device();
            state.disconnect();
        }

        void close_device() {
            if (m_Fd >= 0)
                ::close(m_Fd);

            m_Fd = -1;
            m_Path.clear();
            m_DiscardEvents = false;
        }

        void initialize_axis_info() {
            for (auto& axis : m_AxisInfo)
                axis = {};

            auto initialize = [](input_absinfo& axis, int minimum, int maximum) {
                axis.minimum = minimum;
                axis.maximum = maximum;
            };

            initialize(m_AxisInfo[ABS_X],     -32'768, 32'767);
            initialize(m_AxisInfo[ABS_Y],     -32'768, 32'767);
            initialize(m_AxisInfo[ABS_RX],    -32'768, 32'767);
            initialize(m_AxisInfo[ABS_RY],    -32'768, 32'767);
            initialize(m_AxisInfo[ABS_Z],      0,      255);
            initialize(m_AxisInfo[ABS_RZ],     0,      255);
            initialize(m_AxisInfo[ABS_HAT0X], -1,      1);
            initialize(m_AxisInfo[ABS_HAT0Y], -1,      1);

            refresh_axis_info();
        }

        void refresh_axis_info() {
            for (const auto code : k_AxisCodes) {
                input_absinfo info {};

                if (::ioctl(m_Fd, EVIOCGABS(code), &info) == 0)
                    m_AxisInfo[code] = info;
            }
        }

        void refresh_state(GamepadState& state) {
            m_KeyBits.fill(0);

            if (::ioctl(
                m_Fd,
                EVIOCGKEY(sizeof(m_KeyBits)),
                m_KeyBits.data()
            ) == 0) {
                for (const auto& [code, button] : k_ButtonMappings)
                    update_button(
                        state,
                        button,
                        bit_is_set(m_KeyBits, code)
                    );
            }

            refresh_axis_info();
            update_axes(state);
            update_dpad(state);
        }

        void update_axes(GamepadState& state) {
            auto normalize = [](const input_absinfo& axis, bool trigger) {
                if (axis.maximum <= axis.minimum)
                    return 0.0F;

                if (trigger)
                    return GamepadState::normalize_trigger(
                        axis.value,
                        axis.minimum,
                        axis.maximum
                    );

                return GamepadState::normalize_axis(
                    axis.value,
                    axis.minimum,
                    axis.maximum
                );
            };

            const auto left_x  = normalize(m_AxisInfo[ABS_X], false);
            const auto left_y  = normalize(m_AxisInfo[ABS_Y], false);
            const auto right_x = normalize(m_AxisInfo[ABS_RX], false);
            const auto right_y = normalize(m_AxisInfo[ABS_RY], false);

            state.m_LeftStick = GamepadState::apply_radial_deadzone(
                tg::vec2f {
                    left_x,
                    -left_y // flipped Y
                },
                GamepadState::k_LeftStickDeadzone
            );
            state.m_RightStick = GamepadState::apply_radial_deadzone(
                tg::vec2f {
                    right_x,
                    -right_y // flipped Y
                },
                GamepadState::k_RightStickDeadzone
            );

            state.m_LeftTrigger  = normalize(m_AxisInfo[ABS_Z], true);
            state.m_RightTrigger = normalize(m_AxisInfo[ABS_RZ], true);
        }

        void update_dpad(GamepadState& state) {
            const auto x = m_AxisInfo[ABS_HAT0X].value;
            const auto y = m_AxisInfo[ABS_HAT0Y].value;

            update_button(state, e_GamepadButton::dpad_left,  x < 0);
            update_button(state, e_GamepadButton::dpad_right, x > 0);
            update_button(state, e_GamepadButton::dpad_up,    y < 0);
            update_button(state, e_GamepadButton::dpad_down,  y > 0);
        }

        double      m_LastAttempt   = -1.0;
        int         m_Fd            = -1;
        std::string m_Path;
        bool        m_DiscardEvents = false;

        std::array<input_absinfo, ABS_CNT> m_AxisInfo {};
        KeyBits                            m_KeyBits  {};
        std::unordered_set<std::string>    m_DeniedPaths;
    };

    Gamepad::Gamepad() {
        m_Impl = std::make_unique<Impl>();
    }

    Gamepad::~Gamepad() = default;

    void Gamepad::poll(GamepadState& state, double now_secs) {
        m_Impl->poll(state, now_secs);
    }
}

#endif
