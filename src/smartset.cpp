#include "smartset.h"

#include "correction.h"
#include "pinyin_core.h"

#include <libime/core/languagemodel.h>
#include <libime/core/userlanguagemodel.h>
#include <libime/pinyin/pinyinencoder.h>
#include <libime/pinyin/pinyindictionary.h>
#include <libime/pinyin/pinyinime.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace huixin {

namespace {

/// 一次最多枚举几种切法。切法指数上涨，只留最靠前的几种。
constexpr std::size_t kMaxSplits = 8;

/// 语言模型单字分的线性映射：-8 分以下算 0，-2 分以上算 1。
/// 实测 `中国` -2.84、`吉安` -5.65、生僻词低于 -7。
constexpr double kFrequencyLow = -8.0;
constexpr double kFrequencyHigh = -2.0;

/// 切法里的音节用撇号连起来交给词库编码。
std::string joinSyllables(const std::vector<std::string> &syllables) {
    std::string joined;
    for (const auto &syllable : syllables) {
        if (!joined.empty()) {
            joined.push_back(kKeySeparator);
        }
        joined += syllable;
    }
    return joined;
}

} // namespace

std::vector<std::vector<std::string>>
syllableSplits(std::string_view keys, std::size_t limit) {
    std::vector<std::vector<std::string>> out;
    if (keys.empty() || limit == 0) {
        return out;
    }
    std::vector<std::string> current;
    std::function<void(std::size_t)> walk = [&](std::size_t pos) {
        if (out.size() >= limit) {
            return;
        }
        if (pos == keys.size()) {
            out.push_back(current);
            return;
        }
        // 长音节优先，先到的切法与其它规则里「jian 切 jian」一致。
        const std::size_t maxLen = std::min<std::size_t>(6, keys.size() - pos);
        for (std::size_t len = maxLen; len >= 1; --len) {
            const std::string piece(keys.substr(pos, len));
            if (!Corrector::isPinyinSyllable(piece)) {
                continue;
            }
            current.push_back(piece);
            walk(pos + len);
            current.pop_back();
            if (out.size() >= limit) {
                return;
            }
        }
    };
    walk(0);
    return out;
}

std::vector<SmartForm> dictionaryForms(const libime::PinyinIME &ime,
                                       std::string_view keys,
                                       std::size_t maxWords) {
    std::vector<SmartForm> out;
    const auto *dict = ime.dict();
    if (dict == nullptr || keys.empty() || maxWords == 0) {
        return out;
    }
    const auto splits = syllableSplits(keys, kMaxSplits);
    std::unordered_set<std::string> seen;
    for (std::size_t index = 0; index < splits.size(); ++index) {
        const std::string joined = joinSyllables(splits[index]);
        std::vector<char> encoded;
        try {
            encoded = libime::PinyinEncoder::encodeFullPinyin(joined);
        } catch (const std::exception &) {
            continue;
        }
        dict->matchWords(
            encoded.data(), encoded.size(),
            [&out, &seen, &joined, maxWords,
             canonical = index == 0](std::string_view, std::string_view word,
                                     float) {
                if (out.size() >= maxWords) {
                    return false;
                }
                std::string text(word);
                std::size_t chars = 0;
                bool ascii = false;
                for (const char c : text) {
                    const auto lead = static_cast<unsigned char>(c);
                    if ((lead & 0xC0) == 0x80) {
                        continue;
                    }
                    ++chars;
                    if (lead < 0x80) {
                        ascii = true;
                    }
                }
                // 与上下文补词同一口径：只收 2–4 个汉字的词形。
                if (chars < 2 || chars > 4 || ascii) {
                    return true;
                }
                if (!seen.insert(text).second) {
                    return true;
                }
                SmartForm form;
                form.text = std::move(text);
                form.pinyin = joined;
                form.canonical = canonical;
                out.push_back(std::move(form));
                return true;
            });
    }
    return out;
}

double languageModelFrequency(const libime::PinyinIME &ime,
                              std::string_view word) {
    const auto *model = ime.model();
    if (model == nullptr || word.empty()) {
        return 0.0;
    }
    const float score = model->singleWordScore(word);
    if (!std::isfinite(score)) {
        return 0.0;
    }
    const double value = (static_cast<double>(score) - kFrequencyLow) /
                         (kFrequencyHigh - kFrequencyLow);
    return std::clamp(value, 0.0, 1.0);
}

std::string smartPreedit(std::string_view preedit) {
    if (preedit.empty()) {
        return {};
    }
    std::string out(preedit);
    out += kSmartPreeditMark;
    return out;
}

void SmartController::reset() {
    active_ = false;
    words_.clear();
    keys_.clear();
    lastAction_ = Clock::time_point{};
    enteredAt_ = Clock::time_point{};
}

std::vector<SmartWord> SmartController::buildSet(const SmartInput &input) const {
    std::vector<SmartWord> out;
    if (input.keys.empty() || input.main.empty()) {
        return out;
    }
    std::unordered_set<std::string> mainSet(input.main.begin(),
                                            input.main.end());
    struct Entry {
        double learned = 0.0;
        double context = 0.0;
        double frequency = 0.0;
        double similarity = 0.0;
        std::string source;
    };
    std::unordered_map<std::string, Entry> merged;
    std::vector<std::string> order;
    const auto ensure = [&merged, &order,
                         &mainSet](const std::string &text) -> Entry * {
        // 主候选已有的词不重复收；空词也不要。
        if (text.empty() || mainSet.count(text) != 0) {
            return nullptr;
        }
        auto [iter, fresh] = merged.try_emplace(text);
        if (fresh) {
            order.push_back(text);
        }
        return &iter->second;
    };

    // 学过与置顶：权重已归一到 [0,1]，取最大值。
    if (sources_.learned) {
        for (const auto &target : sources_.learned(input.keys)) {
            Entry *entry = ensure(target);
            if (entry == nullptr) {
                continue;
            }
            const double weight =
                sources_.weight ? sources_.weight(input.keys, target) : 1.0;
            if (weight > entry->learned) {
                entry->learned = std::clamp(weight, 0.0, 1.0);
                entry->source = "learn";
            }
        }
    }
    if (sources_.retop) {
        const std::string target = sources_.retop(input.keys);
        if (Entry *entry = ensure(target)) {
            entry->learned = 1.0;
            entry->source = "retop";
        }
    }

    // 上下文：次数按本次最强搭配归一，只收打得出来的词。
    if (sources_.predict && !input.context.empty()) {
        const auto rows = sources_.predict(input.context);
        std::uint64_t maxCount = 0;
        for (const auto &row : rows) {
            maxCount = std::max(maxCount, row.count);
        }
        if (maxCount > 0) {
            for (const auto &row : rows) {
                if (sources_.compatible &&
                    !sources_.compatible(row.word, input.keys)) {
                    continue;
                }
                Entry *entry = ensure(row.word);
                if (entry == nullptr) {
                    continue;
                }
                const double value =
                    static_cast<double>(row.count) /
                    static_cast<double>(maxCount);
                if (value > entry->context) {
                    entry->context = value;
                    if (entry->source.empty()) {
                        entry->source = "context";
                    }
                }
            }
        }
    }

    // 同键词形：简拼/全拼切分变体与词频靠前但主候选没排进来的词。
    if (sources_.forms) {
        for (const auto &form : sources_.forms(input.keys)) {
            Entry *entry = ensure(form.text);
            if (entry == nullptr) {
                continue;
            }
            double frequency = form.frequency;
            if (sources_.frequency) {
                frequency = std::max(frequency, sources_.frequency(form.text));
            }
            entry->frequency =
                std::max(entry->frequency, std::clamp(frequency, 0.0, 1.0));
            // 整串读法与按键一致是 1；切分变体（`ji'an` 对 `jian`）是 0.5。
            const double similarity =
                stripKeySeparators(form.pinyin) == input.keys ? 1.0 : 0.5;
            entry->similarity = std::max(entry->similarity, similarity);
            if (entry->source.empty()) {
                entry->source = form.canonical ? "freq" : "split";
            }
        }
    }

    for (const auto &text : order) {
        Entry &entry = merged[text];
        // 学习与上下文来的词不带词形信息，能整串打出来就给半档相似度。
        if (entry.similarity <= 0.0 && sources_.compatible &&
            sources_.compatible(text, input.keys)) {
            entry.similarity = 0.5;
        }
        SmartWord word;
        word.text = text;
        word.source = entry.source;
        word.score = kSmartLearnedWeight * entry.learned +
                     kSmartContextWeight * entry.context +
                     kSmartFrequencyWeight * entry.frequency +
                     kSmartSimilarityWeight * entry.similarity;
        out.push_back(std::move(word));
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const SmartWord &a, const SmartWord &b) {
                         return a.score > b.score;
                     });
    if (out.size() > kSmartMaxWords) {
        out.resize(kSmartMaxWords);
    }
    return out;
}

bool SmartController::handleUp(const SmartInput &input,
                               Clock::time_point now) {
    // 已在备用模式：`↑` 不再往上切，键仍归输入法。
    if (active_) {
        return true;
    }
    if (input.keys.empty() || input.main.empty()) {
        return true;
    }
    // 翻过页才进，或停手够久；键一律吞掉。
    if (!input.paged && now - lastAction_ < kSmartIdleTrigger) {
        return true;
    }
    auto words = buildSet(input);
    if (words.empty()) {
        return true;
    }
    words_ = std::move(words);
    keys_ = input.keys;
    active_ = true;
    enteredAt_ = now;
    lastAction_ = now;
    return true;
}

bool SmartController::handleDown() {
    if (active_) {
        leave();
    }
    return true;
}

bool SmartController::tick(Clock::time_point now) {
    if (!active_) {
        return false;
    }
    if (now - lastAction_ >= kSmartIdleTimeout) {
        leave();
        return true;
    }
    return false;
}

bool SmartController::leave() {
    const bool was = active_;
    active_ = false;
    words_.clear();
    keys_.clear();
    return was;
}

} // namespace huixin
