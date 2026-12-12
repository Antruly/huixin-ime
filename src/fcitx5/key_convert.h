#pragma once

#include "core/key.h"

#include <fcitx-utils/key.h>

namespace huixin {

/// 宿主按键转 core 视图：只取符号与修饰键位图，两边数值都按 X11 keysym。
inline Key toCoreKey(const fcitx::Key &key) {
    return Key(static_cast<KeySym>(key.sym()),
               KeyStates::fromInteger(key.states().toInteger()));
}

} // namespace huixin
