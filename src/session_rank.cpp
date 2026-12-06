#include "session_rank.h"

#include "correction.h"

#include <libime/pinyin/pinyindata.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <unordered_set>
#include <utility>

namespace huixin {

namespace {

using namespace std::chrono_literals;

/// 证据衰减时间常数。
constexpr double kEvidenceTauSeconds = 180.0;

/// 饱和系数 λ。
constexpr double kSaturationLambda = 1.0 / 60.0;

/// 四项权重，单位与 s_norm 一致。
constexpr double kSourceWeight = 0.20;
constexpr double kSessionWeight = 0.60;
constexpr double kPenaltyWeight = -0.50;

/// 各信号的证据权重。强信号一次饱和，中信号要两三次。
constexpr double kRetractWeight = 30.0;
constexpr double kSplitWeight = 40.0;
constexpr double kRetypeWeight = 20.0;

/// 浮点同分判定。小于它就当同分，保持原顺序。
constexpr double kScoreEpsilon = 1e-9;

/// 一次 run 里相邻上屏的间隔上限。
constexpr auto kRunGap = 3s;

/// abandoned 的有效期。
constexpr auto kAbandonedWindow = 20s;

/// retype 的判定窗口。
constexpr auto kRetypeWindow = 3s;

/// 撤回的判定窗口。
constexpr auto kRetractWindow = 5s;

/// 整句删除的阈值。
constexpr std::size_t kLongDeleteChars = 8;

/// 全拼音节表，与纠错层同一套来源。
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
            if (letters) {
                result.insert(pinyin);
            }
        }
        return result;
    }();
    return set;
}

/// 最长音节优先的切分。切不开时返回整串。
std::vector<std::string> segment(std::string_view keys) {
    std::vector<std::string> out;
    const auto &dict = syllables();
    std::size_t i = 0;
    while (i < keys.size()) {
        std::size_t take = 0;
        const std::size_t maxLen =
            std::min<std::size_t>(6, keys.size() - i);
        for (std::size_t len = maxLen; len >= 1; --len) {
            if (dict.contains(std::string(keys.substr(i, len)))) {
                take = len;
                break;
            }
        }
        if (take == 0) {
            out.clear();
            out.emplace_back(keys);
            return out;
        }
        out.emplace_back(keys.substr(i, take));
        i += take;
    }
    if (out.empty()) {
        out.emplace_back(keys);
    }
    return out;
}

/// 每个音节的首字母。
std::string initials(std::string_view keys) {
    std::string out;
    for (const auto &syllable : segment(keys)) {
        if (!syllable.empty()) {
            out.push_back(syllable.front());
        }
    }
    return out;
}

/// 最长公共子序列长度 / 较长者长度。
double sequenceSimilarity(const std::vector<std::string> &left,
                          const std::vector<std::string> &right) {
    if (left.empty() || right.empty()) {
        return 0.0;
    }
    const std::size_t n = left.size();
    const std::size_t m = right.size();
    std::vector<std::size_t> previous(m + 1, 0);
    std::vector<std::size_t> current(m + 1, 0);
    for (std::size_t i = 1; i <= n; ++i) {
        for (std::size_t j = 1; j <= m; ++j) {
            if (left[i - 1] == right[j - 1]) {
                current[j] = previous[j - 1] + 1;
            } else {
                current[j] = std::max(previous[j], current[j - 1]);
            }
        }
        std::swap(previous, current);
        std::fill(current.begin(), current.end(), 0);
    }
    const std::size_t common = previous[m];
    return static_cast<double>(common) /
           static_cast<double>(std::max(n, m));
}

/// 拼音串切成音节。带撇号的按音节走。
std::vector<std::string> pinyinSyllables(std::string_view pinyin) {
    std::vector<std::string> out;
    std::string current;
    for (const char c : pinyin) {
        if (c == '\'') {
            if (!current.empty()) {
                out.push_back(current);
                current.clear();
            }
            continue;
        }
        current.push_back(c);
    }
    if (!current.empty()) {
        out.push_back(current);
    }
    return out.empty() ? segment(pinyin) : out;
}

/// 两个拼音串的音节相似度。
double pinyinSimilarity(std::string_view left, std::string_view right) {
    return sequenceSimilarity(pinyinSyllables(left), pinyinSyllables(right));
}

/// 一句上屏文本里有多少个字符。
std::size_t charCount(std::string_view text) {
    return text.size();
}

} // namespace

SessionRanker::SessionRanker() : clock_([] {
    return std::chrono::steady_clock::now();
}) {}

SessionRanker::SessionRanker(SessionClock clock)
    : clock_(std::move(clock)) {}

void SessionRanker::observe(const SessionSignal &signal) {
    const auto now = clock_();
    if (signal.kind == SignalKind::PrefixTruncate) {
        ++prefixTruncations_;
        return;
    }
    if (signal.kind == SignalKind::Commit) {
        ++commitTotal_;
        ++categoryCount_[signal.category];
        return;
    }
    if (signal.text.empty() || signal.pattern.empty()) {
        return;
    }
    auto &entry = entries_[signal.text];
    Stamp stamp{signal.pattern, signal.weight, now};
    if (signal.weight >= 0.0) {
        entry.positive.push_back(std::move(stamp));
    } else {
        entry.negative.push_back(std::move(stamp));
    }
}

double SessionRanker::positiveWeight(const Entry &entry, std::string_view keys,
                                     SessionTime now) const {
    double sum = 0.0;
    for (const auto &stamp : entry.positive) {
        if (!patternMatches(stamp.pattern, keys)) {
            continue;
        }
        const double age = std::chrono::duration<double>(now - stamp.at).count();
        sum += stamp.weight * std::exp(-age / kEvidenceTauSeconds);
    }
    return sum;
}

double SessionRanker::negativeWeight(const Entry &entry, std::string_view keys,
                                     SessionTime now) const {
    double sum = 0.0;
    for (const auto &stamp : entry.negative) {
        if (!patternMatches(stamp.pattern, keys)) {
            continue;
        }
        const double age = std::chrono::duration<double>(now - stamp.at).count();
        sum += std::abs(stamp.weight) * std::exp(-age / kEvidenceTauSeconds);
    }
    return sum;
}

bool SessionRanker::patternMatches(std::string_view pattern,
                                   std::string_view keys) {
    if (pattern.empty() || keys.empty()) {
        return true;
    }
    if (pattern == keys) {
        return true;
    }
    // 简拼：wj 命中 waijian。
    return initials(pattern) == keys || initials(keys) == initials(pattern);
}

std::vector<Candidate> SessionRanker::rank(const std::vector<Candidate> &base,
                                           std::string_view keys) const {
    if (entries_.empty()) {
        return base;
    }
    const auto now = clock_();
    const std::size_t baseCount = base.size();

    std::vector<Candidate> list = base;
    // 基础列表里没有、但会话里有证据的目标补进来。
    for (const auto &[text, entry] : entries_) {
        if (positiveWeight(entry, keys, now) <= 0.0) {
            continue;
        }
        const bool exists =
            std::any_of(list.begin(), list.end(),
                        [&text](const Candidate &candidate) {
                            return candidate.text == text;
                        });
        if (exists) {
            continue;
        }
        Candidate candidate;
        candidate.text = text;
        candidate.source = std::string(keys);
        candidate.session = true;
        list.push_back(std::move(candidate));
    }

    struct Scored {
        double score = 0.0;
        double session = 0.0;
        std::size_t order = 0;
    };
    std::vector<Scored> scored(list.size());
    double sourceTotal = 0.0;
    if (commitTotal_ > 0) {
        for (const auto &[category, count] : categoryCount_) {
            (void)category;
            sourceTotal += static_cast<double>(count) /
                           static_cast<double>(commitTotal_);
        }
    }
    for (std::size_t i = 0; i < list.size(); ++i) {
        const Candidate &candidate = list[i];
        double sNorm = 1.0;
        if (!candidate.session) {
            sNorm = baseCount <= 1
                        ? 1.0
                        : static_cast<double>(baseCount - 1 - i) /
                              static_cast<double>(baseCount - 1);
            if (i >= baseCount) {
                sNorm = 1.0;
            }
        }
        double bSrc = 0.0;
        if (commitTotal_ > 0) {
            const auto iter = categoryCount_.find(candidateCategory(candidate));
            if (iter != categoryCount_.end()) {
                bSrc = static_cast<double>(iter->second) /
                       static_cast<double>(commitTotal_);
            }
        }
        (void)sourceTotal;
        const auto entry = entries_.find(candidate.text);
        double bSess = 0.0;
        double bPen = 0.0;
        if (entry != entries_.end()) {
            bSess = 1.0 - std::exp(-kSaturationLambda *
                                   positiveWeight(entry->second, keys, now));
            bPen = 1.0 - std::exp(-kSaturationLambda *
                                  negativeWeight(entry->second, keys, now));
        }
        scored[i].score = sNorm + kSourceWeight * bSrc +
                          kSessionWeight * bSess + kPenaltyWeight * bPen;
        scored[i].session = bSess;
        scored[i].order = i;
    }

    std::vector<std::size_t> order(list.size());
    for (std::size_t i = 0; i < order.size(); ++i) {
        order[i] = i;
    }
    std::stable_sort(order.begin(), order.end(),
                     [&scored](std::size_t left, std::size_t right) {
                         if (scored[right].score - scored[left].score >
                             kScoreEpsilon) {
                             return true;
                         }
                         if (scored[left].score - scored[right].score >
                             kScoreEpsilon) {
                             return false;
                         }
                         return left < right;
                     });

    // 只有会话证据才允许把候选 0 换掉。
    if (!order.empty() && order.front() != 0 && scored[order.front()].session <= 0.0) {
        const auto iter =
            std::find(order.begin(), order.end(), std::size_t{0});
        if (iter != order.end()) {
            order.erase(iter);
            order.insert(order.begin(), 0);
        }
    }

    std::vector<Candidate> result;
    result.reserve(list.size());
    for (const std::size_t index : order) {
        result.push_back(std::move(list[index]));
    }
    return result;
}

std::size_t SessionRanker::evidenceCount() const {
    std::size_t count = 0;
    for (const auto &[text, entry] : entries_) {
        (void)text;
        count += entry.positive.size();
        count += entry.negative.size();
    }
    return count;
}

void SessionRanker::reset() {
    entries_.clear();
    categoryCount_.clear();
    commitTotal_ = 0;
    prefixTruncations_ = 0;
}

std::string SessionRanker::candidateCategory(const Candidate &candidate) {
    if (candidate.correction) {
        return "correction";
    }
    if (candidate.sentence) {
        return "sentence";
    }
    return Corrector::isValidPinyin(candidate.source) ? "full" : "abbrev";
}

SessionTracker::SessionTracker(SessionClock clock)
    : clock_(clock ? std::move(clock) : SessionClock([] {
          return std::chrono::steady_clock::now();
      })),
      ranker_(clock_) {}

void SessionTracker::setApp(const std::string &app) {
    if (app != app_) {
        reset();
        app_ = app;
    }
}

void SessionTracker::touch() {
    lastActivity_ = clock_();
    hasActivity_ = true;
}

void SessionTracker::checkIdle() {
    if (!hasActivity_) {
        return;
    }
    if (clock_() - lastActivity_ < std::chrono::minutes(5)) {
        return;
    }
    reset();
}

void SessionTracker::reset() {
    ranker_.reset();
    clearRunState();
    hasActivity_ = false;
    pendingDelete_ = false;
    pendingText_.clear();
}

void SessionTracker::clearRunState() {
    runActive_ = false;
    runCommits_ = 0;
    runKeys_.clear();
    runPinyin_.clear();
    runText_.clear();
    splitEmitted_ = false;
    hasAbandoned_ = false;
    abandonedKeys_.clear();
    pendingNewRun_ = false;
}

void SessionTracker::onBackspace(std::string_view oldKeys,
                                 std::string_view newKeys, bool emptied) {
    touch();
    // 退格后仍是旧串的前缀：打多了，只计数。
    if (!oldKeys.empty() && oldKeys.substr(0, newKeys.size()) == newKeys) {
        SessionSignal truncate;
        truncate.kind = SignalKind::PrefixTruncate;
        ranker_.observe(truncate);
    }
    if (!emptied) {
        return;
    }
    abandonedKeys_ = std::string(oldKeys);
    abandonedAt_ = clock_();
    hasAbandoned_ = true;
    splitEmitted_ = false;
    pendingNewRun_ = !runActive_;
    abandonedRunId_ = runActive_ ? runId_ : runId_ + 1;
}

void SessionTracker::onDeletedCommit(std::string_view text) {
    touch();
    // 整句删除：改主意，直接丢。
    if (charCount(text) > kLongDeleteChars) {
        pendingDelete_ = false;
        return;
    }
    pendingDelete_ = true;
    pendingText_ = std::string(text);
    pendingAt_ = clock_();
}

void SessionTracker::onCommit(std::string_view keys, std::string_view text,
                              std::string_view category) {
    touch();
    if (text.empty()) {
        return;
    }
    const auto now = clock_();

    // run：相邻上屏间隔 < 3s 算同一段，中间 Esc 或超时另起。
    if (!runActive_ || now - lastRunAt_ >= kRunGap) {
        ++runId_;
        runActive_ = true;
        runCommits_ = 0;
        runKeys_.clear();
        runPinyin_.clear();
        runText_.clear();
        splitEmitted_ = false;
    }
    if (runCommits_ == 0) {
        runKeys_ = std::string(keys);
        runPinyin_ = std::string(keys);
    } else {
        runKeys_.append(keys);
        runPinyin_.append(keys);
    }
    runText_.append(text);
    ++runCommits_;
    lastRunAt_ = now;

    // 撤回：上屏后 5s 内删掉并改选。
    if (pendingDelete_ && now - pendingAt_ <= kRetractWindow &&
        pendingText_ != text) {
        SessionSignal retract;
        retract.kind = SignalKind::Retract;
        retract.pattern = lastCommitKeys_;
        retract.text = pendingText_;
        retract.weight = -kRetractWeight;
        ranker_.observe(retract);
    }
    pendingDelete_ = false;

    // 拆字拼装：放弃的串与这一段上屏文本拼音相似。
    if (hasAbandoned_ && !splitEmitted_ &&
        now - abandonedAt_ < kAbandonedWindow &&
        abandonedRunId_ == runId_ && runText_.size() >= 2 &&
        charCount(runText_) >= 2) {
        const double sim = similarity(abandonedKeys_, runKeys_);
        if (sim >= 0.85) {
            SessionSignal split;
            split.kind = SignalKind::Split;
            split.pattern = abandonedKeys_;
            split.text = runText_;
            split.weight = kSplitWeight;
            ranker_.observe(split);
            splitEmitted_ = true;
        }
    }

    // 退格重打：删空后 3s 内把相近的串整个打回来。
    if (hasAbandoned_ && now - abandonedAt_ <= kRetypeWindow &&
        similarity(keys, abandonedKeys_) >= 0.85) {
        SessionSignal retype;
        retype.kind = SignalKind::Retype;
        retype.pattern = std::string(keys);
        retype.text = std::string(text);
        retype.weight = kRetypeWeight;
        ranker_.observe(retype);
        hasAbandoned_ = false;
    }

    SessionSignal commit;
    commit.kind = SignalKind::Commit;
    commit.category = std::string(category);
    ranker_.observe(commit);

    lastCommitKeys_ = std::string(keys);
}

void SessionTracker::onEscape(std::string_view keys) {
    touch();
    (void)keys;
    clearRunState();
    pendingDelete_ = false;
}

double SessionTracker::similarity(std::string_view abandonedKeys,
                                  std::string_view otherKeys) const {
    // 全拼按音节比，简拼按首字母比。
    const double full = pinyinSimilarity(abandonedKeys, otherKeys);
    if (full > 0.0) {
        return full;
    }
    if (initials(abandonedKeys) == initials(otherKeys)) {
        return 0.6;
    }
    return 0.0;
}

} // namespace huixin
