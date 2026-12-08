#pragma once

#include <string>
#include <string_view>

namespace huixin {

/// 双拼方案。默认 None，即全拼，行为与没有这个功能时完全一致。
enum class Scheme {
    None,
    Flypy,
    Ms,
    Abc,
};

/// 两键解一个音节。first 是声母键（零声母时另有规则），second 是韵母键。
/// 返回 false 表示这一对不是合法组合，调用方按全拼原样回退。
bool decode(Scheme scheme, char first, char second, std::string &syllable);

/// 单键成音节：a / o / e 这类零声母单字母，按方案不同而不同。
/// 其余单键不是音节，返回 false。
bool decodeSingle(Scheme scheme, char key, std::string &syllable);

/// decode 的反向：音节还原成双拼键，两键一组；单字母音节给一键。
/// 不是合法音节、或这套方案里拼不出时返回 false。
bool encode(Scheme scheme, std::string_view syllable, std::string &keys);

/// 配置里写的方案名：none / flypy / ms / abc。认不出返回 false。
bool schemeFromName(std::string_view name, Scheme &scheme);

/// 配置里写回去的方案名。
const char *schemeName(Scheme scheme);

} // namespace huixin
