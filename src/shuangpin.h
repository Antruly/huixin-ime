#pragma once

#include <string>

namespace huixin {

/// 双拼方案。None 表示全拼，解码一律失败，调用方原样走全拼。
enum class Scheme {
    None,
    Flypy,
    Ms,
    Abc,
};

/// 两键解一个音节：声母键 + 韵母键。
/// 零声母按方案自己的表：小鹤按 a / e / o 打头，微软、智能 ABC 的两键
/// 一律 o 打头；单键 a / o / e 另由 decodeSingle 管。
/// 返回 false 表示这一对不是合法组合，调用方按全拼回退。
bool decode(Scheme scheme, char first, char second, std::string &syllable);

/// 单键成音节：小鹤、微软的 a / o / e，智能 ABC 的 o。
/// 其余单键不是音节，返回 false。
bool decodeSingle(Scheme scheme, char key, std::string &syllable);

/// 单个字母键还原成声母：i/u/v 按方案可能是 ch/sh/zh，其余字母就是它自己。
/// 输入到一半（最后一个键还没等到韵母）时用它出候选。
bool decodeInitial(Scheme scheme, char key, std::string &initial);

} // namespace huixin
