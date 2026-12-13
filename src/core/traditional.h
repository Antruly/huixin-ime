#pragma once

#include <string>
#include <string_view>

namespace huixin {

/// 单字级简→繁。按 UTF-8 码点查表，查不到的码点逐字节原样输出。
/// 只读 data/t2s.tsv；表不在或为空时整段原样返回。
/// 幂等：表只收「简 ≠ 繁」的单字，繁体一侧不会再次命中。
std::string toTraditional(std::string_view text);

/// 表文件的默认位置：安装目录优先，开发树兜底；都没有返回空串。
std::string defaultTraditionalPath();

} // namespace huixin
