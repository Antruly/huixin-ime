#include "correction.h"

#include <libime/pinyin/pinyindata.h>

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <string>
#include <unordered_set>
#include <utility>

namespace huixin {

namespace {

/// 整串能否切成若干合法音节。libime 的 PinyinEncoder::isValidUserPinyin
/// 对 dogn 这类串也返回 true，条件太宽；这里用 libime 的音节表做切分。
/// 音节还要能整体编码，把 u、laing 这类模糊/半截形式挡在外面。
const std::unordered_set<std::string> &syllables() {
    static const std::unordered_set<std::string> set = [] {
        std::unordered_set<std::string> result;
        for (const auto &entry : libime::getPinyinMap()) {
            const std::string pinyin(entry.pinyin());
            if (pinyin.empty() || pinyin.size() > 6) {
                continue;
            }
            bool letters = true;
            for (const char c : pinyin) {
                if (c < 'a' || c > 'z') {
                    letters = false;
                    break;
                }
            }
            if (!letters) {
                continue;
            }
            // 词表里有 kegn 这类非法条目，encodeFullPinyin 会抛异常。
            // 用老版本也有的接口，Ubuntu 22.04 的 libime 1.0.x 编得过。
            try {
                if (libime::PinyinEncoder::encodeFullPinyin(pinyin).empty()) {
                    continue;
                }
            } catch (const std::exception &) {
                continue;
            }
            result.insert(pinyin);
        }
        return result;
    }();
    return set;
}

/// libime 1.1.7 之前的兜底邻键表。内容与 BuiltinPinyinCorrectionProfile::Qwerty
/// 的 correctionMap() 一致：每个字母列出左右相邻键。
const std::unordered_map<char, std::string> &builtinNeighbors() {
    static const std::unordered_map<char, std::string> map = {
        {'q', "w"},  {'w', "qe"}, {'e', "wr"}, {'r', "et"}, {'t', "ry"},
        {'y', "tu"}, {'u', "yi"}, {'i', "uo"}, {'o', "ip"}, {'p', "o"},
        {'a', "s"},  {'s', "ad"}, {'d', "sf"}, {'f', "dg"}, {'g', "fh"},
        {'h', "gj"}, {'j', "hk"}, {'k', "jl"}, {'l', "k"},  {'z', "x"},
        {'x', "zc"}, {'c', "xv"}, {'v', "cb"}, {'b', "vn"}, {'n', "bm"},
        {'m', "n"},
    };
    return map;
}

/// 只认 a–z，别的字符说明不是拼音串。
bool isLetters(std::string_view text) {
    if (text.empty()) {
        return false;
    }
    for (const char c : text) {
        if (c < 'a' || c > 'z') {
            return false;
        }
    }
    return true;
}

/// 声母，宽松切分时允许单独成段。
bool isInitial(std::string_view text) {
    static const std::unordered_set<std::string> initials = {
        "b",  "p",  "m",  "f",  "d",  "t",  "n",  "l",  "g",  "k",  "h",
        "j",  "q",  "x",  "zh", "ch", "sh", "r",  "z",  "c",  "s",  "y",
        "w",
    };
    return initials.contains(std::string(text));
}

/// 规范音节：声母 + 韵母，且这个组合 libime 认。音节表里有
/// quang、ng 这类条目，直接按表切会把 jingquang 切错。
const std::unordered_set<std::string> &canonicalSyllables() {
    static const std::unordered_set<std::string> set = [] {
        std::unordered_set<std::string> result;
        for (const auto &syllable : syllables()) {
            const std::string &text = syllable;
            bool ok = false;
            for (std::size_t cut = 0; cut <= 2 && cut < text.size(); ++cut) {
                const auto initial =
                    cut == 0
                        ? libime::PinyinInitial::Zero
                        : libime::PinyinEncoder::stringToInitial(
                              text.substr(0, cut));
                const auto final = libime::PinyinEncoder::stringToFinal(
                    text.substr(cut));
                if (initial == libime::PinyinInitial::Invalid ||
                    final == libime::PinyinFinal::Invalid) {
                    continue;
                }
                if (libime::PinyinEncoder::isValidInitialFinal(initial,
                                                               final)) {
                    ok = true;
                    break;
                }
            }
            if (ok) {
                result.insert(text);
            }
        }
        return result;
    }();
    return set;
}

/// 某段是不是某个规范音节的字面前缀。宽松读法的准入门槛：
/// 敲入的每一段都必须能补成它想对应的那一个音节。
bool isSyllablePrefix(std::string_view piece) {
    if (piece.empty()) {
        return false;
    }
    for (const auto &syllable : canonicalSyllables()) {
        const std::string_view text(syllable);
        if (text.size() >= piece.size() &&
            text.substr(0, piece.size()) == piece) {
            return true;
        }
    }
    return false;
}

/// 最长音节优先的全切分。失败的位置记下来，回溯不重算。
bool splitGreedy(std::string_view keys, bool allowInitial,
                 std::vector<std::size_t> &take) {
    const auto &dict = canonicalSyllables();
    const std::size_t n = keys.size();
    // 0 未访问，1 切得出，2 切不出。
    std::vector<char> state(n + 1, 0);
    take.assign(n + 1, 0);
    state[n] = 1;

    const auto walk = [&](auto &&self, std::size_t pos) -> bool {
        if (state[pos] != 0) {
            return state[pos] == 1;
        }
        const std::size_t maxLen = std::min<std::size_t>(6, n - pos);
        for (std::size_t len = maxLen; len >= 1; --len) {
            const auto piece = keys.substr(pos, len);
            if (!dict.contains(std::string(piece)) &&
                !(allowInitial && isInitial(piece))) {
                continue;
            }
            take[pos] = len;
            if (self(self, pos + len)) {
                state[pos] = 1;
                return true;
            }
        }
        state[pos] = 2;
        return false;
    };
    return walk(walk, 0);
}

/// 把一行拆成两列。注释行、空行、列数不对都返回 false。
bool parseTypoLine(std::string_view line, std::string &from,
                   std::string &to) {
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) {
        line.remove_suffix(1);
    }
    if (line.empty() || line.front() == '#') {
        return false;
    }
    const auto tab = line.find('\t');
    if (tab == std::string_view::npos) {
        return false;
    }
    from = std::string(line.substr(0, tab));
    to = std::string(line.substr(tab + 1));
    return isLetters(from) && isLetters(to);
}

void loadTypoFile(const std::string &path,
                  std::unordered_map<std::string, std::string> &typos) {
    if (path.empty()) {
        return;
    }
    std::ifstream input(path);
    if (!input) {
        return;
    }
    std::string line;
    while (std::getline(input, line)) {
        std::string from;
        std::string to;
        if (parseTypoLine(line, from, to)) {
            typos[from] = to;
        }
    }
}

std::string dataHome() {
    if (const char *xdg = std::getenv("XDG_DATA_HOME"); xdg && *xdg) {
        return xdg;
    }
    if (const char *home = std::getenv("HOME"); home && *home) {
        return std::string(home) + "/.local/share";
    }
    return {};
}

} // namespace

const char *ruleName(CorrectionRule rule) {
    switch (rule) {
    case CorrectionRule::Typo:
        return "typo";
    case CorrectionRule::Swap:
        return "swap";
    case CorrectionRule::Delete:
        return "delete";
    case CorrectionRule::Insert:
        return "insert";
    case CorrectionRule::Neighbor:
        return "neighbor";
    case CorrectionRule::None:
        break;
    }
    return "none";
}

Corrector::Corrector() = default;
Corrector::~Corrector() = default;

void Corrector::load(const std::string &systemPath,
                     const std::string &userPath) {
    typos_.clear();
    loadTypoFile(systemPath, typos_);
    // 用户表在后，同键覆盖系统表。
    loadTypoFile(userPath, typos_);
}

void Corrector::setNeighborMap(
    const std::unordered_map<char, std::string> &map) {
    if (map.empty()) {
        neighbors_ = builtinNeighbors();
        return;
    }
    neighbors_ = map;
}

bool Corrector::isValidPinyin(std::string_view keys) {
    if (!isLetters(keys)) {
        return false;
    }
    // 同一个串在一次按键里会被查很多遍（原串 + 每个变体），缓存一下。
    static thread_local std::unordered_map<std::string, bool> cache;
    if (cache.size() > 4096) {
        cache.clear();
    }
    if (const auto iter = cache.find(std::string(keys)); iter != cache.end()) {
        return iter->second;
    }
    const bool result = splitValid(keys);
    cache.emplace(std::string(keys), result);
    return result;
}

bool Corrector::splitValid(std::string_view keys) {
    const auto &dict = syllables();
    const std::size_t n = keys.size();
    std::vector<bool> reachable(n + 1, false);
    reachable[0] = true;
    for (std::size_t i = 0; i < n; ++i) {
        if (!reachable[i]) {
            continue;
        }
        const std::size_t maxLen = std::min<std::size_t>(6, n - i);
        for (std::size_t len = 1; len <= maxLen; ++len) {
            if (dict.contains(std::string(keys.substr(i, len)))) {
                reachable[i + len] = true;
            }
        }
    }
    return reachable[n];
}

bool Corrector::isPinyinSyllable(std::string_view syllable) {
    if (syllable.empty() || syllable.size() > 6) {
        return false;
    }
    return syllables().contains(std::string(syllable));
}

bool Corrector::segment(std::string_view keys, bool allowInitial,
                        std::string &joined) {
    joined.clear();
    if (!isLetters(keys)) {
        return false;
    }
    std::vector<std::size_t> take;
    if (!splitGreedy(keys, allowInitial, take)) {
        return false;
    }
    std::size_t pos = 0;
    while (pos < keys.size()) {
        if (!joined.empty()) {
            joined.push_back('\'');
        }
        joined.append(keys.substr(pos, take[pos]));
        pos += take[pos];
    }
    return !joined.empty();
}

bool Corrector::segmentPrefix(std::string_view keys, std::string &joined) {
    joined.clear();
    if (!isLetters(keys)) {
        return false;
    }
    std::vector<std::size_t> take;
    if (!splitGreedy(keys, true, take)) {
        return false;
    }
    std::size_t pos = 0;
    while (pos < keys.size()) {
        const auto piece = keys.substr(pos, take[pos]);
        if (!isSyllablePrefix(piece)) {
            joined.clear();
            return false;
        }
        if (!joined.empty()) {
            joined.push_back('\'');
        }
        joined.append(piece);
        pos += take[pos];
    }
    return !joined.empty();
}

bool Corrector::shouldRepair(std::string_view keys) const {
    if (!isLetters(keys) || keys.size() < 2) {
        return false;
    }
    // 显式敲错表多短都信。
    if (typos_.contains(std::string(keys))) {
        return true;
    }
    // 规则只在三个字母以上启用，`do` `zh` 这类打一半的串不猜。
    if (keys.size() < 3) {
        return false;
    }
    return !isValidPinyin(keys);
}

std::vector<CorrectionVariant> Corrector::variants(std::string_view keys,
                                                   bool twoEdits) const {
    std::vector<CorrectionVariant> out;
    if (!isLetters(keys)) {
        return out;
    }
    const std::string input(keys);

    // 1. 敲错表整串命中，优先级最高。
    if (const auto iter = typos_.find(input); iter != typos_.end()) {
        out.push_back({iter->second, CorrectionRule::Typo});
        return out;
    }

    // 合法拼音不动，这是不回归的底线。
    if (isValidPinyin(input)) {
        return out;
    }

    // 单键还没成串，不猜。
    if (input.size() < 2) {
        return out;
    }

    static constexpr std::size_t kMaxVariants = 3;
    const auto &neighbors = neighbors_.empty() ? builtinNeighbors() : neighbors_;

    // 去重、限长、只收能切分成音节的串。
    auto push = [&out, &input](std::string candidate,
                               CorrectionRule rule) -> bool {
        if (candidate == input || out.size() >= kMaxVariants ||
            !isValidPinyin(candidate)) {
            return false;
        }
        for (const auto &existing : out) {
            if (existing.keys == candidate) {
                return false;
            }
        }
        out.push_back({std::move(candidate), rule});
        return true;
    };

    // 2. 相邻两位互换。
    for (std::size_t i = 0; i + 1 < input.size(); ++i) {
        if (out.size() >= kMaxVariants) {
            return out;
        }
        std::string candidate = input;
        std::swap(candidate[i], candidate[i + 1]);
        push(std::move(candidate), CorrectionRule::Swap);
    }

    // 3. 删掉一位。
    for (std::size_t i = 0; i < input.size() && out.size() < kMaxVariants; ++i) {
        std::string candidate = input;
        candidate.erase(i, 1);
        push(std::move(candidate), CorrectionRule::Delete);
    }

    // 4. 插入一位。
    for (std::size_t pos = 0;
         pos <= input.size() && out.size() < kMaxVariants; ++pos) {
        for (char c = 'a'; c <= 'z' && out.size() < kMaxVariants; ++c) {
            std::string candidate = input;
            candidate.insert(candidate.begin() + static_cast<long>(pos), c);
            push(std::move(candidate), CorrectionRule::Insert);
        }
    }

    // 5. 邻键替换。
    for (std::size_t pos = 0; pos < input.size() && out.size() < kMaxVariants;
         ++pos) {
        const auto iter = neighbors.find(input[pos]);
        if (iter == neighbors.end()) {
            continue;
        }
        for (const char replacement : iter->second) {
            std::string candidate = input;
            candidate[pos] = replacement;
            push(std::move(candidate), CorrectionRule::Neighbor);
        }
    }

    if (out.size() >= kMaxVariants || !twoEdits) {
        return out;
    }

    // 6. 1 处编辑凑不够 3 个时补 2 处编辑，顺序同上面五步。
    // 两处同时插入只试元音：缺两个韵母才是常见手滑，辅音连补两处
    // 噪声太大。所有尝试按次数封顶，长串上不做穷举。
    static constexpr std::size_t kMaxTwoEditAttempts = 3000;
    static constexpr char kInsertLetters[] = "aeiouvbcdfghjklmnpqrstwxyz";
    std::size_t attempts = 0;
    const auto budget = [&attempts, &out]() {
        ++attempts;
        return attempts <= kMaxTwoEditAttempts && out.size() < kMaxVariants;
    };
    const auto stop = [&out]() { return out.size() >= kMaxVariants; };

    // 6.1 相邻两位互换两处。
    for (std::size_t i = 0; i + 1 < input.size() && !stop(); ++i) {
        for (std::size_t j = i + 1; j + 1 < input.size() && !stop(); ++j) {
            if (!budget()) {
                return out;
            }
            std::string candidate = input;
            std::swap(candidate[i], candidate[i + 1]);
            std::swap(candidate[j], candidate[j + 1]);
            push(std::move(candidate), CorrectionRule::Swap);
        }
    }

    // 6.2 删掉两位。
    for (std::size_t i = 0; i < input.size() && !stop(); ++i) {
        for (std::size_t j = i + 1; j < input.size() && !stop(); ++j) {
            if (!budget()) {
                return out;
            }
            std::string candidate = input;
            candidate.erase(j, 1);
            candidate.erase(i, 1);
            push(std::move(candidate), CorrectionRule::Delete);
        }
    }

    // 6.3 两处插入，只试元音。
    for (std::size_t pos = 0; pos <= input.size() && !stop(); ++pos) {
        for (std::size_t k = 0; k < 6 && !stop(); ++k) {
            for (std::size_t pos2 = 0; pos2 <= input.size() + 1 && !stop();
                 ++pos2) {
                for (std::size_t k2 = 0; k2 < 6 && !stop(); ++k2) {
                    if (!budget()) {
                        return out;
                    }
                    std::string candidate = input;
                    candidate.insert(
                        candidate.begin() + static_cast<long>(pos),
                        kInsertLetters[k]);
                    candidate.insert(
                        candidate.begin() + static_cast<long>(pos2),
                        kInsertLetters[k2]);
                    push(std::move(candidate), CorrectionRule::Insert);
                }
            }
        }
    }

    // 6.4 邻键替换两处。
    for (std::size_t pos = 0; pos < input.size() && !stop(); ++pos) {
        const auto first = neighbors.find(input[pos]);
        if (first == neighbors.end()) {
            continue;
        }
        for (const char replacement : first->second) {
            for (std::size_t pos2 = pos + 1;
                 pos2 < input.size() && !stop(); ++pos2) {
                const auto second = neighbors.find(input[pos2]);
                if (second == neighbors.end()) {
                    continue;
                }
                for (const char replacement2 : second->second) {
                    if (!budget()) {
                        return out;
                    }
                    std::string candidate = input;
                    candidate[pos] = replacement;
                    candidate[pos2] = replacement2;
                    push(std::move(candidate), CorrectionRule::Neighbor);
                }
            }
        }
    }

    return out;
}

std::string defaultSystemTyposPath() {
#ifdef HUIXIN_TYPO_DIR
    {
        const std::filesystem::path installed =
            std::filesystem::path(HUIXIN_TYPO_DIR) / "typos.tsv";
        std::error_code ec;
        if (std::filesystem::is_regular_file(installed, ec)) {
            return installed.string();
        }
    }
#endif
    {
        const std::filesystem::path local = "data/typos.tsv";
        std::error_code ec;
        if (std::filesystem::is_regular_file(local, ec)) {
            return local.string();
        }
    }
#ifdef HUIXIN_SOURCE_DIR
    {
        const std::filesystem::path source =
            std::filesystem::path(HUIXIN_SOURCE_DIR) / "data/typos.tsv";
        std::error_code ec;
        if (std::filesystem::is_regular_file(source, ec)) {
            return source.string();
        }
    }
#endif
    return {};
}

std::string defaultUserTyposPath() {
    const std::string base = dataHome();
    if (base.empty()) {
        return {};
    }
    return base + "/huixin/learning/typos.tsv";
}

} // namespace huixin
