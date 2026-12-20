#include "vmenu.h"

#include "platform.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <string>
#include <string_view>
#include <utility>

namespace huixin {

namespace {

bool isBlank(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

std::string_view trim(std::string_view text) {
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && isBlank(text[begin])) {
        ++begin;
    }
    while (end > begin && isBlank(text[end - 1])) {
        --end;
    }
    return text.substr(begin, end - begin);
}

bool contains(const std::vector<std::string> &list, std::string_view value) {
    return std::find(list.begin(), list.end(), value) != list.end();
}

/// 公历日期，天数换算用 Howard Hinnant 的 civil/days 算法，避开平台时间函数。
struct CivilDate {
    int year = 1970;
    unsigned month = 1;
    unsigned day = 1;
};

long long daysFromCivil(int year, unsigned month, unsigned day) {
    year -= month <= 2;
    const int era = (year >= 0 ? year : year - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(year - era * 400);
    const unsigned doy =
        (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return static_cast<long long>(era) * 146097 +
           static_cast<long long>(doe) - 719468;
}

CivilDate civilFromDays(long long z) {
    z += 719468;
    const long long era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe =
        (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const long long year = static_cast<long long>(yoe) + era * 400;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    const unsigned day = doy - (153 * mp + 2) / 5 + 1;
    const unsigned month = mp + (mp < 10 ? 3 : -9);
    return CivilDate{static_cast<int>(year + (month <= 2)), month, day};
}

} // namespace

const std::vector<std::string> &vmenuCategoryLabels() {
    static const std::vector<std::string> labels = {
        "颜文字", "表情", "特殊符号", "短语", "常用日期"};
    return labels;
}

bool isValidVMenuCategory(int category) {
    return category >= 0 && category < kVMenuCategoryCount;
}

std::string defaultKaomojiPath() { return defaultDataFile("kaomoji.tsv"); }

bool KaomojiTable::load(const std::string &path) {
    texts_.clear();
    badLines_ = 0;
    enabled_ = false;
    if (path.empty()) {
        return false;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return false;
    }
    std::string line;
    while (std::getline(in, line)) {
        const std::string_view trimmed = trim(line);
        if (trimmed.empty() || trimmed.front() == '#') {
            continue;
        }
        const auto tab = trimmed.find('\t');
        if (tab == std::string_view::npos) {
            ++badLines_;
            continue;
        }
        const std::string_view category = trim(trimmed.substr(0, tab));
        const std::string_view text = trim(trimmed.substr(tab + 1));
        if (category.empty() || text.empty()) {
            ++badLines_;
            continue;
        }
        if (!contains(texts_, text)) {
            texts_.emplace_back(text);
        }
    }
    enabled_ = !texts_.empty();
    return true;
}

std::vector<std::string> vmenuDateItems(
    std::chrono::system_clock::time_point now) {
    std::vector<std::string> out;
    const std::string iso = platform::formatLocalIso(now);
    int year = 0;
    int month = 0;
    int day = 0;
    if (std::sscanf(iso.c_str(), "%4d-%2d-%2d", &year, &month, &day) != 3 ||
        month < 1 || month > 12 || day < 1 || day > 31) {
        return out;
    }
    const long long today =
        daysFromCivil(year, static_cast<unsigned>(month),
                      static_cast<unsigned>(day));
    for (int offset = 1; offset <= 2; ++offset) {
        const CivilDate date = civilFromDays(today + offset);
        char isoText[32];
        std::snprintf(isoText, sizeof(isoText), "%04d-%02d-%02d",
                      date.year, static_cast<int>(date.month),
                      static_cast<int>(date.day));
        char cnText[48];
        std::snprintf(cnText, sizeof(cnText), "%d月%d日",
                      static_cast<int>(date.month),
                      static_cast<int>(date.day));
        out.emplace_back(isoText);
        out.emplace_back(cnText);
    }
    return out;
}

std::vector<std::string> vmenuItems(int category,
                                    const KaomojiTable &kaomoji,
                                    const EmojiTable *emoji,
                                    const PhraseTable *phrases,
                                    std::chrono::system_clock::time_point now) {
    std::vector<std::string> out;
    const auto push = [&out](std::string_view text) {
        if (text.empty() || contains(out, text)) {
            return;
        }
        out.emplace_back(text);
    };
    switch (static_cast<VMenuCategory>(category)) {
    case VMenuCategory::Kaomoji:
        for (const auto &text : kaomoji.texts()) {
            push(text);
        }
        break;
    case VMenuCategory::Emoji:
        if (emoji != nullptr) {
            for (const auto &text : emoji->emojiValues()) {
                push(text);
            }
        }
        break;
    case VMenuCategory::Symbols:
        if (emoji != nullptr) {
            for (const auto &text : emoji->symbolValues()) {
                push(text);
            }
        }
        break;
    case VMenuCategory::Phrases:
        if (phrases != nullptr && phrases->enabled()) {
            for (const auto &text : phrases->values()) {
                push(text);
            }
        }
        break;
    case VMenuCategory::Dates:
        for (auto &text : vmenuDateItems(now)) {
            push(text);
        }
        break;
    default:
        break;
    }
    return out;
}

} // namespace huixin
