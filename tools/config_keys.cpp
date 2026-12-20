#include "config_keys.h"

#include <charconv>
#include <system_error>

namespace huixin_cli {

namespace {

std::string lower(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char ch : text) {
        out.push_back(static_cast<char>(
            ch >= 'A' && ch <= 'Z' ? ch - 'A' + 'a' : ch));
    }
    return out;
}

bool parseBoolImpl(std::string_view text, bool &out, bool allowYesNo) {
    const std::string name = lower(text);
    if (name == "true" || name == "1") {
        out = true;
        return true;
    }
    if (name == "false" || name == "0") {
        out = false;
        return true;
    }
    if (allowYesNo && name == "yes") {
        out = true;
        return true;
    }
    if (allowYesNo && name == "no") {
        out = false;
        return true;
    }
    return false;
}

} // namespace

const std::vector<std::string> &configKeys() {
    static const std::vector<std::string> keys = {
        "PageSize",      "DualTrack",        "RetopSeconds",
        "Learning",      "EventLog",         "ClearLearning",
        "Shuangpin",     "ShowFullPinyin",   "Traditional",
        "Punctuation",
        "SmartPunctuation",
        "Assoc",         "FuzzyZhiChiShi",   "FuzzyNL",
        "FuzzyNasal",    "Migration",        "SmartSet",
        "SmartSetSeconds", "ProfCode",       "ProfMed",
        "ProfLaw",       "Money",
    };
    return keys;
}

std::string normalizeKey(std::string_view key) {
    std::string out;
    out.reserve(key.size());
    for (const char ch : key) {
        if (ch == '-' || ch == '_') {
            continue;
        }
        out.push_back(static_cast<char>(
            ch >= 'A' && ch <= 'Z' ? ch - 'A' + 'a' : ch));
    }
    return out;
}

std::string canonicalKey(std::string_view key) {
    const std::string name = normalizeKey(key);
    for (const auto &candidate : configKeys()) {
        if (normalizeKey(candidate) == name) {
            return candidate;
        }
    }
    return {};
}

bool parseBool(std::string_view text, bool &out) {
    return parseBoolImpl(text, out, true);
}

bool parseBoolStrict(std::string_view text, bool &out) {
    return parseBoolImpl(text, out, false);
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

bool isBoolKey(std::string_view canonical) {
    return canonical == "DualTrack" || canonical == "Learning" ||
           canonical == "EventLog" || canonical == "ClearLearning" ||
           canonical == "ShowFullPinyin" || canonical == "Punctuation" ||
           canonical == "Traditional" ||
           canonical == "SmartPunctuation" ||
           canonical == "Assoc" || canonical == "FuzzyZhiChiShi" ||
           canonical == "FuzzyNL" || canonical == "FuzzyNasal" ||
           canonical == "Migration" || canonical == "SmartSet" ||
           canonical == "ProfCode" || canonical == "ProfMed" ||
           canonical == "ProfLaw" || canonical == "Money";
}

bool readKeyValue(const huixin::HuixinConfig &config, std::string_view key,
                  std::string &out) {
    const std::string name = canonicalKey(key);
    if (name.empty()) {
        return false;
    }
    if (name == "PageSize") {
        out = std::to_string(config.PageSize.value());
        return true;
    }
    if (name == "RetopSeconds") {
        out = std::to_string(config.RetopSeconds.value());
        return true;
    }
    if (name == "SmartSetSeconds") {
        out = std::to_string(config.SmartSetSeconds.value());
        return true;
    }
    if (name == "Shuangpin") {
        switch (config.Shuangpin.value()) {
        case huixin::ShuangpinScheme::flypy:
            out = "flypy";
            return true;
        case huixin::ShuangpinScheme::ms:
            out = "ms";
            return true;
        case huixin::ShuangpinScheme::abc:
            out = "abc";
            return true;
        case huixin::ShuangpinScheme::none:
            out = "none";
            return true;
        }
        return false;
    }
    bool value = false;
    if (name == "DualTrack") {
        value = config.DualTrack.value();
    } else if (name == "Learning") {
        value = config.Learning.value();
    } else if (name == "Migration") {
        value = config.Migration.value();
    } else if (name == "EventLog") {
        value = config.EventLog.value();
    } else if (name == "ClearLearning") {
        value = config.ClearLearning.value();
    } else if (name == "ShowFullPinyin") {
        value = config.ShowFullPinyin.value();
    } else if (name == "Traditional") {
        value = config.Traditional.value();
    } else if (name == "Punctuation") {
        value = config.Punctuation.value();
    } else if (name == "SmartPunctuation") {
        value = config.SmartPunctuation.value();
    } else if (name == "Assoc") {
        value = config.Assoc.value();
    } else if (name == "FuzzyZhiChiShi") {
        value = config.FuzzyZhiChiShi.value();
    } else if (name == "FuzzyNL") {
        value = config.FuzzyNL.value();
    } else if (name == "FuzzyNasal") {
        value = config.FuzzyNasal.value();
    } else if (name == "SmartSet") {
        value = config.SmartSet.value();
    } else if (name == "ProfCode") {
        value = config.ProfCode.value();
    } else if (name == "ProfMed") {
        value = config.ProfMed.value();
    } else if (name == "ProfLaw") {
        value = config.ProfLaw.value();
    } else if (name == "Money") {
        value = config.Money.value();
    } else {
        return false;
    }
    out = value ? "true" : "false";
    return true;
}

} // namespace huixin_cli
