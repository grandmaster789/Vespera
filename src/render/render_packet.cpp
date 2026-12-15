#include "render_packet.h"

namespace vespera::render {
    bool operator==(const LineVertex& a, const LineVertex& b) {
        return
            a.m_Position == b.m_Position &&
            a.m_Color    == b.m_Color;
    }

    bool operator==(const BulletInstance& a, const BulletInstance& b) {
        return
            a.m_Position == b.m_Position &&
            a.m_Size     == b.m_Size &&
            a.m_Color    == b.m_Color;
    }
}