#include "config.h"

#include "global_learner.h"
#include "platform.h"
#include "session_rank.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace huixin {

namespace {

bool parseBool(std::string_view text, bool &out) {
    std::string lower;
    lower.reserve(text.size());
    for (const char ch : text) {
        lower.push_back(static_cast<char>(
            ch >= 'A' && ch <= 'Z' ? ch - 'A' + 'a' : ch));
    }
    if (lower == "true" || lower == "1" || lower == "yes") {
        out = true;
        return true;
    }
    if (lower == "false" || lower == "0" || lower == "no") {
        out = false;
        return true;
    }
    return false;
}

bool parseDouble(std::string_view text, double &out) {
    if (text.empty()) {
        return false;
    }
    const std::string copy(text);
    char *end = nullptr;
    const double value = std::strtod(copy.c_str(), &end);
    if (end == copy.c_str() || end == nullptr || *end != '\0' ||
        !std::isfinite(value)) {
        return false;
    }
    out = value;
    return true;
}

std::string formatDouble(double value) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.2f", value);
    return buffer;
}

bool parseInt(std::string_view text, int &out) {
    if (text.empty()) {
        return false;
    }
    int value = 0;
    const auto *begin = text.data();
    const auto *end = begin + text.size();
    const auto result = std::from_chars(begin, end, value);
    if (result.ec != std::errc() || result.ptr != end) {
        return false;
    }
    out = value;
    return true;
}

std::string_view trim(std::string_view text) {
    while (!text.empty() &&
           (text.front() == ' ' || text.front() == '\t' ||
            text.front() == '\r' || text.front() == '\n')) {
        text.remove_prefix(1);
    }
    while (!text.empty() &&
           (text.back() == ' ' || text.back() == '\t' ||
            text.back() == '\r' || text.back() == '\n')) {
        text.remove_suffix(1);
    }
    return text;
}

const char *const kBoolKeys[] = {
    "DualTrack",   "Traditional", "Learning",   "Migration",
    "EventLog",    "ClearLearning", "ShowFullPinyin", "Punctuation",
    "SmartPunctuation", "Assoc", "Money", "SmartSet",
    "FuzzyZhiChiShi", "FuzzyNL", "FuzzyNasal", "FuzzyDelay", "TypoFix",
    "ProfCode",    "ProfMed",    "ProfLaw",
};

bool isBoolKey(std::string_view key) {
    for (const char *candidate : kBoolKeys) {
        if (key == candidate) {
            return true;
        }
    }
    return false;
}

struct IntRule {
    const char *key;
    int min;
    int max;
};

const IntRule kIntRules[] = {
    {"PageSize", kPageSizeMin, kPageSizeMax},
    {"RetopSeconds", kRetopSecondsMin, kRetopSecondsMax},
    {"SmartSetSeconds", kSmartSetSecondsMin, kSmartSetSecondsMax},
    {"GreedyDecayTime", kGreedyDecayTimeMin, kGreedyDecayTimeMax},
    {"GreedyDecayChars", kGreedyDecayCharsMin, kGreedyDecayCharsMax},
};

const IntRule *intRuleOf(std::string_view key) {
    for (const auto &rule : kIntRules) {
        if (key == rule.key) {
            return &rule;
        }
    }
    return nullptr;
}

bool knownKey(std::string_view key) {
    if (isBoolKey(key) || intRuleOf(key) != nullptr || key == "Shuangpin") {
        return true;
    }
    for (const auto &name : configKeyNames()) {
        if (key == name) {
            return true;
        }
    }
    return false;
}

std::string boolText(bool value) { return value ? "True" : "False"; }

const char *greedyDecayModeTextImpl(GreedyDecayType mode) {
    switch (mode) {
    case GreedyDecayType::time:
        return "time";
    case GreedyDecayType::chars:
        return "chars";
    case GreedyDecayType::off:
        break;
    }
    return "off";
}

bool parseGreedyDecayModeImpl(std::string_view text, GreedyDecayType &mode) {
    if (text == "off") {
        mode = GreedyDecayType::off;
        return true;
    }
    if (text == "time") {
        mode = GreedyDecayType::time;
        return true;
    }
    if (text == "chars") {
        mode = GreedyDecayType::chars;
        return true;
    }
    return false;
}

std::string shuangpinText(ShuangpinScheme scheme) {
    switch (scheme) {
    case ShuangpinScheme::flypy:
        return "flypy";
    case ShuangpinScheme::ms:
        return "ms";
    case ShuangpinScheme::abc:
        return "abc";
    case ShuangpinScheme::none:
        break;
    }
    return "none";
}

bool parseShuangpin(std::string_view text, ShuangpinScheme &out) {
    if (text == "none") {
        out = ShuangpinScheme::none;
        return true;
    }
    if (text == "flypy") {
        out = ShuangpinScheme::flypy;
        return true;
    }
    if (text == "ms") {
        out = ShuangpinScheme::ms;
        return true;
    }
    if (text == "abc") {
        out = ShuangpinScheme::abc;
        return true;
    }
    return false;
}

std::string *findValue(std::vector<ConfigEntry> &entries,
                       std::string_view key) {
    for (auto &entry : entries) {
        if (entry.key == key) {
            return &entry.value;
        }
    }
    return nullptr;
}

void setValue(std::vector<ConfigEntry> &entries, std::string_view key,
              std::string value) {
    if (std::string *slot = findValue(entries, key)) {
        *slot = std::move(value);
        return;
    }
    entries.push_back(ConfigEntry{std::string(key), std::move(value)});
}

} // namespace

const char *greedyDecayModeText(GreedyDecayType mode) {
    return greedyDecayModeTextImpl(mode);
}

bool parseGreedyDecayMode(std::string_view text, GreedyDecayType &mode) {
    return parseGreedyDecayModeImpl(text, mode);
}

const std::vector<std::string> &configKeyNames() {
    static const std::vector<std::string> keys = {
        "PageSize",      "DualTrack",        "RetopSeconds",
        "Learning",      "EventLog",         "ClearLearning",
        "Shuangpin",     "ShowFullPinyin",   "Traditional",
        "Punctuation",   "SmartPunctuation", "Assoc",
        "FuzzyZhiChiShi", "FuzzyNL",         "FuzzyNasal",
        "FuzzyDelay",     "TypoFix",
        "Migration",     "SmartSet",         "SmartSetSeconds",
        "ProfCode",      "ProfMed",          "ProfLaw",
        "Money",         "ContextWeight",
        "GreedyDecayMode", "GreedyDecayTime", "GreedyDecayChars",
    };
    return keys;
}

bool readConfigFile(const std::string &path,
                    std::vector<ConfigEntry> &entries) {
    entries.clear();
    std::string content;
    if (!platform::readTextFile(path, content)) {
        return false;
    }
    std::size_t start = 0;
    while (start <= content.size()) {
        const std::size_t newline = content.find('\n', start);
        const std::string_view raw =
            newline == std::string::npos
                ? std::string_view(content).substr(start)
                : std::string_view(content).substr(start, newline - start);
        const std::string_view line = trim(raw);
        if (!line.empty() && line.front() != '#') {
            const std::size_t equal = line.find('=');
            if (equal != std::string_view::npos) {
                const std::string_view key = trim(line.substr(0, equal));
                const std::string_view value = trim(line.substr(equal + 1));
                if (!key.empty()) {
                    entries.push_back(ConfigEntry{std::string(key),
                                                  std::string(value)});
                }
            }
        }
        if (newline == std::string::npos) {
            break;
        }
        start = newline + 1;
    }
    return true;
}

bool writeConfigFile(const std::string &path,
                     const std::vector<ConfigEntry> &entries) {
    std::string content;
    for (const auto &entry : entries) {
        content += entry.key;
        content += '=';
        content += entry.value;
        content += '\n';
    }
    return platform::writeTextFile(path, content, true);
}

bool sanitizeConfigEntry(std::string_view key, std::string &value) {
    if (isBoolKey(key)) {
        bool flag = false;
        if (!parseBool(value, flag)) {
            return false;
        }
        value = boolText(flag);
        return true;
    }
    if (key == "ContextWeight") {
        double number = 0.0;
        if (!parseDouble(value, number)) {
            return false;
        }
        value = formatDouble(
            std::clamp(number, kContextWeightMin, kContextWeightMax));
        return true;
    }
    if (key == "Shuangpin") {
        ShuangpinScheme scheme = ShuangpinScheme::none;
        if (!parseShuangpin(value, scheme)) {
            return false;
        }
        value = shuangpinText(scheme);
        return true;
    }
    if (key == "GreedyDecayMode") {
        GreedyDecayType mode = GreedyDecayType::chars;
        if (!parseGreedyDecayModeImpl(value, mode)) {
            mode = GreedyDecayType::chars;
        }
        value = greedyDecayModeTextImpl(mode);
        return true;
    }
    if (const IntRule *rule = intRuleOf(key)) {
        int number = 0;
        if (!parseInt(value, number)) {
            return false;
        }
        value = std::to_string(std::clamp(number, rule->min, rule->max));
        return true;
    }
    (void)knownKey(key);
    return true;
}

void sanitizeConfigEntries(std::vector<ConfigEntry> &entries) {
    std::vector<ConfigEntry> kept;
    kept.reserve(entries.size());
    for (auto &entry : entries) {
        if (sanitizeConfigEntry(entry.key, entry.value)) {
            kept.push_back(std::move(entry));
        }
    }
    entries = std::move(kept);
}

std::vector<ConfigEntry> coreConfigEntries(const CoreConfig &config) {
    std::vector<ConfigEntry> entries;
    entries.reserve(configKeyNames().size());
    setValue(entries, "PageSize", std::to_string(config.PageSize.value()));
    setValue(entries, "DualTrack", boolText(config.DualTrack.value()));
    setValue(entries, "RetopSeconds",
             std::to_string(config.RetopSeconds.value()));
    setValue(entries, "Learning", boolText(config.Learning.value()));
    setValue(entries, "Migration", boolText(config.Migration.value()));
    setValue(entries, "EventLog", boolText(config.EventLog.value()));
    setValue(entries, "ClearLearning",
             boolText(config.ClearLearning.value()));
    setValue(entries, "Shuangpin",
             shuangpinText(config.Shuangpin.value()));
    setValue(entries, "ShowFullPinyin",
             boolText(config.ShowFullPinyin.value()));
    setValue(entries, "Traditional", boolText(config.Traditional.value()));
    setValue(entries, "Punctuation", boolText(config.Punctuation.value()));
    setValue(entries, "SmartPunctuation",
             boolText(config.SmartPunctuation.value()));
    setValue(entries, "Assoc", boolText(config.Assoc.value()));
    setValue(entries, "Money", boolText(config.Money.value()));
    setValue(entries, "SmartSet", boolText(config.SmartSet.value()));
    setValue(entries, "SmartSetSeconds",
             std::to_string(config.SmartSetSeconds.value()));
    setValue(entries, "FuzzyZhiChiShi",
             boolText(config.FuzzyZhiChiShi.value()));
    setValue(entries, "FuzzyNL", boolText(config.FuzzyNL.value()));
    setValue(entries, "FuzzyNasal", boolText(config.FuzzyNasal.value()));
    setValue(entries, "FuzzyDelay", boolText(config.FuzzyDelay.value()));
    setValue(entries, "TypoFix", boolText(config.TypoFix.value()));
    setValue(entries, "ProfCode", boolText(config.ProfCode.value()));
    setValue(entries, "ProfMed", boolText(config.ProfMed.value()));
    setValue(entries, "ProfLaw", boolText(config.ProfLaw.value()));
    setValue(entries, "ContextWeight",
             formatDouble(config.ContextWeight.value()));
    setValue(entries, "GreedyDecayMode",
             greedyDecayModeTextImpl(config.GreedyDecayMode.value()));
    setValue(entries, "GreedyDecayTime",
             std::to_string(config.GreedyDecayTime.value()));
    setValue(entries, "GreedyDecayChars",
             std::to_string(config.GreedyDecayChars.value()));
    return entries;
}

void applyConfigEntries(CoreConfig &config,
                        const std::vector<ConfigEntry> &entries) {
    for (const auto &entry : entries) {
        std::string value = entry.value;
        if (!sanitizeConfigEntry(entry.key, value)) {
            continue;
        }
        bool flag = false;
        int number = 0;
        double real = 0.0;
        ShuangpinScheme scheme = ShuangpinScheme::none;
        GreedyDecayType mode = GreedyDecayType::chars;
        if (entry.key == "PageSize" && parseInt(value, number)) {
            config.PageSize.setValue(number);
        } else if (entry.key == "RetopSeconds" && parseInt(value, number)) {
            config.RetopSeconds.setValue(number);
        } else if (entry.key == "SmartSetSeconds" && parseInt(value, number)) {
            config.SmartSetSeconds.setValue(number);
        } else if (entry.key == "GreedyDecayTime" &&
                   parseInt(value, number)) {
            config.GreedyDecayTime.setValue(number);
        } else if (entry.key == "GreedyDecayChars" &&
                   parseInt(value, number)) {
            config.GreedyDecayChars.setValue(number);
        } else if (entry.key == "ContextWeight" &&
                   parseDouble(value, real)) {
            config.ContextWeight.setValue(real);
        } else if (entry.key == "GreedyDecayMode" &&
                   parseGreedyDecayModeImpl(value, mode)) {
            config.GreedyDecayMode.setValue(mode);
        } else if (entry.key == "Shuangpin" &&
                   parseShuangpin(value, scheme)) {
            config.Shuangpin.setValue(scheme);
        } else if (parseBool(value, flag)) {
            if (entry.key == "DualTrack") {
                config.DualTrack.setValue(flag);
            } else if (entry.key == "Traditional") {
                config.Traditional.setValue(flag);
            } else if (entry.key == "Learning") {
                config.Learning.setValue(flag);
            } else if (entry.key == "Migration") {
                config.Migration.setValue(flag);
            } else if (entry.key == "EventLog") {
                config.EventLog.setValue(flag);
            } else if (entry.key == "ClearLearning") {
                config.ClearLearning.setValue(flag);
            } else if (entry.key == "ShowFullPinyin") {
                config.ShowFullPinyin.setValue(flag);
            } else if (entry.key == "Punctuation") {
                config.Punctuation.setValue(flag);
            } else if (entry.key == "SmartPunctuation") {
                config.SmartPunctuation.setValue(flag);
            } else if (entry.key == "Assoc") {
                config.Assoc.setValue(flag);
            } else if (entry.key == "Money") {
                config.Money.setValue(flag);
            } else if (entry.key == "SmartSet") {
                config.SmartSet.setValue(flag);
            } else if (entry.key == "FuzzyZhiChiShi") {
                config.FuzzyZhiChiShi.setValue(flag);
            } else if (entry.key == "FuzzyNL") {
                config.FuzzyNL.setValue(flag);
            } else if (entry.key == "FuzzyNasal") {
                config.FuzzyNasal.setValue(flag);
            } else if (entry.key == "FuzzyDelay") {
                config.FuzzyDelay.setValue(flag);
            } else if (entry.key == "TypoFix") {
                config.TypoFix.setValue(flag);
            } else if (entry.key == "ProfCode") {
                config.ProfCode.setValue(flag);
            } else if (entry.key == "ProfMed") {
                config.ProfMed.setValue(flag);
            } else if (entry.key == "ProfLaw") {
                config.ProfLaw.setValue(flag);
            }
        }
    }
}

bool loadConfig(CoreConfig &config, const std::string &path) {
    if (path.empty()) {
        return false;
    }
    std::vector<ConfigEntry> entries;
    if (!readConfigFile(path, entries)) {
        return false;
    }
    sanitizeConfigEntries(entries);
    applyConfigEntries(config, entries);
    return true;
}

bool saveConfig(const CoreConfig &config, const std::string &path) {
    if (path.empty()) {
        return false;
    }
    return writeConfigFile(path, coreConfigEntries(config));
}

std::size_t clearLearningData(CoreConfig &config, GlobalLearner &learner) {
    const std::size_t removed = learner.clear();
    config.ClearLearning.setValue(false);
    return removed;
}

} // namespace huixin
