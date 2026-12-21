#pragma once

#include "key.h"

#include <string>
#include <string_view>

namespace huixin {

/// 单个按键转全角：空格 → U+3000，可见 ASCII 0x21–0x7E → U+FF01–U+FF5E。
/// 不是可转换的 ASCII 键返回空串。
std::string fullwidthForKeySym(KeySym sym);

/// 整串按同一张表转全角；非 ASCII 原样保留。
std::string toFullwidth(std::string_view text);

} // namespace huixin
