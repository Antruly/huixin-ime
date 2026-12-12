#include "correction.h"

#include "platform.h"

#include <libime/pinyin/pinyindata.h>

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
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

/// 一个音节与按键片段之间允许的最大编辑距离。漏元音、多打字母、
/// 敲错一位（含邻键）各算一次编辑。
constexpr int kMaxSyllableCost = 2;

/// 整串容错切分允许的编辑总数。再多就是把整条句子重新编排，不再可信。
constexpr int kMaxSegmentCost = 4;

/// 每个位置留存的路径数。只按代价取最省的几条，够覆盖多解。
constexpr std::size_t kMaxSegmentStates = 64;

/// 音节分隔符，与 pinyin_core.h 的 kKeySeparator 同一字符。
/// 这里单独写一份：pinyin_core.h 反过来包含本头文件，不能反向引用。
constexpr char kSegmentSeparator = '\'';

/// 两个字符串的编辑距离，超过 kMaxSyllableCost 时返回 -1。
/// 长度差先挡一道，省掉大部分无用计算。
/// 替换只认邻键：真正的敲错几乎都在相邻键上，远处换字母是在改词，
/// 不能算手滑。非邻键替换按 3 计，超过上限即被拒。
int alignCost(std::string_view syllable, std::string_view text,
              const std::unordered_map<char, std::string> &neighbors) {
    const auto near = [&neighbors](char a, char b) {
        const auto iter = neighbors.find(a);
        if (iter == neighbors.end()) {
            return false;
        }
        return iter->second.find(b) != std::string::npos;
    };
    const std::size_t n = syllable.size();
    const std::size_t m = text.size();
    if (n > m + kMaxSyllableCost || m > n + kMaxSyllableCost) {
        return -1;
    }
    std::vector<int> prev(m + 1);
    std::vector<int> cur(m + 1);
    for (std::size_t j = 0; j <= m; ++j) {
        prev[j] = static_cast<int>(j);
    }
    for (std::size_t i = 1; i <= n; ++i) {
        cur[0] = static_cast<int>(i);
        for (std::size_t j = 1; j <= m; ++j) {
            const char a = syllable[i - 1];
            const char b = text[j - 1];
            const int substitute =
                prev[j - 1] +
                (a == b ? 0 : (near(a, b) || near(b, a) ? 1 : 3));
            const int drop = prev[j] + 1;
            const int add = cur[j - 1] + 1;
            cur[j] = std::min({substitute, drop, add});
        }
        std::swap(prev, cur);
    }
    const int cost = prev[m];
    return cost <= kMaxSyllableCost ? cost : -1;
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
    case CorrectionRule::Segment:
        return "segment";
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
                                                   bool repairValid) const {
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

    // 合法拼音不动，这是不回归的底线；冷启动补读法时放行。
    if (!repairValid && isValidPinyin(input)) {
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
    // 冷启动给合法串补读法时只认换位：增删与邻键在合法串上代价太散，
    // 会把不相关候选顶上来（zhongguo 的 红果、宏国）。
    if (repairValid && isValidPinyin(input)) {
        return out;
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

    return out;
}

std::vector<CorrectionVariant> Corrector::segments(std::string_view keys,
                                                   std::size_t limit) const {
    std::vector<CorrectionVariant> out;
    if (!isLetters(keys) || keys.size() < 3 || limit == 0) {
        return out;
    }
    // 能严格切开的串走原路径，这里只留切不开的。
    if (splitValid(keys)) {
        return out;
    }
    const std::string input(keys);
    const auto &neighbors =
        neighbors_.empty() ? builtinNeighbors() : neighbors_;
    // 音节按首字母分组：匹配时只扫同组，省掉整表比对。
    static const auto byFirst = [] {
        std::unordered_map<char, std::vector<std::string>> groups;
        for (const auto &syllable : syllables()) {
            groups[syllable.front()].push_back(syllable);
        }
        for (auto &entry : groups) {
            std::sort(entry.second.begin(), entry.second.end());
        }
        return groups;
    }();

    struct State {
        int cost = 0;
        std::size_t parts = 0;
        std::string path;
    };
    // 代价小的优先；同代价时音节少的优先，再按串排，保证结果稳定。
    const auto better = [](const State &a, const State &b) {
        if (a.cost != b.cost) {
            return a.cost < b.cost;
        }
        if (a.parts != b.parts) {
            return a.parts < b.parts;
        }
        return a.path < b.path;
    };
    std::vector<std::vector<State>> front(input.size() + 1);
    front[0].push_back(State{});
    for (std::size_t i = 0; i < input.size(); ++i) {
        auto &states = front[i];
        if (states.empty()) {
            continue;
        }
        std::sort(states.begin(), states.end(), better);
        states.erase(std::unique(states.begin(), states.end(),
                                 [](const State &a, const State &b) {
                                     return a.path == b.path;
                                 }),
                     states.end());
        if (states.size() > kMaxSegmentStates) {
            states.resize(kMaxSegmentStates);
        }
        const std::size_t remain = input.size() - i;
        const std::string_view rest = std::string_view(input).substr(i);
        // 音节可能整段对上，也可能首字母被多打一位挤开：两种都试。
        const char first[2] = {
            input[i],
            i + 1 < input.size() ? input[i + 1] : input[i],
        };
        for (std::size_t k = 0; k < 2; ++k) {
            if (k == 1 && first[1] == first[0]) {
                continue;
            }
            const auto group = byFirst.find(first[k]);
            if (group == byFirst.end()) {
                continue;
            }
            for (const auto &syllable : group->second) {
                // 片段长度在音节长度上下 kMaxSyllableCost 以内。
                const std::size_t low =
                    syllable.size() > kMaxSyllableCost
                        ? syllable.size() - kMaxSyllableCost
                        : 1;
                const std::size_t high = std::min(
                    remain, syllable.size() + kMaxSyllableCost);
                for (std::size_t len = low; len <= high; ++len) {
                    const int cost = alignCost(syllable, rest.substr(0, len),
                                           neighbors);
                    if (cost < 0) {
                        continue;
                    }
                    for (const auto &state : states) {
                        if (state.cost + cost > kMaxSegmentCost) {
                            continue;
                        }
                        State next;
                        next.cost = state.cost + cost;
                        next.parts = state.parts + 1;
                        next.path = state.path;
                        if (!next.path.empty()) {
                            next.path.push_back(kSegmentSeparator);
                        }
                        next.path.append(syllable);
                        front[i + len].push_back(std::move(next));
                    }
                }
            }
        }
    }

    auto &last = front[input.size()];
    std::sort(last.begin(), last.end(), better);
    last.erase(std::unique(last.begin(), last.end(),
                           [](const State &a, const State &b) {
                               return a.path == b.path;
                           }),
               last.end());
    for (const auto &state : last) {
        if (out.size() >= limit) {
            break;
        }
        out.push_back({state.path, CorrectionRule::Segment});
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
    const std::string base = platform::dataDir();
    if (base.empty()) {
        return {};
    }
    return base + "/learning/typos.tsv";
}

} // namespace huixin
