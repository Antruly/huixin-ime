#include "shuangpin.h"

#include "correction.h"

#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>

namespace huixin {

namespace {

/// 韵母键 → 韵母。同一个键在不同声母后面可能对应两个韵母
/// （小鹤的 x 既是 ia 也是 ua，s 既是 iong 也是 ong），所以按 key 存多行，
/// 解码时逐个试，第一个成立的就是答案。
/// 表内容与 libime 的 libime/pinyin/shuangpindata.h 一致：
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

/// 声母键。没列出来的单字母键就是它自己；a / e / o 在三套方案里都不是
/// 声母键，智能 ABC 的 zh / ch / sh 占的正是这三个。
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

/// 零声母音节：声母位打哪个字母、由哪个韵母键引出。
/// 依次是「音节、声母位字母、韵母」。与 libime 三张表的零声母项一致：
/// 小鹤、微软的 a / e / o 打头按韵母首字母归类，智能 ABC 一律 o 打头。
struct ZeroRule {
    const char *syllable;
    char marker;
    const char *final;
};

constexpr ZeroRule kFlypyZero[] = {
    {"a", 'a', "a"},     {"ai", 'a', "ai"},   {"an", 'a', "an"},
    {"ang", 'a', "ang"}, {"ao", 'a', "ao"},   {"e", 'e', "e"},
    {"ei", 'e', "ei"},   {"en", 'e', "en"},   {"eng", 'e', "eng"},
    {"er", 'e', "er"},   {"o", 'o', "o"},     {"ou", 'o', "ou"},
};

constexpr ZeroRule kMsZero[] = {
    {"a", 'a', "a"},     {"ai", 'a', "ai"},   {"an", 'a', "an"},
    {"ang", 'a', "ang"}, {"ao", 'a', "ao"},   {"e", 'e', "e"},
    {"ei", 'e', "ei"},   {"en", 'e', "en"},   {"eng", 'e', "eng"},
    {"er", 'e', "er"},   {"o", 'o', "o"},     {"ou", 'o', "ou"},
};

constexpr ZeroRule kAbcZero[] = {
    {"a", 'o', "a"},     {"ai", 'o', "ai"},   {"an", 'o', "an"},
    {"ang", 'o', "ang"}, {"ao", 'o', "ao"},   {"e", 'o', "e"},
    {"ei", 'o', "ei"},   {"en", 'o', "en"},   {"eng", 'o', "eng"},
    {"er", 'o', "er"},   {"o", 'o', "o"},     {"ou", 'o', "ou"},
};

/// 单键成音节的那几个键。小鹤、微软 a / o / e，智能 ABC 只剩 o。
constexpr char kFlypySingles[] = {'a', 'o', 'e'};
constexpr char kMsSingles[] = {'a', 'o', 'e'};
constexpr char kAbcSingles[] = {'o'};

template <typename T, std::size_t N>
constexpr std::size_t countOf(const T (&)[N]) {
    return N;
}

struct FinalTable {
    const FinalRule *rules;
    std::size_t count;
};

struct InitialTable {
    const InitialRule *rules;
    std::size_t count;
};

struct ZeroTable {
    const ZeroRule *rules;
    std::size_t count;
};

struct SingleTable {
    const char *keys;
    std::size_t count;
};

/// 下标是 Scheme 的值，None 位留空。
constexpr FinalTable kFinals[4] = {
    {nullptr, 0},
    {kFlypyFinals, countOf(kFlypyFinals)},
    {kMsFinals, countOf(kMsFinals)},
    {kAbcFinals, countOf(kAbcFinals)},
};

constexpr InitialTable kInitials[4] = {
    {nullptr, 0},
    {kFlypyInitials, countOf(kFlypyInitials)},
    {kMsInitials, countOf(kMsInitials)},
    {kAbcInitials, countOf(kAbcInitials)},
};

constexpr ZeroTable kZeros[4] = {
    {nullptr, 0},
    {kFlypyZero, countOf(kFlypyZero)},
    {kMsZero, countOf(kMsZero)},
    {kAbcZero, countOf(kAbcZero)},
};

constexpr SingleTable kSingles[4] = {
    {nullptr, 0},
    {kFlypySingles, countOf(kFlypySingles)},
    {kMsSingles, countOf(kMsSingles)},
    {kAbcSingles, countOf(kAbcSingles)},
};

std::size_t indexOf(Scheme scheme) {
    return static_cast<std::size_t>(scheme);
}

/// 声母键对应的声母。不是声母键返回空串；a / e / o 永远不是。
std::string initialOf(Scheme scheme, char key) {
    const auto &table = kInitials[indexOf(scheme)];
    for (std::size_t i = 0; i < table.count; ++i) {
        if (table.rules[i].key == key) {
            return table.rules[i].initial;
        }
    }
    if (key < 'a' || key > 'z' || key == 'a' || key == 'e' || key == 'o') {
        return {};
    }
    return std::string(1, key);
}

/// 这个键在这一套方案里是不是零声母的声母位。
bool isZeroMarker(Scheme scheme, char key) {
    const auto &table = kZeros[indexOf(scheme)];
    for (std::size_t i = 0; i < table.count; ++i) {
        if (table.rules[i].marker == key) {
            return true;
        }
    }
    return false;
}

/// 韵母键引出的零声母音节。按表顺序找第一个音节首字母与 marker 相符的。
std::string zeroByKey(Scheme scheme, char marker, char key) {
    const auto &table = kZeros[indexOf(scheme)];
    for (std::size_t i = 0; i < table.count; ++i) {
        if (table.rules[i].marker != marker) {
            continue;
        }
        const std::string_view final = table.rules[i].final;
        const auto &finals = kFinals[indexOf(scheme)];
        for (std::size_t j = 0; j < finals.count; ++j) {
            if (finals.rules[j].key == key && final == finals.rules[j].final) {
                return table.rules[i].syllable;
            }
        }
    }
    return {};
}

/// 两键原样就是一个合法音节：小鹤、微软的 er / ou / en 这类。
bool literalPair(Scheme scheme, char first, char second) {
    if (!isZeroMarker(scheme, first) && first != 'e') {
        // 智能 ABC 的 er：e 是 ch 的键，ch + er 拼不出来，原样收下。
        if (scheme != Scheme::Abc || first != 'e') {
            return false;
        }
    }
    const char pair[3] = {first, second, '\0'};
    return Corrector::isPinyinSyllable(pair);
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

    // 1) 声母 + 韵母。y / w 与 j q x 的写法靠音节表兜底：
    //    y + e 是 ye，y + ie 拼成 yie 不成立，自然落到下一个韵母或回退。
    const std::string initial = initialOf(scheme, first);
    if (!initial.empty()) {
        const auto &finals = kFinals[indexOf(scheme)];
        for (std::size_t i = 0; i < finals.count; ++i) {
            if (finals.rules[i].key != second) {
                continue;
            }
            std::string built = initial + finals.rules[i].final;
            if (Corrector::isPinyinSyllable(built)) {
                syllable = std::move(built);
                return true;
            }
        }
        // 声母键打出来的两键也可能本身就是完整音节以外的组合，回退。
        return false;
    }

    // 2) 零声母：ai = ad，er = er。
    if (isZeroMarker(scheme, first)) {
        std::string zero = zeroByKey(scheme, first, second);
        if (!zero.empty()) {
            syllable = std::move(zero);
            return true;
        }
    }

    // 3) 原样就是一个音节：er / ou / ai 这些。
    if (literalPair(scheme, first, second)) {
        syllable.assign(2, '\0');
        syllable[0] = first;
        syllable[1] = second;
        return true;
    }
    return false;
}

bool decodeSingle(Scheme scheme, char key, std::string &syllable) {
    syllable.clear();
    if (scheme == Scheme::None) {
        return false;
    }
    const auto &singles = kSingles[indexOf(scheme)];
    for (std::size_t i = 0; i < singles.count; ++i) {
        if (singles.keys[i] == key) {
            syllable.assign(1, key);
            return true;
        }
    }
    return false;
}

bool encode(Scheme scheme, std::string_view syllable, std::string &keys) {
    keys.clear();
    if (scheme == Scheme::None || syllable.empty()) {
        return false;
    }
    if (decodeSingle(scheme, syllable.front(), keys) &&
        syllable.size() == 1 && keys == syllable) {
        return true;
    }
    keys.clear();
    // 空间很小：26 个声母键 × 27 个韵母键。逐对试 decode，比维护反向表可靠。
    static constexpr char kFirstKeys[] = "abcdefghijklmnopqrstuvwxyz";
    static constexpr char kSecondKeys[] = "abcdefghijklmnopqrstuvwxyz;";
    std::string decoded;
    for (const char first : kFirstKeys) {
        for (const char second : kSecondKeys) {
            if (decode(scheme, first, second, decoded) && decoded == syllable) {
                keys.assign(1, first);
                keys.push_back(second);
                return true;
            }
        }
    }
    // 智能 ABC 的 er 走字面分支，decode 已经覆盖；单字母音节也已被上面挡住。
    return false;
}

bool schemeFromName(std::string_view name, Scheme &scheme) {
    std::string lower;
    lower.reserve(name.size());
    for (const char ch : name) {
        lower.push_back(static_cast<char>(
            ch >= 'A' && ch <= 'Z' ? ch - 'A' + 'a' : ch));
    }
    if (lower.empty() || lower == "none") {
        scheme = Scheme::None;
        return true;
    }
    if (lower == "flypy") {
        scheme = Scheme::Flypy;
        return true;
    }
    if (lower == "ms") {
        scheme = Scheme::Ms;
        return true;
    }
    if (lower == "abc") {
        scheme = Scheme::Abc;
        return true;
    }
    return false;
}

const char *schemeName(Scheme scheme) {
    switch (scheme) {
    case Scheme::Flypy:
        return "flypy";
    case Scheme::Ms:
        return "ms";
    case Scheme::Abc:
        return "abc";
    case Scheme::None:
        break;
    }
    return "none";
}

} // namespace huixin
