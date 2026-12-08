#include "shuangpin.h"

#include "correction.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>

namespace huixin {

namespace {

/// 韵母键 → 韵母。同一键在不同声母后可对应两个韵母：
/// 小鹤 x 既是 ia 也是 ua，s 既是 iong 也是 ong；微软 w 是 ia / ua。
/// decode 按表顺序逐个试，第一个能拼成合法音节的就是答案。
/// 内容与 libime 的 libime/pinyin/shuangpindata.h 一致：
/// SPMap_C_XIAOHE / SPMap_C_MS / SPMap_C_ABC。
struct FinalRule {
    char key;
    const char *final;
};

constexpr FinalRule kFlypyFinals[] = {
    {'a', "a"},   {'e', "e"},   {'i', "i"},    {'o', "o"},
    {'u', "u"},   {'d', "ai"},  {'j', "an"},   {'h', "ang"},
    {'c', "ao"},  {'w', "ei"},  {'f', "en"},   {'g', "eng"},
    {'x', "ia"},  {'m', "ian"}, {'l', "iang"}, {'n', "iao"},
    {'p', "ie"},  {'b', "in"},  {'k', "ing"},  {'s', "iong"},
    {'q', "iu"},  {'s', "ong"}, {'z', "ou"},   {'x', "ua"},
    {'k', "uai"}, {'r', "uan"}, {'l', "uang"}, {'t', "ue"},
    {'v', "ui"},  {'y', "un"},  {'o', "uo"},   {'t', "ve"},
    {'v', "v"},
};

constexpr FinalRule kMsFinals[] = {
    {'a', "a"},   {'e', "e"},   {'i', "i"},    {'o', "o"},
    {'u', "u"},   {'l', "ai"},  {'j', "an"},   {'h', "ang"},
    {'k', "ao"},  {'z', "ei"},  {'f', "en"},   {'g', "eng"},
    {'r', "er"},  {'w', "ia"},  {'m', "ian"},  {'d', "iang"},
    {'c', "iao"}, {'x', "ie"},  {'n', "in"},   {';', "ing"},
    {'s', "iong"}, {'q', "iu"}, {'s', "ong"},  {'b', "ou"},
    {'w', "ua"},  {'y', "uai"}, {'r', "uan"},  {'d', "uang"},
    {'t', "ue"},  {'v', "ui"},  {'p', "un"},   {'o', "uo"},
    {'v', "ve"},  {'y', "v"},
};

constexpr FinalRule kAbcFinals[] = {
    {'a', "a"},   {'e', "e"},   {'i', "i"},    {'o', "o"},
    {'u', "u"},   {'l', "ai"},  {'j', "an"},   {'h', "ang"},
    {'k', "ao"},  {'q', "ei"},  {'f', "en"},   {'g', "eng"},
    {'r', "er"},  {'d', "ia"},  {'w', "ian"},  {'t', "iang"},
    {'z', "iao"}, {'x', "ie"},  {'c', "in"},   {'y', "ing"},
    {'s', "iong"}, {'r', "iu"}, {'s', "ong"},  {'b', "ou"},
    {'d', "ua"},  {'c', "uai"}, {'p', "uan"},  {'t', "uang"},
    {'m', "ue"},  {'m', "ui"},  {'n', "un"},   {'o', "uo"},
    {'m', "ve"},  {'v', "v"},
};

/// 声母键。表里没有的单字母键就是它自己；a / e / o 在三套方案里
/// 都不是普通声母键，智能 ABC 的 zh / ch / sh 占的正是这三个。
struct InitialRule {
    char key;
    const char *initial;
};

constexpr InitialRule kFlypyInitials[] = {
    {'i', "ch"},
    {'u', "sh"},
    {'v', "zh"},
};

constexpr InitialRule kMsInitials[] = {
    {'i', "ch"},
    {'u', "sh"},
    {'v', "zh"},
};

constexpr InitialRule kAbcInitials[] = {
    {'a', "zh"},
    {'e', "ch"},
    {'v', "sh"},
};

/// 零声母表，两键或单键一组。
/// 与 SPMap_C_* 对得上：小鹤 a / e / o 打头；微软、智能 ABC 的
/// 两个键一律 o 打头，单字母按 a / e / o 直接成音节（智能 ABC 只有 o）。
/// 后面那几条「两键原样就是音节」（ai、er、oo）是 libime 构表时
/// shuangpinprofile.cpp 另外补的，为与它逐键一致一并收下。
struct ZeroRule {
    const char *keys;
    const char *syllable;
};

constexpr ZeroRule kFlypyZeros[] = {
    {"a", "a"},   {"aa", "a"},  {"ad", "ai"}, {"aj", "an"}, {"ah", "ang"},
    {"ac", "ao"}, {"ai", "ai"}, {"an", "an"}, {"ao", "ao"}, {"e", "e"},
    {"ee", "e"},  {"ew", "ei"}, {"ef", "en"}, {"eg", "eng"}, {"ei", "ei"},
    {"en", "en"}, {"er", "er"}, {"o", "o"},   {"oo", "o"},  {"ou", "ou"},
    {"oz", "ou"},
};

constexpr ZeroRule kMsZeros[] = {
    {"a", "a"},   {"e", "e"},   {"o", "o"},
    {"oa", "a"},  {"ol", "ai"}, {"oj", "an"}, {"oh", "ang"}, {"ok", "ao"},
    {"oe", "e"},  {"oz", "ei"}, {"of", "en"}, {"og", "eng"}, {"or", "er"},
    {"ob", "ou"},
    // 两键本身就是零声母音节时 libime 也收：ai、er 这些。
    {"ai", "ai"}, {"an", "an"}, {"ao", "ao"}, {"ei", "ei"}, {"en", "en"},
    {"er", "er"}, {"oo", "o"},
};

constexpr ZeroRule kAbcZeros[] = {
    {"o", "o"},   {"oo", "o"},  {"er", "er"},
    {"oa", "a"},  {"ol", "ai"}, {"oj", "an"}, {"oh", "ang"}, {"ok", "ao"},
    {"oe", "e"},  {"oq", "ei"}, {"of", "en"}, {"og", "eng"}, {"or", "er"},
    {"ob", "ou"},
};

template <typename T, std::size_t N>
constexpr std::size_t countOf(const T (&)[N]) {
    return N;
}

struct SchemeTable {
    const FinalRule *finals;
    std::size_t finalCount;
    const InitialRule *initials;
    std::size_t initialCount;
    const ZeroRule *zeros;
    std::size_t zeroCount;
};

/// 三张方案表：韵母、声母、零声母。None 位留空。
constexpr SchemeTable kFlypyTable = {
    kFlypyFinals, countOf(kFlypyFinals), kFlypyInitials,
    countOf(kFlypyInitials), kFlypyZeros, countOf(kFlypyZeros)};

constexpr SchemeTable kMsTable = {
    kMsFinals, countOf(kMsFinals), kMsInitials, countOf(kMsInitials),
    kMsZeros, countOf(kMsZeros)};

constexpr SchemeTable kAbcTable = {
    kAbcFinals, countOf(kAbcFinals), kAbcInitials, countOf(kAbcInitials),
    kAbcZeros, countOf(kAbcZeros)};

/// 下标是 Scheme 的值。
constexpr SchemeTable kTables[4] = {
    {nullptr, 0, nullptr, 0, nullptr, 0},
    kFlypyTable,
    kMsTable,
    kAbcTable,
};

const SchemeTable &tableOf(Scheme scheme) {
    return kTables[static_cast<std::size_t>(scheme)];
}

/// 声母键对应的声母。a / e / o 永远不是普通声母键，返回空串。
std::string initialOf(const SchemeTable &table, char key) {
    for (std::size_t i = 0; i < table.initialCount; ++i) {
        if (table.initials[i].key == key) {
            return table.initials[i].initial;
        }
    }
    if (key < 'a' || key > 'z' || key == 'a' || key == 'e' || key == 'o') {
        return {};
    }
    return std::string(1, key);
}

/// 零声母表里完全匹配的项；没有返回空。
std::string zeroOf(const SchemeTable &table, std::string_view keys) {
    for (std::size_t i = 0; i < table.zeroCount; ++i) {
        if (keys == table.zeros[i].keys) {
            return table.zeros[i].syllable;
        }
    }
    return {};
}

/// v / ve 只跟在 l、n 后面；j q x y 的 ü 走 u / ue 键，表里没有这一组。
bool spellable(std::string_view initial, std::string_view final) {
    if (final == "v" || final == "ve") {
        return initial == "l" || initial == "n";
    }
    return true;
}

} // namespace

bool decode(Scheme scheme, char first, char second, std::string &syllable) {
    syllable.clear();
    if (scheme == Scheme::None) {
        return false;
    }
    // 第一键只认 a–z；第二键除 a–z 外，微软的 ing 写在 ';' 上。
    if (first < 'a' || first > 'z') {
        return false;
    }
    if (second != ';' && (second < 'a' || second > 'z')) {
        return false;
    }
    if (second == ';' && scheme != Scheme::Ms) {
        return false;
    }

    const SchemeTable &table = tableOf(scheme);

    // 1) 零声母整对命中：ai = ad（小鹤）、a = oa（微软 / 智能 ABC）。
    const char keys[3] = {first, second, '\0'};
    if (std::string zero = zeroOf(table, keys); !zero.empty()) {
        syllable = std::move(zero);
        return true;
    }

    // 2) 声母 + 韵母。从零声母位打头的组合不在这里，已经走上面。
    const std::string initial = initialOf(table, first);
    if (initial.empty()) {
        return false;
    }
    for (std::size_t i = 0; i < table.finalCount; ++i) {
        if (table.finals[i].key != second) {
            continue;
        }
        const std::string_view final = table.finals[i].final;
        if (!spellable(initial, final)) {
            continue;
        }
        std::string built = initial + std::string(final);
        if (Corrector::isPinyinSyllable(built)) {
            syllable = std::move(built);
            return true;
        }
    }
    return false;
}

bool decodeSingle(Scheme scheme, char key, std::string &syllable) {
    syllable.clear();
    if (scheme == Scheme::None) {
        return false;
    }
    const char keys[2] = {key, '\0'};
    std::string single = zeroOf(tableOf(scheme), keys);
    if (single.empty() || single.size() != 1 || single.front() != key) {
        return false;
    }
    syllable = std::move(single);
    return true;
}

bool decodeInitial(Scheme scheme, char key, std::string &initial) {
    initial.clear();
    if (scheme == Scheme::None) {
        return false;
    }
    initial = initialOf(tableOf(scheme), key);
    return !initial.empty();
}

} // namespace huixin
