#include "session_rank.h"

#include "platform.h"

#include "pinyin_core.h"

#include <libime/pinyin/pinyindata.h>
#include <libime/pinyin/pinyinencoder.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <unordered_set>

namespace huixin {

namespace {

/// 打分权重，与 docs/PLAN.md §4.3 对齐。
constexpr double kSourceWeight = 0.20;
constexpr double kSessionWeight = 0.60;
constexpr double kPenaltyWeight = 0.50;

/// 会话证据衰减 τ = 180s；λ = 1/60。
constexpr double kTauSeconds = 180.0;
constexpr double kLambda = 1.0 / 60.0;

/// 一次满置信度强信号折算的证据量。λ·w = 2 时 B_sess ≈ 0.86，
/// 足以把 `sj` 里排第 8 的「事件」抬到候选 0。
constexpr double kEvidenceScale = 120.0;

/// 退格重打属中等信号。
constexpr double kRetypeConfidence = 0.5;
/// 同串同词重复输入只是确认，强度取重打的一半。
constexpr double kRepeatConfidence = 0.25;

/// 上屏后多久内删除算撤回。
constexpr auto kRetractWindow = std::chrono::seconds(5);
/// 删空后多久内重新上屏算重打。
constexpr auto kRetypeWindow = std::chrono::seconds(3);
/// 相邻上屏间隔超过它就算新的 run。
constexpr auto kRunGap = std::chrono::seconds(3);
/// 放弃的串保留多久还能配到后续上屏。
constexpr auto kAbandonWindow = std::chrono::seconds(20);
/// 待定选择 / 整串超过这么久没被退格打断就转正。
constexpr auto kLearningCleanWindow =
    std::chrono::seconds(kLearningCleanSeconds);
/// 连续操作期：任意两次操作间隔达到它就结束草稿。
constexpr auto kDraftIdle = kLearningCleanWindow;
/// 单段草稿在慢间隔下保留多久：允许 4 秒慢速分打接上下一段。
constexpr auto kDraftSingleHold = std::chrono::seconds(8);
/// 会话空闲上限。
constexpr auto kSessionIdle = std::chrono::minutes(5);
/// 连续删除超过这么多字就结束会话。
constexpr std::size_t kMaxDeleteRun = 8;
/// 拆字全拼相似度阈值。
constexpr double kSplitThreshold = 0.85;
/// 证据点保留 4τ，再老对 B_sess 已无影响。
constexpr double kEvidenceKeepSeconds = 4.0 * kTauSeconds;
/// 上下文尾巴最多保留的码点数。四词足够，留一点余量。
constexpr std::size_t kContextTailUnits = 32;

/// 音节表，口径与 correction.cpp 一致。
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

/// 音节序列的最长公共子序列 / 较长者长度。
double lcsRatio(const std::vector<std::string> &a,
                const std::vector<std::string> &b) {
    if (a.empty() || b.empty()) {
        return 0.0;
    }
    const std::size_t longer = std::max(a.size(), b.size());
    std::vector<std::size_t> prev(b.size() + 1, 0);
    std::vector<std::size_t> cur(b.size() + 1, 0);
    for (std::size_t i = 1; i <= a.size(); ++i) {
        for (std::size_t j = 1; j <= b.size(); ++j) {
            cur[j] = a[i - 1] == b[j - 1]
                         ? prev[j - 1] + 1
                         : std::max(prev[j], cur[j - 1]);
        }
        std::swap(prev, cur);
        std::fill(cur.begin(), cur.end(), 0);
    }
    return static_cast<double>(prev[b.size()]) /
           static_cast<double>(longer);
}

/// 取音节首字母串。`shi jian` → `sj`。
std::string initials(const std::vector<std::string> &syllables) {
    std::string out;
    for (const auto &syllable : syllables) {
        if (!syllable.empty()) {
            out.push_back(syllable.front());
        }
    }
    return out;
}

/// 取 UTF-8 首字。空串返回空。
std::string_view firstUnit(std::string_view text) {
    if (text.empty()) {
        return {};
    }
    const auto lead = static_cast<unsigned char>(text[0]);
    std::size_t length = 1;
    if ((lead & 0xE0) == 0xC0) {
        length = 2;
    } else if ((lead & 0xF0) == 0xE0) {
        length = 3;
    } else if ((lead & 0xF8) == 0xF0) {
        length = 4;
    }
    return text.substr(0, std::min(length, text.size()));
}

/// 前文 previous 是否以 row 的上下文结尾。context0 为空表示 unigram。
bool contextMatches(std::string_view previous, std::string_view context0,
                    std::string_view context1) {
    if (previous.empty() || !previous.ends_with(context1)) {
        return false;
    }
    if (context0.empty()) {
        return true;
    }
    const std::size_t both = context0.size() + context1.size();
    return previous.size() >= both &&
           previous.substr(previous.size() - both, context0.size()) ==
               context0;
}

/// 词级前文是否以 ctx 结尾。ctx 可以跨 context0 / context1 的边界。
bool nextContextMatches(std::string_view ctx, std::string_view context0,
                        std::string_view context1) {
    if (ctx.empty()) {
        return false;
    }
    if (context1.size() >= ctx.size()) {
        return context1.ends_with(ctx);
    }
    const std::size_t rest = ctx.size() - context1.size();
    if (context0.size() < rest) {
        return false;
    }
    return context0.substr(context0.size() - rest) == ctx.substr(0, rest) &&
           context1 == ctx.substr(rest);
}

/// 取末尾 count 个 UTF-8 码点。不足 count 时返回整段。
std::string lastUnits(std::string_view text, std::size_t count) {
    if (text.empty() || count == 0) {
        return {};
    }
    std::size_t start = text.size();
    for (std::size_t taken = 0; taken < count && start > 0; ++taken) {
        std::size_t pos = start - 1;
        while (pos > 0 &&
               (static_cast<unsigned char>(text[pos]) & 0xC0) == 0x80) {
            --pos;
        }
        start = pos;
    }
    return std::string(text.substr(start));
}

/// UTF-8 码点数。
std::size_t unitCount(std::string_view text) {
    std::size_t count = 0;
    for (const char c : text) {
        if ((static_cast<unsigned char>(c) & 0xC0) != 0x80) {
            ++count;
        }
    }
    return count;
}

/// 句读断链。上下文只取最后一个标点之后的词。
bool isBreakUnit(std::string_view unit) {
    return unit == "，" || unit == "。" || unit == "？" || unit == "！" ||
           unit == "、" || unit == "；" || unit == "：" || unit == "\n" ||
           unit == "\r";
}

/// 已上屏文本的尾巴：最后一个句读之后的全部内容。
std::string contextTail(std::string_view text) {
    if (text.empty()) {
        return {};
    }
    std::size_t cut = 0;
    std::size_t pos = 0;
    while (pos < text.size()) {
        std::size_t next = pos + 1;
        while (next < text.size() &&
               (static_cast<unsigned char>(text[next]) & 0xC0) == 0x80) {
            ++next;
        }
        const std::string_view unit = text.substr(pos, next - pos);
        if (isBreakUnit(unit)) {
            cut = next;
        }
        pos = next;
    }
    return std::string(text.substr(cut));
}

/// 词级键：一个列可能是空串，拼接时加分隔符免得歧义。
std::string contextKey(std::string_view context0, std::string_view context1) {
    std::string key(context0);
    key.push_back('\x1f');
    key.append(context1);
    return key;
}

/// 前文的词数，四词封顶。
std::size_t wordLevel(std::string_view context0, std::string_view context1) {
    return std::min<std::size_t>(
        4, unitCount(context0) + unitCount(context1));
}

} // namespace

bool BigramModel::load(const std::string &path) {
    rows_.clear();
    byContextLast_.clear();
    contextTotals_.clear();
    charCounts_.clear();
    words_.clear();
    byLastWord_.clear();
    byLastTwoWords_.clear();
    maxWordBytes_ = 0;
    if (path.empty()) {
        return false;
    }
    std::ifstream input(path);
    if (!input) {
        return false;
    }
    const auto addWord = [this](const std::string &word) {
        if (word.empty()) {
            return;
        }
        words_.insert(word);
        maxWordBytes_ = std::max(maxWordBytes_, word.size());
    };
    std::string line;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty() || line.front() == '#') {
            continue;
        }
        std::vector<std::string> fields;
        std::string::size_type start = 0;
        for (;;) {
            const auto tab = line.find('\t', start);
            if (tab == std::string::npos) {
                fields.push_back(line.substr(start));
                break;
            }
            fields.push_back(line.substr(start, tab - start));
            start = tab + 1;
        }
        Row row;
        const std::string *countText = nullptr;
        if (fields.size() == 3) {
            row.context1 = fields[0];
            row.next = fields[1];
            countText = &fields[2];
        } else if (fields.size() == 4) {
            row.context0 = fields[0];
            row.context1 = fields[1];
            row.next = fields[2];
            countText = &fields[3];
        } else {
            continue;
        }
        char *end = nullptr;
        const unsigned long long count =
            std::strtoull(countText->c_str(), &end, 10);
        if (end == nullptr || *end != '\0' || count == 0 || row.next.empty() ||
            row.context1.empty()) {
            continue;
        }
        row.count = count;
        const std::size_t index = rows_.size();
        const std::string first(firstUnit(row.next));
        const std::string last(lastUnits(row.context1, 1));
        byFirst_[first].push_back(index);
        contextTotals_[contextKey(row.context0, row.context1)] += count;
        charCounts_[last + '\x1f' + first] += count;
        addWord(row.context1);
        addWord(row.next);
        if (!row.context0.empty()) {
            addWord(row.context0);
            auto &stats = byLastTwoWords_[row.context0 + "\t" + row.context1];
            stats.nextCounts[row.next] += count;
            stats.maxCount = std::max(stats.maxCount,
                                      stats.nextCounts[row.next]);
        }
        auto &stats = byLastWord_[row.context1];
        stats.nextCounts[row.next] += count;
        stats.maxCount = std::max(stats.maxCount, stats.nextCounts[row.next]);
        rows_.push_back(std::move(row));
        byContextLast_[last].push_back(index);
    }
    return true;
}

std::vector<std::string>
BigramModel::tailWords(std::string_view previous) const {
    std::vector<std::string> out;
    if (previous.empty() || words_.empty()) {
        return out;
    }
    // 码点边界，倒着切不会切进 UTF-8 中间。
    std::vector<std::size_t> bounds;
    bounds.push_back(0);
    for (std::size_t i = 1; i < previous.size(); ++i) {
        if ((static_cast<unsigned char>(previous[i]) & 0xC0) != 0x80) {
            bounds.push_back(i);
        }
    }
    bounds.push_back(previous.size());
    std::size_t end = bounds.size() - 1;
    while (end > 0 && out.size() < 2) {
        std::size_t start = end;
        // 从最长的候选往前试：最大匹配。
        for (std::size_t i = end; i > 0; --i) {
            const std::size_t begin = bounds[i - 1];
            if (previous.size() - begin > maxWordBytes_) {
                break;
            }
            if (words_.contains(std::string(previous.substr(begin)))) {
                start = i - 1;
            }
        }
        if (start == end) {
            break;
        }
        out.emplace_back(previous.substr(bounds[start]));
        end = start;
    }
    return out;
}

std::vector<std::string>
BigramModel::contextKeys(std::string_view previous) const {
    std::vector<std::string> keys;
    if (previous.empty() || rows_.empty()) {
        return keys;
    }
    auto words = tailWords(previous);
    if (words.empty()) {
        // 切不出词就退到末 1–2 字，直接当上下文键查。
        words.push_back(lastUnits(previous, 1));
        words.push_back(lastUnits(previous, 2));
        words.erase(std::remove(words.begin(), words.end(), std::string()),
                    words.end());
    }
    keys = std::move(words);
    return keys;
}

std::vector<NextWord>
BigramModel::successorsOf(std::string_view key) const {
    std::vector<NextWord> out;
    if (key.empty()) {
        return out;
    }
    const auto iter = byLastWord_.find(std::string(key));
    if (iter == byLastWord_.end()) {
        return out;
    }
    out.reserve(iter->second.nextCounts.size());
    for (const auto &[word, count] : iter->second.nextCounts) {
        out.push_back(NextWord{word, count});
    }
    std::sort(out.begin(), out.end(), [](const NextWord &a, const NextWord &b) {
        if (a.count != b.count) {
            return a.count > b.count;
        }
        return a.word < b.word;
    });
    return out;
}

double BigramModel::score(std::string_view previous,
                          std::string_view candidate) const {
    if (previous.empty() || candidate.empty() || rows_.empty()) {
        return 0.0;
    }
    const std::string tail = contextTail(previous);
    if (tail.empty()) {
        return 0.0;
    }
    const std::string first(firstUnit(candidate));
    const auto iter = byFirst_.find(first);
    // 二阶链不一定从首字起跳，条目不命中时不能提前返回。
    double best = 0.0;
    bool enough = false;
    if (iter != byFirst_.end()) {
        for (const std::size_t index : iter->second) {
            const Row &row = rows_[index];
            // 只认整词相等。按前缀会把「大量」「打来」这类以「打」
            // 开头的候选全部抬到和「打」同分，等于没做预测。
            if (candidate != row.next) {
                continue;
            }
            if (!contextMatches(tail, row.context0, row.context1)) {
                continue;
            }
            enough = true;
            const std::size_t level = wordLevel(row.context0, row.context1);
            const auto totalIter =
                contextTotals_.find(contextKey(row.context0, row.context1));
            const double total =
                totalIter == contextTotals_.end()
                    ? 1.0
                    : static_cast<double>(totalIter->second);
            const double prob =
                std::min(1.0, static_cast<double>(row.count) / total);
            // 长者优先：长度独占 0.20 一档，四词封顶；同长度再比条件概率。
            const double value =
                0.15 + 0.20 * static_cast<double>(level) + 0.05 * prob;
            best = std::max(best, value);
        }
    }
    // 二阶：前文 → 中间词 → 候选，两跳次数取几何平均。
    // `然后 → 打` 与 `打 → 了` 接成 `然后 + 打了`，与一阶同一标尺。
    const auto keys = contextKeys(tail);
    for (const auto &key : keys) {
        for (const auto &middle : successorsOf(key)) {
            if (middle.word.empty() || !candidate.starts_with(middle.word)) {
                continue;
            }
            for (const auto &last : successorsOf(middle.word)) {
                if (last.word.empty()) {
                    continue;
                }
                const std::string_view rest =
                    candidate.substr(middle.word.size());
                if (rest.empty() || !rest.starts_with(last.word)) {
                    continue;
                }
                const double joined =
                    SessionRanker::kContextChainWeight *
                    std::sqrt(static_cast<double>(middle.count) *
                              static_cast<double>(last.count));
                // 折到一阶同一标尺：两跳最多算到 3 词档。
                const double value = std::min(1.0, 0.15 + 0.20 * 3.0 +
                                                      0.05 * joined);
                best = std::max(best, value);
                enough = true;
            }
        }
    }
    if (enough) {
        return best;
    }
    // 词级 ngram 缺失时按字级兜底：上文末字 + 候选首字。
    const auto chars =
        charCounts_.find(lastUnits(tail, 1) + '\x1f' + first);
    if (chars == charCounts_.end() || chars->second == 0) {
        return 0.0;
    }
    // 低于词级任何一档，避免字级压过词级。
    return std::min(0.30, static_cast<double>(chars->second) / 10.0);
}

std::vector<NextWord>
BigramModel::successors(std::string_view previous) const {
    std::vector<NextWord> out;
    if (previous.empty() || rows_.empty()) {
        return out;
    }
    const auto keys = contextKeys(previous);
    if (keys.empty()) {
        return out;
    }
    // 前两词的精确搭配优先；没有再退到末词。两处结果取并集，
    // 同一后词取较大次数，免得长前文压掉真实存在的短搭配。
    std::unordered_map<std::string, std::uint64_t> merged;
    if (keys.size() >= 2) {
        const auto iter = byLastTwoWords_.find(keys[1] + "\t" + keys[0]);
        if (iter != byLastTwoWords_.end()) {
            for (const auto &[word, count] : iter->second.nextCounts) {
                auto &slot = merged[word];
                slot = std::max(slot, count);
            }
        }
    }
    for (const auto &key : keys) {
        const auto iter = byLastWord_.find(key);
        if (iter == byLastWord_.end()) {
            continue;
        }
        for (const auto &[word, count] : iter->second.nextCounts) {
            auto &slot = merged[word];
            slot = std::max(slot, count);
        }
    }
    out.reserve(merged.size());
    for (const auto &[word, count] : merged) {
        out.push_back(NextWord{word, count});
    }
    std::sort(out.begin(), out.end(), [](const NextWord &a, const NextWord &b) {
        if (a.count != b.count) {
            return a.count > b.count;
        }
        return a.word < b.word;
    });
    return out;
}

std::vector<std::pair<std::string, std::uint64_t>>
BigramModel::next(std::string_view ctx, std::size_t limit) const {
    std::vector<std::pair<std::string, std::uint64_t>> result;
    if (ctx.empty() || limit == 0 || rows_.empty()) {
        return result;
    }
    struct Hit {
        std::uint64_t count = 0;
        /// 命中的最后一行，靠后的行新一些，同分用。
        std::size_t order = 0;
    };
    // 任何命中的前文末尾都与 ctx 的末字相同，先按末字缩范围。
    const auto bucket = byContextLast_.find(lastUnits(ctx, 1));
    if (bucket == byContextLast_.end()) {
        return result;
    }
    std::unordered_map<std::string, std::size_t> index;
    std::vector<Hit> hits;
    // 同一后词可能来自 3 列与 4 列两种前文，次数相加。
    for (const std::size_t i : bucket->second) {
        const Row &row = rows_[i];
        if (row.count < 2 ||
            !nextContextMatches(ctx, row.context0, row.context1)) {
            continue;
        }
        const auto iter = index.find(row.next);
        if (iter == index.end()) {
            index.emplace(row.next, hits.size());
            hits.push_back(Hit{row.count, i});
        } else {
            Hit &hit = hits[iter->second];
            hit.count += row.count;
            hit.order = i;
        }
    }
    result.reserve(hits.size());
    for (const auto &[word, slot] : index) {
        result.emplace_back(word, hits[slot].count);
    }
    // 次数从大到小；同分按表中靠后的行优先，即最近导入的在前。
    std::stable_sort(result.begin(), result.end(), [&](const auto &a,
                                                       const auto &b) {
        if (a.second != b.second) {
            return a.second > b.second;
        }
        return hits[index.at(a.first)].order > hits[index.at(b.first)].order;
    });
    if (result.size() > limit) {
        result.resize(limit);
    }
    return result;
}

namespace {

struct AssocCandidate {
    std::string text;
    std::uint64_t count = 0;
    /// 会话内最近使用序号；全局表为 0。
    std::uint64_t recency = 0;
};

/// 单个上下文取候选：全局表与会话历史合并，同词取最大次数。
std::vector<AssocCandidate>
collectAssoc(const BigramModel *model,
             const std::vector<SessionBigram> &history,
             std::string_view ctx) {
    std::vector<AssocCandidate> merged;
    std::unordered_map<std::string, std::size_t> index;
    const auto put = [&](const std::string &word, std::uint64_t count,
                         std::uint64_t recency) {
        if (word.empty() || count < 2) {
            return;
        }
        const auto iter = index.find(word);
        if (iter == index.end()) {
            index.emplace(word, merged.size());
            merged.push_back(AssocCandidate{word, count, recency});
            return;
        }
        AssocCandidate &slot = merged[iter->second];
        slot.count = std::max(slot.count, count);
        slot.recency = std::max(slot.recency, recency);
    };
    if (model) {
        for (const auto &[word, count] : model->next(ctx, kAssocLimit * 4)) {
            put(word, count, 0);
        }
    }
    std::unordered_map<std::string, std::pair<std::uint64_t, std::uint64_t>>
        session;
    for (const auto &pair : history) {
        if (pair.previous.empty() || !pair.previous.ends_with(ctx)) {
            continue;
        }
        auto &slot = session[pair.next];
        ++slot.first;
        slot.second = std::max(slot.second, pair.sequence);
    }
    for (const auto &[word, slot] : session) {
        put(word, slot.first, slot.second);
    }
    std::stable_sort(merged.begin(), merged.end(),
                     [](const AssocCandidate &a, const AssocCandidate &b) {
                         if (a.count != b.count) {
                             return a.count > b.count;
                         }
                         return a.recency > b.recency;
                     });
    return merged;
}

} // namespace

/// 标记收成一个字，序号列才放得下；未知标记原样保留。
std::string_view compactBadge(std::string_view badge) {
    if (badge == "联想") {
        return kAssocBadge;
    }
    // 模糊标记只在内部识别，标签列不占字，只留序号。
    if (badge == "模糊") {
        return {};
    }
    if (badge == "常错") {
        return "错";
    }
    if (badge == "短语") {
        return "短";
    }
    if (badge == "表情") {
        return "表";
    }
    if (badge == "符号") {
        return "符";
    }
    return badge;
}

std::string candidateLabel(std::size_t index, std::string_view badge) {
    // 数字键到 9；再靠后的位置不显示序号，免得给出按不出来的数字。
    std::string label;
    if (index < kCandidateKeyCount) {
        label = std::to_string(index + 1);
    }
    if (!badge.empty()) {
        label.append(compactBadge(badge));
    }
    return label;
}

std::vector<std::string>
suggestAssoc(const BigramModel *model,
             const std::vector<SessionBigram> &history,
             std::string_view context, std::size_t limit,
             const std::vector<std::string> &exclude) {
    std::vector<std::string> out;
    if (context.empty() || limit == 0) {
        return out;
    }
    std::vector<std::string> seen;
    const auto blocked = [&exclude, context](std::string_view word) {
        // 上下文本身与调用方给的排除项都不再推。
        if (word == context) {
            return true;
        }
        return std::find(exclude.begin(), exclude.end(), word) !=
               exclude.end();
    };
    const auto take = [&](std::string_view ctx) {
        for (auto &item : collectAssoc(model, history, ctx)) {
            if (out.size() >= limit) {
                return;
            }
            // 刚上屏的词、上一次上屏的词与上下文本身都不再推。
            if (blocked(item.text)) {
                continue;
            }
            if (std::find(seen.begin(), seen.end(), item.text) != seen.end()) {
                continue;
            }
            seen.push_back(item.text);
            out.push_back(std::move(item.text));
        }
    };
    // 最后一个字优先，命中不足再退到两个字。
    take(lastUnits(context, 1));
    if (out.size() < limit) {
        take(lastUnits(context, 2));
    }
    return out;
}

SourceKind classifySource(std::string_view keys, std::size_t textChars,
                          bool correction, bool sentence) {
    if (correction) {
        return SourceKind::Correction;
    }
    // 音节数少于字数，说明用了简拼（或串切不出音节）。
    const auto count = parseSyllables(keys).size();
    if (count > 0 && textChars > count) {
        return SourceKind::Abbreviation;
    }
    return sentence ? SourceKind::Sentence : SourceKind::Full;
}

std::size_t utf8CharCount(std::string_view text) {
    std::size_t count = 0;
    for (const char c : text) {
        if ((static_cast<unsigned char>(c) & 0xC0) != 0x80) {
            ++count;
        }
    }
    return count;
}

std::size_t learnedInsertPosition(std::size_t candidateCount) {
    // 空列表从 0 起；否则接在首条之后，不顶掉解码原序的第一条。
    return candidateCount == 0 ? 0 : kLearnedInsertPosition;
}

std::vector<std::string> parseSyllables(std::string_view keys) {
    std::vector<std::string> out;
    const std::size_t n = keys.size();
    std::vector<bool> reachable(n + 1, false);
    std::vector<std::pair<std::size_t, std::size_t>> from(n + 1);
    reachable[0] = true;
    for (std::size_t i = 0; i < n; ++i) {
        if (!reachable[i]) {
            continue;
        }
        const std::size_t maxLen = std::min<std::size_t>(6, n - i);
        for (std::size_t len = maxLen; len >= 1; --len) {
            if (syllables().contains(std::string(keys.substr(i, len)))) {
                // 只记第一次到达：i 升序、len 降序，先到的是长音节，
                // 保证 jian 切成 jian 而不是 ji+an。
                if (!reachable[i + len]) {
                    reachable[i + len] = true;
                    from[i + len] = {i, len};
                }
            }
        }
    }
    if (!reachable[n]) {
        return out;
    }
    std::size_t pos = n;
    while (pos > 0) {
        const auto [prev, len] = from[pos];
        out.push_back(std::string(keys.substr(prev, len)));
        pos = prev;
    }
    std::reverse(out.begin(), out.end());
    return out;
}

std::string abbreviationKey(std::string_view keys) {
    if (keys.empty()) {
        return {};
    }
    std::vector<std::string> syllables;
    if (keys.find(kKeySeparator) != std::string_view::npos) {
        // 用户自己断了音节：撇号位置就是音节边界，照着取首字母。
        std::size_t start = 0;
        while (start <= keys.size()) {
            const auto quote = keys.find(kKeySeparator, start);
            const auto end =
                quote == std::string_view::npos ? keys.size() : quote;
            if (end > start) {
                syllables.emplace_back(keys.substr(start, end - start));
            }
            if (quote == std::string_view::npos) {
                break;
            }
            start = quote + 1;
        }
    } else {
        syllables = parseSyllables(keys);
    }
    // 只有一个音节时首字母串就是键本身，没有兄弟键可传。
    if (syllables.size() < 2) {
        return {};
    }
    std::string out = initials(syllables);
    const std::string plain = stripKeySeparators(keys);
    if (out == plain || out.size() < 2 || out.size() > kMaxAbbrevKeyLength) {
        return {};
    }
    return out;
}

bool isAbbreviatedKeys(std::string_view keys) {
    if (keys.size() < 2 || keys.size() > kMaxAbbrevKeyLength) {
        return false;
    }
    for (const char c : keys) {
        if (c < 'a' || c > 'z') {
            return false;
        }
    }
    // 切得出音节的是全拼或单音节；简拼（yg、zg）整串切不开。
    return parseSyllables(keys).empty();
}

SessionRanker::SessionRanker(SessionClock clock) : clock_(std::move(clock)) {}

std::chrono::steady_clock::time_point SessionRanker::now() const {
    return clock_ ? clock_() : platform::monotonicNow();
}

double SessionRanker::decayed(const Points &points) const {
    const auto current = now();
    double sum = 0.0;
    for (const auto &[at, weight] : points) {
        const double age =
            std::chrono::duration<double>(current - at).count();
        if (age < 0.0) {
            continue;
        }
        sum += weight * std::exp(-age / kTauSeconds);
    }
    return sum;
}

void SessionRanker::prune(Evidence &evidence) const {
    const auto current = now();
    auto fresh = [&current](const Points &points) {
        Points kept;
        for (const auto &point : points) {
            const double age =
                std::chrono::duration<double>(current - point.first).count();
            if (age <= kEvidenceKeepSeconds) {
                kept.push_back(point);
            }
        }
        return kept;
    };
    evidence.positive = fresh(evidence.positive);
    evidence.negative = fresh(evidence.negative);
}

void SessionRanker::observe(const SessionSignal &signal) {
    if (!signal.target.empty() && signal.target == signal.rejected) {
        return;
    }
    const auto current = now();
    if (!signal.rejected.empty()) {
        auto &entry = evidence_[signal.rejected];
        entry.negative.emplace_back(current, kEvidenceScale);
        prune(entry);
    }
    if (!signal.target.empty()) {
        const double confidence =
            std::clamp(signal.confidence, 0.0, 1.0);
        const double weight = kEvidenceScale * confidence;
        if (weight > 0.0) {
            auto &entry = evidence_[signal.target];
            entry.positive.emplace_back(current, weight);
            prune(entry);
        }
    }
    if (signal.kind == SignalKind::Selection) {
        ++sourceCounts_[signal.source];
        ++sourceTotal_;
    }
}

void SessionRanker::setGlobalLookup(GlobalLookup lookup) {
    globalLookup_ = std::move(lookup);
}

void SessionRanker::setGlobalSuppress(GlobalSuppress lookup) {
    globalSuppress_ = std::move(lookup);
}

void SessionRanker::setContextLookup(ContextLookup lookup) {
    contextLookup_ = std::move(lookup);
}

void SessionRanker::setGlobalPromotion(GlobalPromotion promotion) {
    globalPromotion_ = std::move(promotion);
}

void SessionRanker::setAppLookup(AppLookup lookup) {
    appLookup_ = std::move(lookup);
}

void SessionRanker::setAppPromotion(AppPromotion promotion) {
    appPromotion_ = std::move(promotion);
}

void SessionRanker::setGlobalWeight(double weight) {
    globalWeight_ = std::clamp(weight, 0.0, 1.0);
}

void SessionRanker::setAppWeight(double weight) {
    appWeight_ = std::clamp(weight, 0.0, 1.0);
}

void SessionRanker::setContextWeight(double weight) {
    contextWeight_ = std::clamp(weight, 0.0, 5.0);
}

void SessionRanker::setGreedyDecayMode(GreedyDecayType mode) {
    if (greedyDecayMode_ == mode) {
        return;
    }
    greedyDecayMode_ = mode;
    if (mode == GreedyDecayType::off) {
        decay_.clear();
        lastContextValues_.clear();
    }
}

void SessionRanker::setGreedyDecayTime(int seconds) {
    greedyDecayTime_ =
        std::clamp(seconds, kGreedyDecayTimeMin, kGreedyDecayTimeMax);
    pruneGreedyDecay(now());
}

void SessionRanker::setGreedyDecayChars(int chars) {
    greedyDecayChars_ =
        std::clamp(chars, kGreedyDecayCharsMin, kGreedyDecayCharsMax);
    pruneGreedyDecay(now());
}

double SessionRanker::decayFactorOf(
    const GreedyDecayEntry &entry,
    std::chrono::steady_clock::time_point current) const {
    if (greedyDecayMode_ == GreedyDecayType::off) {
        return 0.0;
    }
    if (greedyDecayMode_ == GreedyDecayType::time) {
        if (greedyDecayTime_ <= 0) {
            return 0.0;
        }
        const double elapsed =
            std::chrono::duration<double>(current - entry.started).count();
        if (elapsed <= 0.0) {
            return 1.0;
        }
        const double limit = static_cast<double>(greedyDecayTime_);
        if (elapsed >= limit) {
            return 0.0;
        }
        return 1.0 - elapsed / limit;
    }
    if (greedyDecayChars_ <= 0) {
        return 0.0;
    }
    const std::size_t limit =
        static_cast<std::size_t>(greedyDecayChars_);
    if (entry.chars >= limit) {
        return 0.0;
    }
    return 1.0 - static_cast<double>(entry.chars) /
                    static_cast<double>(limit);
}

void SessionRanker::pruneGreedyDecay(
    std::chrono::steady_clock::time_point current) const {
    if (greedyDecayMode_ == GreedyDecayType::off) {
        decay_.clear();
        return;
    }
    for (auto iter = decay_.begin(); iter != decay_.end();) {
        if (decayFactorOf(*iter, current) <= 0.0) {
            iter = decay_.erase(iter);
        } else {
            ++iter;
        }
    }
}

void SessionRanker::mergeGreedyDecay(
    const std::string &word, double weight, bool pinned,
    const std::string &pattern,
    std::chrono::steady_clock::time_point current) {
    if (greedyDecayMode_ == GreedyDecayType::off || word.empty()) {
        return;
    }
    const double clamped = std::clamp(weight, 0.0, 1.0);
    if (clamped <= 0.0 && !pinned) {
        return;
    }
    pruneGreedyDecay(current);
    for (auto &entry : decay_) {
        if (entry.word != word) {
            continue;
        }
        // 只允许原权重取较大者，不重置衰减进度，因子不会回升。
        entry.weight = std::max(entry.weight, clamped);
        entry.lastUsed = current;
        if (pinned) {
            entry.pinned = true;
            if (!pattern.empty()) {
                entry.patterns.insert(pattern);
            }
        }
        return;
    }
    GreedyDecayEntry entry;
    entry.word = word;
    entry.weight = clamped;
    entry.pinned = pinned;
    if (pinned && !pattern.empty()) {
        entry.patterns.insert(pattern);
    }
    entry.started = current;
    entry.lastUsed = current;
    decay_.push_back(std::move(entry));
}

void SessionRanker::migrateGreedyDecay(
    std::chrono::steady_clock::time_point current) {
    pruneGreedyDecay(current);
    if (greedyDecayMode_ == GreedyDecayType::off) {
        return;
    }
    // 未过期的会话置顶迁入；置顶强度按 1.0 计。
    if (retopSeconds_ > 0) {
        for (const auto &[pattern, slot] : retop_) {
            if (pattern.empty() || slot.first.empty()) {
                continue;
            }
            const double age =
                std::chrono::duration<double>(current - slot.second).count();
            if (age < 0.0 || age > static_cast<double>(retopSeconds_)) {
                continue;
            }
            mergeGreedyDecay(slot.first, 1.0, true, pattern, current);
        }
    }
    // 被重打门放行的正向会话证据，按当前会话分记原权重。
    for (const auto &[word, entry] : evidence_) {
        if (!wasRetyped(word)) {
            continue;
        }
        const double positive = decayed(entry.positive);
        if (positive <= 0.0) {
            continue;
        }
        const double score = 1.0 - std::exp(-kLambda * positive);
        if (score > 0.0) {
            mergeGreedyDecay(word, score, false, {}, current);
        }
    }
    // 最后一次上下文 bigram 给出的逐词加成也按词留存。
    for (const auto &[word, score] : lastContextValues_) {
        if (score > 0.0) {
            mergeGreedyDecay(word, score, false, {}, current);
        }
    }
    lastContextValues_.clear();
}

void SessionRanker::noteGreedyChars(std::size_t count) {
    if (greedyDecayMode_ != GreedyDecayType::chars || count == 0 ||
        decay_.empty()) {
        return;
    }
    for (auto &entry : decay_) {
        entry.chars += count;
    }
    pruneGreedyDecay(now());
}

std::vector<GreedyDecayInfo> SessionRanker::greedyDecayEntries() const {
    const auto current = now();
    pruneGreedyDecay(current);
    std::vector<GreedyDecayInfo> out;
    out.reserve(decay_.size());
    for (const auto &entry : decay_) {
        const double factor = decayFactorOf(entry, current);
        if (factor <= 0.0) {
            continue;
        }
        GreedyDecayInfo info;
        info.word = entry.word;
        if (!entry.patterns.empty()) {
            info.pattern = *std::min_element(entry.patterns.begin(),
                                             entry.patterns.end());
        }
        info.weight = entry.weight;
        info.factor = factor;
        info.effective = std::clamp(entry.weight * factor, 0.0, 1.0);
        info.pinned = entry.pinned;
        info.chars = entry.chars;
        info.elapsedSeconds =
            std::max(0.0, std::chrono::duration<double>(current -
                                                        entry.started)
                              .count());
        out.push_back(std::move(info));
    }
    std::sort(out.begin(), out.end(),
              [](const GreedyDecayInfo &a, const GreedyDecayInfo &b) {
                  if (a.weight != b.weight) {
                      return a.weight > b.weight;
                  }
                  if (a.word != b.word) {
                      return a.word < b.word;
                  }
                  return a.factor > b.factor;
              });
    return out;
}

double SessionRanker::greedyDecayFactor(std::string_view word) const {
    const auto current = now();
    pruneGreedyDecay(current);
    for (const auto &entry : decay_) {
        if (entry.word == word) {
            return decayFactorOf(entry, current);
        }
    }
    return 0.0;
}

std::size_t SessionRanker::greedyDecayCount() const {
    pruneGreedyDecay(now());
    return decay_.size();
}

bool SessionRanker::removeGreedyDecay(const std::string &word) {
    if (word.empty()) {
        return false;
    }
    pruneGreedyDecay(now());
    for (auto iter = decay_.begin(); iter != decay_.end(); ++iter) {
        if (iter->word == word) {
            decay_.erase(iter);
            return true;
        }
    }
    return false;
}

bool SessionRanker::resetGreedyDecayFactor(const std::string &word) {
    if (word.empty() || greedyDecayMode_ == GreedyDecayType::off) {
        return false;
    }
    const auto current = now();
    pruneGreedyDecay(current);
    for (auto &entry : decay_) {
        if (entry.word != word) {
            continue;
        }
        if (greedyDecayMode_ == GreedyDecayType::time) {
            entry.started = current;
        } else if (greedyDecayMode_ == GreedyDecayType::chars) {
            entry.chars = 0;
        } else {
            return false;
        }
        return true;
    }
    return false;
}

void SessionRanker::pruneDeleted(
    std::chrono::steady_clock::time_point current) const {
    if (deletedMemoryTtlSeconds_ <= 0) {
        deleted_.clear();
        return;
    }
    const double ttl = static_cast<double>(deletedMemoryTtlSeconds_);
    for (auto iter = deleted_.begin(); iter != deleted_.end();) {
        const double age =
            std::chrono::duration<double>(current - iter->at).count();
        if (age < 0.0 || age > ttl) {
            iter = deleted_.erase(iter);
        } else {
            ++iter;
        }
    }
}

void SessionRanker::noteDeleted(const std::string &keys,
                                const std::string &text,
                                const std::string &abbrev, bool armed) {
    if (keys.empty() || text.empty() || deletedMemoryTtlSeconds_ <= 0) {
        return;
    }
    const auto current = now();
    pruneDeleted(current);
    DeletedMemory entry;
    entry.keys = stripKeySeparators(keys);
    entry.abbrev = stripKeySeparators(abbrev);
    if (entry.abbrev.empty()) {
        entry.abbrev = abbreviationKey(entry.keys);
        if (entry.abbrev.empty() && isAbbreviatedKeys(entry.keys)) {
            entry.abbrev = entry.keys;
        }
    }
    if (entry.keys.empty()) {
        return;
    }
    entry.text = text;
    entry.at = current;
    entry.armed = armed;
    // 同一 (keys, text) 刷新到最新，不占第二条名额。
    for (auto iter = deleted_.begin(); iter != deleted_.end();) {
        if (iter->keys == entry.keys && iter->text == entry.text) {
            iter = deleted_.erase(iter);
        } else {
            ++iter;
        }
    }
    while (deleted_.size() >= kDeletedMemoryMax) {
        auto oldest = deleted_.begin();
        for (auto iter = deleted_.begin(); iter != deleted_.end(); ++iter) {
            if (iter->at < oldest->at) {
                oldest = iter;
            }
        }
        deleted_.erase(oldest);
    }
    deleted_.push_back(std::move(entry));
}

void SessionRanker::armDeletedMemory() {
    for (auto &entry : deleted_) {
        entry.armed = true;
    }
}

void SessionRanker::clearDeletedMemory() { deleted_.clear(); }

void SessionRanker::setDeletedMemoryTtlSeconds(int seconds) {
    deletedMemoryTtlSeconds_ = std::clamp(seconds, 0, 600);
    pruneDeleted(now());
}

std::size_t SessionRanker::deletedMemoryCount() const {
    pruneDeleted(now());
    return deleted_.size();
}

void SessionRanker::cancelRecentLearning(
    std::chrono::steady_clock::time_point current) {
    // 干净窗口内刚记下的删除短时记忆作废。
    for (auto iter = deleted_.begin(); iter != deleted_.end();) {
        const auto age = current - iter->at;
        if (age >= std::chrono::steady_clock::duration::zero() &&
            age <= kLearningCleanWindow) {
            iter = deleted_.erase(iter);
        } else {
            ++iter;
        }
    }
    // 会话证据里落在这个窗口里的点一并撤掉；撤空的条目整个删掉。
    for (auto iter = evidence_.begin(); iter != evidence_.end();) {
        auto removeRecent = [&](Points &points) {
            points.erase(
                std::remove_if(points.begin(), points.end(),
                               [&](const std::pair<
                                       std::chrono::steady_clock::time_point,
                                       double> &point) {
                                   const auto age = current - point.first;
                                   return age >= std::chrono::steady_clock::
                                                      duration::zero() &&
                                          age <= kLearningCleanWindow;
                               }),
                points.end());
        };
        removeRecent(iter->second.positive);
        removeRecent(iter->second.negative);
        if (iter->second.positive.empty() &&
            iter->second.negative.empty()) {
            iter = evidence_.erase(iter);
        } else {
            ++iter;
        }
    }
    // 刚设下的重打置顶到点作废。
    for (auto iter = retop_.begin(); iter != retop_.end();) {
        const auto age = current - iter->second.second;
        if (age >= std::chrono::steady_clock::duration::zero() &&
            age <= kLearningCleanWindow) {
            iter = retop_.erase(iter);
        } else {
            ++iter;
        }
    }
}

void SessionRanker::setRetopSeconds(int seconds) {
    retopSeconds_ = std::clamp(seconds, kRetopSecondsMin, kRetopSecondsMax);
}

void SessionRanker::setRetop(const std::string &pattern,
                             const std::string &text) {
    if (pattern.empty() || text.empty() || retopSeconds_ <= 0) {
        return;
    }
    const auto current = now();
    // 置顶按串记：只顶这个串，且只顶这一次改出来的目标。
    retop_[pattern] = {text, current};
    // 顺手清掉过期的：表只活一段会话，量很小。
    for (auto iter = retop_.begin(); iter != retop_.end();) {
        const double age =
            std::chrono::duration<double>(current - iter->second.second)
                .count();
        if (age < 0.0 || age > static_cast<double>(retopSeconds_)) {
            iter = retop_.erase(iter);
        } else {
            ++iter;
        }
    }
}

void SessionRanker::noteRetype(const std::string &pattern,
                               const std::string &text) {
    setRetop(pattern, text);
}

void SessionRanker::noteRepeatSelection(const std::string &pattern,
                                        const std::string &text) {
    // 同串同目标第 2 次干净选择才进来。只写置顶表，
    // 不动 retyped_ 与证据：口径与重打分开。
    setRetop(pattern, text);
}

std::string SessionRanker::retopTarget(const std::string &pattern) const {
    if (pattern.empty() || retopSeconds_ <= 0) {
        return {};
    }
    const auto current = now();
    const auto iter = retop_.find(pattern);
    if (iter != retop_.end()) {
        const double age =
            std::chrono::duration<double>(current - iter->second.second)
                .count();
        if (age >= 0.0 && age <= static_cast<double>(retopSeconds_)) {
            return iter->second.first;
        }
    }
    if (greedyDecayMode_ == GreedyDecayType::off) {
        return {};
    }
    pruneGreedyDecay(current);
    for (const auto &entry : decay_) {
        if (!entry.pinned || !entry.patterns.contains(pattern)) {
            continue;
        }
        const double factor = decayFactorOf(entry, current);
        if (factor + 1e-9 >= kGreedyDecayPinFloor) {
            return entry.word;
        }
    }
    return {};
}

bool SessionRanker::unlearn(const std::string &pattern,
                            const std::string &text) {
    if (text.empty()) {
        return false;
    }
    bool changed = false;
    // 会话证据与重打门一起清：撤完再打同一个串，它回到没学过的位置。
    if (evidence_.erase(text) > 0) {
        changed = true;
    }
    // 衰减中的同词条目一并撤掉，避免撤销后仍被残留加成顶回来。
    for (auto iter = decay_.begin(); iter != decay_.end();) {
        if (iter->word == text) {
            iter = decay_.erase(iter);
            changed = true;
        } else {
            ++iter;
        }
    }
    lastContextValues_.erase(text);
    if (retyped_.erase(text) > 0) {
        changed = true;
    }
    if (const auto iter = retypedPatterns_.find(text);
        iter != retypedPatterns_.end()) {
        iter->second.erase(pattern);
        if (iter->second.empty()) {
            retypedPatterns_.erase(iter);
        }
    }
    if (!pattern.empty()) {
        if (const auto iter = retop_.find(pattern);
            iter != retop_.end() && iter->second.first == text) {
            retop_.erase(iter);
            changed = true;
        }
        // 撤销标记按 (串, 目标) 记，展示层据此把 ● 换成 ´。
        unlearned_[pattern].insert(text);
    }
    // 撤销本身不算一次选择，后续「同串重复确认」也不该再拿它当参照。
    if (const auto iter = lastChoice_.find(pattern);
        iter != lastChoice_.end() && iter->second == text) {
        lastChoice_.erase(iter);
    }
    return changed;
}

void SessionRanker::noteBacktrack(const std::string &oldPattern,
                                  const std::string &oldJianpin,
                                  const std::string &oldText,
                                  const std::string &newPattern,
                                  const std::string &newJianpin,
                                  const std::string &newText) {
    if (newPattern.empty() || newText.empty()) {
        return;
    }
    // 旧词：撤会话证据、重打门与置顶，撤销标记留给展示层。
    if (!oldText.empty()) {
        unlearn(oldPattern, oldText);
        if (!oldJianpin.empty() && oldJianpin != oldPattern) {
            unlearn(oldJianpin, oldText);
        }
    }
    // 改新词侧之前先快照，1 秒内退格新词时恢复原值。
    BacktrackUndo undo;
    undo.valid = true;
    undo.target = newText;
    undo.pattern = newPattern;
    undo.jianpin = newJianpin;
    if (const auto iter = evidence_.find(newText); iter != evidence_.end()) {
        undo.hadEvidence = true;
        undo.evidence = iter->second;
    }
    undo.hadRetyped = retyped_.contains(newText);
    if (const auto iter = retypedPatterns_.find(newText);
        iter != retypedPatterns_.end()) {
        undo.hadRetypedPatterns = true;
        undo.retypedPatterns = iter->second;
    }
    auto saveRetop = [&](const std::string &pattern, bool &had,
                         std::pair<std::string,
                                   std::chrono::steady_clock::time_point> &slot) {
        const auto iter = retop_.find(pattern);
        if (iter != retop_.end()) {
            had = true;
            slot = iter->second;
        }
    };
    saveRetop(newPattern, undo.hadRetopPattern, undo.retopPattern);
    if (!newJianpin.empty() && newJianpin != newPattern) {
        saveRetop(newJianpin, undo.hadRetopJianpin, undo.retopJianpin);
    }
    auto saveUnlearned = [&](const std::string &pattern, bool &had,
                             std::unordered_set<std::string> &set) {
        const auto iter = unlearned_.find(pattern);
        if (iter != unlearned_.end()) {
            had = true;
            set = iter->second;
        }
    };
    saveUnlearned(newPattern, undo.hadUnlearnedPattern,
                  undo.unlearnedPattern);
    if (!newJianpin.empty() && newJianpin != newPattern) {
        saveUnlearned(newJianpin, undo.hadUnlearnedJianpin,
                      undo.unlearnedJianpin);
    }
    backtrackUndo_ = std::move(undo);

    clearUnlearned(newPattern, newText);
    if (!newJianpin.empty() && newJianpin != newPattern) {
        clearUnlearned(newJianpin, newText);
    }
    // 新词是退格纠正后的强信号：上下文证据按满置信度记，两个键都置顶。
    // 用 Retype 类信号只记证据，不改来源占比，撤掉时上下文能回到原值。
    SessionSignal signal;
    signal.kind = SignalKind::Retype;
    signal.pattern = newPattern;
    signal.target = newText;
    signal.confidence = 1.0;
    signal.source = SourceKind::Full;
    observe(signal);
    markRetyped(newPattern, newText);
    noteRetype(newPattern, newText);
    if (!newJianpin.empty() && newJianpin != newPattern) {
        markRetyped(newJianpin, newText);
        noteRetype(newJianpin, newText);
    }
}

bool SessionRanker::cancelBacktrack() {
    if (!backtrackUndo_.valid) {
        return false;
    }
    BacktrackUndo undo = std::move(backtrackUndo_);
    backtrackUndo_ = BacktrackUndo{};
    if (undo.hadEvidence) {
        evidence_[undo.target] = std::move(undo.evidence);
    } else {
        evidence_.erase(undo.target);
    }
    if (undo.hadRetyped) {
        retyped_.insert(undo.target);
    } else {
        retyped_.erase(undo.target);
    }
    if (undo.hadRetypedPatterns) {
        retypedPatterns_[undo.target] = std::move(undo.retypedPatterns);
    } else {
        retypedPatterns_.erase(undo.target);
    }
    auto restoreRetop = [&](const std::string &pattern, bool had,
                            std::pair<std::string,
                                      std::chrono::steady_clock::time_point>
                                &slot) {
        if (pattern.empty()) {
            return;
        }
        if (had) {
            retop_[pattern] = slot;
        } else {
            retop_.erase(pattern);
        }
    };
    restoreRetop(undo.pattern, undo.hadRetopPattern, undo.retopPattern);
    if (!undo.jianpin.empty() && undo.jianpin != undo.pattern) {
        restoreRetop(undo.jianpin, undo.hadRetopJianpin, undo.retopJianpin);
    }
    auto restoreUnlearned = [&](const std::string &pattern, bool had,
                                std::unordered_set<std::string> &set) {
        if (pattern.empty()) {
            return;
        }
        if (had) {
            unlearned_[pattern] = std::move(set);
        } else {
            unlearned_.erase(pattern);
        }
    };
    restoreUnlearned(undo.pattern, undo.hadUnlearnedPattern,
                     undo.unlearnedPattern);
    if (!undo.jianpin.empty() && undo.jianpin != undo.pattern) {
        restoreUnlearned(undo.jianpin, undo.hadUnlearnedJianpin,
                         undo.unlearnedJianpin);
    }
    // 刚退格新词时 B321 短时记忆也记了一条，一票否决一并清掉。
    for (auto iter = deleted_.begin(); iter != deleted_.end();) {
        if (iter->text == undo.target) {
            iter = deleted_.erase(iter);
        } else {
            ++iter;
        }
    }
    return true;
}

bool SessionRanker::suppressed(const std::string &pattern,
                               const std::string &text) const {
    if (pattern.empty() || text.empty()) {
        return false;
    }
    const auto iter = unlearned_.find(pattern);
    return iter != unlearned_.end() && iter->second.contains(text);
}

void SessionRanker::clearUnlearned(const std::string &pattern,
                                   const std::string &text) {
    if (pattern.empty() || text.empty()) {
        return;
    }
    const auto iter = unlearned_.find(pattern);
    if (iter == unlearned_.end()) {
        return;
    }
    iter->second.erase(text);
    if (iter->second.empty()) {
        unlearned_.erase(iter);
    }
}

std::size_t SessionRanker::retopCount() const {
    if (retopSeconds_ <= 0) {
        return 0;
    }
    const auto current = now();
    std::size_t count = 0;
    std::unordered_set<std::string> activePatterns;
    for (const auto &[pattern, slot] : retop_) {
        const double age =
            std::chrono::duration<double>(current - slot.second).count();
        if (age >= 0.0 && age <= static_cast<double>(retopSeconds_)) {
            ++count;
            activePatterns.insert(pattern);
        }
    }
    if (greedyDecayMode_ != GreedyDecayType::off) {
        pruneGreedyDecay(current);
        for (const auto &entry : decay_) {
            if (!entry.pinned ||
                decayFactorOf(entry, current) + 1e-9 <
                    kGreedyDecayPinFloor) {
                continue;
            }
            for (const auto &pattern : entry.patterns) {
                if (!activePatterns.contains(pattern)) {
                    ++count;
                }
            }
        }
    }
    return count;
}

std::vector<RankedIndex> SessionRanker::rank(
    const std::vector<RankItem> &items, std::string_view pattern,
    std::string_view previous,
    const std::vector<bool> &eligible) const {
    std::vector<RankedIndex> out;
    out.reserve(items.size());
    if (items.empty()) {
        return out;
    }
    // 重打置顶：只认完全相同的输入串，且目标必须在候选里。
    const std::string patternText(pattern);
    const std::string retop = retopTarget(patternText);

    // 删除 / 退格短时记忆：只认完全相同的 keys 或简拼，命中即消费一条。
    // 多条匹配按时间最近者优先；目标不在本次候选里就不消费。
    const auto currentDeleted = now();
    pruneDeleted(currentDeleted);
    std::size_t deletedIndex = items.size();
    const std::string lookup = stripKeySeparators(pattern);
    if (!lookup.empty() && !deleted_.empty()) {
        std::size_t best = deleted_.size();
        for (std::size_t e = 0; e < deleted_.size(); ++e) {
            const auto &entry = deleted_[e];
            if (!entry.armed) {
                continue;
            }
            const bool keyMatch = entry.keys == lookup;
            const bool abbrevMatch =
                !entry.abbrev.empty() && entry.abbrev == lookup;
            if (!keyMatch && !abbrevMatch) {
                continue;
            }
            std::size_t index = items.size();
            for (std::size_t i = 0; i < items.size(); ++i) {
                if (items[i].text == entry.text) {
                    index = i;
                    break;
                }
            }
            if (index == items.size()) {
                continue;
            }
            if (best == deleted_.size() || entry.at > deleted_[best].at ||
                (entry.at == deleted_[best].at && e > best)) {
                best = e;
                deletedIndex = index;
            }
        }
        if (best < deleted_.size()) {
            deleted_.erase(deleted_.begin() + static_cast<std::ptrdiff_t>(best));
        }
    }
    // 会话证据或全局权重，二者都没有时不动顺序。
    // 三层打分：上下文 > 应用 > 全局；应用与全局只调排序，不设 retop。
    std::vector<double> apps(items.size(), 0.0);
    bool anyApp = false;
    if (appLookup_) {
        for (std::size_t i = 0; i < items.size(); ++i) {
            const double value =
                std::clamp(appLookup_(pattern, items[i].text), 0.0, 1.0);
            apps[i] = value;
            if (value > 0.0) {
                anyApp = true;
            }
        }
    }
    // 全局值先算一遍：排序前要据此决定是否短路，主循环复用同一份。
    std::vector<double> globals(items.size(), 0.0);
    bool anyGlobal = false;
    if (globalLookup_) {
        for (std::size_t i = 0; i < items.size(); ++i) {
            const double value =
                std::clamp(globalLookup_(pattern, items[i].text), 0.0, 1.0);
            globals[i] = value;
            if (value > 0.0) {
                anyGlobal = true;
            }
        }
    }
    // 删除短时记忆命中：全局层只加一小档（默认步长 4 倍），不落盘。
    if (deletedIndex < items.size()) {
        globals[deletedIndex] =
            std::min(1.0, globals[deletedIndex] + kDeletedGlobalBoost);
    }
    // 全局抑制：候选上按过 Delete 的词。按现有半衰期衰减，
    // 与全局加成一起决定要不要重排。
    std::vector<double> suppresses(items.size(), 0.0);
    bool anySuppress = false;
    if (globalSuppress_) {
        for (std::size_t i = 0; i < items.size(); ++i) {
            const double value = std::clamp(
                globalSuppress_(pattern, items[i].text), 0.0, 1.0);
            suppresses[i] = value;
            if (value > 0.0) {
                anySuppress = true;
            }
        }
    }
    // 本会话撤销过的目标：与全局抑制取较大者，立即生效。
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (suppressed(patternText, std::string(items[i].text))) {
            suppresses[i] = 1.0;
            anySuppress = true;
        }
    }
    bool anyEvidence = false;
    for (const auto &item : items) {
        const auto iter = evidence_.find(std::string(item.text));
        if (iter == evidence_.end()) {
            continue;
        }
        // 正向证据要过重打门，惩罚不看门。
        const bool positive =
            wasRetyped(std::string(pattern), std::string(item.text)) &&
            decayed(iter->second.positive) > 0.0;
        if (positive || decayed(iter->second.negative) > 0.0) {
            anyEvidence = true;
            break;
        }
    }
    // 上下文逐条算；顺带决定是否要重排。
    // 资格位为假的候选不加分；资格位对不上就整体按合格处理。
    const bool hasEligible = eligible.size() == items.size();
    std::vector<double> contexts(items.size(), 0.0);
    bool anyContext = false;
    if (greedyDecayMode_ != GreedyDecayType::off) {
        lastContextValues_.clear();
    }
    if (contextLookup_ && !previous.empty()) {
        for (std::size_t i = 0; i < items.size(); ++i) {
            if (hasEligible && !eligible[i]) {
                continue;
            }
            const double value = std::clamp(
                contextLookup_(previous, items[i].text), 0.0, 1.0);
            contexts[i] = value;
            if (value > 0.0) {
                anyContext = true;
                if (greedyDecayMode_ != GreedyDecayType::off) {
                    const std::string word(items[i].text);
                    auto &slot = lastContextValues_[word];
                    slot = std::max(slot, value);
                }
            }
        }
    }
    // 长效衰减条目：原权重 × factor 注入上下文（贪心）项。
    // off 模式 decay_ 恒空，这段完全不参与，排序与旧行为逐字节一致。
    std::vector<double> decays(items.size(), 0.0);
    if (greedyDecayMode_ != GreedyDecayType::off && !decay_.empty()) {
        pruneGreedyDecay(currentDeleted);
        for (std::size_t i = 0; i < items.size(); ++i) {
            const auto found = std::find_if(
                decay_.begin(), decay_.end(),
                [&](const GreedyDecayEntry &entry) {
                    return entry.word == items[i].text;
                });
            if (found == decay_.end()) {
                continue;
            }
            const double factor = decayFactorOf(*found, currentDeleted);
            if (factor <= 0.0) {
                continue;
            }
            const double effective =
                std::clamp(found->weight * factor, 0.0, 1.0);
            if (effective <= 0.0) {
                continue;
            }
            decays[i] = effective;
            if (effective > contexts[i]) {
                contexts[i] = effective;
            }
            anyContext = true;
        }
    }
    const bool anySignal = anyEvidence || anyApp || anyGlobal ||
                           anyContext || anySuppress;

    // 置顶目标在候选里才生效；不在就退回加权排序，绝不造候选。
    std::size_t retopIndex = items.size();
    if (!retop.empty()) {
        for (std::size_t i = 0; i < items.size(); ++i) {
            if (items[i].text == retop) {
                retopIndex = i;
                break;
            }
        }
    }

    // 基础名次跨度封顶 19：20 条以内与旧版逐字节一致；单音节长列表
    // 前 20 名保留原间距，20 名之后 base=0，不再把抑制放大成十几名。
    const std::size_t spanCount =
        items.size() > 1 ? std::min<std::size_t>(items.size() - 1, kMaxRankSpan)
                         : 1;
    const double span = static_cast<double>(spanCount);
    // 补词落位对应的基础分：学习表认识的目标若被解码器排到了这个位置
    // 之后，基础分按落位计，不按实际序号计。同一条目标由 libime 给出
    // 还是由补词插入，名次起点一致，不因解码器排序得更深而吃亏。
    // 只垫到落位为止，不顶第 1 条；撤销与刚撤回的候选不垫。
    const std::size_t learnedPos =
        std::min(learnedInsertPosition(items.size()), items.size() - 1);
    const double learnedBase =
        (span - static_cast<double>(std::min(learnedPos, spanCount))) / span;
    for (std::size_t i = 0; i < items.size(); ++i) {
        RankedIndex ranked;
        ranked.baseIndex = i;
        ranked.base =
            i < spanCount ? (span - static_cast<double>(i)) / span : 0.0;
        if (sourceTotal_ > 0) {
            const auto iter = sourceCounts_.find(items[i].source);
            if (iter != sourceCounts_.end()) {
                ranked.source = static_cast<double>(iter->second) /
                                static_cast<double>(sourceTotal_);
            }
        }
        const auto iter = evidence_.find(std::string(items[i].text));
        if (iter != evidence_.end()) {
            const double negative = decayed(iter->second.negative);
            // 会话加成只给被重打过的目标；其余目标的证据只是噪声。
            if (wasRetyped(std::string(pattern), std::string(items[i].text))) {
                const double positive = decayed(iter->second.positive);
                ranked.session = 1.0 - std::exp(-kLambda * positive);
            }
            ranked.penalty = 1.0 - std::exp(-kLambda * negative);
        }
        ranked.app = apps[i];
        ranked.global = globals[i];
        ranked.context = contexts[i];
        ranked.decay = decays[i];
        ranked.suppress = suppresses[i];
        // 学习表有这条目标、本轮没撤销也没刚撤回：基础分往补词落位靠，
        // 靠多少按学习权重线性折算，权重弱的只垫一点。
        // 判据是学习表，不是键串或词形，任何串走同一条。
        if ((ranked.app > 0.0 || ranked.global > 0.0) &&
            ranked.suppress <= 0.0 && ranked.penalty <= 0.0 &&
            ranked.base < learnedBase) {
            ranked.base += (learnedBase - ranked.base) *
                           std::min(1.0, std::max(ranked.app,
                                                  ranked.global));
        }
        ranked.retop = i == retopIndex;
        ranked.deleted = i == deletedIndex;
        if (ranked.deleted) {
            // 短时记忆命中：上下文（贪心）与会话权重都顶格，置顶同级；
            // 本次命中不再扣撤销抑制，展示层同样给 ●。
            ranked.context = 1.0;
            ranked.session = 1.0;
            ranked.suppress = 0.0;
        }
        ranked.score = ranked.base + kSourceWeight * ranked.source +
                       kSessionWeight * ranked.session -
                       kPenaltyWeight * ranked.penalty +
                       contextWeight_ * ranked.context +
                       appWeight_ * ranked.app +
                       globalWeight_ * ranked.global -
                       kSuppressWeight * ranked.suppress;
        out.push_back(ranked);
    }
    if (retopIndex < items.size() || deletedIndex < items.size()) {
        // 置顶优先于其余信号：重打意图与删除短时记忆都是用户直接指令。
        // 两者同为 1● 级，命中短时记忆的候选分数也更高。
        std::stable_sort(out.begin(), out.end(),
                         [](const RankedIndex &a, const RankedIndex &b) {
                             const bool aTop = a.retop || a.deleted;
                             const bool bTop = b.retop || b.deleted;
                             if (aTop != bTop) {
                                 return aTop;
                             }
                             if (a.score != b.score) {
                                 return a.score > b.score;
                             }
                             return a.baseIndex < b.baseIndex;
                         });
        return out;
    }
    if (!anySignal) {
        // 没有会话证据、全局权重与上下文：不排序，列表与关闭学习逐条一致。
        // 得分照算，方便 trace 看来源占比。
        return out;
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const RankedIndex &a, const RankedIndex &b) {
                         if (a.score != b.score) {
                             return a.score > b.score;
                         }
                         return a.baseIndex < b.baseIndex;
                     });
    // 候选 0 只有在会话、全局或上下文证据为正时才允许上浮；
    // 否则保持基础顺序，免得只靠来源占比把候选顶上去。
    // 有抑制项时不再退回基础序：撤销的目的就是让第一条让出来。
    if (!anySuppress && !out.empty() && out.front().session <= 0.0 &&
        out.front().app <= 0.0 && out.front().global <= 0.0 &&
        out.front().context <= 0.0 && out.front().baseIndex != 0) {
        std::stable_sort(out.begin(), out.end(),
                         [](const RankedIndex &a, const RankedIndex &b) {
                             return a.baseIndex < b.baseIndex;
                         });
    }
    // 全局提位：选择权重比强信号小一个量级，单靠打分压不过基础序。
    // 跨会话累计够次数的目标由学习器给等级，这里只挪一次、只挪一条。
    // 本次会话里被惩罚过的（刚撤回）不提，免得把用户否掉的目标顶回去；
    // 全局抑制里的旧目标同理：撤回改选否掉的那个词仍有正向权重，
    // 但它已被用户明确否掉，不该再占置顶名额，留给纠正后的目标。
    if (appPromotion_ || globalPromotion_) {
        std::size_t pick = out.size();
        int best = 0;
        // 应用层优先于全局层；两层都只挪位，不写 retop、不带 ●。
        if (appPromotion_) {
            for (std::size_t i = 0; i < out.size(); ++i) {
                if (out[i].penalty > 0.0 || out[i].suppress > 0.0) {
                    continue;
                }
                const int level = appPromotion_(
                    pattern, items[out[i].baseIndex].text);
                if (level > best) {
                    best = level;
                    pick = i;
                }
            }
        }
        if (best == 0 && globalPromotion_) {
            for (std::size_t i = 0; i < out.size(); ++i) {
                if (out[i].penalty > 0.0 || out[i].suppress > 0.0) {
                    continue;
                }
                const int level = globalPromotion_(
                    pattern, items[out[i].baseIndex].text);
                if (level > best) {
                    best = level;
                    pick = i;
                }
            }
        }
        const std::size_t targetPos =
            best >= 2 ? 0 : std::min<std::size_t>(1, out.size() - 1);
        if (best > 0 && pick < out.size() && pick > targetPos) {
            const RankedIndex row = out[pick];
            out.erase(out.begin() + static_cast<std::ptrdiff_t>(pick));
            out.insert(out.begin() + static_cast<std::ptrdiff_t>(targetPos),
                       row);
        }
    }
    // 会话证据换位：前两条分差不到 0.05 时，有会话加成的第二条本该在前。
    // 只在「第一条会话项为 0、第二条为正」这一格生效：其余组合一条不动；
    // 交换只碰前两位，所以命中的事件最多从第 2 升到第 1，不会掉出前二。
    if (out.size() > 1 && out[0].session <= 0.0 && out[1].session > 0.0 &&
        out[0].score - out[1].score < 0.05 - 1e-9) {
        std::swap(out[0], out[1]);
    }
    return out;
}

void SessionRanker::markRetyped(const std::string &text) {
    if (text.empty()) {
        return;
    }
    retyped_.insert(text);
}

void SessionRanker::markRetyped(const std::string &pattern,
                                const std::string &text) {
    if (text.empty()) {
        return;
    }
    if (pattern.empty()) {
        markRetyped(text);
        return;
    }
    retypedPatterns_[text].insert(pattern);
}

bool SessionRanker::wasRetyped(const std::string &text) const {
    return !text.empty() &&
           (retyped_.contains(text) || retypedPatterns_.contains(text));
}

bool SessionRanker::wasRetyped(const std::string &pattern,
                               const std::string &text) const {
    if (text.empty()) {
        return false;
    }
    if (retyped_.contains(text)) {
        return true;
    }
    const auto iter = retypedPatterns_.find(text);
    return iter != retypedPatterns_.end() &&
           (pattern.empty() || iter->second.contains(pattern));
}

void SessionRanker::noteRepeat(const std::string &pattern,
                               const std::string &text) {
    if (pattern.empty() || text.empty()) {
        return;
    }
    auto &last = lastChoice_[pattern];
    const bool repeated = last == text;
    last = text;
    if (!repeated) {
        return;
    }
    // 同一串连着上屏同一个词：用户已经用两次确认了这个选择。
    // 证据量取重打的一半，门按「串 + 目标」记，换个串不加分。
    auto &entry = evidence_[text];
    entry.positive.emplace_back(now(), kEvidenceScale * kRepeatConfidence);
    prune(entry);
    markRetyped(pattern, text);
}

void SessionRanker::forgetRepeat(std::string_view pattern,
                                 std::string_view target) {
    if (pattern.empty() || target.empty()) {
        return;
    }
    const auto iter = lastChoice_.find(std::string(pattern));
    if (iter != lastChoice_.end() && iter->second == target) {
        lastChoice_.erase(iter);
    }
}

std::size_t SessionRanker::evidenceCount() const {
    std::size_t count = 0;
    for (const auto &[text, entry] : evidence_) {
        if (!wasRetyped(text)) {
            continue;
        }
        if (!entry.positive.empty() && decayed(entry.positive) > 1e-6) {
            ++count;
        }
    }
    return count;
}

void SessionRanker::reset() {
    const auto current = now();
    if (greedyDecayMode_ != GreedyDecayType::off) {
        migrateGreedyDecay(current);
        pruneGreedyDecay(current);
    } else {
        decay_.clear();
        lastContextValues_.clear();
    }
    evidence_.clear();
    retyped_.clear();
    retypedPatterns_.clear();
    retop_.clear();
    deleted_.clear();
    lastChoice_.clear();
    unlearned_.clear();
    sourceCounts_.clear();
    sourceTotal_ = 0;
}

namespace {

/// 全局单调的会话序号。跟踪器每开一段会话取一个新号，
/// 全局学习用「会话 + 目标」判重复，不同 app 的跟踪器不会撞号。
std::atomic<std::uint64_t> nextSessionId{0};

std::uint64_t newSessionId() { return ++nextSessionId; }

} // namespace

SessionTracker::SessionTracker(SessionRanker &ranker, SessionClock clock)
    : ranker_(ranker), clock_(std::move(clock)), sessionId_(newSessionId()),
      lastActivity_(now()) {}

std::chrono::steady_clock::time_point SessionTracker::now() const {
    return clock_ ? clock_() : platform::monotonicNow();
}

void SessionTracker::noteRetype(std::string_view pattern,
                                std::string_view target, double confidence) {
    if (pattern.empty() || target.empty()) {
        return;
    }
    SessionSignal signal;
    signal.kind = SignalKind::Retype;
    signal.pattern = std::string(pattern);
    signal.target = std::string(target);
    signal.confidence =
        confidence > 0.0 ? std::min(confidence, 1.0) : kRetypeConfidence;
    signal.source = SourceKind::Full;
    ranker_.observe(signal);
    ranker_.markRetyped(signal.pattern, signal.target);
    queueStrong(SignalKind::Retype, signal.pattern, signal.target);
    ++retypeSignals_;
}

void SessionTracker::expireLearning(
    std::chrono::steady_clock::time_point current) {
    // 分段草稿里的段过上屏后 1 秒即转正。
    for (auto &segment : draft_) {
        if (!segment.confirmed &&
            current - segment.at >= kLearningCleanWindow) {
            segment.confirmed = true;
        }
    }
    // 待定选择与待定整串到 1 秒就转正。
    settlePendingSelections(false);
    settlePendingAssembliesAt(current, false);
    settlePendingTypoFixesAt(current, false);
    // 连续操作期结束：草稿收尾并清空；只有全部转正的完整串才学。
    if (current - lastActivity_ >= kDraftIdle) {
        finalizeDraft(current);
    }
}

void SessionTracker::noteActivity() {
    const auto current = now();
    expireLearning(current);
    lastActivity_ = current;
    // 新按键之后，退格串要重新算起点。
    backspaceStart_.clear();
    // 分次选词被新按键打断：已经拼出的前缀不再算同一次输入。
    run_.parts = 0;
    run_.keys.clear();
    // 距上次上屏已过 1 秒且中间没有退格：这段选择已经干净。
    settlePendingSelections(false);
}

void SessionTracker::noteOperation() {
    const auto current = now();
    expireLearning(current);
    lastActivity_ = current;
}

void SessionTracker::noteBoundary() {
    clearDraft();
    typoWrongKeys_.clear();
    typoWrongValid_ = false;
    lastActivity_ = now();
}

void SessionTracker::clearDraft() {
    draft_.clear();
    draftSlowGap_ = false;
    draftKeys_.clear();
    draftText_.clear();
    // 草稿边界（标点、放弃、退格否决等）同时丢掉未发布的草稿快照，
    // 分次选词产生的非 draft 待定项不动。
    pendingAssemblies_.erase(
        std::remove_if(pendingAssemblies_.begin(), pendingAssemblies_.end(),
                       [](const PendingAssembly &pending) {
                           return pending.draft;
                       }),
        pendingAssemblies_.end());
}

std::size_t SessionTracker::draftConfirmedCount() const {
    std::size_t count = 0;
    for (const auto &segment : draft_) {
        if (segment.confirmed) {
            ++count;
        }
    }
    return count;
}

void SessionTracker::noteBackspace(std::string_view oldKeys,
                                   std::string_view newKeys) {
    // 退格一票否决：待定选择、待定整串、草稿与刚记下的短时记忆一起作废。
    invalidatePendingLearning();
    const auto current = now();
    // 记下这一轮首次退格前的原串：后面改对并上屏就配成常错纠正对。
    if (typoFixEnabled_ && !oldKeys.empty() &&
        (!typoWrongValid_ || current - typoWrongAt_ > kRetypeWindow)) {
        typoWrongKeys_.assign(oldKeys);
        typoWrongAt_ = current;
        typoWrongValid_ = true;
    }
    lastActivity_ = current;
    // 退格回到拼装中的前缀上，这次拼装作废。
    run_.parts = 0;
    run_.keys.clear();
    // 前缀截断：退格后剩下的串是旧串的严格前缀，说明打多了。
    // 计数是噪声指标；剩下的串记下来，紧接着上屏才算退格重打。
    if (oldKeys.size() > newKeys.size() &&
        oldKeys.substr(0, newKeys.size()) == newKeys) {
        ++prefixTruncations_;
        truncatedKeys_.assign(newKeys);
        truncatedAt_ = now();
    }
    // 一串退格从第一次按键算起，abandoned 记的是这一串退格前的完整串。
    if (backspaceStart_.empty()) {
        backspaceStart_.assign(oldKeys);
    }
    if (newKeys.empty()) {
        // 退格到空且未上屏：记下放弃的串。
        if (!backspaceStart_.empty()) {
            abandoned_.valid = true;
            abandoned_.keys = backspaceStart_;
            abandoned_.syllables = parseSyllables(backspaceStart_);
            abandoned_.at = now();
            abandoned_.runId = run_.active ? run_.id : nextRunId_;
        }
        backspaceStart_.clear();
    }
    // 缓冲在动，上一笔不算撤回。
    retractPending_ = false;
}

void SessionTracker::noteAbandon() {
    lastActivity_ = now();
    // 放弃缓冲也是打断：这一段的选择与草稿不算干净。
    dirtySelections();
    clearDraft();
    pendingAssemblies_.clear();
    if (!backspaceStart_.empty()) {
        abandoned_.valid = true;
        abandoned_.keys = backspaceStart_;
        abandoned_.syllables = parseSyllables(backspaceStart_);
        abandoned_.at = now();
        abandoned_.runId = run_.active ? run_.id : nextRunId_;
    }
    backspaceStart_.clear();
    typoWrongKeys_.clear();
    typoWrongValid_ = false;
    // Esc / 换行会截断 run。
    run_ = Run{};
    retractPending_ = false;
}

void SessionTracker::endRun() {
    run_ = Run{};
    retractPending_ = false;
}

void SessionTracker::setApp(std::string_view app) {
    const std::string value(app);
    if (value == app_) {
        return;
    }
    app_ = value;
    reset();
}

void SessionTracker::invalidatePendingLearning() {
    const auto current = now();
    dirtySelections();
    pendingAssemblies_.clear();
    pendingTypoFixes_.clear();
    clearDraft();
    // 会话层刚记下的置顶 / 证据 / 删除短时记忆同样在干净窗口里作废。
    ranker_.cancelRecentLearning(current);
    // 刚排队、还没交给全局学习的强信号（重打 / 撤回 / 拆字）一起撤掉。
    strongSignals_.erase(
        std::remove_if(strongSignals_.begin(), strongSignals_.end(),
                       [&](const StrongSignal &signal) {
                           const auto age = current - signal.at;
                           return age >= std::chrono::steady_clock::
                                              duration::zero() &&
                                  age <= kLearningCleanWindow;
                       }),
        strongSignals_.end());
    if (invalidateHook_) {
        invalidateHook_();
    }
}

void SessionTracker::publishAssembly(const AssemblySignal &signal) {
    if (signal.pattern.empty() || signal.target.empty()) {
        return;
    }
    // 拼出的整串是比单次选词更强的信号：权重按重打算，同串置顶。
    SessionSignal session;
    session.kind = SignalKind::Selection;
    session.pattern = signal.pattern;
    session.target = signal.target;
    session.confidence = kRetypeConfidence;
    session.source = SourceKind::Full;
    ranker_.observe(session);
    ranker_.markRetyped(signal.pattern, signal.target);
    ranker_.noteRetype(signal.pattern, signal.target);
    if (!signal.jianpin.empty() && signal.jianpin != signal.pattern) {
        // 简拼同传：同会话里 whtgxx 也直接顶到第一条。
        ranker_.markRetyped(signal.jianpin, signal.target);
        ranker_.noteRetype(signal.jianpin, signal.target);
    }
    assemblies_.push_back(signal);
}

void SessionTracker::settlePendingAssembliesAt(
    std::chrono::steady_clock::time_point current, bool force) {
    if (pendingAssemblies_.empty()) {
        return;
    }
    std::vector<PendingAssembly> keep;
    for (auto &pending : pendingAssemblies_) {
        if (force || current - pending.at >= kLearningCleanWindow) {
            publishAssembly(pending.signal);
            // 草稿快照已发布：草稿还在且内容没变就清掉，避免 finalizeDraft
            // 再发一次。这里直接清内部数组，不碰正在遍历的待定队列。
            if (pending.draft && pending.signal.pattern == draftKeys_ &&
                pending.signal.target == draftText_) {
                draft_.clear();
                draftKeys_.clear();
                draftText_.clear();
            }
        } else {
            keep.push_back(std::move(pending));
        }
    }
    pendingAssemblies_.swap(keep);
}

void SessionTracker::settlePendingAssemblies(bool force) {
    settlePendingAssembliesAt(now(), force);
}

void SessionTracker::appendDraftSegment(
    const std::string &keys, const std::string &text,
    std::chrono::steady_clock::time_point current, bool explicitChoice) {
    const std::string cleanKeys = stripKeySeparators(keys);
    if (cleanKeys.empty() || text.empty()) {
        return;
    }
    const std::size_t added = utf8CharCount(text);
    if (added == 0 || added > kAssemblyMaxChars) {
        // 单段就超过上限：不进草稿，旧的也不留。
        clearDraft();
        return;
    }
    // 慢间隔不接多字词：跨过 1 秒干净窗口后，只允许单汉字接单汉字。
    if (!draft_.empty()) {
        const bool slowGap =
            current - lastActivity_ >= kLearningCleanWindow ||
            current - draft_.back().at >= kLearningCleanWindow;
        if (slowGap) {
            bool allSingle = true;
            for (const auto &segment : draft_) {
                if (utf8CharCount(segment.text) != 1) {
                    allSingle = false;
                    break;
                }
            }
            if (!allSingle || added != 1) {
                clearDraft();
            } else {
                draftSlowGap_ = true;
            }
        }
    }
    std::size_t total = utf8CharCount(draftText_);
    while (!draft_.empty() && total + added > kAssemblyMaxChars) {
        total -= utf8CharCount(draft_.front().text);
        draft_.erase(draft_.begin());
    }
    draft_.push_back(
        DraftSegment{cleanKeys, text, current, false, explicitChoice});
    draftKeys_.clear();
    draftText_.clear();
    for (const auto &segment : draft_) {
        draftKeys_ += segment.keys;
        draftText_ += segment.text;
    }
    const auto dropDraftPending = [this]() {
        pendingAssemblies_.erase(
            std::remove_if(pendingAssemblies_.begin(),
                           pendingAssemblies_.end(),
                           [](const PendingAssembly &pending) {
                               return pending.draft;
                           }),
            pendingAssemblies_.end());
    };
    bool allSingle = true;
    bool anyExplicit = false;
    for (const auto &segment : draft_) {
        if (utf8CharCount(segment.text) != 1) {
            allSingle = false;
        }
        if (segment.explicitChoice) {
            anyExplicit = true;
        }
    }
    if (draft_.size() < 2 || !allSingle ||
        utf8CharCount(draftText_) > 4 || !anyExplicit) {
        // 条件不满足：移除旧的草稿快照，不入队。
        // 快速连打留给 finalizeDraft 收尾；同一次输入分次选词走 run 路径。
        dropDraftPending();
        return;
    }
    // 满足条件时留一份草稿快照在待定队列里：慢速分打超过 1 秒空闲时，
    // 下一段上屏前草稿仍在；新快照替换旧快照，不堆多个前缀。
    AssemblySignal signal;
    signal.pattern = draftKeys_;
    signal.target = draftText_;
    if (jianpinBuilder_) {
        signal.jianpin = jianpinBuilder_(signal.pattern, signal.target);
    }
    dropDraftPending();
    pendingAssemblies_.push_back(
        PendingAssembly{std::move(signal), current, true});
}

void SessionTracker::finalizeDraft(
    std::chrono::steady_clock::time_point current) {
    if (draft_.size() < 2) {
        // 只有一段时仅在单汉字且还在保留期内才留着：
        // 允许 4 秒慢速分打「显」→「式」，多字词或超时直接清掉。
        if (draft_.size() == 1) {
            const bool single = utf8CharCount(draft_.back().text) == 1;
            if (!single || current - draft_.back().at > kDraftSingleHold) {
                clearDraft();
            }
        }
        return;
    }
    for (const auto &segment : draft_) {
        if (!segment.confirmed &&
            current - segment.at < kLearningCleanWindow) {
            // 还有段没转正：等下一次操作再收尾。
            return;
        }
    }
    bool anyExplicit = false;
    for (const auto &segment : draft_) {
        if (segment.explicitChoice) {
            anyExplicit = true;
        }
    }
    // 慢间隔接起来的全默认单字串不学成整串；快速连打仍由这里收尾。
    if (draftSlowGap_ && !anyExplicit) {
        clearDraft();
        return;
    }
    if (draftText_.empty() ||
        utf8CharCount(draftText_) > kAssemblyMaxChars) {
        clearDraft();
        return;
    }
    AssemblySignal signal;
    signal.pattern = draftKeys_;
    signal.target = draftText_;
    if (jianpinBuilder_) {
        signal.jianpin = jianpinBuilder_(signal.pattern, signal.target);
    }
    clearDraft();
    publishAssembly(signal);
}

void SessionTracker::queueStrong(SignalKind kind, std::string_view pattern,
                                 std::string_view target) {
    if (pattern.empty() || target.empty()) {
        return;
    }
    StrongSignal signal;
    switch (kind) {
    case SignalKind::Retract:
        signal.source = "retract";
        break;
    case SignalKind::Split:
        signal.source = "split";
        break;
    case SignalKind::Retype:
        signal.source = "retype";
        break;
    case SignalKind::Selection:
        return;
    }
    signal.pattern = std::string(pattern);
    signal.target = std::string(target);
    signal.at = now();
    // 带目标的强信号说明这条确实被重打过，正向加成只对它们开。
    // 拆字没有单一输入串，按文本记；撤回与重打按「串 + 目标」记。
    if (kind == SignalKind::Split) {
        ranker_.markRetyped(signal.target);
    } else {
        ranker_.markRetyped(signal.pattern, signal.target);
    }
    // 重打 / 撤回改选就是用户的纠错意图：同一串下次输入直接顶到第一条。
    // 拆字拼出来的文本不挂，串本身并没有被重打。
    if (kind == SignalKind::Retype || kind == SignalKind::Retract) {
        ranker_.noteRetype(signal.pattern, signal.target);
    }
    strongSignals_.push_back(std::move(signal));
}

std::vector<StrongSignal> SessionTracker::takeStrongSignals() {
    std::vector<StrongSignal> out;
    out.swap(strongSignals_);
    return out;
}

std::vector<AssemblySignal> SessionTracker::takeAssemblies() {
    // 取之前先推进 1 秒窗口：空闲够久的草稿在这里自然收尾。
    expireLearning(now());
    std::vector<AssemblySignal> out;
    out.swap(assemblies_);
    return out;
}

void SessionTracker::queueSelection(std::string_view pattern,
                                    std::string_view target,
                                    std::size_t count, std::size_t index,
                                    std::string_view leading,
                                    std::string_view source,
                                    bool corrected) {
    if (pattern.empty() || target.empty()) {
        return;
    }
    const bool fuzzyChosen = source == "fuzzy";
    const bool abbreviated = isAbbreviatedKeys(pattern);
    const std::string sibling =
        abbreviated ? std::string() : abbreviationKey(pattern);
    // 纠错 / 缩写（含简拼）候选的默认首选也记一条弱正向，且要求候选数 ≥2；
    // 普通全拼与句子的 index 0 仍保持「默认选择不学」。
    const bool weakDefault =
        index == 0 && count >= 2 && (corrected || abbreviated);
    if (index == 0 && !fuzzyChosen && !weakDefault) {
        // 选第一条是默认，本键不记正向权重（老口径）；但全拼键的选择
        // 仍要传给它的首字母串：打 yigu 选「一股」，yg 也跟着加权。
        if (sibling.empty()) {
            return;
        }
        if (pendingSelections_.empty()) {
            pendingSince_ = now();
        }
        CleanSelection selection;
        selection.pattern = std::string(pattern);
        selection.target = std::string(target);
        selection.sibling = sibling;
        selection.source = std::string(source);
        selection.primary = false;
        pendingSelections_.push_back(std::move(selection));
        return;
    }
    // 只有一条没得选；选了后面的条目才有信息量。模糊候选即使只有一条
    // 也是用户明确在犹豫后选中的，照样记一次学习。
    if (count < 2 && !fuzzyChosen) {
        return;
    }
    if (pendingSelections_.empty()) {
        pendingSince_ = now();
    }
    CleanSelection selection;
    selection.pattern = std::string(pattern);
    selection.target = std::string(target);
    selection.source = std::string(source);
    if (isAbbreviatedKeys(pattern)) {
        // 原第 1 名只记在简拼键上：全拼路径不受简拼侧降权影响。
        selection.leading = std::string(leading);
    } else {
        // 全拼键的选择转记到它的首字母串；简拼键本身没有兄弟键。
        selection.sibling = sibling;
    }
    pendingSelections_.push_back(std::move(selection));
}

void SessionTracker::dirtySelections() {
    // 退格、删除、放弃缓冲：这段选择作废，本次不学。
    // 局部重复确认（贪心通道）与全局弱信号看同一份待定队列，
    // 作废时把它的重复参照一起忘掉，两条通道都不记。
    for (const auto &selection : pendingSelections_) {
        ranker_.forgetRepeat(selection.pattern, selection.target);
    }
    pendingSelections_.clear();
}

void SessionTracker::discardSelections() {
    pendingSelections_.clear();
    cleanSelections_.clear();
    pendingTypoFixes_.clear();
}

void SessionTracker::settlePendingSelections(bool force) {
    if (!force && !pendingSelections_.empty() &&
        now() - pendingSince_ < kLearningCleanWindow) {
        // 还没到 1 秒，留着等下一次按键或退格。
        return;
    }
    // 走到这里说明没有退格打断；整批转正，按本会话序号记账。
    for (auto &selection : pendingSelections_) {
        selection.session = sessionId_;
        // 同串同目标第 2 次干净选择才置顶；第 1 次点错不该当场改序。
        // 只在第 2 次写一次，之后再选不刷新，避免一直续期。
        unsigned &repeats =
            cleanRepeats_[selection.pattern][selection.target];
        ++repeats;
        if (repeats == 2) {
            ranker_.noteRepeatSelection(selection.pattern, selection.target);
        }
        cleanSelections_.push_back(std::move(selection));
    }
    pendingSelections_.clear();
}

std::vector<CleanSelection> SessionTracker::takeCleanSelections() {
    // 只取已转正的；待定的等 1 秒窗口到了再转，
    // 这里强制结算就等于上屏即学，待定机制形同虚设。
    settlePendingSelections(false);
    std::vector<CleanSelection> out;
    out.swap(cleanSelections_);
    return out;
}

void SessionTracker::setTypoFixEnabled(bool enabled) {
    typoFixEnabled_ = enabled;
    if (!enabled) {
        pendingTypoFixes_.clear();
        typoWrongKeys_.clear();
        typoWrongValid_ = false;
    }
}

void SessionTracker::noteTypoFix(std::string_view wrongKeys,
                                 std::string_view rightKeys,
                                 std::string_view rightText) {
    if (!typoFixEnabled_) {
        return;
    }
    queueTypoFix(wrongKeys, rightKeys, rightText, now());
}

void SessionTracker::queueTypoFix(
    std::string_view wrongKeys, std::string_view rightKeys,
    std::string_view rightText, std::chrono::steady_clock::time_point current) {
    if (!typoFixEnabled_ || wrongKeys.empty() || rightKeys.empty() ||
        rightText.empty() || wrongKeys == rightKeys) {
        return;
    }
    for (auto &pending : pendingTypoFixes_) {
        if (pending.wrongKeys == wrongKeys &&
            pending.rightKeys == rightKeys &&
            pending.rightText == rightText) {
            return;
        }
    }
    PendingTypoFix pending;
    pending.wrongKeys = std::string(wrongKeys);
    pending.rightKeys = std::string(rightKeys);
    pending.rightText = std::string(rightText);
    pending.at = current;
    pendingTypoFixes_.push_back(std::move(pending));
}

void SessionTracker::settlePendingTypoFixesAt(
    std::chrono::steady_clock::time_point current, bool force) {
    if (pendingTypoFixes_.empty()) {
        return;
    }
    std::vector<PendingTypoFix> keep;
    for (auto &pending : pendingTypoFixes_) {
        if (force || current - pending.at >= kLearningCleanWindow) {
            if (typoFixHook_) {
                typoFixHook_(pending.wrongKeys, pending.rightKeys,
                             pending.rightText);
            }
        } else {
            keep.push_back(std::move(pending));
        }
    }
    pendingTypoFixes_.swap(keep);
}

void SessionTracker::settlePendingTypoFixes(bool force) {
    settlePendingTypoFixesAt(now(), force);
}

void SessionTracker::notePartial(const std::string &text,
                                 const std::string &keys) {
    if (text.empty()) {
        return;
    }
    const auto current = now();
    // 和 noteCommit 共用 run：相邻间隔超过门槛就另起一段。
    if (!run_.active || current - run_.lastCommit >= kRunGap) {
        run_ = Run{};
        run_.active = true;
        run_.id = nextRunId_++;
    }
    run_.lastCommit = current;
    run_.text += text;
    if (run_.keys.empty()) {
        run_.keys = keys;
        // 音节按整串记一次；后面几段不再重复追加。
        const auto syllables = parseSyllables(keys);
        if (syllables.empty()) {
            run_.syllablesOk = false;
        } else {
            run_.syllables.insert(run_.syllables.end(), syllables.begin(),
                                  syllables.end());
        }
    }
    ++run_.parts;
    lastActivity_ = current;
}

void SessionTracker::noteContext(std::string_view text) {
    if (text.empty()) {
        return;
    }
    // 标点、空格、联想等拼音之外的输出是自然断点：草稿立即清空。
    clearDraft();
    lastActivity_ = now();
    ranker_.noteGreedyChars(unitCount(text));
    contextText_.append(text);
    if (unitCount(contextText_) > kContextTailUnits) {
        contextText_ = lastUnits(contextText_, kContextTailUnits);
    }
}

void SessionTracker::noteCommit(const std::string &text,
                                const std::string &keys, SourceKind kind,
                                const SelectionInfo *info,
                                bool continuingAssembly) {
    const auto current = now();
    const bool skipRetract = suppressNextRetract_;
    suppressNextRetract_ = false;
    backspaceStart_.clear();
    // 连续操作期的 1 秒窗口先推进：到期的待定选择 / 整串转正，
    // 空闲够久的旧草稿在这里收尾。
    expireLearning(current);
    // 撤销后重打同一个词：它是重新选回来的，撤销标记到此为止。
    // 只看「同一串重打同一个词」这一个动作，不看 TTL。
    ranker_.clearUnlearned(keys, text);

    // 本次上屏是不是一次当场纠正。重打 / 撤回都算：会话里已置顶，
    // 全局也要落一条强信号，重开应用后这个纠正还在。
    bool corrected = false;
    // 被这次纠正否掉的旧上屏文本；退格重打没有配对的旧词，留空。
    std::string rejectedText;
    // 撤回重选：上屏后 5s 内删掉并改选别的词。
    // 宿主接手光标回溯纠正时跳过，统一走 B324 的强信号写入。
    if (!skipRetract && retractPending_ && lastCommitValid_ &&
        current - lastCommitAt_ <= kRetractWindow &&
        !lastCommitText_.empty() && text != lastCommitText_) {
        SessionSignal signal;
        signal.kind = SignalKind::Retract;
        signal.pattern = keys;
        signal.target = text;
        signal.rejected = lastCommitText_;
        signal.confidence = 1.0;
        signal.source = kind;
        ranker_.observe(signal);
        queueStrong(SignalKind::Retract, keys, text);
        ++retractSignals_;
        rejectedText = lastCommitText_;
        corrected = true;
    }
    retractPending_ = false;
    deleteRun_ = 0;

    // 退格重打（打多了再删）：删完 3s 内用剩下的串上屏。
    if (!truncatedKeys_.empty() && truncatedKeys_ == keys &&
        current - truncatedAt_ <= kRetypeWindow) {
        SessionSignal signal;
        signal.kind = SignalKind::Retype;
        signal.pattern = keys;
        signal.target = text;
        signal.confidence = kRetypeConfidence;
        signal.source = kind;
        ranker_.observe(signal);
        queueStrong(SignalKind::Retype, keys, text);
        ++retypeSignals_;
        corrected = true;
    }
    truncatedKeys_.clear();

    // 退格重打：删空后 3s 内重新打出同一串并上屏。
    if (abandoned_.valid && current - abandoned_.at <= kRetypeWindow &&
        abandoned_.keys == keys) {
        SessionSignal signal;
        signal.kind = SignalKind::Retype;
        signal.pattern = keys;
        signal.target = text;
        signal.confidence = kRetypeConfidence;
        signal.source = kind;
        ranker_.observe(signal);
        queueStrong(SignalKind::Retype, keys, text);
        ++retypeSignals_;
        abandoned_.valid = false;
        corrected = true;
    }

    // 常错纠正对：这一轮退过格（或删掉刚上屏的旧词），最后上屏的
    // 串与原来不同，就记一条 原串 → 新串 + 上屏文本，等 1 秒干净窗口。
    if (typoWrongValid_) {
        if (typoFixEnabled_ && current - typoWrongAt_ <= kRetypeWindow &&
            !typoWrongKeys_.empty() && typoWrongKeys_ != keys) {
            queueTypoFix(typoWrongKeys_, keys, text, current);
        }
        typoWrongKeys_.clear();
        typoWrongValid_ = false;
    }

    // run：相邻上屏间隔 < 3s 算同一段，否则另起一段。
    // 分次选词收尾时，用户可能在候选里翻很久，不能按时间切开；
    // 只要 run 里已有本串的前缀就接着拼。
    const bool continuing =
        continuingAssembly && run_.active && run_.parts > 0 &&
        !run_.keys.empty();
    if (!continuing &&
        (!run_.active || current - run_.lastCommit >= kRunGap)) {
        run_ = Run{};
        run_.active = true;
        run_.id = nextRunId_++;
        run_.lastCommit = current;
    }
    // 分次上屏：run 里已记着前几段，这次是最后一段，整串到这里才齐。
    const bool assembled = run_.parts > 0 && !run_.keys.empty();
    const std::string partialText = run_.text;
    run_.lastCommit = current;
    run_.text += text;
    // 音节按每次上屏各自切分后追加。分两次上屏的 shi + jian
    // 仍是 shi/jian；若把按键串硬拼成 sjan 就再也切不开。
    // 整串拼装的首段已在 notePartial 里记过整串音节，这里不再重复。
    if (!assembled) {
        const auto syllables = parseSyllables(keys);
        if (syllables.empty()) {
            run_.syllablesOk = false;
        } else {
            run_.syllables.insert(run_.syllables.end(), syllables.begin(),
                                  syllables.end());
        }
    }
    const std::string committed = assembled ? partialText + text : text;
    // 长效衰减按新上屏字数推进（只对 chars 模式有效）。
    ranker_.noteGreedyChars(unitCount(committed));
    // 上下文累积到会话尾巴里，标点截断在读的时候做。
    contextText_.append(committed);
    if (unitCount(contextText_) > kContextTailUnits) {
        contextText_ = lastUnits(contextText_, kContextTailUnits);
    }

    SessionSignal selection;
    selection.kind = SignalKind::Selection;
    selection.source = kind;
    ranker_.observe(selection);
    // 同一串连着上屏同一个词，给半强度确认；换了词或换了串都不算。
    if (!assembled) {
        ranker_.noteRepeat(keys, text);
    }
    // 干净的选择先挂成待定，不当场进全局权重。
    if (info && !assembled) {
        queueSelection(keys, text, info->count, info->index, info->leading,
                       info->source, info->corrected);
    }
    if (assembled) {
        // 同一次输入分次选完的整串也进 1 秒干净窗口，退格即作废。
        AssemblySignal signal;
        signal.pattern = stripKeySeparators(run_.keys);
        signal.target = committed;
        if (jianpinBuilder_) {
            signal.jianpin = jianpinBuilder_(signal.pattern, signal.target);
        }
        pendingAssemblies_.push_back(
            PendingAssembly{std::move(signal), current, false});
        run_.parts = 0;
        run_.keys.clear();
        run_.splitUsed = true;
    } else if (!text.empty() && !keys.empty()) {
        // 分段单打：相邻完整上屏拼进草稿，连续操作结束才学。
        appendDraftSegment(keys, text, current, info && info->index > 0);
    }

    emitSplit();

    // 当场纠正要跨进程留下：每次会话判定为重打 / 撤回都写一条强信号。
    // 钩子只写内存，落盘走学习器自己的节流；没接钩子时什么都不做。
    // 撤回改选带上被否掉的旧词：全局据此给它降位（只降位、不删除）。
    if (corrected && correctionHook_) {
        correctionHook_(keys, committed, rejectedText);
    }

    lastCommitValid_ = true;
    lastCommitText_ = committed;
    lastCommitKeys_ = keys;
    lastCommitAt_ = current;
    lastActivity_ = current;
}

bool SessionTracker::lastCommitWithinRetractWindow() const {
    if (!lastCommitValid_ || lastCommitText_.empty() ||
        lastCommitKeys_.empty()) {
        return false;
    }
    const auto current = now();
    return current - lastCommitAt_ <= kRetractWindow;
}

bool SessionTracker::emitSplit() {
    if (!abandoned_.valid || run_.splitUsed || run_.text.empty()) {
        return false;
    }
    const auto current = now();
    if (current - abandoned_.at >= kAbandonWindow ||
        abandoned_.runId != run_.id) {
        return false;
    }
    if (utf8CharCount(run_.text) < 2) {
        return false;
    }
    if (!run_.syllablesOk || run_.syllables.empty()) {
        return false;
    }
    // 全拼：音节序列相似度。简拼：放弃的串就是 run 文本的首字母序列。
    double confidence = 0.0;
    if (!abandoned_.syllables.empty()) {
        const double similarity = lcsRatio(abandoned_.syllables,
                                           run_.syllables);
        if (similarity >= kSplitThreshold) {
            confidence = similarity >= 1.0 ? 0.95 : similarity;
        }
    }
    if (confidence == 0.0 && initials(run_.syllables) == abandoned_.keys) {
        confidence = 0.6;
    }
    if (confidence == 0.0) {
        return false;
    }
    SessionSignal signal;
    signal.kind = SignalKind::Split;
    signal.pattern = abandoned_.keys;
    signal.target = run_.text;
    signal.confidence = confidence;
    signal.source = SourceKind::Full;
    ranker_.observe(signal);
    queueStrong(SignalKind::Split, abandoned_.keys, run_.text);
    ++splitSignals_;
    run_.splitUsed = true;
    abandoned_.valid = false;
    return true;
}

bool SessionTracker::noteDelete(std::size_t count) {
    const auto current = now();
    // 删掉刚上屏的字就是反悔：统一作废入口清掉待定选择、待定整串、
    // 草稿与刚记下的短时记忆；拼装到一半的前缀也不再算数。
    invalidatePendingLearning();
    run_.parts = 0;
    run_.keys.clear();
    if (deleteRun_ > 0 && current - lastDeleteAt_ > kRetractWindow) {
        deleteRun_ = 0;
    }
    deleteRun_ += count;
    lastDeleteAt_ = current;
    lastActivity_ = current;
    // 整句删除：改主意，丢弃本次会话的全部证据。
    if (deleteRun_ > kMaxDeleteRun) {
        reset();
        return true;
    }
    // 小段删除可能是撤回，等下一次上屏定性。
    if (lastCommitValid_ && current - lastCommitAt_ <= kRetractWindow) {
        retractPending_ = true;
        if (typoFixEnabled_ && !lastCommitKeys_.empty() &&
            (!typoWrongValid_ ||
             current - typoWrongAt_ > kRetypeWindow)) {
            typoWrongKeys_ = lastCommitKeys_;
            typoWrongAt_ = current;
            typoWrongValid_ = true;
        }
    }
    return false;
}

void SessionTracker::expireIfIdle() {
    const auto current = now();
    // 先走 1 秒窗口：空闲够久的草稿收尾、待定信号转正。
    expireLearning(current);
    if (current - lastActivity_ >= kSessionIdle) {
        // 会话收尾：没被打断的待定选择先转正，再清证据。
        settlePendingSelections(true);
        reset();
    }
}

void SessionTracker::reset() {
    // 失焦、切应用也会走到这里：待定选择在清会话前定案，
    // 已经作废的不在此列。cleanSelections_ 留到全局学习取走。
    // 先定案再清证据：新写的置顶跟着旧会话一起清掉。
    settlePendingSelections(true);
    settlePendingTypoFixes(true);
    // 草稿与待定整串是进行中的连续操作，切换上下文直接丢弃不学。
    clearDraft();
    pendingAssemblies_.clear();
    ranker_.reset();
    strongSignals_.clear();
    assemblies_.clear();
    // 重复选择计数按会话记，换会话重新数。
    cleanRepeats_.clear();
    // 换一段会话就换一个序号：同一输入框连用几天，
    // 下一天的第一次选择也要算新会话。
    sessionId_ = newSessionId();
    run_ = Run{};
    contextText_.clear();
    abandoned_ = Abandoned{};
    backspaceStart_.clear();
    truncatedKeys_.clear();
    prefixTruncations_ = 0;
    retractPending_ = false;
    suppressNextRetract_ = false;
    typoWrongKeys_.clear();
    typoWrongValid_ = false;
    lastCommitValid_ = false;
    lastCommitText_.clear();
    lastCommitKeys_.clear();
    deleteRun_ = 0;
    lastDeleteAt_ = {};
    lastActivity_ = now();
}

} // namespace huixin
