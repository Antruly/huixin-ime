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
    return huixin::configKeyNames();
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
           canonical == "FuzzyDelay" || canonical == "TypoFix" ||
           canonical == "Migration" || canonical == "SmartSet" ||
           canonical == "ProfCode" || canonical == "ProfMed" ||
           canonical == "ProfLaw" || canonical == "Money";
}

} // namespace huixin_cli
