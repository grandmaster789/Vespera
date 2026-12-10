#ifndef VESPERA_INPUT_KEYBOARD_H
#define VESPERA_INPUT_KEYBOARD_H

#include <cstdint>

#include "button.h"
#include <clean-core/string/formatter.hh> // cc::custom::formatter, cc::format_sink
#include <clean-core/container/fixed_array.hh>
#include <clean-core/function/function_ref.hh>

namespace vespera::input {
    // NOTE this is an incomplete list, add entries as needed
    enum class e_Key:
        std::uint8_t
    {
        a, b, c, d, e, f, g, h, i, j, k, l, m, n, o, p, q, r, s, t, u, v, w, x, y, z,
        digit_0, digit_1, digit_2, digit_3, digit_4, digit_5, digit_6, digit_7, digit_8, digit_9,
        left_shift, right_shift, left_ctrl, right_ctrl, left_alt, right_alt, left_super, right_super, menu,
        up, down, left, right,
        home, end, insert, del, page_up, page_down,
        f1, f2, f3, f4, f5, f6, f7, f8, f9, f10, f11, f12,
        escape, space, enter, tab, backspace,
        count
    };

    struct KeyboardState {
        using KeyList     = cc::fixed_array<ButtonState, static_cast<size_t>(e_Key::count)>;
        using KeyCallback = cc::function_ref<void(e_Key, const ButtonState&)>;

        void clear_all_edges();
        void release_all();

        [[nodiscard]]       ButtonState& operator[](e_Key k);
        [[nodiscard]] const ButtonState& operator[](e_Key k) const;

        void for_all_keys(KeyCallback callback) const;

        KeyList m_Keys;
    };

    // physical key translation is platform specific, see platform/[$]/input_keyboard_[$].[h, cpp]
}

template <>
struct cc::custom::formatter<vespera::input::e_Key> {
    static consteval void validate(string_view spec) {
        if (!spec.empty())
            throw "e_Key takes no format spec";
    }

    static void format(
        format_sink           out,
        string_view           spec,
        vespera::input::e_Key k
    );
};

#endif