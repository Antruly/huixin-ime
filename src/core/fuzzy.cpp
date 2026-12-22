#include "fuzzy.h"

#include "correction.h"
#include "session_rank.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace huixin {

namespace {

/// 一条规则最多展开几种写法；含自身。
constexpr std::size_t kMaxVariants = 8;

/// 一个音节最多派生出几种写法。组合规则时防指数增长。
constexpr std::size_t kMaxPerSyllable = 8;

/// 一种切分方式下拼出的整串上限。超出只说明输入太怪，不展开。
constexpr std::size_t kMaxCombinations = 256;

/// 最多枚举几种音节切分。fangan 有 fan'gan / fang'an 两种，都要。
constexpr std::size_t kMaxSegmentations = 32;

bool isLowerLetters(std::string_view text) {
    if (text.empty()) {
        return false;
    }
    for (const char ch : text) {
        if (ch < 'a' || ch > 'z') {
            return false;
        }
    }
    return true;
}

bool endsWith(std::string_view text, std::string_view suffix) {
    return text.size() >= suffix.size() &&
           text.substr(text.size() - suffix.size()) == suffix;
}

/// zh→z、ch→c、sh→s；反向只在后接 h 不成立时补 h，且结果要是合法音节。
void addZhiChiShi(const std::string &syllable,
                  std::vector<std::string> &out) {
    if (syllable.size() >= 3) {
        if (syllable[0] == 'z' && syllable[1] == 'h') {
            std::string alt = "z" + syllable.substr(2);
            if (Corrector::isPinyinSyllable(alt)) {
                out.push_back(std::move(alt));
            }
        } else if (syllable[0] == 'c' && syllable[1] == 'h') {
            std::string alt = "c" + syllable.substr(2);
            if (Corrector::isPinyinSyllable(alt)) {
                out.push_back(std::move(alt));
            }
        } else if (syllable[0] == 's' && syllable[1] == 'h') {
            std::string alt = "s" + syllable.substr(2);
            if (Corrector::isPinyinSyllable(alt)) {
                out.push_back(std::move(alt));
            }
        }
    }
    const char first = syllable.front();
    if ((first == 'z' || first == 'c' || first == 's') &&
        (syllable.size() < 2 || syllable[1] != 'h')) {
        std::string alt = syllable;
        alt.insert(alt.begin() + 1, 'h');
        if (Corrector::isPinyinSyllable(alt)) {
            out.push_back(std::move(alt));
        }
    }
}

/// n↔l，替换音节首字母。
void addNl(const std::string &syllable, std::vector<std::string> &out) {
    const char first = syllable.front();
    if (first != 'n' && first != 'l') {
        return;
    }
    std::string alt = syllable;
    alt[0] = static_cast<char>(first == 'n' ? 'l' : 'n');
    if (Corrector::isPinyinSyllable(alt)) {
        out.push_back(std::move(alt));
    }
}

/// en↔eng、in↔ing、an↔ang。只认音节末尾，ian 这类也算 an。
void addNasal(const std::string &syllable, std::vector<std::string> &out) {
    for (const std::string_view final : {"en", "in", "an"}) {
        if (endsWith(syllable, final)) {
            std::string alt = syllable + "g";
            if (Corrector::isPinyinSyllable(alt)) {
                out.push_back(std::move(alt));
            }
        }
    }
    for (const std::string_view final : {"eng", "ing", "ang"}) {
        if (endsWith(syllable, final)) {
            std::string alt = syllable.substr(0, syllable.size() - 1);
            if (Corrector::isPinyinSyllable(alt)) {
                out.push_back(std::move(alt));
            }
        }
    }
}

/// 一个音节的等价写法：自身 + 单条规则 + 规则组合，结果都验过音节表。
std::vector<std::string> syllableVariants(const std::string &syllable,
                                          const FuzzyOptions &opt) {
    std::vector<std::string> alts{syllable};
    if (!Corrector::isPinyinSyllable(syllable)) {
        return alts;
    }
    // 逐个派生：新写法再走一遍其余规则，得到跨类组合（如 zang→zan）。
    for (std::size_t i = 0; i < alts.size() && alts.size() < kMaxPerSyllable;
         ++i) {
        std::vector<std::string> next;
        const std::string base = alts[i];
        if (opt.zhiChiShi) {
            addZhiChiShi(base, next);
        }
        if (opt.nl) {
            addNl(base, next);
        }
        if (opt.nasal) {
            addNasal(base, next);
        }
        for (auto &alt : next) {
            if (alts.size() >= kMaxPerSyllable) {
                break;
            }
            if (std::find(alts.begin(), alts.end(), alt) == alts.end()) {
                alts.push_back(std::move(alt));
            }
        }
    }
    return alts;
}

/// 枚举整串切成合法音节的全部方式，最多 kMaxSegmentations 种。
void collectSegmentations(std::string_view keys, std::size_t start,
                          std::vector<std::string> &current,
                          std::vector<std::vector<std::string>> &out) {
    if (out.size() >= kMaxSegmentations) {
        return;
    }
    if (start == keys.size()) {
        out.push_back(current);
        return;
    }
    const std::size_t maxLen = std::min<std::size_t>(6, keys.size() - start);
    for (std::size_t len = 1; len <= maxLen; ++len) {
        const auto piece = keys.substr(start, len);
        if (!Corrector::isPinyinSyllable(piece)) {
            continue;
        }
        current.emplace_back(piece);
        collectSegmentations(keys, start + len, current, out);
        current.pop_back();
        if (out.size() >= kMaxSegmentations) {
            return;
        }
    }
}

/// 切不开时按最长音节切，剩下的一截原样当一个块；块不合法就不展开。
std::vector<std::string> greedyChunks(std::string_view keys) {
    std::vector<std::string> chunks;
    std::size_t pos = 0;
    while (pos < keys.size()) {
        std::size_t take = 0;
        const std::size_t maxLen =
            std::min<std::size_t>(6, keys.size() - pos);
        for (std::size_t len = maxLen; len >= 1; --len) {
            if (Corrector::isPinyinSyllable(keys.substr(pos, len))) {
                take = len;
                break;
            }
        }
        if (take == 0) {
            chunks.emplace_back(keys.substr(pos));
            break;
        }
        chunks.emplace_back(keys.substr(pos, take));
        pos += take;
    }
    return chunks;
}

int editDistance(std::string_view left, std::string_view right) {
    std::vector<int> previous(right.size() + 1);
    std::vector<int> current(right.size() + 1);
    for (std::size_t j = 0; j <= right.size(); ++j) {
        previous[j] = static_cast<int>(j);
    }
    for (std::size_t i = 1; i <= left.size(); ++i) {
        current[0] = static_cast<int>(i);
        for (std::size_t j = 1; j <= right.size(); ++j) {
            const int cost = left[i - 1] == right[j - 1] ? 0 : 1;
            current[j] = std::min(
                {previous[j] + 1, current[j - 1] + 1, previous[j - 1] + cost});
        }
        previous.swap(current);
    }
    return previous[right.size()];
}

/// UTF-8 字符串按字符切开，保留原字节。
std::vector<std::string> utf8Chars(std::string_view text) {
    std::vector<std::string> out;
    for (std::size_t i = 0; i < text.size();) {
        const unsigned char lead = static_cast<unsigned char>(text[i]);
        std::size_t len = 1;
        if ((lead & 0xE0) == 0xC0) {
            len = 2;
        } else if ((lead & 0xF0) == 0xE0) {
            len = 3;
        } else if ((lead & 0xF8) == 0xF0) {
            len = 4;
        }
        if (i + len > text.size()) {
            len = 1;
        }
        out.emplace_back(text.substr(i, len));
        i += len;
    }
    return out;
}

std::string stripSeparators(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char ch : text) {
        if (ch != '\'') {
            out.push_back(ch);
        }
    }
    return out;
}

} // namespace

std::string annotateFuzzy(std::string_view text, std::string_view typedKeys,
                          std::string_view variant) {
    const std::string variantClean = stripSeparators(variant);
    const auto variantSyllables = parseSyllables(variantClean);
    if (variantSyllables.empty()) {
        return std::string(text);
    }
    const auto typedSyllables = parseSyllables(stripSeparators(typedKeys));
    const auto chars = utf8Chars(text);
    if (chars.size() != variantSyllables.size()) {
        return std::string(text);
    }
    std::string out;
    out.reserve(text.size() + variantSyllables.size() * 4);
    for (std::size_t i = 0; i < chars.size(); ++i) {
        out += chars[i];
        const bool changed = i >= typedSyllables.size() ||
                             typedSyllables[i] != variantSyllables[i];
        if (changed) {
            out.push_back('(');
            out += variantSyllables[i];
            out.push_back(')');
        }
    }
    return out;
}

std::vector<std::string> expand(std::string_view keys,
                                const FuzzyOptions &opt) {
    std::vector<std::string> result{std::string(keys)};
    if (!opt.any() || !isLowerLetters(keys)) {
        return result;
    }

    std::vector<std::vector<std::string>> segmentations;
    std::vector<std::string> current;
    collectSegmentations(keys, 0, current, segmentations);
    if (segmentations.empty()) {
        segmentations.push_back(greedyChunks(keys));
    }

    std::vector<std::pair<std::string, int>> scored;
    std::unordered_set<std::string> seen;
    const std::string original(keys);
    for (const auto &chunks : segmentations) {
        std::vector<std::string> combos{""};
        for (const auto &chunk : chunks) {
            const auto alts = syllableVariants(chunk, opt);
            std::vector<std::string> next;
            next.reserve(combos.size() * alts.size());
            for (const auto &prefix : combos) {
                for (const auto &alt : alts) {
                    if (next.size() >= kMaxCombinations) {
                        break;
                    }
                    next.push_back(prefix + alt);
                }
            }
            combos = std::move(next);
        }
        for (auto &text : combos) {
            if (seen.insert(text).second) {
                scored.emplace_back(std::move(text), 0);
            }
        }
    }
    for (auto &entry : scored) {
        entry.second = entry.first == original
                           ? 0
                           : editDistance(original, entry.first);
    }
    // 距离小的在前；同距保持生成顺序，原串排第一。
    std::stable_sort(scored.begin(), scored.end(),
                     [](const auto &left, const auto &right) {
                         return left.second < right.second;
                     });
    result.clear();
    result.reserve(std::min(scored.size(), kMaxVariants));
    for (std::size_t i = 0; i < scored.size() && i < kMaxVariants; ++i) {
        result.push_back(std::move(scored[i].first));
    }
    return result;
}

} // namespace huixin
