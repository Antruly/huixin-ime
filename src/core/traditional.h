#pragma once

#include <string>
#include <string_view>

namespace huixin {

/// 简→繁，按词优先、单字回退。每个位置先试最长词条（最多 4 码点），
/// 命中就整段替换；否则退回单码点查表；仍查不到就把该码点原样输出。
/// 只读 data/t2s.tsv；表不在或为空时整段原样返回。
/// 幂等：表只收「简 ≠ 繁」的词条，繁体一侧不会再次命中。
std::string toTraditional(std::string_view text);

/// 表文件的默认位置：安装目录优先，开发树兜底；都没有返回空串。
std::string defaultTraditionalPath();

} // namespace huixin
