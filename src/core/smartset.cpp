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
    if (!input.paged && now - lastAction_ < idleTrigger_) {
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

namespace {

void appendJsonString(std::string &out, std::string_view text) {
    out.push_back('"');
    for (const unsigned char c : text) {
        switch (c) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\b':
            out += "\\b";
            break;
        case '\f':
            out += "\\f";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (c < 0x20) {
                static const char hex[] = "0123456789abcdef";
                out += "\\u00";
                out.push_back(hex[(c >> 4) & 0x0f]);
                out.push_back(hex[c & 0x0f]);
            } else {
                out.push_back(static_cast<char>(c));
            }
            break;
        }
    }
    out.push_back('"');
}

} // namespace

std::string smartAltMessage(std::string_view keys, std::string_view preedit,
                            const std::vector<SmartWord> &words,
                            int caretX, int caretY, int caretW, int caretH,
                            bool visible) {
    std::string out = "alt {\"keys\":";
    appendJsonString(out, keys);
    out += ",\"preedit\":";
    appendJsonString(out, preedit);
    out += ",\"items\":[";
    if (visible) {
        for (std::size_t i = 0; i < words.size(); ++i) {
            if (i > 0) {
                out.push_back(',');
            }
            const std::string number = std::to_string(i + 1);
            out += "{\"i\":";
            out += number;
            out += ",\"text\":";
            appendJsonString(out, words[i].text);
            out += ",\"label\":";
            appendJsonString(out, std::string(kSmartBadge) + number);
            out.push_back('}');
        }
    }
    out += "],\"caret\":{\"x\":";
    out += std::to_string(caretX);
    out += ",\"y\":";
    out += std::to_string(caretY);
    out += ",\"w\":";
    out += std::to_string(caretW);
    out += ",\"h\":";
    out += std::to_string(caretH);
    out += "},\"visible\":";
    out += visible ? "true" : "false";
    out.push_back('}');
    return out;
}

std::optional<int> parseAltPickCommand(std::string_view line) {
    auto isSpace = [](char c) {
        return c == ' ' || c == '\t' || c == '\r' || c == '\n';
    };
    while (!line.empty() && isSpace(line.front())) {
        line.remove_prefix(1);
    }
    while (!line.empty() && isSpace(line.back())) {
        line.remove_suffix(1);
    }
    constexpr std::string_view kPrefix = "alt_pick";
    if (line.size() <= kPrefix.size() ||
        line.substr(0, kPrefix.size()) != kPrefix ||
        !isSpace(line[kPrefix.size()])) {
        return std::nullopt;
    }
    line.remove_prefix(kPrefix.size());
    while (!line.empty() && isSpace(line.front())) {
        line.remove_prefix(1);
    }
    if (line.empty() || line.size() > 4) {
        return std::nullopt;
    }
    int value = 0;
    for (const char c : line) {
        if (c < '0' || c > '9') {
            return std::nullopt;
        }
        value = value * 10 + (c - '0');
    }
    if (value <= 0) {
        return std::nullopt;
    }
    return value;
}

namespace {

bool isPanelSpace(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

std::string_view trimPanel(std::string_view text) {
    while (!text.empty() && isPanelSpace(text.front())) {
        text.remove_prefix(1);
    }
    while (!text.empty() && isPanelSpace(text.back())) {
        text.remove_suffix(1);
    }
    return text;
}

/// 取出 `name {...}` 里的 JSON 部分；不是该命令返回 false。
bool panelCommandRest(std::string_view line, std::string_view name,
                      std::string_view &rest) {
    line = trimPanel(line);
    if (line.size() <= name.size() ||
        line.substr(0, name.size()) != name ||
        !isPanelSpace(line[name.size()])) {
        return false;
    }
    rest = trimPanel(line.substr(name.size() + 1));
    return !rest.empty();
}

int hexDigit(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

bool parseHex4(std::string_view text, std::size_t &pos, std::uint32_t &out) {
    if (pos + 4 > text.size()) {
        return false;
    }
    std::uint32_t value = 0;
    for (int i = 0; i < 4; ++i) {
        const int digit = hexDigit(text[pos + static_cast<std::size_t>(i)]);
        if (digit < 0) {
            return false;
        }
        value = (value << 4) | static_cast<std::uint32_t>(digit);
    }
    pos += 4;
    out = value;
    return true;
}

void appendUtf8(std::string &out, std::uint32_t code) {
    if (code < 0x80) {
        out.push_back(static_cast<char>(code));
    } else if (code < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (code >> 6)));
        out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
    } else if (code < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (code >> 12)));
        out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (code >> 18)));
        out.push_back(static_cast<char>(0x80 | ((code >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
    }
}

/// 读一个 JSON 字符串字面量，pos 指向起始引号。
bool parseJsonStringAt(std::string_view text, std::size_t &pos,
                       std::string &out) {
    if (pos >= text.size() || text[pos] != '"') {
        return false;
    }
    ++pos;
    out.clear();
    while (pos < text.size()) {
        const char c = text[pos++];
        if (c == '"') {
            return true;
        }
        if (static_cast<unsigned char>(c) < 0x20) {
            return false;
        }
        if (c != '\\') {
            out.push_back(c);
            continue;
        }
        if (pos >= text.size()) {
            return false;
        }
        const char escape = text[pos++];
        switch (escape) {
        case '"':
            out.push_back('"');
            break;
        case '\\':
            out.push_back('\\');
            break;
        case '/':
            out.push_back('/');
            break;
        case 'b':
            out.push_back('\b');
            break;
        case 'f':
            out.push_back('\f');
            break;
        case 'n':
            out.push_back('\n');
            break;
        case 'r':
            out.push_back('\r');
            break;
        case 't':
            out.push_back('\t');
            break;
        case 'u': {
            std::uint32_t code = 0;
            if (!parseHex4(text, pos, code)) {
                return false;
            }
            if (code >= 0xD800 && code <= 0xDBFF) {
                // 代理对：后面必须紧跟低代理。
                if (pos + 1 >= text.size() || text[pos] != '\\' ||
                    text[pos + 1] != 'u') {
                    return false;
                }
                pos += 2;
                std::uint32_t low = 0;
                if (!parseHex4(text, pos, low) || low < 0xDC00 ||
                    low > 0xDFFF) {
                    return false;
                }
                code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
            } else if (code >= 0xDC00 && code <= 0xDFFF) {
                return false;
            }
            appendUtf8(out, code);
            break;
        }
        default:
            return false;
        }
    }
    return false;
}

/// 从单层 JSON 对象里取一个字符串字段，格式不合法返回 nullopt。
std::optional<std::string> jsonStringField(std::string_view json,
                                           std::string_view field) {
    json = trimPanel(json);
    if (json.size() < 2 || json.front() != '{' || json.back() != '}') {
        return std::nullopt;
    }
    std::size_t pos = 1;
    std::optional<std::string> result;
    for (;;) {
        while (pos < json.size() && isPanelSpace(json[pos])) {
            ++pos;
        }
        if (pos >= json.size()) {
            return std::nullopt;
        }
        if (json[pos] == '}') {
            if (pos + 1 != json.size()) {
                return std::nullopt;
            }
            return result;
        }
        std::string key;
        if (!parseJsonStringAt(json, pos, key)) {
            return std::nullopt;
        }
        while (pos < json.size() && isPanelSpace(json[pos])) {
            ++pos;
        }
        if (pos >= json.size() || json[pos] != ':') {
            return std::nullopt;
        }
        ++pos;
        while (pos < json.size() && isPanelSpace(json[pos])) {
            ++pos;
        }
        std::string value;
        if (!parseJsonStringAt(json, pos, value)) {
            return std::nullopt;
        }
        if (key == field && !result) {
            result = std::move(value);
        }
        while (pos < json.size() && isPanelSpace(json[pos])) {
            ++pos;
        }
        if (pos >= json.size()) {
            return std::nullopt;
        }
        if (json[pos] == ',') {
            ++pos;
            continue;
        }
        if (json[pos] == '}') {
            if (pos + 1 != json.size()) {
                return std::nullopt;
            }
            return result;
        }
        return std::nullopt;
    }
}

} // namespace

std::optional<std::string> parsePanelCommitCommand(std::string_view line) {
    std::string_view rest;
    if (!panelCommandRest(line, "commit", rest)) {
        return std::nullopt;
    }
    return jsonStringField(rest, "text");
}

std::optional<std::string> parsePanelKeyCommand(std::string_view line) {
    std::string_view rest;
    if (!panelCommandRest(line, "key", rest)) {
        return std::nullopt;
    }
    auto sym = jsonStringField(rest, "sym");
    if (!sym || sym->empty()) {
        return std::nullopt;
    }
    return sym;
}

} // namespace huixin
