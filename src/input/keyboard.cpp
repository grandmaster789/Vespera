#include "keyboard.h"

namespace vespera::input {
    void KeyboardState::clear_all_edges() {
        for (auto& button: m_Keys)
            button.clear_edges();
    }

    void KeyboardState::release_all() {
        for (auto& button: m_Keys)
            button.release();
    }

    ButtonState& KeyboardState::operator[](e_Key k) {
        return m_Keys[static_cast<std::size_t>(k)];
    }

    const ButtonState& KeyboardState::operator[](e_Key k) const {
        return m_Keys[static_cast<std::size_t>(k)];
    }

    void KeyboardState::set_press_callback(const std::function<void(e_Key)>& callback) {
        for (std::underlying_type_t<e_Key> i = 0;
            i < static_cast<std::underlying_type_t<e_Key>>(e_Key::count);
            ++i
        )
            m_Keys[i].set_press_callback(
                [callback, key = static_cast<e_Key>(i)] {
                    callback(key);
                }
            );
    }

    void KeyboardState::set_release_callback(const std::function<void(e_Key)>& callback) {
        for (std::underlying_type_t<e_Key> i = 0;
            i < static_cast<std::underlying_type_t<e_Key>>(e_Key::count);
            ++i
        )
            m_Keys[i].set_release_callback(
                [callback, key = static_cast<e_Key>(i)] {
                    callback(key);
                }
            );
    }
}

void cc::custom::formatter<vespera::input::e_Key>::format(
    format_sink           out,
    string_view           /*spec*/,
    vespera::input::e_Key key
) {
    using vespera::input::e_Key;

    switch (key) {
    case e_Key::a: out.put("<a>"); break;
    case e_Key::b: out.put("<b>"); break;
    case e_Key::c: out.put("<c>"); break;
    case e_Key::d: out.put("<d>"); break;
    case e_Key::e: out.put("<e>"); break;
    case e_Key::f: out.put("<f>"); break;
    case e_Key::g: out.put("<g>"); break;
    case e_Key::h: out.put("<h>"); break;
    case e_Key::i: out.put("<i>"); break;
    case e_Key::j: out.put("<j>"); break;
    case e_Key::k: out.put("<k>"); break;
    case e_Key::l: out.put("<l>"); break;
    case e_Key::m: out.put("<m>"); break;
    case e_Key::n: out.put("<n>"); break;
    case e_Key::o: out.put("<o>"); break;
    case e_Key::p: out.put("<p>"); break;
    case e_Key::q: out.put("<q>"); break;
    case e_Key::r: out.put("<r>"); break;
    case e_Key::s: out.put("<s>"); break;
    case e_Key::t: out.put("<t>"); break;
    case e_Key::u: out.put("<u>"); break;
    case e_Key::v: out.put("<v>"); break;
    case e_Key::w: out.put("<w>"); break;
    case e_Key::x: out.put("<x>"); break;
    case e_Key::y: out.put("<y>"); break;
    case e_Key::z: out.put("<z>"); break;

    case e_Key::digit_0: out.put("<0>"); break;
    case e_Key::digit_1: out.put("<1>"); break;
    case e_Key::digit_2: out.put("<2>"); break;
    case e_Key::digit_3: out.put("<3>"); break;
    case e_Key::digit_4: out.put("<4>"); break;
    case e_Key::digit_5: out.put("<5>"); break;
    case e_Key::digit_6: out.put("<6>"); break;
    case e_Key::digit_7: out.put("<7>"); break;
    case e_Key::digit_8: out.put("<8>"); break;
    case e_Key::digit_9: out.put("<9>"); break;

    case e_Key::left_shift:  out.put("<left shift>");  break;
    case e_Key::right_shift: out.put("<right shift>"); break;
    case e_Key::left_ctrl:   out.put("<left ctrl>");   break;
    case e_Key::right_ctrl:  out.put("<right ctrl>");  break;
    case e_Key::left_alt:    out.put("<left alt>");    break;
    case e_Key::right_alt:   out.put("<right alt>");   break;
    case e_Key::left_super:  out.put("<left super>");  break;
    case e_Key::right_super: out.put("<right super>"); break;
    case e_Key::menu:        out.put("<menu>");        break;

    case e_Key::up:    out.put("<up>");    break;
    case e_Key::down:  out.put("<down>");  break;
    case e_Key::left:  out.put("<left>");  break;
    case e_Key::right: out.put("<right>"); break;

    case e_Key::f1:  out.put("<f1>");  break;
    case e_Key::f2:  out.put("<f2>");  break;
    case e_Key::f3:  out.put("<f3>");  break;
    case e_Key::f4:  out.put("<f4>");  break;
    case e_Key::f5:  out.put("<f5>");  break;
    case e_Key::f6:  out.put("<f6>");  break;
    case e_Key::f7:  out.put("<f7>");  break;
    case e_Key::f8:  out.put("<f8>");  break;
    case e_Key::f9:  out.put("<f9>");  break;
    case e_Key::f10: out.put("<f10>"); break;
    case e_Key::f11: out.put("<f11>"); break;
    case e_Key::f12: out.put("<f12>"); break;

    case e_Key::escape:    out.put("<escape>");    break;
    case e_Key::space:     out.put("<space>");     break;
    case e_Key::enter:     out.put("<enter>");     break;
    case e_Key::tab:       out.put("<tab>");       break;
    case e_Key::backspace: out.put("<backspace>"); break;

    case e_Key::count: out.put("<count>"); break;
    }

    // intentionally skipped a 'default' case so when we add keys we'd be notified
}