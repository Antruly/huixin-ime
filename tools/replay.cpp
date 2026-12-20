// huixin-replay：离线回放事件日志。
//   --mode logged  只读日志里的 index，即 Q 的基线；
//   --mode base    重新解码 keys，不启用学习，看目标文本的名次；
//   --mode session 按日志时间推进虚拟时钟，回放 commit / retype / retract。
// 只读 JSONL 文件，文件外不写东西。

#include "core/global_learner.h"
#include "core/pinyin_core.h"

#include "core/platform.h"

#include <libime/core/datrie.h>
#include <libime/core/languagemodel.h>
#include <libime/core/lattice.h>
#include <libime/core/userlanguagemodel.h>
#include <libime/pinyin/pinyindecoder.h>
#include <libime/pinyin/pinyindictionary.h>
#include <libime/pinyin/pinyinencoder.h>
#include <libime/pinyin/pinyinime.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace {

struct Value {
    enum class Type { String, Number, Boolean, Null, Array, Other };

    Type type = Type::Null;
    std::string text;
    double number = 0;
    bool boolean = false;
    std::vector<std::string> items;
};

/// 够用的 JSON 子集：对象 + 字符串/数字/布尔/null/数组。
/// 认不出来的结构一律判失败，坏行跳过。
class Parser {
public:
    explicit Parser(std::string_view text) : text_(text) {}

    bool parseObject(std::map<std::string, Value> &out) {
        skipSpace();
        if (!consume('{')) {
            return false;
        }
        skipSpace();
        if (consume('}')) {
            return atEnd();
        }
        for (;;) {
            std::string key;
            if (!parseString(key)) {
                return false;
            }
            skipSpace();
            if (!consume(':')) {
                return false;
            }
            Value value;
            if (!parseValue(value)) {
                return false;
            }
            out.emplace(std::move(key), std::move(value));
            skipSpace();
            if (consume(',')) {
                continue;
            }
            if (consume('}')) {
                return atEnd();
            }
            return false;
        }
    }

private:
    char peek() const {
        return pos_ < text_.size() ? text_[pos_] : '\0';
    }

    bool atEnd() {
        skipSpace();
        return pos_ >= text_.size();
    }

    void skipSpace() {
        while (pos_ < text_.size()) {
            const char c = text_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    bool consume(char expected) {
        if (peek() != expected) {
            return false;
        }
        ++pos_;
        return true;
    }

    bool startsWith(std::string_view word) const {
        return text_.substr(pos_, word.size()) == word;
    }

    bool parseValue(Value &out) {
        skipSpace();
        const char c = peek();
        if (c == '"') {
            out.type = Value::Type::String;
            return parseString(out.text);
        }
        if (c == '{') {
            out.type = Value::Type::Other;
            return skipObject();
        }
        if (c == '[') {
            return parseArray(out);
        }
        if (startsWith("true")) {
            pos_ += 4;
            out.type = Value::Type::Boolean;
            out.boolean = true;
            return true;
        }
        if (startsWith("false")) {
            pos_ += 5;
            out.type = Value::Type::Boolean;
            out.boolean = false;
            return true;
        }
        if (startsWith("null")) {
            pos_ += 4;
            out.type = Value::Type::Null;
            return true;
        }
        return parseNumber(out);
    }

    bool parseArray(Value &out) {
        out.type = Value::Type::Array;
        if (!consume('[')) {
            return false;
        }
        skipSpace();
        if (consume(']')) {
            return true;
        }
        for (;;) {
            Value item;
            if (!parseValue(item)) {
                return false;
            }
            if (item.type == Value::Type::String) {
                out.items.push_back(std::move(item.text));
            }
            skipSpace();
            if (consume(',')) {
                continue;
            }
            if (consume(']')) {
                return true;
            }
            return false;
        }
    }

    bool skipObject() {
        if (!consume('{')) {
            return false;
        }
        skipSpace();
        if (consume('}')) {
            return true;
        }
        for (;;) {
            std::string key;
            if (!parseString(key)) {
                return false;
            }
            skipSpace();
            if (!consume(':')) {
                return false;
            }
            Value ignored;
            if (!parseValue(ignored)) {
                return false;
            }
            skipSpace();
            if (consume(',')) {
                continue;
            }
            if (consume('}')) {
                return true;
            }
            return false;
        }
    }

    bool parseNumber(Value &out) {
        const std::size_t start = pos_;
        if (peek() == '-') {
            ++pos_;
        }
        bool digits = false;
        while (pos_ < text_.size() &&
               text_[pos_] >= '0' && text_[pos_] <= '9') {
            ++pos_;
            digits = true;
        }
        if (pos_ < text_.size() && text_[pos_] == '.') {
            ++pos_;
            while (pos_ < text_.size() &&
                   text_[pos_] >= '0' && text_[pos_] <= '9') {
                ++pos_;
                digits = true;
            }
        }
        if (!digits) {
            return false;
        }
        if (pos_ < text_.size() && (text_[pos_] == 'e' || text_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < text_.size() &&
                (text_[pos_] == '+' || text_[pos_] == '-')) {
                ++pos_;
            }
            bool expDigits = false;
            while (pos_ < text_.size() &&
                   text_[pos_] >= '0' && text_[pos_] <= '9') {
                ++pos_;
                expDigits = true;
            }
            if (!expDigits) {
                return false;
            }
        }
        out.type = Value::Type::Number;
        out.number = std::strtod(std::string(text_.substr(start, pos_ - start))
                                     .c_str(),
                                 nullptr);
        return true;
    }

    bool parseString(std::string &out) {
        skipSpace();
        if (!consume('"')) {
            return false;
        }
        out.clear();
        while (pos_ < text_.size()) {
            const char c = text_[pos_++];
            if (c == '"') {
                return true;
            }
            if (c != '\\') {
                out += c;
                continue;
            }
            if (pos_ >= text_.size()) {
                return false;
            }
            const char esc = text_[pos_++];
            switch (esc) {
            case '"':
                out += '"';
                break;
            case '\\':
                out += '\\';
                break;
            case '/':
                out += '/';
                break;
            case 'b':
                out += '\b';
                break;
            case 'f':
                out += '\f';
                break;
            case 'n':
                out += '\n';
                break;
            case 'r':
                out += '\r';
                break;
            case 't':
                out += '\t';
                break;
            case 'u': {
                std::uint32_t code = 0;
                if (!parseHex4(code)) {
                    return false;
                }
                if (code >= 0xD800 && code <= 0xDBFF &&
                    startsWith("\\u")) {
                    pos_ += 2;
                    std::uint32_t low = 0;
                    if (!parseHex4(low)) {
                        return false;
                    }
                    if (low < 0xDC00 || low > 0xDFFF) {
                        return false;
                    }
                    code = 0x10000 + ((code - 0xD800) << 10) +
                           (low - 0xDC00);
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

    bool parseHex4(std::uint32_t &code) {
        if (pos_ + 4 > text_.size()) {
            return false;
        }
        code = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = text_[pos_++];
            code <<= 4;
            if (c >= '0' && c <= '9') {
                code |= static_cast<std::uint32_t>(c - '0');
            } else if (c >= 'a' && c <= 'f') {
                code |= static_cast<std::uint32_t>(c - 'a' + 10);
            } else if (c >= 'A' && c <= 'F') {
                code |= static_cast<std::uint32_t>(c - 'A' + 10);
            } else {
                return false;
            }
        }
        return true;
    }

    static void appendUtf8(std::string &out, std::uint32_t code) {
        if (code < 0x80) {
            out += static_cast<char>(code);
        } else if (code < 0x800) {
            out += static_cast<char>(0xC0 | (code >> 6));
            out += static_cast<char>(0x80 | (code & 0x3F));
        } else if (code < 0x10000) {
            out += static_cast<char>(0xE0 | (code >> 12));
            out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (code & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (code >> 18));
            out += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (code & 0x3F));
        }
    }

    std::string_view text_;
    std::size_t pos_ = 0;
};

/// 一条日志记录。
struct Event {
    std::string raw;
    std::string type;
    std::string keys;
    std::string pinyin;
    std::string text;
    std::string app;
    /// 上屏来源：raw / english / emoji / sentence / word，老行可能没有。
    std::string source;
    /// retype 的按键串。
    std::string before;
    std::string after;
    /// retract 的替代文本。
    std::string chosen;
    bool hasIndex = false;
    double index = -1;
    /// 日志里的自增上屏号；retype 的 of 指向它。
    bool hasId = false;
    std::uint64_t id = 0;
    bool hasOf = false;
    std::uint64_t of = 0;
    /// 这条 commit 前发生过的「打多了再删」：先打 before，再退到 after。
    bool hasRetype = false;
    /// 已挂到 commit 上的 retype 事件不再单独喂一遍。
    bool consumed = false;
    std::string retypeBefore;
    std::string retypeAfter;
    bool hasTime = false;
    std::int64_t time = 0;
    /// 日志里的原始时间串，留出切分要打印。
    std::string timeText;
};

struct Stats {
    std::uint64_t valid = 0;
    std::uint64_t skipped = 0;
    std::uint64_t commits = 0;
    /// 候选通道事件总数：定位到与 miss 都算一条，events = commits + miss。
    /// 老字段只算定位到的那部分，别改它的语义。
    std::uint64_t events = 0;
    std::uint64_t top1 = 0;
    std::uint64_t top3 = 0;
    std::uint64_t retype = 0;
    std::uint64_t retract = 0;
    std::uint64_t miss = 0;
    /// miss 分桶，三者之和等于 miss。
    std::uint64_t missParse = 0;
    std::uint64_t missDict = 0;
    std::uint64_t missTruncated = 0;
    /// 回车原样上屏的行数，以及其中 text 与 keys 相等的条数。
    /// 这条路径不经过候选列表，不进 commits，也不计 miss。
    std::uint64_t raw = 0;
    std::uint64_t rawHit = 0;
    /// english / emoji：另一套候选通道，回放不模拟，同样不进 commits 与 miss。
    std::uint64_t other = 0;
    std::uint64_t otherHit = 0;
    /// 诊断：解析不通过、但宽口径解码其实有目标串的条数。
    std::uint64_t missParseDecodable = 0;
    /// 上下文 bigram：重排时至少有一条候选命中 / 目标候选命中。
    std::uint64_t bigramHits = 0;
    std::uint64_t bigramTargetHits = 0;
    double mrr = 0;
    double rank = 0;
    /// 按按键长度分档：1-2 / 3-4 / 5+。
    std::uint64_t bucketCommits[3] = {};
    std::uint64_t bucketTop1[3] = {};
    /// 与 bucketCommits 同桶的全量事件数；定位到与 miss 都算。
    std::uint64_t bucketEvents[3] = {};
};

enum class Mode { Logged, Base, Session, Full };

/// 逐条名次采集。--diff 用它比对两种 mode，
/// ranks 与事件按下标对齐，-1 表示没定位到。
struct RunCapture {
    std::vector<long> ranks;
    Stats stats;
    std::uint64_t attempted = 0;
};

struct Options {
    std::string logPath;
    Mode mode = Mode::Logged;
    /// --diff <mode>：base 与这个 mode 各跑一遍，逐 commit 比名次。
    bool hasDiff = false;
    Mode diffMode = Mode::Session;
    std::string reportPath;
    /// --report-detail：报表追加通道、首条与目标候选的逐项得分。
    bool reportDetail = false;
    /// --miss-audit：每个 miss 多打一行判因，只用于离线回放。
    bool missAudit = false;
    /// --retype-audit：每条 retype 判四桶并试判可救回，只用于离线回放。
    bool retypeAudit = false;
    /// --retype-unlocated：再给解不出目标的 102 条判因，只用于离线回放。
    bool retypeUnlocated = false;
    /// --retype-truncated：truncated 桶按 after 键串补判名次，只用于离线回放。
    bool retypeTruncated = false;
    /// --mode 是否显式给了；--retype-audit 单给时只跑审计。
    bool modeGiven = false;
    /// --wide-cost：合法串宽解回捞的代价核算，只用于离线回放。
    bool wideCost = false;
    bool byKeys = false;
    bool sample = false;
    bool help = false;
    std::uint64_t sampleCount = 0;
    std::uint64_t seed = 0;
    std::string outPath;
    /// 全局权重夹具根目录，权重在 <dir>/learning/weights.tsv。
    std::string weightsDir;
    /// --data-dir：PinyinCore 的数据根；空时按默认数据目录。
    std::string dataDir;
    /// --global-weight 是否给了；没给时用 SessionRanker 的默认常量。
    bool hasGlobalWeight = false;
    double globalWeight = 0.0;
    /// --stats 的目标 TSV；非空时只按 logged 口径统计并追加一行。
    std::string statsPath;
    /// 统计行的日期，默认当天。
    std::string date;
    /// 报表比对：两份 --report TSV，按 col 比同一份日志的两次跑分。
    bool reportDiff = false;
    std::string reportDiffA;
    std::string reportDiffB;
    std::string reportDiffCol = "full_rank";
    /// --col 是否给了；只和 --report-diff 一起用。
    bool hasCol = false;
    /// --report-diff-selftest：造临时报表自检比对逻辑。
    bool reportDiffSelftest = false;
    /// 按时间切：前 (1-ratio) 学习，后 ratio 评测。
    bool holdout = false;
    double holdoutRatio = 0.0;
    /// 评测时跳过学习侧已见过的 (keys,text)。
    bool excludeKnown = false;
};

bool isBlank(std::string_view line) {
    for (const char c : line) {
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n') {
            return false;
        }
    }
    return true;
}

void printUsage(std::ostream &out = std::cerr) {
    out << "用法: huixin-replay --log <path>"
                 " [--mode logged|base|session|full] [--report <tsv>]"
                 " [--report-detail] [--diff session|full]"
                 " [--by-keys] [--data-dir <dir>] [--weights-dir <dir>]"
                 " [--global-weight <x>]"
                 " [--holdout <ratio>] [--exclude-known]"
                 " [--stats <tsv> [--date YYYY-MM-DD]]"
                 " [--miss-audit] [--retype-audit] [--retype-unlocated]"
                 " [--retype-truncated]"
                 " [--wide-cost]"
                 " [--sample N --seed S --out <path>]\n"
                 "       huixin-replay --report-diff <a.tsv> <b.tsv>"
                 " [--col full_rank|base_rank|session_rank]\n"
                 "       huixin-replay --report-diff-selftest\n"
                 "  --version          打版本号（--version --json 打单行 JSON {\"version\":\"…\"}）\n"
                 "  --selftest         在临时目录里跑内置自检\n"
                 "退出码: 0 正常，1 审计或自检失败，2 用法错误或打不开日志/报表文件\n";
}

std::string stringField(const std::map<std::string, Value> &object,
                        const char *key) {
    const auto it = object.find(key);
    if (it == object.end() || it->second.type != Value::Type::String) {
        return {};
    }
    return it->second.text;
}

/// 公历日期转 Unix 纪元天数。Hinnant 的 days_from_civil。
std::int64_t daysFromCivil(int year, unsigned month, unsigned day) {
    year -= month <= 2;
    const int era = (year >= 0 ? year : year - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(year - era * 400);
    const unsigned doy =
        (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<int>(doe) - 719468;
}

/// 解析 ISO8601：YYYY-MM-DDTHH:MM:SS[.mmm][Z|+HH:MM|-HH:MM]。
/// 解析不出返回 false。
bool parseTimestamp(std::string_view text, std::int64_t &out) {
    if (text.size() < 19) {
        return false;
    }
    auto digit = [&text](std::size_t pos) -> int {
        const char c = text[pos];
        if (c < '0' || c > '9') {
            return -1;
        }
        return c - '0';
    };
    auto number = [&digit](std::size_t pos, int count, int &value) -> bool {
        value = 0;
        for (int i = 0; i < count; ++i) {
            const int d = digit(pos + static_cast<std::size_t>(i));
            if (d < 0) {
                return false;
            }
            value = value * 10 + d;
        }
        return true;
    };
    int year = 0;
    int month = 0;
    int day = 0;
    int hour = 0;
    int minute = 0;
    int second = 0;
    if (!number(0, 4, year) || text[4] != '-' ||
        !number(5, 2, month) || text[7] != '-' ||
        !number(8, 2, day) || text[10] != 'T' ||
        !number(11, 2, hour) || text[13] != ':' ||
        !number(14, 2, minute) || text[16] != ':' ||
        !number(17, 2, second)) {
        return false;
    }
    std::size_t pos = 19;
    if (pos < text.size() && text[pos] == '.') {
        ++pos;
        while (pos < text.size() && text[pos] >= '0' && text[pos] <= '9') {
            ++pos;
        }
    }
    std::int64_t offset = 0;
    if (pos < text.size()) {
        if (text[pos] == 'Z') {
            ++pos;
        } else if (text[pos] == '+' || text[pos] == '-') {
            const int sign = text[pos] == '-' ? -1 : 1;
            ++pos;
            if (pos + 5 > text.size() || text[pos + 2] != ':') {
                return false;
            }
            int tzHour = 0;
            int tzMinute = 0;
            if (!number(pos, 2, tzHour) || !number(pos + 3, 2, tzMinute)) {
                return false;
            }
            pos += 5;
            offset = sign * (tzHour * 3600 + tzMinute * 60);
        }
    }
    if (pos != text.size()) {
        return false;
    }
    const std::int64_t days = daysFromCivil(year, static_cast<unsigned>(month),
                                            static_cast<unsigned>(day));
    out = days * 86400 + hour * 3600 + minute * 60 + second - offset;
    return true;
}

/// 解析一行；空行返回 false 且不计失败。成功时填好 Event。
bool parseLine(const std::string &line, Event &event, bool &malformed) {
    malformed = false;
    if (isBlank(line)) {
        return false;
    }
    std::map<std::string, Value> object;
    Parser parser(line);
    if (!parser.parseObject(object)) {
        malformed = true;
        return false;
    }
    const auto eventIt = object.find("event");
    if (eventIt == object.end() ||
        eventIt->second.type != Value::Type::String) {
        malformed = true;
        return false;
    }
    event.raw = line;
    event.type = eventIt->second.text;
    event.keys = stringField(object, "keys");
    event.pinyin = stringField(object, "pinyin");
    event.text = stringField(object, "text");
    event.app = stringField(object, "app");
    event.source = stringField(object, "source");
    event.before = stringField(object, "before");
    event.after = stringField(object, "after");
    event.chosen = stringField(object, "chosen");
    const auto indexIt = object.find("index");
    if (indexIt != object.end() &&
        indexIt->second.type == Value::Type::Number &&
        indexIt->second.number >= 0) {
        event.hasIndex = true;
        event.index = indexIt->second.number;
    }
    const auto idIt = object.find("id");
    if (idIt != object.end() && idIt->second.type == Value::Type::Number &&
        idIt->second.number >= 0) {
        event.hasId = true;
        event.id = static_cast<std::uint64_t>(idIt->second.number);
    }
    const auto ofIt = object.find("of");
    if (ofIt != object.end() && ofIt->second.type == Value::Type::Number &&
        ofIt->second.number >= 0) {
        event.hasOf = true;
        event.of = static_cast<std::uint64_t>(ofIt->second.number);
    }
    const std::string timestamp = stringField(object, "t");
    if (!timestamp.empty()) {
        event.timeText = timestamp;
        event.hasTime = parseTimestamp(timestamp, event.time);
    }
    return true;
}

/// 把 retype 事件挂回到它描述的那条 commit 上。
/// 日志里 retype 写在上屏之后，但动作发生在上屏之前；
/// 会话学习要按真实顺序经历「打多了再删」，所以回放前先挂好。
void attachRetype(std::vector<Event> &events) {
    // of 是 1 起的上屏序号，不是 id：id 在日志分段里会重排。
    std::vector<std::size_t> commits;
    for (std::size_t i = 0; i < events.size(); ++i) {
        if (events[i].type == "commit") {
            commits.push_back(i);
        }
    }
    for (auto &event : events) {
        if (event.type != "retype" || !event.hasOf) {
            continue;
        }
        if (event.of == 0 || event.of > commits.size()) {
            continue;
        }
        Event &commit = events[commits[event.of - 1]];
        commit.hasRetype = true;
        commit.retypeBefore = event.before;
        commit.retypeAfter = event.after;
        event.consumed = true;
    }
}

/// 名次；-1 表示列表里没有目标文本。
long locate(const std::vector<huixin::Candidate> &candidates,
            const std::string &text) {
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        if (candidates[i].text == text) {
            return static_cast<long>(i);
        }
    }
    return -1;
}

std::size_t bucketOf(std::size_t keyCount) {
    if (keyCount <= 2) {
        return 0;
    }
    if (keyCount <= 4) {
        return 1;
    }
    return 2;
}

/// 上屏不走拼音候选列表的来源。回放不模拟这两条通道，
/// 单列计数：不进 commits 分母，也不计 miss。
bool isOtherSource(std::string_view source) {
    return source == "english" || source == "emoji";
}

/// 回车原样上屏：日志 source=raw，引擎直接 commitString(keys)。
bool isRawSource(std::string_view source) {
    return source == "raw";
}

/// 上屏走的通道。候选通道进 commits / miss；回车原样上屏与英文/表情
/// 候选不经过拼音候选列表，单独计数。
enum class Path { Candidate, Raw, Other };

Path pathOf(const Event &event) {
    if (isRawSource(event.source)) {
        return Path::Raw;
    }
    if (isOtherSource(event.source)) {
        return Path::Other;
    }
    return Path::Candidate;
}

const char *pathName(Path path) {
    switch (path) {
    case Path::Raw:
        return "raw";
    case Path::Other:
        return "other";
    case Path::Candidate:
        break;
    }
    return "candidate";
}

/// 去掉音节分隔符，只留字母。
std::string spellLetters(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char c : text) {
        if (c >= 'a' && c <= 'z') {
            out.push_back(c);
        }
    }
    return out;
}

/// 文本的 UTF-8 字符数。
std::size_t utf8Count(std::string_view text) {
    std::size_t count = 0;
    for (const unsigned char c : text) {
        if ((c & 0xC0) != 0x80) {
            ++count;
        }
    }
    return count;
}

/// 文本第一个 UTF-8 字符。
std::string_view utf8Head(std::string_view text) {
    std::size_t length = 1;
    while (length < text.size() &&
           (static_cast<unsigned char>(text[length]) & 0xC0) == 0x80) {
        ++length;
    }
    return text.substr(0, length);
}

/// 目标文本的全拼写是否正好等于按键串。1 是全拼，0 是缩写，-1 查不到读音。
int fullSpelling(const Event &event, const huixin::PinyinCore &core) {
    const std::string keys = spellLetters(event.keys);
    if (keys.empty() || event.text.empty()) {
        return -1;
    }
    std::vector<std::string> readings;
    if (utf8Count(event.text) == 1) {
        const auto iter = core.charPinyin().find(event.text);
        if (iter != core.charPinyin().end()) {
            readings = iter->second;
        }
    } else {
        const auto iter =
            core.wordIndex().find(std::string(utf8Head(event.text)));
        if (iter != core.wordIndex().end()) {
            for (const auto &form : iter->second) {
                if (form.text == event.text) {
                    readings.push_back(form.pinyin);
                }
            }
        }
    }
    if (readings.empty()) {
        return -1;
    }
    for (const auto &pinyin : readings) {
        if (spellLetters(pinyin) == keys) {
            return 1;
        }
    }
    return 0;
}

/// 跳过一整个 UTF-8 字符，返回下一个字符的起点。
std::size_t nextUtf8(std::string_view text, std::size_t pos) {
    const auto lead = static_cast<unsigned char>(text[pos]);
    std::size_t length = 1;
    if ((lead & 0xE0) == 0xC0) {
        length = 2;
    } else if ((lead & 0xF0) == 0xE0) {
        length = 3;
    } else if ((lead & 0xF8) == 0xF0) {
        length = 4;
    }
    return pos + std::min(length, text.size() - pos);
}

/// 目标文本是否含汉字。ASCII、emoji、标点都不算汉字。
/// 汉字主要落在 CJK 基本区 U+4E00–U+9FFF，UTF-8 首字节 E4–E9。
bool hasHanzi(std::string_view text) {
    for (std::size_t pos = 0; pos < text.size(); pos = nextUtf8(text, pos)) {
        const auto lead = static_cast<unsigned char>(text[pos]);
        if (lead >= 0xE4 && lead <= 0xE9 && pos + 2 < text.size()) {
            return true;
        }
    }
    return false;
}

/// 单个汉字的读音。查不到返回空。
std::vector<std::string> charReadings(const huixin::PinyinCore &core,
                                      std::string_view unit) {
    const auto iter = core.charPinyin().find(std::string(unit));
    if (iter == core.charPinyin().end()) {
        return {};
    }
    return iter->second;
}

/// 目标文本按字拼出的全部读音组合（带引号）。多音字各取一种，
/// 组合数封顶，避免生僻长词把枚举摊开。
std::vector<std::string> composedReadings(const huixin::PinyinCore &core,
                                          std::string_view text) {
    static constexpr std::size_t kMaxReadings = 64;
    std::vector<std::string> out;
    std::string current;
    bool dead = false;
    std::function<void(std::size_t)> walk = [&](std::size_t pos) {
        if (dead || out.size() >= kMaxReadings) {
            return;
        }
        if (pos >= text.size()) {
            out.push_back(current);
            return;
        }
        const std::size_t next = nextUtf8(text, pos);
        const auto units = charReadings(core, text.substr(pos, next - pos));
        if (units.empty()) {
            dead = true;
            return;
        }
        const std::size_t saved = current.size();
        for (const auto &reading : units) {
            if (out.size() >= kMaxReadings) {
                return;
            }
            if (!current.empty()) {
                current.push_back('\'');
            }
            current += reading;
            walk(next);
            current.resize(saved);
        }
    };
    walk(0);
    return out;
}

/// 词库键：编码拼音 + '!' + 词，例如 ni'hao!你好。
/// 读音编码失败时返回空串。
std::string dictKey(std::string_view pinyin, std::string_view text) {
    std::string key;
    try {
        const auto encoded = libime::PinyinEncoder::encodeFullPinyin(pinyin);
        key.assign(encoded.begin(), encoded.end());
    } catch (const std::exception &) {
        return {};
    }
    key.push_back('!');
    key.append(text);
    return key;
}

/// 词在系统词库里的命中情况。整词键在 trie 里即 hit。
/// triple 记「命中词条」：hit 时是目标本身，miss 时是同音下已有的词条。
struct DictProbe {
    bool hit = false;
    std::string triple;
};

DictProbe probeDict(const libime::PinyinIME &ime,
                    const huixin::PinyinCore &core,
                    std::string_view text) {
    DictProbe out;
    const auto *dict = ime.dict();
    if (dict == nullptr) {
        return out;
    }
    const auto *trie = dict->trie(libime::PinyinDictionary::SystemDict);
    if (trie == nullptr) {
        return out;
    }
    std::string samePinyin;
    for (const auto &pinyin : composedReadings(core, text)) {
        const std::string key = dictKey(pinyin, text);
        if (key.empty()) {
            continue;
        }
        if (libime::DATrie<float>::isValid(trie->exactMatchSearch(key))) {
            out.hit = true;
            out.triple.assign(text);
            return out;
        }
        if (!samePinyin.empty()) {
            continue;
        }
        // 同音词条：同一编码拼音下词典已有的词。命中目标本身说明
        // 这条读音其实有词条，只是键没拼上（多音读法取了别的写法）。
        std::vector<char> encoded;
        try {
            encoded = libime::PinyinEncoder::encodeFullPinyin(pinyin);
        } catch (const std::exception &) {
            continue;
        }
        dict->matchWords(
            encoded.data(), encoded.size(),
            [&samePinyin, text](std::string_view, std::string_view word,
                                float) {
                if (word.empty()) {
                    return true;
                }
                if (word == text) {
                    return true;
                }
                samePinyin.assign(word);
                return false;
            });
    }
    out.triple = samePinyin;
    return out;
}

/// 判因表里的宽解深度：与 src/pinyin_core.cpp 的 kWideNBest 同值（main 值）。
/// 本单不调深度，只在离线回放里复现同一条宽解路径。
constexpr std::size_t kAuditWideNBest = 32;

/// 宽解 n-best 里目标的最深下标；-1 表示没有。深度沿用 main 的 kWideNBest。
/// 只走离线回放的解码路径，不进按键路径。
/// us 是这一条 parseUserPinyin + decode 的耗时，用于 --wide-cost 核算。
struct WideProbe {
    long index = -1;
    long long us = 0;
};

WideProbe wideProbe(const libime::PinyinIME &ime, std::string_view keys,
                    const std::string &target) {
    WideProbe probe;
    if (keys.empty() || ime.decoder() == nullptr || ime.model() == nullptr) {
        return probe;
    }
    const auto start = std::chrono::steady_clock::now();
    try {
        const std::string text(keys);
        const auto graph =
            libime::PinyinEncoder::parseUserPinyin(text, ime.fuzzyFlags());
        libime::Lattice lattice;
        if (ime.decoder()->decode(lattice, graph, kAuditWideNBest,
                                  ime.model()->beginState(),
                                  ime.maxDistance(), ime.minPath(),
                                  ime.beamSize(), ime.frameSize())) {
            for (std::size_t i = 0; i < lattice.sentenceSize(); ++i) {
                if (lattice.sentence(i).toString() == target) {
                    probe.index = static_cast<long>(i);
                    break;
                }
            }
        }
    } catch (const std::exception &) {
        probe.index = -1;
    }
    probe.us = std::chrono::duration_cast<std::chrono::microseconds>(
                   std::chrono::steady_clock::now() - start)
                   .count();
    return probe;
}

long wideNbestIndex(const libime::PinyinIME &ime, std::string_view keys,
                    const std::string &target) {
    return wideProbe(ime, keys, target).index;
}

/// --wide-cost 的取样窗口。上界与 src/pinyin_core.cpp 的 kMaxRepairableKeys
/// 同值；下界比 kMinSegmentKeys（4）低一位：b63 的 `nio` 是 3 键合法串，
/// 引擎的 4 键下限本来就会把它挡在外面，这里放宽到 3 才能把它一起算进代价。
/// 两个数字都不改引擎，只决定这份离线测量取哪些事件。
constexpr std::size_t kWideCostMinKeys = 3;
constexpr std::size_t kWideCostMaxKeys = 16;

/// 最近秩分位数。p 取百分数，样本不足时退到最大值。
long long percentile(std::vector<long long> &samples, int p) {
    if (samples.empty()) {
        return 0;
    }
    std::sort(samples.begin(), samples.end());
    const std::size_t n = samples.size();
    std::size_t rank = (n * static_cast<std::size_t>(p) + 99) / 100;
    if (rank == 0) {
        rank = 1;
    }
    if (rank > n) {
        rank = n;
    }
    return samples[rank - 1];
}

/// --wide-cost：合法串宽解回捞的代价核算。只在离线回放里跑，
/// 不建会话、不改引擎；逐条一条 TSV，末尾一行汇总。
int runWideCost(const std::vector<Event> &events, const Options &options) {
    huixin::PinyinCore core(options.dataDir);
    if (!core.available()) {
        std::cerr << "词库或语言模型不可用\n";
        return 3;
    }
    std::uint64_t legal = 0;
    std::uint64_t hits = 0;
    long long total = 0;
    std::unordered_set<std::string> unique;
    std::vector<long long> samples;
    for (const auto &event : events) {
        if (event.type != "commit" || event.text.empty() ||
            pathOf(event) != Path::Candidate) {
            continue;
        }
        if (event.keys.size() < kWideCostMinKeys ||
            event.keys.size() > kWideCostMaxKeys ||
            !huixin::Corrector::isValidPinyin(event.keys)) {
            continue;
        }
        const WideProbe probe = wideProbe(*core.ime(), event.keys, event.text);
        ++legal;
        if (probe.index >= 0) {
            ++hits;
        }
        total += probe.us;
        samples.push_back(probe.us);
        unique.insert(event.keys);
        std::cout << "key=" << event.keys << '\t' << "target=" << event.text
                  << '\t' << "wide_hit=" << (probe.index >= 0 ? 1 : 0)
                  << '\t' << "target_index=" << probe.index << '\t'
                  << "us=" << probe.us << '\n';
    }
    std::vector<long long> sortable = samples;
    std::cout << "events_legal=" << legal
              << " unique_keys=" << unique.size() << " hits=" << hits
              << " p50_us=" << percentile(sortable, 50)
              << " p95_us=" << percentile(sortable, 95)
              << " p99_us=" << percentile(sortable, 99)
              << " cold_total_us=" << total << '\n';
    return 0;
}

/// --miss-audit 的判因：四类互斥，按顺序判定。
///   parse  —— 严格切分不通且纠错通道解不出（b61 口径的解析类）；
///   symbol —— 目标里没有汉字，不算词库缺口；
///   dict   —— 目标含汉字且拼完的词条在 trie 里查不到；
///   rank   —— 词条在 trie 里，但候选或解码 n-best 里没有它。
enum class MissCat { Parse, Symbol, Dict, Rank };

const char *missCatName(MissCat cat) {
    switch (cat) {
    case MissCat::Parse:
        return "parse";
    case MissCat::Symbol:
        return "symbol";
    case MissCat::Dict:
        return "dict";
    case MissCat::Rank:
        break;
    }
    return "rank";
}

struct MissAudit {
    MissCat cat = MissCat::Dict;
    DictProbe dict;
    long nbest = -1;
};

MissAudit auditMiss(const libime::PinyinIME &ime,
                    const huixin::PinyinCore &core,
                    const huixin::PinyinSession &session,
                    const Event &event) {
    MissAudit audit;
    // 词典与宽解两列对所有 miss 都算，判因再按顺序定类。
    audit.dict = probeDict(ime, core, event.text);
    audit.nbest = wideNbestIndex(ime, event.keys, event.text);
    const bool parsed = huixin::Corrector::isValidPinyin(event.keys);
    if (!parsed && !session.decodesTarget(event.text)) {
        audit.cat = MissCat::Parse;
    } else if (!hasHanzi(event.text)) {
        audit.cat = MissCat::Symbol;
    } else if (!audit.dict.hit) {
        audit.cat = MissCat::Dict;
    } else {
        audit.cat = MissCat::Rank;
    }
    return audit;
}

/// 一行判因：字段固定，用制表符分隔。
void printMissAudit(const MissAudit &audit, const Event &event) {
    std::cout << "key=" << event.keys << '\t' << "target=" << event.text
              << '\t' << "cat=" << missCatName(audit.cat) << '\t'
              << "dict=" << (audit.dict.hit ? "hit" : "miss") << '\t'
              << "nbest=" << audit.nbest << '\t'
              << "triple="
              << (audit.dict.triple.empty() ? "-" : audit.dict.triple) << '\n';
}

/// 解析口径与解码路径一致：Corrector::isValidPinyin 为 false 即解析类。
/// core 非空时（--miss-audit）额外打一行判因。
void recordMiss(Stats &stats, const huixin::PinyinSession &session,
                const Event &event, const huixin::PinyinCore *core) {
    static const bool debug = std::getenv("HUIXIN_DEBUG_MISS") != nullptr;
    // 解析不通过（按 Corrector 的严格切分）。
    if (!huixin::Corrector::isValidPinyin(event.keys)) {
        ++stats.missParse;
        // 缩写串 libime 仍能解，单独记数，避免把这类误判成解析问题。
        if (session.decodesTarget(event.text)) {
            ++stats.missParseDecodable;
        }
        if (debug) {
            std::cerr << "miss_parse\t" << event.keys << '\t' << event.text
                      << '\n';
        }
        if (core != nullptr) {
            printMissAudit(auditMiss(*core->ime(), *core, session, event),
                           event);
        }
        return;
    }
    // 宽口径解码有目标串，说明是候选名额截断。
    if (session.decodesTarget(event.text)) {
        ++stats.missTruncated;
        if (debug) {
            std::cerr << "miss_truncated\t" << event.keys << '\t' << event.text
                      << '\n';
        }
        if (core != nullptr) {
            printMissAudit(auditMiss(*core->ime(), *core, session, event),
                           event);
        }
        return;
    }
    ++stats.missDict;
    if (debug) {
        std::cerr << "miss_dict\t" << event.keys << '\t' << event.text << '\n';
    }
    if (core != nullptr) {
        printMissAudit(auditMiss(*core->ime(), *core, session, event), event);
    }
}

/// HUIXIN_DEBUG_RANK=1 时把名次落在尾部（>=5）的行导到 stderr，
/// 供批量统计用。格式：tail_rank<TAB>名次<TAB>keys<TAB>text。
void debugTailRank(const Event &event, long rank) {
    static const bool debug = std::getenv("HUIXIN_DEBUG_RANK") != nullptr;
    if (!debug || rank < 5) {
        return;
    }
    std::cerr << "tail_rank\t" << rank << '\t' << event.keys << '\t'
              << event.text << '\n';
}

/// 记一条候选通道的结果：定位到名次，或定位不到记 miss。
/// 两条路径都算一个事件，events = commits + miss。
void recordRank(Stats &stats, long rank, std::size_t keyCount) {
    ++stats.events;
    const std::size_t bucket = bucketOf(keyCount);
    ++stats.bucketEvents[bucket];
    if (rank < 0) {
        ++stats.miss;
        return;
    }
    const auto position = static_cast<std::uint64_t>(rank);
    ++stats.commits;
    stats.rank += static_cast<double>(position);
    stats.mrr += 1.0 / static_cast<double>(position + 1);
    if (position == 0) {
        ++stats.top1;
    }
    if (position < 3) {
        ++stats.top3;
    }
    ++stats.bucketCommits[bucket];
    if (position == 0) {
        ++stats.bucketTop1[bucket];
    }
}

/// 记一条候选通道的结果：定位到就记名次，定位不到记 miss 并分桶。
void recordCandidate(Stats &stats, const huixin::PinyinSession &session,
                     const Event &event, long rank,
                     const huixin::PinyinCore *core) {
    recordRank(stats, rank, event.keys.size());
    debugTailRank(event, rank);
    if (rank < 0) {
        recordMiss(stats, session, event, core);
    }
}

/// 记一条不走候选列表的上屏。raw 判 text 与 keys 是否相等；
/// other（english / emoji）只记能否在回放候选里找到，不参与 miss。
void recordOffList(Stats &stats, Path path, const Event &event, long rank) {
    if (path == Path::Raw) {
        ++stats.raw;
        if (event.text == event.keys) {
            ++stats.rawHit;
        }
        return;
    }
    ++stats.other;
    if (rank >= 0) {
        ++stats.otherHit;
    }
}

void printStats(const Stats &stats, bool withMiss) {
    const double count = static_cast<double>(stats.commits);
    const double top1 = count > 0 ? static_cast<double>(stats.top1) / count : 0;
    const double top3 = count > 0 ? static_cast<double>(stats.top3) / count : 0;
    const double mrr = count > 0 ? stats.mrr / count : 0;
    const double avg = count > 0 ? stats.rank / count : 0;
    std::cout << "commits=" << stats.commits << std::fixed
              << std::setprecision(3) << " top1=" << top1 << " top3=" << top3
              << " mrr=" << mrr << " avg_rank=" << avg;
    if (withMiss) {
        std::cout << " miss=" << stats.miss;
    }
    std::cout << '\n';
    // 全量口径：分母是候选通道事件数，miss 记 mrr 0。
    const double events = static_cast<double>(stats.events);
    const double top1All = events > 0
                               ? static_cast<double>(stats.top1) / events
                               : 0;
    const double top3All = events > 0
                               ? static_cast<double>(stats.top3) / events
                               : 0;
    const double mrrAll = events > 0 ? stats.mrr / events : 0;
    std::cout << "events=" << stats.events << std::fixed
              << std::setprecision(3) << " top1_all=" << top1All
              << " top3_all=" << top3All << " mrr_all=" << mrrAll << '\n';
    // avg_rank_located：分子是定位到的名次和，分母是 commits，
    // 即「只对定位到的条数求」，与上面老口径的 avg_rank 同值；
    // miss 没有名次，不并进平均。
    std::cout << "avg_rank_located=" << avg << '\n';
    if (withMiss) {
        std::cout << "miss_parse=" << stats.missParse
                  << " miss_dict=" << stats.missDict
                  << " miss_truncated=" << stats.missTruncated << '\n';
        if (stats.missParseDecodable != 0) {
            std::cout << "miss_parse_decodable=" << stats.missParseDecodable
                      << '\n';
        }
    }
    if (stats.raw != 0) {
        std::cout << "raw=" << stats.raw << " hit=" << stats.rawHit << '\n';
    }
    if (stats.other != 0) {
        std::cout << "other=" << stats.other << " hit=" << stats.otherHit
                  << '\n';
    }
    std::cout << "retype=" << stats.retype << " retract=" << stats.retract
              << '\n';
}

void printBuckets(const Stats &stats) {
    static const char *const names[3] = {"1-2", "3-4", "5+"};
    for (std::size_t i = 0; i < 3; ++i) {
        const double count = static_cast<double>(stats.bucketCommits[i]);
        const double top1 =
            count > 0 ? static_cast<double>(stats.bucketTop1[i]) / count : 0;
        const double events = static_cast<double>(stats.bucketEvents[i]);
        const double top1All =
            events > 0 ? static_cast<double>(stats.bucketTop1[i]) / events : 0;
        std::cout << "bucket=" << names[i]
                  << " commits=" << stats.bucketCommits[i] << std::fixed
                  << std::setprecision(3) << " top1=" << top1
                  << " events=" << stats.bucketEvents[i]
                  << " top1_all=" << top1All << '\n';
    }
}

/// 逐条名次报表。当前 mode 的列有值，其余留空；-1 表示没定位到。
/// --report-detail 的一条附加信息：通道、首条文本与两侧逐项得分。
/// 得分按 rank() 的八项顺序存：base/source/session/global/context/
/// penalty/suppress/score。
struct ScoreDetail {
    std::string path;
    std::string firstText;
    bool firstCorrect = false;
    double first[8] = {};
    bool hasTarget = false;
    bool targetCorrect = false;
    double target[8] = {};
    /// 两侧候选词在语言模型里的单字/词分数。
    double firstUnigram = 0.0;
    double targetUnigram = 0.0;
    /// 目标全拼是否正好等于按键串：1 全拼，0 缩写，-1 查不到读音。
    int fullInput = -1;
    /// 首条与第二、目标候选的来源类别：F 全拼 / A 缩写 / C 纠错 / S 整句。
    char firstKind = '?';
    std::string secondText;
    char secondKind = '?';
    double secondScore = 0.0;
    double second[8] = {};
    double secondUnigram = 0.0;
    char targetKind = '?';
};

/// 来源类别单字符，口径与 rank() 一致。
char kindOf(const huixin::Candidate &candidate) {
    switch (huixin::classifySource(candidate.source,
                                   huixin::utf8CharCount(candidate.text),
                                   candidate.correction, candidate.sentence)) {
    case huixin::SourceKind::Full:
        return 'F';
    case huixin::SourceKind::Abbreviation:
        return 'A';
    case huixin::SourceKind::Correction:
        return 'C';
    case huixin::SourceKind::Sentence:
        break;
    }
    return 'S';
}

void fillScore(double (&out)[8], const huixin::RankedIndex &row) {
    out[0] = row.base;
    out[1] = row.source;
    out[2] = row.session;
    out[3] = row.global;
    out[4] = row.context;
    out[5] = row.penalty;
    out[6] = row.suppress;
    out[7] = row.score;
}

/// 语言模型给单个词的分数，分析用；模型不可用时返回 0。
double unigramOf(const libime::LanguageModel *model,
                 const std::string &text) {
    if (model == nullptr || text.empty()) {
        return 0.0;
    }
    return static_cast<double>(model->singleWordScore(text));
}

/// 定长小数字符串。
std::string fixed(double value, int digits) {
    std::ostringstream out;
    out << std::fixed << std::setprecision(digits) << value;
    return out.str();
}

class Report {
public:
    bool open(const std::string &path, bool full, bool detail) {
        if (path.empty()) {
            return true;
        }
        full_ = full;
        detail_ = detail;
        out_.open(path);
        if (!out_) {
            return false;
        }
        out_ << "keys\tpinyin\ttext\tlogged_rank\tbase_rank\tsession_rank";
        if (full_) {
            out_ << "\tfull_rank";
        }
        if (detail_) {
            out_ << "\tpath\tsource\tfirst_text\tfirst_correct";
            for (const char *name :
                 {"base", "source", "session", "global", "context",
                  "penalty", "suppress", "score"}) {
                out_ << "\tfirst_" << name;
            }
            out_ << "\ttarget_correct";
            for (const char *name :
                 {"base", "source", "session", "global", "context",
                  "penalty", "suppress", "score"}) {
                out_ << "\ttarget_" << name;
            }
            out_ << "\tfull_input\ttarget_unigram\tfirst_unigram"
                    "\tfirst_kind\tsecond_text\tsecond_kind\tsecond_score"
                    "\ttarget_kind";
            for (const char *name :
                 {"base", "source", "session", "global", "context",
                  "penalty", "suppress", "score"}) {
                out_ << "\tsecond_" << name;
            }
            out_ << "\tsecond_unigram";
        }
        // 全量口径四列：逐条贡献，列求和等于统计行里的总数。
        out_ << "\tevents\ttop1_all\ttop3_all\tmrr_all";
        out_ << '\n';
        if (detail_) {
            out_ << std::fixed << std::setprecision(10);
        }
        return true;
    }

    void row(const Event &event, Mode mode, long rank,
             const ScoreDetail *detail = nullptr) {
        if (!out_.is_open()) {
            return;
        }
        out_ << event.keys << '\t' << event.pinyin << '\t' << event.text
             << '\t';
        if (mode == Mode::Logged) {
            out_ << rank;
        }
        out_ << '\t';
        if (mode == Mode::Base) {
            out_ << rank;
        }
        out_ << '\t';
        if (mode == Mode::Session) {
            out_ << rank;
        }
        if (full_) {
            out_ << '\t';
            if (mode == Mode::Full) {
                out_ << rank;
            }
        }
        // 全量口径四列放最后，逐条记这一行的贡献，列求和等于统计行里的总数：
        // events 只对候选通道记 1（raw / other 与没有 index 的 logged 行记 0），
        // top1_all / top3_all 是 0/1 命中，mrr_all 是 1/(名次+1)，miss 记 0。
        double mrrAll = 0.0;
        bool counted = false;
        bool top1All = false;
        bool top3All = false;
        if (mode == Mode::Logged) {
            counted = event.hasIndex;
            if (counted) {
                const long index = static_cast<long>(event.index);
                top1All = index == 0;
                top3All = index < 3;
                mrrAll = 1.0 / static_cast<double>(index + 1);
            }
        } else {
            counted = pathOf(event) == Path::Candidate;
            if (counted && rank >= 0) {
                top1All = rank == 0;
                top3All = rank < 3;
                mrrAll = 1.0 / static_cast<double>(rank + 1);
            }
        }
        if (detail_ && detail != nullptr) {
            out_ << '\t' << detail->path << '\t' << event.source << '\t'
                 << detail->firstText << '\t' << detail->firstCorrect;
            auto components = [this](const double (&score)[8]) {
                for (const double value : score) {
                    out_ << '\t' << value;
                }
            };
            components(detail->first);
            out_ << '\t' << detail->targetCorrect;
            if (detail->hasTarget) {
                components(detail->target);
            } else {
                for (int i = 0; i < 8; ++i) {
                    out_ << '\t';
                }
            }
            out_ << '\t' << detail->fullInput << '\t'
                 << detail->targetUnigram << '\t' << detail->firstUnigram
                 << '\t' << detail->firstKind << '\t' << detail->secondText
                 << '\t' << detail->secondKind << '\t' << detail->secondScore
                 << '\t' << detail->targetKind;
            for (const double value : detail->second) {
                out_ << '\t' << value;
            }
            out_ << '\t' << detail->secondUnigram;
        } else if (detail_) {
            // 没有得分明细时补齐列数，保证表对齐。
            for (int i = 0; i < 38; ++i) {
                out_ << '\t';
            }
        }
        out_ << '\t' << (counted ? 1 : 0) << '\t' << (top1All ? 1 : 0) << '\t'
             << (top3All ? 1 : 0) << '\t' << fixed(mrrAll, 3);
        out_ << '\n';
    }

private:
    std::ofstream out_;
    bool full_ = false;
    bool detail_ = false;
};

/// 可推进的虚拟时钟，与 session-probe 一致。
struct VirtualClock {
    std::chrono::steady_clock::time_point now{
        std::chrono::steady_clock::time_point{}};

    void advance(std::int64_t ms) {
        now += std::chrono::milliseconds(ms);
    }
};

huixin::SessionClock clockOf(const std::shared_ptr<VirtualClock> &clock) {
    return [clock]() { return clock->now; };
}

/// 按 logged 口径统计：只读日志里的 index。
/// --mode logged 与 --stats 共用，保证两处数字出自同一份循环。
Stats collectLogged(const std::vector<Event> &events, std::uint64_t malformed,
                    bool byKeys, Report *report) {
    Stats stats;
    stats.skipped = malformed;
    for (const auto &event : events) {
        ++stats.valid;
        if (event.type == "retype") {
            ++stats.retype;
        } else if (event.type == "retract") {
            ++stats.retract;
        } else if (event.type == "commit") {
            if (!event.hasIndex) {
                ++stats.skipped;
                if (report) {
                    report->row(event, Mode::Logged, -1);
                }
                continue;
            }
            const auto rank = static_cast<std::uint64_t>(event.index);
            // logged 口径没有 miss 通道：每条有 index 的 commit 都是一个事件。
            ++stats.commits;
            ++stats.events;
            stats.rank += static_cast<double>(rank);
            stats.mrr += 1.0 / static_cast<double>(rank + 1);
            if (rank == 0) {
                ++stats.top1;
            }
            if (rank < 3) {
                ++stats.top3;
            }
            if (byKeys) {
                const std::size_t bucket = bucketOf(event.keys.size());
                ++stats.bucketCommits[bucket];
                ++stats.bucketEvents[bucket];
                if (rank == 0) {
                    ++stats.bucketTop1[bucket];
                }
            }
            if (report) {
                report->row(event, Mode::Logged, static_cast<long>(rank));
            }
        }
    }
    return stats;
}

int runLogged(const std::vector<Event> &events, std::uint64_t malformed,
              const Options &options, Report &report) {
    const Stats stats = collectLogged(events, malformed, options.byKeys,
                                      &report);

    if (stats.valid == 0 || stats.commits == 0) {
        std::cerr << "没有可用的记录: " << options.logPath << '\n';
        return 2;
    }

    printStats(stats, false);
    if (options.byKeys) {
        printBuckets(stats);
    }
    if (stats.skipped != 0) {
        std::cerr << "skipped=" << stats.skipped << '\n';
    }
    return 0;
}

/// 本地日期 YYYY-MM-DD。
std::string todayLocal() {
    const std::time_t now = std::time(nullptr);
    std::tm local{};
    localtime_r(&now, &local);
    char buffer[16] = {};
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%d", &local);
    return buffer;
}

/// UTF-8 字符数：不以 10xxxxxx 开头的字节算一个。
std::size_t utf8Length(const std::string &text) {
    std::size_t count = 0;
    for (const unsigned char byte : text) {
        if ((byte & 0xC0) != 0x80) {
            ++count;
        }
    }
    return count;
}

bool isValidDate(const std::string &date) {
    if (date.size() != 10) {
        return false;
    }
    for (std::size_t i = 0; i < date.size(); ++i) {
        const char c = date[i];
        if (i == 4 || i == 7) {
            if (c != '-') {
                return false;
            }
        } else if (c < '0' || c > '9') {
            return false;
        }
    }
    return true;
}

/// --stats：把一次运行写成一行 TSV。口径与 --mode logged 共用 collectLogged。
int runStats(const std::vector<Event> &events, std::uint64_t malformed,
             const Options &options) {
    const Stats stats = collectLogged(events, malformed, false, nullptr);
    if (stats.valid == 0 || stats.commits == 0) {
        std::cerr << "没有可用的记录: " << options.logPath << '\n';
        return 2;
    }

    std::uint64_t keyCount = 0;
    std::uint64_t charCount = 0;
    for (const auto &event : events) {
        if (event.type != "commit") {
            continue;
        }
        keyCount += event.keys.size();
        if (!event.text.empty()) {
            charCount += utf8Length(event.text);
        }
    }
    const double keysPer100 =
        charCount > 0 ? static_cast<double>(keyCount) * 100.0 /
                            static_cast<double>(charCount)
                      : 0.0;

    const std::string header =
        "date\tcommits\ttop1\ttop3\tretype\tretract\tkeys_per_100_chars";
    const std::string date =
        options.date.empty() ? todayLocal() : options.date;
    std::string row = date;
    row += '\t';
    row += std::to_string(stats.commits);
    row += '\t';
    row += fixed(static_cast<double>(stats.top1) /
                     static_cast<double>(stats.commits),
                 3);
    row += '\t';
    row += fixed(static_cast<double>(stats.top3) /
                     static_cast<double>(stats.commits),
                 3);
    row += '\t';
    row += std::to_string(stats.retype);
    row += '\t';
    row += std::to_string(stats.retract);
    row += '\t';
    row += fixed(keysPer100, 2);

    bool needHeader = true;
    std::error_code ec;
    if (std::filesystem::exists(options.statsPath, ec) && !ec) {
        const auto size = std::filesystem::file_size(options.statsPath, ec);
        if (!ec && size > 0) {
            needHeader = false;
        }
    }

    std::ofstream out(options.statsPath, std::ios::app);
    if (!out) {
        std::cerr << "打不开统计文件: " << options.statsPath << '\n';
        return 2;
    }
    if (needHeader) {
        out << header << '\n';
    }
    out << row << '\n';
    if (!out) {
        std::cerr << "写统计文件失败: " << options.statsPath << '\n';
        return 2;
    }

    std::cout << header << '\n' << row << '\n';
    return 0;
}

bool typeKeys(huixin::PinyinSession &session, const std::string &keys) {
    if (keys.empty()) {
        return false;
    }
    for (const char c : keys) {
        if (c < 'a' || c > 'z') {
            return false;
        }
    }
    try {
        return session.type(keys);
    } catch (...) {
        return false;
    }
}

/// --retype-audit 的四桶。一条 retype 只进一桶，按顺序判定。
enum class RetypeBucket { Truncated, Extended, Typo, Redo };

const char *retypeBucketName(RetypeBucket bucket) {
    switch (bucket) {
    case RetypeBucket::Truncated:
        return "truncated";
    case RetypeBucket::Extended:
        return "extended";
    case RetypeBucket::Typo:
        return "typo";
    case RetypeBucket::Redo:
        break;
    }
    return "redo";
}

/// 真前缀：prefix 比 whole 短且整段相同。
bool isProperPrefix(const std::string &prefix, const std::string &whole) {
    return prefix.size() < whole.size() &&
           whole.compare(0, prefix.size(), prefix) == 0;
}

/// 打多了是 truncated，漏打是 extended，等长且排序相同是 typo，其余 redo。
RetypeBucket classifyRetype(const std::string &before,
                            const std::string &after) {
    if (isProperPrefix(after, before)) {
        return RetypeBucket::Truncated;
    }
    if (isProperPrefix(before, after)) {
        return RetypeBucket::Extended;
    }
    if (before.size() == after.size()) {
        std::string left = before;
        std::string right = after;
        std::sort(left.begin(), left.end());
        std::sort(right.begin(), right.end());
        if (left == right) {
            return RetypeBucket::Typo;
        }
    }
    return RetypeBucket::Redo;
}

/// 解不出目标时的判因。None 表示目标在候选里。
enum class UnlocatedReason { None, InvalidKeys, EmptyDecode, TargetMissing, Other };

const char *unlocatedReasonName(UnlocatedReason reason) {
    switch (reason) {
    case UnlocatedReason::None:
        break;
    case UnlocatedReason::InvalidKeys:
        return "invalid_keys";
    case UnlocatedReason::EmptyDecode:
        return "empty_decode";
    case UnlocatedReason::TargetMissing:
        return "target_missing";
    case UnlocatedReason::Other:
        return "other";
    }
    return "other";
}

/// 解一次 before 串，同时给出目标名次与缺口判因。
/// 名次口径就是 retypeRank 的名次：-1 表定位不到。
UnlocatedReason probeRetype(const huixin::PinyinCore &core,
                            const std::string &before,
                            const std::string &target, long &rank) {
    rank = -1;
    for (const char c : before) {
        // 敲不出来的串不解码：与 typeKeys 同一口径，撇号只当分隔符。
        if (c != '\'' && (c < 'a' || c > 'z')) {
            return UnlocatedReason::InvalidKeys;
        }
    }
    huixin::PinyinSession session(core.ime(), &core.corrector());
    session.setLearningEnabled(false);
    session.setUserDict(&core.userDict());
    const bool typed = typeKeys(session, spellLetters(before));
    const auto &candidates = session.candidates();
    if (!typed) {
        // 原路径这里直接返回 -1，不解候选；判因只看候选是否为空。
        return candidates.empty() ? UnlocatedReason::EmptyDecode
                                  : UnlocatedReason::Other;
    }
    if (candidates.empty()) {
        return UnlocatedReason::EmptyDecode;
    }
    rank = locate(candidates, target);
    if (rank < 0) {
        return UnlocatedReason::TargetMissing;
    }
    return UnlocatedReason::None;
}

/// before 串按现有解码路径能给出的目标名次；-1 表定位不到。
/// 与 runBase 的逐条口径相同：每条单独建会话，学习关掉。
long retypeRank(const huixin::PinyinCore &core, const std::string &before,
                const std::string &target) {
    long rank = -1;
    probeRetype(core, before, target, rank);
    return rank;
}

/// 跳到相邻的 commit 下标；遇会话边界或到头返回 false。
bool adjacentCommit(const std::vector<Event> &events, std::size_t from,
                    int step, std::size_t &out) {
    for (std::size_t pos = from;;) {
        if (step < 0) {
            if (pos == 0) {
                return false;
            }
            --pos;
        } else {
            if (pos + 1 >= events.size()) {
                return false;
            }
            ++pos;
        }
        const Event &event = events[pos];
        if (event.type == "session") {
            return false;
        }
        if (event.type == "commit") {
            out = pos;
            return true;
        }
    }
}

/// retype 指向的 commit 下标；events.size() 表示对不上。
/// of 是上屏号，跨会话时 id 会重排（本语料有 4 段），所以先用
/// 与 after 相邻的那条 commit 认；都对不上才退回 of 的序位。
std::size_t retypeCommit(const std::vector<Event> &events,
                         const std::vector<std::size_t> &commits,
                         std::size_t index) {
    const Event &event = events[index];
    for (const int step : {-1, 1}) {
        std::size_t adjacent = 0;
        if (!adjacentCommit(events, index, step, adjacent)) {
            continue;
        }
        if (events[adjacent].keys == event.after) {
            return adjacent;
        }
    }
    if (event.hasOf && event.of != 0 && event.of <= commits.size()) {
        return commits[event.of - 1];
    }
    return events.size();
}

/// --retype-audit：每条 retype 判一桶；truncated 之外的桶再判 before 能否
/// 解出该 commit 的目标文本。只读日志，不建学习、不改引擎。
/// unlocated 非空时，解不出的再判因，明细打进 stdout。
/// truncated 非空时，truncated 桶按 after 键串补判名次，另发明细与汇总行。
int runRetypeAudit(const std::vector<Event> &events,
                   const Options *options = nullptr) {
    const bool wantUnlocated = options && options->retypeUnlocated;
    const bool wantTruncated = options && options->retypeTruncated;
    huixin::PinyinCore core(options ? options->dataDir : std::string());
    if (!core.available()) {
        std::cerr << "词库或语言模型不可用\n";
        return 3;
    }
    core.setupCorrection();

    std::vector<std::size_t> commits;
    for (std::size_t i = 0; i < events.size(); ++i) {
        if (events[i].type == "commit") {
            commits.push_back(i);
        }
    }

    std::uint64_t total = 0;
    std::uint64_t counts[4] = {};
    std::uint64_t savable = 0;
    std::uint64_t savableTop3 = 0;
    std::uint64_t unlocated[5] = {};
    std::uint64_t truncatedLocated = 0;
    std::uint64_t truncatedTop3 = 0;
    std::uint64_t truncatedUnlocated = 0;
    for (std::size_t index = 0; index < events.size(); ++index) {
        const Event &event = events[index];
        if (event.type != "retype") {
            continue;
        }
        ++total;
        const RetypeBucket bucket = classifyRetype(event.before, event.after);
        ++counts[static_cast<std::size_t>(bucket)];

        std::string keys;
        std::string text;
        const std::size_t target = retypeCommit(events, commits, index);
        if (target < events.size()) {
            keys = events[target].keys;
            text = events[target].text;
        }

        long rank = -1;
        UnlocatedReason reason = UnlocatedReason::None;
        if (bucket != RetypeBucket::Truncated) {
            if (wantUnlocated) {
                reason = probeRetype(core, event.before, text, rank);
            } else if (!text.empty()) {
                rank = retypeRank(core, event.before, text);
            }
            if (rank >= 0) {
                ++savable;
                if (rank <= 2) {
                    ++savableTop3;
                }
            } else if (wantUnlocated && reason != UnlocatedReason::None) {
                ++unlocated[static_cast<std::size_t>(reason)];
            }
        } else if (wantTruncated) {
            // 删尾后的键串：after 去掉撇号，其余字符原样保留。
            std::string afterKeys;
            for (const char c : event.after) {
                if (c != '\'') {
                    afterKeys.push_back(c);
                }
            }
            long afterRank = -1;
            const UnlocatedReason afterReason =
                probeRetype(core, afterKeys, text, afterRank);
            if (afterRank >= 0) {
                ++truncatedLocated;
                if (afterRank <= 2) {
                    ++truncatedTop3;
                }
            } else {
                ++truncatedUnlocated;
            }
            std::cout << "retype_truncated_line\tbefore=" << event.before
                      << "\tafter=" << event.after << "\tkeys=" << afterKeys
                      << "\ttext=" << text << "\trank=" << afterRank;
            if (afterRank < 0) {
                std::cout << "\treason=" << unlocatedReasonName(afterReason);
            }
            std::cout << '\n';
        }
        std::cout << "retype\tbucket=" << retypeBucketName(bucket)
                  << "\tbefore=" << event.before << "\tafter=" << event.after
                  << "\tof=" << (event.hasOf ? std::to_string(event.of)
                                            : std::string("0"))
                  << "\tkeys=" << keys << "\ttext=" << text
                  << "\trank=" << rank << '\n';
        if (wantUnlocated && rank < 0 && reason != UnlocatedReason::None) {
            std::cout << "retype_unlocated_line\tbucket="
                      << retypeBucketName(bucket) << "\tbefore="
                      << event.before << "\treason="
                      << unlocatedReasonName(reason) << "\tkeys=" << keys
                      << '\n';
        }
    }

    const std::uint64_t truncated = counts[0];
    const std::uint64_t extended = counts[1];
    const std::uint64_t typo = counts[2];
    const std::uint64_t redo = counts[3];
    const std::uint64_t audited = extended + typo + redo;
    std::cout << "retype_audit total=" << total
              << " truncated=" << truncated << " extended=" << extended
              << " typo=" << typo << " redo=" << redo << '\n';
    std::cout << "retype_audit_savable audited=" << audited
              << " savable=" << savable << " savable_top3=" << savableTop3
              << '\n';
    if (truncated + extended + typo + redo != total ||
        savableTop3 > savable || savable > audited) {
        return 1;
    }
    if (wantTruncated) {
        std::cout << "retype_truncated total=" << truncated
                  << " located=" << truncatedLocated
                  << " top3=" << truncatedTop3
                  << " unlocated=" << truncatedUnlocated << '\n';
        if (truncatedTop3 > truncatedLocated ||
            truncatedLocated + truncatedUnlocated != truncated) {
            return 1;
        }
    }
    if (wantUnlocated) {
        std::cout << "retype_unlocated audited=" << audited
                  << " located=" << savable
                  << " invalid_keys=" << unlocated[1]
                  << " empty_decode=" << unlocated[2]
                  << " target_missing=" << unlocated[3]
                  << " other=" << unlocated[4] << '\n';
        const std::uint64_t sum =
            unlocated[1] + unlocated[2] + unlocated[3] + unlocated[4];
        if (sum != audited - savable) {
            return 1;
        }
    }
    return 0;
}

/// 留出切分：前 (1-ratio) 条 commit 学习，其余评测。
struct HoldoutSplit {
    std::size_t learnEnd = 0;
    std::uint64_t learnCommits = 0;
    std::uint64_t holdoutCommits = 0;
    std::string from;
};

bool computeHoldoutSplit(const std::vector<Event> &events, double ratio,
                          HoldoutSplit &split, std::string &error) {
    std::uint64_t total = 0;
    for (const auto &event : events) {
        if (event.type == "commit" && !event.text.empty()) {
            ++total;
        }
    }
    if (total < 2) {
        error = "commit 太少，切不出留出段";
        return false;
    }
    const std::uint64_t holdout = static_cast<std::uint64_t>(
        static_cast<double>(total) * ratio + 0.5);
    if (holdout == 0 || holdout >= total) {
        error = "--holdout 比例切不出两侧样本";
        return false;
    }
    const std::uint64_t learn = total - holdout;
    std::uint64_t seen = 0;
    for (std::size_t i = 0; i < events.size(); ++i) {
        const auto &event = events[i];
        if (event.type != "commit" || event.text.empty()) {
            continue;
        }
        if (seen == learn) {
            split.learnEnd = i;
            split.learnCommits = learn;
            split.holdoutCommits = holdout;
            split.from = event.timeText;
            if (split.from.empty()) {
                error = "留出段起点没有时间戳";
                return false;
            }
            return true;
        }
        ++seen;
    }
    error = "找不到留出段起点";
    return false;
}

std::string weightsKey(std::string_view pattern, std::string_view target) {
    std::string key(pattern);
    key.push_back('\t');
    key.append(target);
    return key;
}

/// 学习侧重算的权重：键是 (keys,text)，值按同一 keys 下的最大次数归一到 1。
struct HoldoutWeights {
    std::unordered_map<std::string, double> weights;
    std::unordered_set<std::string> known;
    /// keys → 目标，按权重降序；候选补齐用。
    std::unordered_map<std::string, std::vector<std::string>> targets;
};

HoldoutWeights buildHoldoutWeights(const std::vector<Event> &events,
                                   std::size_t end) {
    std::unordered_map<std::string, std::uint64_t> counts;
    std::unordered_map<std::string, std::uint64_t> maxCounts;
    for (std::size_t i = 0; i < end; ++i) {
        const auto &event = events[i];
        if (event.type != "commit" || event.keys.empty() ||
            event.text.empty()) {
            continue;
        }
        const std::string key = weightsKey(event.keys, event.text);
        const std::uint64_t count = ++counts[key];
        std::uint64_t &best = maxCounts[event.keys];
        if (count > best) {
            best = count;
        }
    }
    HoldoutWeights built;
    for (const auto &[key, count] : counts) {
        const auto tab = key.find('\t');
        const std::string pattern = key.substr(0, tab);
        const auto best = maxCounts.find(pattern);
        const std::uint64_t max =
            best == maxCounts.end() ? 1 : best->second;
        built.weights[key] = static_cast<double>(count) /
                             static_cast<double>(std::max<std::uint64_t>(
                                 1, max));
        built.known.insert(key);
    }
    for (const auto &[key, weight] : built.weights) {
        const auto tab = key.find('\t');
        built.targets[key.substr(0, tab)].push_back(key.substr(tab + 1));
    }
    for (auto &[pattern, list] : built.targets) {
        std::sort(list.begin(), list.end(),
                  [&built, &pattern](const std::string &a,
                                     const std::string &b) {
                      const double wa = built.weights.at(weightsKey(pattern, a));
                      const double wb = built.weights.at(weightsKey(pattern, b));
                      if (wa != wb) {
                          return wa > wb;
                      }
                      return a < b;
                  });
    }
    return built;
}

void printHoldoutHeader(const HoldoutSplit &split,
                        const std::vector<Event> &events) {
    std::cout << "holdout_from=" << split.from
              << " learning_commits=" << split.learnCommits
              << " holdout_commits=" << split.holdoutCommits
              << " learning_events=" << split.learnEnd
              << " holdout_events=" << events.size() - split.learnEnd << '\n';
}

int runBase(const std::vector<Event> &events, const Options &options,
            Report &report, RunCapture *capture = nullptr) {
    huixin::PinyinCore core(options.dataDir);
    if (!core.available()) {
        std::cerr << "词库或语言模型不可用\n";
        return 3;
    }
    core.setupCorrection();

    std::size_t begin = 0;
    if (options.holdout) {
        HoldoutSplit split;
        std::string error;
        if (!computeHoldoutSplit(events, options.holdoutRatio, split, error)) {
            std::cerr << error << '\n';
            return 2;
        }
        printHoldoutHeader(split, events);
        begin = split.learnEnd;
    }

    Stats stats;
    std::uint64_t attempted = 0;
    if (capture) {
        capture->ranks.assign(events.size(), -1);
    }
    for (std::size_t index = begin; index < events.size(); ++index) {
        const auto &event = events[index];
        if (event.type == "retype") {
            ++stats.retype;
            continue;
        }
        if (event.type == "retract") {
            ++stats.retract;
            continue;
        }
        if (event.type != "commit") {
            continue;
        }
        if (event.text.empty()) {
            continue;
        }
        ++attempted;
        long rank = -1;
        // 每条 commit 单独建会话，学习关掉，只看词库的原始顺序。
        huixin::PinyinSession session(core.ime(), &core.corrector());
        session.setLearningEnabled(false);
        session.setUserDict(&core.userDict());
        if (typeKeys(session, event.keys)) {
            rank = locate(session.candidates(), event.text);
        }
        const Path path = pathOf(event);
        if (path == Path::Candidate) {
            recordCandidate(stats, session, event, rank,
                            options.missAudit ? &core : nullptr);
        } else {
            recordOffList(stats, path, event, rank);
        }
        report.row(event, Mode::Base, rank);
        if (capture) {
            capture->ranks[index] = rank;
        }
        session.clear();
    }

    if (attempted == 0) {
        std::cerr << "没有可用的记录: " << options.logPath << '\n';
        return 2;
    }

    if (capture) {
        capture->stats = stats;
        capture->attempted = attempted;
        return 0;
    }
    printStats(stats, true);
    if (options.byKeys) {
        printBuckets(stats);
    }
    return 0;
}

/// 把一条事件对应的动作喂给会话。
/// 只使用 PinyinSession 已有的方法与 session-probe 的喂法。
void feedEvent(huixin::PinyinSession &session, const Event &event) {
    if (event.type == "retype") {
        // 退格重打在对应 commit 处记账，这里不动缓冲。
    } else if (event.type == "retract") {
        // 删掉已上屏的字，下一次上屏由会话自己定性为撤回。
        session.deleteCommitted(1);
    }
}

int runSession(const std::vector<Event> &events, const Options &options,
               Report &report, RunCapture *capture = nullptr) {
    HoldoutSplit split;
    if (options.holdout) {
        std::string error;
        if (!computeHoldoutSplit(events, options.holdoutRatio, split, error)) {
            std::cerr << error << '\n';
            return 2;
        }
        printHoldoutHeader(split, events);
    }

    huixin::PinyinCore core(options.dataDir);
    if (!core.available()) {
        std::cerr << "词库或语言模型不可用\n";
        return 3;
    }
    core.setupCorrection();

    // full 模式在 session 之上叠全局权重。只读：不建线程、不落盘。
    // 有 --holdout 时不用磁盘上的全量权重，只用学习侧日志重算，
    // 否则等于拿评测段自己的选择背答案。
    std::unique_ptr<huixin::GlobalLearner> learner;
    HoldoutWeights rebuilt;
    const bool useRebuilt = options.mode == Mode::Full && options.holdout;
    if (useRebuilt) {
        rebuilt = buildHoldoutWeights(events, split.learnEnd);
        std::cout << "rebuilt_weights=" << rebuilt.weights.size() << '\n';
    } else if (options.mode == Mode::Full && !options.weightsDir.empty()) {
        huixin::LearnConfig config;
        config.enabled = false;
        config.dir = options.weightsDir;
        learner = std::make_unique<huixin::GlobalLearner>(config);
        learner->reload();
    }

    auto clock = std::make_shared<VirtualClock>();
    huixin::PinyinSession session(core.ime(), &core.corrector(),
                                  clockOf(clock));
    session.setLearningEnabled(true);
    session.setCharPinyin(&core.charPinyin());
    session.setWordIndex(&core.wordIndex());
    session.setAbbrevIndex(&core.abbrevIndex());
    session.setUserDict(&core.userDict());
    if (learner) {
        session.setGlobalLookup([&learner](std::string_view pattern,
                                           std::string_view target) {
            const auto record = learner->find(std::string(pattern),
                                              std::string(target));
            if (!record) {
                return 0.0;
            }
            return std::min(1.0, record->w);
        });
        session.setGlobalTargets(
            [&learner](std::string_view pattern) {
                return learner->targets(pattern);
            });
        session.setGlobalPromotion(
            [&learner](std::string_view pattern, std::string_view target) {
                return learner->promotionLevel(std::string(pattern),
                                               std::string(target));
            });
    } else if (useRebuilt) {
        session.setGlobalLookup(
            [&rebuilt](std::string_view pattern, std::string_view target) {
                const auto iter =
                    rebuilt.weights.find(weightsKey(pattern, target));
                if (iter == rebuilt.weights.end()) {
                    return 0.0;
                }
                return std::min(1.0, iter->second);
            });
        session.setGlobalTargets([&rebuilt](std::string_view pattern) {
            const auto iter = rebuilt.targets.find(std::string(pattern));
            if (iter == rebuilt.targets.end()) {
                return std::vector<std::string>();
            }
            return iter->second;
        });
    }
    if (options.hasGlobalWeight) {
        session.ranker().setGlobalWeight(options.globalWeight);
    }

    // 上下文 bigram 只在 full 且不切留出段时接：留出段不读磁盘权重，
    // ngram 与 weights 同一规则。命中计数由 replay 打印。
    std::shared_ptr<huixin::BigramModel> bigram;
    if (options.mode == Mode::Full && !options.holdout &&
        !options.weightsDir.empty()) {
        const std::filesystem::path ngramPath =
            std::filesystem::path(options.weightsDir) / "learning" /
            "ngram.tsv";
        std::error_code ec;
        if (std::filesystem::is_regular_file(ngramPath, ec) && !ec) {
            auto model = std::make_shared<huixin::BigramModel>();
            if (model->load(ngramPath.string()) && model->size() > 0) {
                bigram = std::move(model);
                session.setContextLookup(
                    [bigram](std::string_view previous,
                             std::string_view candidate) {
                        return bigram->score(previous, candidate);
                    });
                session.setContextPredict([bigram](std::string_view previous) {
                    return bigram->successors(previous);
                });
            }
        }
    }

    Stats stats;
    std::uint64_t attempted = 0;
    if (capture) {
        capture->ranks.assign(events.size(), -1);
    }
    std::uint64_t skippedKnown = 0;
    std::uint64_t maxEvidence = 0;
    bool haveTime = false;
    std::int64_t lastTime = 0;
    for (std::size_t index = 0; index < events.size(); ++index) {
        const auto &event = events[index];
        const bool evaluating =
            !options.holdout || index >= split.learnEnd;
        if (event.hasTime) {
            std::int64_t delta = haveTime ? event.time - lastTime : 0;
            if (delta < 0) {
                delta = 0;
            }
            clock->advance(delta * 1000);
            lastTime = event.time;
            haveTime = true;
        }
        // 和引擎一致：每个事件先按空闲判一次，隔够 5 分钟就结束旧会话。
        session.expireSession();
        if (!event.app.empty()) {
            session.noteApp(event.app);
        }

        if (event.type == "retract") {
            if (evaluating) {
                ++stats.retract;
            }
            feedEvent(session, event);
            maxEvidence = std::max(maxEvidence,
                                   session.tracker().evidenceCount());
            continue;
        }
        if (event.type == "retype") {
            if (evaluating) {
                ++stats.retype;
            }
            // 事件已挂到对应 commit 上，那里记证据；这里不再动缓冲。
            continue;
        }
        if (event.type != "commit") {
            continue;
        }
        if (event.text.empty()) {
            continue;
        }
        if (evaluating && options.excludeKnown &&
            rebuilt.known.count(weightsKey(event.keys, event.text)) != 0) {
            ++skippedKnown;
            continue;
        }
        if (evaluating) {
            ++attempted;
        }
        long rank = -1;
        ScoreDetail detail;
        const Path path = pathOf(event);
        if (options.reportDetail) {
            detail.path = pathName(path);
            detail.fullInput = fullSpelling(event, core);
        }
        if (typeKeys(session, event.keys)) {
            rank = locate(session.candidates(), event.text);
            // 得分要在 select 之前取：select 会重算剩余缓冲的候选表。
            if (options.reportDetail) {
                const auto &cands = session.candidates();
                const auto &scores = session.rankScores();
                const auto *model =
                    core.ime() ? core.ime()->model() : nullptr;
                if (!cands.empty()) {
                    detail.firstText = cands.front().text;
                    detail.firstCorrect = cands.front().correction;
                    detail.firstKind = kindOf(cands.front());
                    detail.firstUnigram =
                        unigramOf(model, detail.firstText);
                }
                if (cands.size() > 1) {
                    detail.secondText = cands[1].text;
                    detail.secondKind = kindOf(cands[1]);
                    detail.secondUnigram =
                        unigramOf(model, detail.secondText);
                }
                if (scores.size() == cands.size() && !scores.empty()) {
                    fillScore(detail.first, scores.front());
                    if (cands.size() > 1) {
                        detail.secondScore = scores[1].score;
                        fillScore(detail.second, scores[1]);
                    }
                    if (rank >= 0 &&
                        static_cast<std::size_t>(rank) < scores.size()) {
                        detail.hasTarget = true;
                        detail.targetCorrect =
                            cands[static_cast<std::size_t>(rank)].correction;
                        detail.targetKind =
                            kindOf(cands[static_cast<std::size_t>(rank)]);
                        fillScore(detail.target,
                                  scores[static_cast<std::size_t>(rank)]);
                        detail.targetUnigram = unigramOf(
                            model, event.text);
                    }
                }
            }
            if (bigram) {
                const auto &scores = session.rankScores();
                const bool any = std::any_of(
                    scores.begin(), scores.end(),
                    [](const huixin::RankedIndex &row) {
                        return row.context > 0.0;
                    });
                if (any) {
                    ++stats.bigramHits;
                }
                if (rank >= 0 &&
                    static_cast<std::size_t>(rank) < scores.size() &&
                    scores[static_cast<std::size_t>(rank)].context > 0.0) {
                    ++stats.bigramTargetHits;
                }
            }
            // 学习侧照常选中；评测侧只看名次，不再把答案喂回会话。
            if (rank >= 0 && (!options.holdout || !evaluating)) {
                // 名次是重排后的位置。select 失败只说明这条候选盖不住整串，
                // 证据记不上，但名次仍然有效。
                std::string chosen;
                session.select(static_cast<std::size_t>(rank), chosen);
                // 日志的 retype 记在这次上屏之前：用户改过串才上屏。
                // 只在上屏文本确实没变时记证据，避免名次和上屏不一致。
                if (event.hasRetype && !chosen.empty() &&
                    chosen == event.text) {
                    session.tracker().noteRetype(event.keys, event.text);
                }
            }
        }
        if (evaluating) {
            if (path == Path::Candidate) {
                recordCandidate(stats, session, event, rank,
                                options.missAudit ? &core : nullptr);
            } else {
                recordOffList(stats, path, event, rank);
            }
            report.row(event, options.mode, rank,
                       options.reportDetail ? &detail : nullptr);
            if (capture) {
                capture->ranks[index] = rank;
            }
        }
        session.clear();
        maxEvidence = std::max(maxEvidence, session.tracker().evidenceCount());
    }

    if (capture) {
        if (attempted == 0) {
            std::cerr << "没有可用的记录: " << options.logPath << '\n';
            return 2;
        }
        capture->stats = stats;
        capture->attempted = attempted;
        return 0;
    }
    // 会话信号是本人这份日志里的真实产出；为 0 的通道要看事件本身是否成立。
    std::cout << "session_signals retype=" << session.tracker().retypeSignals()
              << " retract=" << session.tracker().retractSignals()
              << " split=" << session.tracker().splitSignals()
              << " evidence_peak=" << maxEvidence << '\n';
    if (bigram) {
        std::cout << "bigram_hits=" << stats.bigramHits
                  << " bigram_target_hits=" << stats.bigramTargetHits
                  << " bigram_rows=" << bigram->size() << '\n';
    }

    if (options.excludeKnown) {
        const double total = static_cast<double>(split.holdoutCommits);
        const double ratio = total > 0.0
                                 ? static_cast<double>(skippedKnown) / total
                                 : 0.0;
        std::cout << "skipped_known=" << skippedKnown << std::fixed
                  << std::setprecision(3)
                  << " skipped_known_ratio=" << ratio
                  << " evaluated=" << attempted << '\n';
    }

    if (attempted == 0) {
        std::cerr << "没有可用的记录: " << options.logPath << '\n';
        return 2;
    }

    printStats(stats, true);
    if (options.byKeys) {
        printBuckets(stats);
    }
    return 0;
}

const char *modeName(Mode mode) {
    switch (mode) {
    case Mode::Logged:
        return "logged";
    case Mode::Base:
        return "base";
    case Mode::Session:
        return "session";
    case Mode::Full:
        return "full";
    }
    return "?";
}

/// 单个分类的比较结果。
struct DiffBucket {
    std::uint64_t n = 0;
    std::uint64_t improved = 0;
    std::uint64_t worsened = 0;
    std::uint64_t unchanged = 0;
};

/// 返回 -1 变好、1 变差、0 不变。名次 -1 表示没定位到：
/// 一边没定位到而另一边定位到，按定位到的为准；
/// 两边都没定位到就算不变。
int compareRank(long baseRank, long otherRank) {
    if (baseRank < 0 && otherRank < 0) {
        return 0;
    }
    if (baseRank < 0) {
        return -1;
    }
    if (otherRank < 0) {
        return 1;
    }
    if (otherRank < baseRank) {
        return -1;
    }
    if (otherRank > baseRank) {
        return 1;
    }
    return 0;
}

void countRank(DiffBucket &bucket, long baseRank, long otherRank) {
    ++bucket.n;
    switch (compareRank(baseRank, otherRank)) {
    case -1:
        ++bucket.improved;
        break;
    case 1:
        ++bucket.worsened;
        break;
    default:
        ++bucket.unchanged;
        break;
    }
}

void printDiffBucket(const char *label, const DiffBucket &bucket) {
    std::cout << "diff: " << label << " n=" << bucket.n
              << " improved=" << bucket.improved
              << " worsened=" << bucket.worsened
              << " unchanged=" << bucket.unchanged << '\n';
}

double top1Of(const RunCapture &capture) {
    if (capture.stats.commits == 0) {
        return 0.0;
    }
    return static_cast<double>(capture.stats.top1) /
           static_cast<double>(capture.stats.commits);
}

/// 同一条日志跑 base 与另一 mode 两遍，逐 commit 比名次。
/// 分类只用日志里已有的 retype / retract / split 事件，不按按键猜。
int runDiff(const std::vector<Event> &events, const Options &options) {
    Options baseOptions = options;
    baseOptions.mode = Mode::Base;
    baseOptions.hasDiff = false;
    Report noReport;
    RunCapture base;
    const int baseStatus = runBase(events, baseOptions, noReport, &base);
    if (baseStatus != 0) {
        return baseStatus;
    }

    Options otherOptions = options;
    otherOptions.mode = options.diffMode;
    otherOptions.hasDiff = false;
    RunCapture other;
    const int otherStatus = runSession(events, otherOptions, noReport, &other);
    if (otherStatus != 0) {
        return otherStatus;
    }

    // retype 事件按 of 挂到 commit 上，attachRetype 已经做过一遍；
    // 这里只数挂上的 commit，不重复解析 of。
    DiffBucket retype;
    for (std::size_t i = 0; i < events.size(); ++i) {
        if (events[i].type == "commit" && events[i].hasRetype) {
            countRank(retype, base.ranks[i], other.ranks[i]);
        }
    }

    // retract：日志写在原上屏被删之后、替代文本上屏之前。
    // 比较的是替代文本那次 commit 的名次，不猜 replaced 文本。
    DiffBucket retract;
    std::vector<std::size_t> commits;
    for (std::size_t i = 0; i < events.size(); ++i) {
        if (events[i].type == "commit") {
            commits.push_back(i);
        }
    }
    for (std::size_t i = 0; i < events.size(); ++i) {
        if (events[i].type != "retract") {
            continue;
        }
        std::size_t next = events.size();
        for (std::size_t j = i + 1; j < events.size(); ++j) {
            if (events[j].type == "commit") {
                next = j;
                break;
            }
        }
        if (next == events.size()) {
            continue;
        }
        // 日志的 chosen 是替代文本；对不上就不拿别的上屏充当撤回结果。
        if (!events[i].chosen.empty() &&
            events[next].text != events[i].chosen) {
            continue;
        }
        countRank(retract, base.ranks[next], other.ranks[next]);
    }

    // 日志里没有拆字标记：n=0，不按按键去猜。
    DiffBucket split;
    for (const auto &event : events) {
        if (event.type != "split" || !event.hasOf) {
            continue;
        }
        if (event.of == 0 || event.of > commits.size()) {
            continue;
        }
        const std::size_t target = commits[event.of - 1];
        countRank(split, base.ranks[target], other.ranks[target]);
    }

    printDiffBucket("retype", retype);
    printDiffBucket("retract", retract);
    printDiffBucket("split", split);

    const double baseTop1 = top1Of(base);
    const double otherTop1 = top1Of(other);
    double delta = otherTop1 - baseTop1;
    if (std::abs(delta) < 0.0005) {
        delta = 0.0;
    }
    const char *sign = delta > 0.0 ? "+" : (delta < 0.0 ? "-" : "");
    std::cout << "diff: top1 base=" << std::fixed << std::setprecision(3)
              << baseTop1 << " " << modeName(options.diffMode) << "="
              << otherTop1 << " delta=" << sign << std::abs(delta) << '\n';
    return 0;
}

/// 报表比对：读两份 --report TSV，按列名找列，逐行比名次。
/// 行数或 keys/pinyin/text 不一致时只报错，不打印统计。
struct ReportRow {
    std::string keys;
    std::string pinyin;
    std::string text;
    long rank = -1;
};

struct ReportTable {
    std::vector<std::string> header;
    std::vector<ReportRow> rows;
};

std::vector<std::string> splitTabs(const std::string &line) {
    std::vector<std::string> fields;
    std::size_t start = 0;
    for (;;) {
        const auto tab = line.find('\t', start);
        if (tab == std::string::npos) {
            fields.push_back(line.substr(start));
            break;
        }
        fields.push_back(line.substr(start, tab - start));
        start = tab + 1;
    }
    return fields;
}

int columnIndex(const std::vector<std::string> &header,
                const std::string &name) {
    for (std::size_t i = 0; i < header.size(); ++i) {
        if (header[i] == name) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

/// 名次串转数。空串表示这一行没跑该列，与 -1（没定位到）同一档。
bool parseRank(const std::string &text, long &rank) {
    if (text.empty()) {
        rank = -1;
        return true;
    }
    char *end = nullptr;
    const long parsed = std::strtol(text.c_str(), &end, 10);
    if (end == nullptr || *end != '\0' || parsed < -1) {
        return false;
    }
    rank = parsed;
    return true;
}

/// 读一份报表。表头里找不到 keys / pinyin / text / col 就失败。
bool readReport(const std::string &path, const std::string &col,
                ReportTable &table, std::string &error) {
    std::ifstream in(path);
    if (!in) {
        error = "打不开 " + path;
        return false;
    }
    std::string line;
    bool haveHeader = false;
    int keysIndex = -1;
    int pinyinIndex = -1;
    int textIndex = -1;
    int rankIndex = -1;
    bool hasEvents = false;
    std::uint64_t lineNo = 0;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (isBlank(line)) {
            continue;
        }
        if (!haveHeader) {
            table.header = splitTabs(line);
            keysIndex = columnIndex(table.header, "keys");
            pinyinIndex = columnIndex(table.header, "pinyin");
            textIndex = columnIndex(table.header, "text");
            rankIndex = columnIndex(table.header, col);
            hasEvents = columnIndex(table.header, "events") >= 0;
            for (const auto &[name, index] :
                 std::initializer_list<std::pair<const char *, int>>{
                     {"keys", keysIndex}, {"pinyin", pinyinIndex},
                     {"text", textIndex}, {col.c_str(), rankIndex}}) {
                if (index < 0) {
                    error = path + " 缺少列 " + name;
                    return false;
                }
            }
            haveHeader = true;
            continue;
        }
        ++lineNo;
        const std::vector<std::string> fields = splitTabs(line);
        // 汇总行（events top1_all top3_all mrr_all）不参与比对：
        // 表头有 events 列，且这一行首格就是 events。
        // 数据行的 keys 也可能是 events，所以还要求名次列装不下数字。
        if (fields.size() < table.header.size()) {
            if (hasEvents && fields.front() == "events") {
                continue;
            }
            error = "第 " + std::to_string(lineNo) + " 行列数不一致";
            return false;
        }
        if (fields.size() > table.header.size()) {
            error = "第 " + std::to_string(lineNo) + " 行列数不一致";
            return false;
        }
        long probe = -1;
        if (hasEvents && fields.front() == "events" &&
            !parseRank(fields[static_cast<std::size_t>(rankIndex)], probe)) {
            continue;
        }
        ReportRow row;
        row.keys = fields[static_cast<std::size_t>(keysIndex)];
        row.pinyin = fields[static_cast<std::size_t>(pinyinIndex)];
        row.text = fields[static_cast<std::size_t>(textIndex)];
        if (!parseRank(fields[static_cast<std::size_t>(rankIndex)], row.rank)) {
            error = "第 " + std::to_string(lineNo) + " 行 " + col +
                    " 不是名次: " + fields[static_cast<std::size_t>(rankIndex)];
            return false;
        }
        table.rows.push_back(std::move(row));
    }
    if (!haveHeader) {
        error = path + " 是空文件";
        return false;
    }
    return true;
}

struct ReportMove {
    std::string keys;
    std::string text;
    long a = -1;
    long b = -1;
};

/// 前三名是 0/1/2；-1 表示没定位到，不在前三。
bool inTop3(long rank) { return rank >= 0 && rank <= 2; }

struct ReportDiffStats {
    std::uint64_t aTop1 = 0;
    std::uint64_t aTop3 = 0;
    std::uint64_t aMiss = 0;
    std::uint64_t bTop1 = 0;
    std::uint64_t bTop3 = 0;
    std::uint64_t bMiss = 0;
    std::uint64_t movedOutOfTop3 = 0;
    std::vector<ReportMove> moves;
};

int reportDiff(const std::string &aPath, const std::string &bPath,
               const std::string &col, std::ostream &out,
               std::ostream &err) {
    ReportTable a;
    ReportTable b;
    std::string error;
    if (!readReport(aPath, col, a, error) ||
        !readReport(bPath, col, b, error)) {
        err << "report-diff: " << error << '\n';
        return 2;
    }
    if (a.rows.size() != b.rows.size()) {
        err << "report-diff: 行数不一致 a=" << a.rows.size()
            << " b=" << b.rows.size() << '\n';
        return 2;
    }
    for (std::size_t i = 0; i < a.rows.size(); ++i) {
        const ReportRow &left = a.rows[i];
        const ReportRow &right = b.rows[i];
        if (left.keys != right.keys || left.pinyin != right.pinyin ||
            left.text != right.text) {
            err << "report-diff: 第 " << (i + 1) << " 行不一致\n";
            return 2;
        }
    }

    ReportDiffStats stats;
    for (std::size_t i = 0; i < a.rows.size(); ++i) {
        const long left = a.rows[i].rank;
        const long right = b.rows[i].rank;
        if (left == 0) {
            ++stats.aTop1;
        }
        if (inTop3(left)) {
            ++stats.aTop3;
        }
        if (left == -1) {
            ++stats.aMiss;
        }
        if (right == 0) {
            ++stats.bTop1;
        }
        if (inTop3(right)) {
            ++stats.bTop3;
        }
        if (right == -1) {
            ++stats.bMiss;
        }
        // 跌出前三按字面口径：a 在前三（≤2），b 掉到 3 名以后。
        // b=-1 单列在 b_miss 里，不计入本条。
        if (inTop3(left) && right > 2) {
            ++stats.movedOutOfTop3;
        }
        // 位移：变化幅度 ≥2，或跨过第 1（0）名 / 前三（2）名的边界。
        const long delta = right - left;
        const bool crossesTop1 = (left == 0) != (right == 0);
        const bool crossesTop3 = inTop3(left) != inTop3(right);
        const bool moved = (delta >= 2 || delta <= -2) || crossesTop1 ||
                           crossesTop3;
        if (moved) {
            stats.moves.push_back(ReportMove{a.rows[i].keys,
                                             a.rows[i].text, left, right});
        }
    }
    // 按 |Δ| 降序；同幅度的保持日志顺序。
    std::stable_sort(stats.moves.begin(), stats.moves.end(),
                     [](const ReportMove &l, const ReportMove &r) {
                         return std::labs(l.b - l.a) > std::labs(r.b - r.a);
                     });

    out << "rows=" << a.rows.size() << '\n';
    out << "a_top1=" << stats.aTop1 << " a_top3=" << stats.aTop3
              << " a_miss=" << stats.aMiss << '\n';
    out << "b_top1=" << stats.bTop1 << " b_top3=" << stats.bTop3
              << " b_miss=" << stats.bMiss << '\n';
    out << "moved_out_of_top3=" << stats.movedOutOfTop3 << '\n';
    out << "moved=" << stats.moves.size() << '\n';
    for (const auto &move : stats.moves) {
        out << "keys=" << move.keys << " text=" << move.text
                  << " a=" << move.a << " b=" << move.b << '\n';
    }
    return 0;
}

/// 写一个临时报表文件。
bool writeFile(const std::string &path, const std::string &content) {
    std::ofstream out(path);
    if (!out) {
        return false;
    }
    out << content;
    return static_cast<bool>(out);
}

/// 自检计数与输出。
struct SelftestReporter {
    std::ostream &out;
    int total = 0;
    int pass = 0;
    int fail = 0;

    void check(const std::string &name, bool ok,
               const std::string &detail = std::string()) {
        ++total;
        if (ok) {
            ++pass;
            out << "PASS\t" << name << '\n';
            return;
        }
        ++fail;
        out << "FAIL\t" << name;
        if (!detail.empty()) {
            out << '\t' << detail;
        }
        out << '\n';
    }
};

/// --report-diff-selftest：造两份小报表，断言统计与退出码。
int reportDiffSelftest(SelftestReporter &rep, std::ostream &err) {
    std::error_code ec;
    std::string tmpl =
        std::filesystem::temp_directory_path(ec).string() +
        "/huixin-replay-selftest-XXXXXX";
    if (ec) {
        err << "拿不到临时目录\n";
        return 1;
    }
    std::vector<char> buffer(tmpl.begin(), tmpl.end());
    buffer.push_back('\0');
    if (::mkdtemp(buffer.data()) == nullptr) {
        err << "建不了临时目录: " << std::strerror(errno) << '\n';
        return 1;
    }
    const std::string dir(buffer.data());

    auto check = [&rep](const std::string &name, bool ok,
                        const std::string &detail = std::string()) {
        rep.check(name, ok, detail);
    };

    // 主用例：列顺序两表不同，按表头找列；末尾带汇总行。
    const std::string aPath = dir + "/a.tsv";
    const std::string bPath = dir + "/b.tsv";
    check("写主用例报表",
          writeFile(aPath,
                    "keys\tpinyin\ttext\tfull_rank\tevents\ttop1_all\t"
                    "top3_all\tmrr_all\n"
                    "a\ta\tX\t0\t1\t1\t1\t1.000\n"
                    "b\tb\tY\t1\t1\t0\t1\t0.500\n"
                    "c\tc\tZ\t2\t1\t0\t1\t0.333\n"
                    "d\td\tW\t-1\t1\t0\t0\t0.000\n"
                    "e\te\tV\t5\t1\t0\t0\t0.000\n"
                    "f\tf\tU\t4\t1\t0\t0\t0.000\n"
                    "g\tg\tT\t3\t1\t0\t0\t0.000\n"
                    "h\th\tS\t0\t1\t1\t1\t1.000\n"
                    "i\ti\tR\t10\t1\t0\t0\t0.000\n"
                    "j\tj\tQ\t2\t1\t0\t1\t0.333\n"
                    "events\t10\t2\t4\t0.500\n") &&
              writeFile(bPath,
                        "events\tkeys\tpinyin\ttext\tfull_rank\n"
                        "1\ta\ta\tX\t1\n"
                        "1\tb\tb\tY\t3\n"
                        "1\tc\tc\tZ\t2\n"
                        "1\td\td\tW\t0\n"
                        "1\te\te\tV\t5\n"
                        "1\tf\tf\tU\t9\n"
                        "1\tg\tg\tT\t-1\n"
                        "1\th\th\tS\t0\n"
                        "1\ti\ti\tR\t12\n"
                        "1\tj\tj\tQ\t-1\n"
                        "events\t10\t2\t4\t0.500\n"));

    const std::string expected =
        "rows=10\n"
        "a_top1=2 a_top3=5 a_miss=1\n"
        "b_top1=2 b_top3=4 b_miss=2\n"
        "moved_out_of_top3=1\n"
        "moved=7\n"
        "keys=f text=U a=4 b=9\n"
        "keys=g text=T a=3 b=-1\n"
        "keys=j text=Q a=2 b=-1\n"
        "keys=b text=Y a=1 b=3\n"
        "keys=i text=R a=10 b=12\n"
        "keys=a text=X a=0 b=1\n"
        "keys=d text=W a=-1 b=0\n";
    {
        std::ostringstream out;
        std::ostringstream err;
        const int status = reportDiff(aPath, bPath, "full_rank", out, err);
        check("主用例退出码", status == 0, "status=" + std::to_string(status));
        check("主用例统计与明细", out.str() == expected,
              "实际输出:\n" + out.str());
        check("主用例不报错", err.str().empty(), err.str());
    }

    // --col base_rank：只换列名，口径不变。
    const std::string baseA = dir + "/base-a.tsv";
    const std::string baseB = dir + "/base-b.tsv";
    check("写 base_rank 报表",
          writeFile(baseA,
                    "keys\tpinyin\ttext\tbase_rank\n"
                    "k1\tp1\tt1\t0\n"
                    "k2\tp2\tt2\t1\n") &&
              writeFile(baseB,
                        "keys\tpinyin\ttext\tbase_rank\n"
                        "k1\tp1\tt1\t2\n"
                        "k2\tp2\tt2\t1\n"));
    {
        std::ostringstream out;
        std::ostringstream err;
        const int status = reportDiff(baseA, baseB, "base_rank", out, err);
        const std::string expectedBase =
            "rows=2\n"
            "a_top1=1 a_top3=2 a_miss=0\n"
            "b_top1=0 b_top3=2 b_miss=0\n"
            "moved_out_of_top3=0\n"
            "moved=1\n"
            "keys=k1 text=t1 a=0 b=2\n";
        check("base_rank 退出码", status == 0,
              "status=" + std::to_string(status));
        check("base_rank 统计与明细", out.str() == expectedBase,
              "实际输出:\n" + out.str());
    }

    // 行数不一致：exit 2，不打印统计。
    {
        const std::string shortB = dir + "/short-b.tsv";
        writeFile(shortB,
                  "keys\tpinyin\ttext\tbase_rank\n"
                  "k1\tp1\tt1\t2\n");
        std::ostringstream out;
        std::ostringstream err;
        const int status = reportDiff(baseA, shortB, "base_rank", out, err);
        check("行数不一致 exit 2", status == 2,
              "status=" + std::to_string(status));
        check("行数不一致不打印统计", out.str().empty(), out.str());
        check("行数不一致报错",
              err.str().find("行数不一致") != std::string::npos, err.str());
    }

    // 同行数但 text 不同：exit 2，指出第几行。
    {
        const std::string badB = dir + "/bad-b.tsv";
        writeFile(badB,
                  "keys\tpinyin\ttext\tbase_rank\n"
                  "k1\tp1\tt1\t0\n"
                  "k2\tp2\ttX\t1\n");
        std::ostringstream out;
        std::ostringstream err;
        const int status = reportDiff(baseA, badB, "base_rank", out, err);
        check("text 不一致 exit 2", status == 2,
              "status=" + std::to_string(status));
        check("text 不一致不打印统计", out.str().empty(), out.str());
        check("text 不一致报第 2 行",
              err.str().find("第 2 行不一致") != std::string::npos, err.str());
    }

    std::filesystem::remove_all(dir, ec);
    return 0;
}

/// --report-diff-selftest 的 CLI 入口：只跑原有 13 项。
int runReportDiffSelftestCli(std::ostream &out, std::ostream &err) {
    SelftestReporter rep{out};
    if (reportDiffSelftest(rep, err) != 0) {
        return 1;
    }
    out << "total=" << rep.total << " pass=" << rep.pass
        << " fail=" << rep.fail << '\n';
    return rep.fail == 0 ? 0 : 1;
}

std::uint64_t nextRandom(std::uint64_t &state) {
    state += 0x9E3779B97F4A7C15ULL;
    std::uint64_t z = state;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

int writeSample(const std::vector<Event> &events, const Options &options) {
    std::vector<std::size_t> commits;
    for (std::size_t i = 0; i < events.size(); ++i) {
        if (events[i].type == "commit") {
            commits.push_back(i);
        }
    }
    if (options.sampleCount > commits.size()) {
        std::cerr << "样本不足: 需要 " << options.sampleCount << " 条，只有 "
                  << commits.size() << " 条\n";
        return 2;
    }
    if (options.outPath.empty()) {
        std::cerr << "--sample 需要 --out <path>\n";
        return 2;
    }

    std::uint64_t state = options.seed;
    const std::size_t take = static_cast<std::size_t>(options.sampleCount);
    for (std::size_t i = 0; i < take; ++i) {
        const std::size_t range = commits.size() - i;
        const std::size_t offset =
            static_cast<std::size_t>(nextRandom(state) % range);
        std::swap(commits[i], commits[i + offset]);
    }
    std::sort(commits.begin(), commits.begin() + static_cast<long>(take));

    std::ofstream out(options.outPath);
    if (!out) {
        std::cerr << "打不开输出文件: " << options.outPath << '\n';
        return 2;
    }
    for (std::size_t i = 0; i < take; ++i) {
        out << events[commits[i]].raw << '\n';
    }
    if (!out) {
        std::cerr << "写输出文件失败: " << options.outPath << '\n';
        return 2;
    }
    return 0;
}

bool parseUnsigned(const std::string &text, std::uint64_t &value) {
    if (text.empty()) {
        return false;
    }
    char *end = nullptr;
    const unsigned long long parsed =
        std::strtoull(text.c_str(), &end, 10);
    if (end == nullptr || *end != '\0') {
        return false;
    }
    value = parsed;
    return true;
}

bool parseDouble(const std::string &text, double &value) {
    if (text.empty()) {
        return false;
    }
    char *end = nullptr;
    const double parsed = std::strtod(text.c_str(), &end);
    if (end == nullptr || *end != '\0') {
        return false;
    }
    value = parsed;
    return true;
}

bool parseMode(const std::string &text, Mode &mode) {
    if (text == "logged") {
        mode = Mode::Logged;
    } else if (text == "base") {
        mode = Mode::Base;
    } else if (text == "session") {
        mode = Mode::Session;
    } else if (text == "full") {
        mode = Mode::Full;
    } else {
        return false;
    }
    return true;
}

/// 返回 0 继续，非 0 直接作为退出码。
int parseArgs(int argc, char **argv, Options &options, std::ostream &stdOut,
              std::ostream &err) {
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto value = [&](std::string &out) -> bool {
            if (i + 1 >= argc) {
                return false;
            }
            out = argv[++i];
            return true;
        };
        if (arg == "--log") {
            if (!value(options.logPath)) {
                printUsage(err);
                return 2;
            }
        } else if (arg.rfind("--log=", 0) == 0) {
            options.logPath = arg.substr(6);
        } else if (arg == "--mode") {
            std::string mode;
            if (!value(mode) || !parseMode(mode, options.mode)) {
                printUsage(err);
                return 2;
            }
            options.modeGiven = true;
        } else if (arg.rfind("--mode=", 0) == 0) {
            if (!parseMode(arg.substr(7), options.mode)) {
                printUsage(err);
                return 2;
            }
            options.modeGiven = true;
        } else if (arg == "--diff") {
            std::string mode;
            if (!value(mode) || !parseMode(mode, options.diffMode)) {
                printUsage(err);
                return 2;
            }
            options.hasDiff = true;
        } else if (arg.rfind("--diff=", 0) == 0) {
            if (!parseMode(arg.substr(7), options.diffMode)) {
                printUsage(err);
                return 2;
            }
            options.hasDiff = true;
        } else if (arg == "--report") {
            if (!value(options.reportPath)) {
                printUsage(err);
                return 2;
            }
        } else if (arg.rfind("--report=", 0) == 0) {
            options.reportPath = arg.substr(9);
        } else if (arg == "--report-diff") {
            if (!value(options.reportDiffA) || !value(options.reportDiffB)) {
                printUsage(err);
                return 2;
            }
            options.reportDiff = true;
        } else if (arg == "--col") {
            std::string col;
            if (!value(col)) {
                printUsage(err);
                return 2;
            }
            options.reportDiffCol = col;
            options.hasCol = true;
        } else if (arg.rfind("--col=", 0) == 0) {
            options.reportDiffCol = arg.substr(6);
            options.hasCol = true;
        } else if (arg == "--report-diff-selftest") {
            options.reportDiffSelftest = true;
        } else if (arg == "--by-keys") {
            options.byKeys = true;
        } else if (arg == "--report-detail") {
            options.reportDetail = true;
        } else if (arg == "--miss-audit") {
            options.missAudit = true;
        } else if (arg == "--retype-audit") {
            options.retypeAudit = true;
        } else if (arg == "--retype-unlocated") {
            // 单给时等价于「只跑审计 + 缺口判因」。
            options.retypeUnlocated = true;
            options.retypeAudit = true;
        } else if (arg == "--retype-truncated") {
            // 单给时等价于「只跑审计 + truncated 名次」。
            options.retypeTruncated = true;
            options.retypeAudit = true;
        } else if (arg == "--wide-cost") {
            options.wideCost = true;
        } else if (arg == "--weights-dir") {
            if (!value(options.weightsDir)) {
                printUsage(err);
                return 2;
            }
        } else if (arg.rfind("--weights-dir=", 0) == 0) {
            options.weightsDir = arg.substr(14);
        } else if (arg == "--data-dir") {
            if (!value(options.dataDir) || options.dataDir.empty()) {
                printUsage(err);
                return 2;
            }
        } else if (arg.rfind("--data-dir=", 0) == 0) {
            options.dataDir = arg.substr(11);
            if (options.dataDir.empty()) {
                printUsage(err);
                return 2;
            }
        } else if (arg == "--holdout") {
            std::string ratio;
            if (!value(ratio) || !parseDouble(ratio, options.holdoutRatio)) {
                printUsage(err);
                return 2;
            }
            options.holdout = true;
        } else if (arg.rfind("--holdout=", 0) == 0) {
            if (!parseDouble(arg.substr(10), options.holdoutRatio)) {
                printUsage(err);
                return 2;
            }
            options.holdout = true;
        } else if (arg == "--exclude-known") {
            options.excludeKnown = true;
        } else if (arg == "--global-weight") {
            std::string weight;
            if (!value(weight) || !parseDouble(weight, options.globalWeight) ||
                options.globalWeight < 0.0 || options.globalWeight > 1.0) {
                err << "--global-weight 取值须在 [0,1]\n";
                printUsage(err);
                return 2;
            }
            options.hasGlobalWeight = true;
        } else if (arg.rfind("--global-weight=", 0) == 0) {
            if (!parseDouble(arg.substr(16), options.globalWeight) ||
                options.globalWeight < 0.0 || options.globalWeight > 1.0) {
                err << "--global-weight 取值须在 [0,1]\n";
                printUsage(err);
                return 2;
            }
            options.hasGlobalWeight = true;
        } else if (arg == "--stats") {
            if (!value(options.statsPath) || options.statsPath.empty()) {
                printUsage(err);
                return 2;
            }
        } else if (arg.rfind("--stats=", 0) == 0) {
            options.statsPath = arg.substr(8);
            if (options.statsPath.empty()) {
                printUsage(err);
                return 2;
            }
        } else if (arg == "--date") {
            if (!value(options.date) || !isValidDate(options.date)) {
                err << "--date 须为 YYYY-MM-DD\n";
                printUsage(err);
                return 2;
            }
        } else if (arg.rfind("--date=", 0) == 0) {
            options.date = arg.substr(7);
            if (!isValidDate(options.date)) {
                err << "--date 须为 YYYY-MM-DD\n";
                printUsage(err);
                return 2;
            }
        } else if (arg == "--sample") {
            std::string count;
            if (!value(count) || !parseUnsigned(count, options.sampleCount)) {
                printUsage(err);
                return 2;
            }
            options.sample = true;
        } else if (arg.rfind("--sample=", 0) == 0) {
            if (!parseUnsigned(arg.substr(9), options.sampleCount)) {
                printUsage(err);
                return 2;
            }
            options.sample = true;
        } else if (arg == "--seed") {
            std::string seed;
            if (!value(seed) || !parseUnsigned(seed, options.seed)) {
                printUsage(err);
                return 2;
            }
        } else if (arg.rfind("--seed=", 0) == 0) {
            if (!parseUnsigned(arg.substr(7), options.seed)) {
                printUsage(err);
                return 2;
            }
        } else if (arg == "--out") {
            if (!value(options.outPath)) {
                printUsage(err);
                return 2;
            }
        } else if (arg.rfind("--out=", 0) == 0) {
            options.outPath = arg.substr(6);
        } else if (arg == "--help" || arg == "-h") {
            printUsage(stdOut);
            options.help = true;
            return 0;
        } else {
            err << "未知参数: " << arg << '\n';
            printUsage(err);
            return 2;
        }
    }

    if (options.reportDiff || options.hasCol || options.reportDiffSelftest) {
        if (options.reportDiffSelftest) {
            if (!options.logPath.empty() || options.reportDiff ||
                options.hasCol || !options.dataDir.empty()) {
                err << "--report-diff-selftest 不能和别的参数一起用\n";
                return 2;
            }
            return 0;
        }
        if (!options.reportDiff) {
            err << "--col 只能和 --report-diff 一起用\n";
            return 2;
        }
        if (options.reportDiffCol != "full_rank" &&
            options.reportDiffCol != "base_rank" &&
            options.reportDiffCol != "session_rank") {
            err << "--col 只接受 full_rank|base_rank|session_rank\n";
            return 2;
        }
        if (!options.logPath.empty() || options.hasDiff || options.sample ||
            !options.reportPath.empty() || !options.statsPath.empty() ||
            options.mode != Mode::Logged || !options.weightsDir.empty() ||
            !options.dataDir.empty() ||
            options.holdout || options.excludeKnown ||
            !options.date.empty() || !options.outPath.empty() ||
            options.hasGlobalWeight || options.byKeys ||
            options.reportDetail || options.wideCost) {
            err << "--report-diff 不能和别的回放参数一起用\n";
            return 2;
        }
        return 0;
    }
    if (options.logPath.empty()) {
        printUsage(err);
        return 2;
    }
    // --wide-cost 自成一份测量：它不建会话、不读权重，也不产出报表。
    // 和其它输出参数一起给会被静默忽略，直接拒掉。
    if (options.wideCost &&
        (!options.reportPath.empty() || !options.statsPath.empty() ||
         options.hasDiff || options.holdout || options.sample ||
         options.reportDetail || options.missAudit ||
         !options.weightsDir.empty())) {
        err << "--wide-cost 只和 --log 一起用\n";
        return 2;
    }
    if (!options.weightsDir.empty()) {
        std::error_code ec;
        const bool exists = std::filesystem::exists(options.weightsDir, ec);
        const bool directory =
            !ec && std::filesystem::is_directory(options.weightsDir, ec);
        if (ec || !exists || !directory) {
            err << "权重目录不存在: " << options.weightsDir << '\n';
            return 2;
        }
    }
    if (!options.dataDir.empty()) {
        std::error_code ec;
        const bool exists = std::filesystem::exists(options.dataDir, ec);
        const bool directory =
            !ec && std::filesystem::is_directory(options.dataDir, ec);
        if (ec || !exists || !directory) {
            err << "数据目录不存在: " << options.dataDir << '\n';
            return 2;
        }
    }
    if (options.sample && options.outPath.empty()) {
        err << "--sample 需要 --out <path>\n";
        return 2;
    }
    if (!options.sample && !options.outPath.empty()) {
        err << "--out 只能和 --sample 一起用\n";
        return 2;
    }
    if (options.retypeAudit && (options.sample || !options.statsPath.empty() ||
                                options.hasDiff)) {
        err << "--retype-audit 不能和 --sample / --stats / --diff 一起用\n";
        return 2;
    }
    if (!options.statsPath.empty() && options.sample) {
        err << "--stats 与 --sample 不能同时用\n";
        return 2;
    }
    if (!options.date.empty() && options.statsPath.empty()) {
        err << "--date 只能和 --stats 一起用\n";
        return 2;
    }
    if (options.holdout &&
        !(options.holdoutRatio > 0.0 && options.holdoutRatio < 1.0)) {
        err << "--holdout 取值须在 (0,1)\n";
        return 2;
    }
    if (options.holdout && options.mode == Mode::Logged) {
        err << "--holdout 只用于 base/session/full\n";
        return 2;
    }
    if (options.holdout && !options.statsPath.empty()) {
        err << "--holdout 与 --stats 不能同时用\n";
        return 2;
    }
    if (options.excludeKnown && !options.holdout) {
        err << "--exclude-known 必须和 --holdout 一起用\n";
        return 2;
    }
    if (options.excludeKnown && options.mode != Mode::Full) {
        err << "--exclude-known 只用于 --mode full\n";
        return 2;
    }
    if (options.hasDiff) {
        if (options.mode != Mode::Base) {
            err << "--diff 需要 --mode base\n";
            return 2;
        }
        if (options.diffMode == Mode::Logged ||
            options.diffMode == Mode::Base) {
            err << "--diff 的 mode 只接受 session 或 full\n";
            return 2;
        }
        if (options.holdout || options.excludeKnown || options.sample ||
            !options.reportPath.empty() || !options.statsPath.empty()) {
            err << "--diff 不能和 --holdout / --exclude-known /"
                         " --sample / --report / --stats 一起用\n";
            return 2;
        }
    }
    return 0;
}

/// 回放分支的哨兵：CLI 层返回它表示交给 main 继续回放。
constexpr int kContinueReplay = -1;

int runSelftest(std::ostream &out, std::ostream &err);

/// CLI 层：版本、帮助、自检与参数校验。
/// 返回 >=0 表示已处理完、直接作为退出码；返回 kContinueReplay 交给 main 回放。
int runCli(int argc, char **argv, Options &options, std::ostream &out,
           std::ostream &err) {
    bool hasVersion = false;
    bool hasJson = false;
    for (int i = 1; i < argc; ++i) {
        const std::string arg(argv[i]);
        if (arg == "--version") {
            hasVersion = true;
        } else if (arg == "--json") {
            hasJson = true;
        }
    }
    if (hasVersion) {
        if (hasJson) {
            out << "{\"version\":\"" << HUIXIN_VERSION << "\"}\n";
        } else {
            out << "huixin-replay " << HUIXIN_VERSION << '\n';
        }
        return 0;
    }
    bool hasSelftest = false;
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--selftest") {
            hasSelftest = true;
        }
    }
    if (hasSelftest) {
        if (argc != 2 || std::string(argv[1]) != "--selftest") {
            err << "--selftest 不能和别的参数一起用\n";
            return 2;
        }
        return runSelftest(out, err);
    }
    const int argStatus = parseArgs(argc, argv, options, out, err);
    if (options.help) {
        return 0;
    }
    if (argStatus != 0) {
        return argStatus;
    }
    if (options.reportDiffSelftest) {
        return runReportDiffSelftestCli(out, err);
    }
    if (options.reportDiff) {
        return reportDiff(options.reportDiffA, options.reportDiffB,
                          options.reportDiffCol, out, err);
    }
    return kContinueReplay;
}

/// --selftest：原有 13 项 + 7 项 CLI 自检。
int runSelftest(std::ostream &out, std::ostream &err) {
    SelftestReporter rep{out};
    if (reportDiffSelftest(rep, err) != 0) {
        return 1;
    }

    struct CliRun {
        int status;
        std::string out;
        std::string err;
    };
    auto invoke = [](std::vector<std::string> args) {
        args.insert(args.begin(), "huixin-replay");
        std::vector<char *> argv;
        argv.reserve(args.size());
        for (auto &arg : args) {
            argv.push_back(arg.data());
        }
        Options options;
        std::ostringstream outStream;
        std::ostringstream errStream;
        const int status = runCli(static_cast<int>(argv.size()), argv.data(),
                                  options, outStream, errStream);
        return CliRun{status, outStream.str(), errStream.str()};
    };
    const std::string versionLine =
        std::string("huixin-replay ") + HUIXIN_VERSION + "\n";
    const std::string versionJsonLine =
        std::string("{\"version\":\"") + HUIXIN_VERSION + "\"}\n";

    {
        const CliRun r = invoke({"--version"});
        rep.check("--version 输出",
                  r.status == 0 && r.out == versionLine && r.err.empty(),
                  "status=" + std::to_string(r.status));
    }
    {
        const CliRun r = invoke({"--bogus", "--version"});
        rep.check("--version 优先于非法参数",
                  r.status == 0 && r.out == versionLine && r.err.empty(),
                  "status=" + std::to_string(r.status));
    }
    {
        const CliRun r1 = invoke({"--version", "--json"});
        const CliRun r2 = invoke({"--json", "--version"});
        const bool ok = r1.status == 0 && r1.out == versionJsonLine &&
            r1.err.empty() && r2.status == 0 && r2.out == versionJsonLine &&
            r2.err.empty();
        rep.check("--version --json 输出单行 JSON", ok,
                  "status=" + std::to_string(r1.status) + "/" +
                      std::to_string(r2.status));
    }
    {
        const CliRun r = invoke({"--version", "--json=1"});
        rep.check("--version --json=1 仍打文本",
                  r.status == 0 && r.out == versionLine && r.err.empty(),
                  "status=" + std::to_string(r.status));
    }
    {
        const CliRun r = invoke({"--version=1"});
        rep.check("--version=1 未知参数退 2",
                  r.status == 2 && r.out.empty() && !r.err.empty(),
                  "status=" + std::to_string(r.status));
    }
    {
        const CliRun r = invoke({"--help"});
        const bool ok = r.status == 0 && !r.out.empty() &&
            r.out.find("--version") != std::string::npos &&
            r.out.find("--selftest") != std::string::npos && r.err.empty();
        rep.check("--help 退 0", ok, "status=" + std::to_string(r.status));
    }
    {
        const CliRun r = invoke({"--bogus"});
        const bool ok = r.status == 2 && r.out.empty() &&
            r.err.find("未知参数: --bogus") != std::string::npos;
        rep.check("未知参数退 2", ok, "status=" + std::to_string(r.status));
    }
    {
        const CliRun r = invoke({"--report-diff-selftest", "--log", "x"});
        const bool ok = r.status == 2 && r.out.empty() &&
            r.err.find("--report-diff-selftest 不能和别的参数一起用") !=
                std::string::npos;
        rep.check("--report-diff-selftest 与 --log 互斥退 2", ok,
                  "status=" + std::to_string(r.status));
    }
    {
        const CliRun r = invoke({"--col", "full_rank"});
        const bool ok = r.status == 2 && r.out.empty() &&
            r.err.find("--col 只能和 --report-diff 一起用") !=
                std::string::npos;
        rep.check("--col 单独退 2", ok,
                  "status=" + std::to_string(r.status));
    }
    {
        const CliRun r =
            invoke({"--holdout", "1.5", "--log", "x", "--mode", "full"});
        const bool ok = r.status == 2 && r.out.empty() &&
            r.err.find("--holdout 取值须在 (0,1)") != std::string::npos;
        rep.check("--holdout 越界退 2", ok,
                  "status=" + std::to_string(r.status));
    }

    out << "total=" << rep.total << " pass=" << rep.pass
        << " fail=" << rep.fail << '\n';
    return rep.fail == 0 ? 0 : 1;
}

} // namespace

int main(int argc, char **argv) {
    Options options;
    const int cliStatus = runCli(argc, argv, options, std::cout, std::cerr);
    if (cliStatus != kContinueReplay) {
        return cliStatus;
    }

    // 命令行输出要能直接比对，日志只留告警。
    huixin::platform::setLogLevel(huixin::platform::LogLevel::Error);

    std::ifstream input(options.logPath);
    if (!input) {
        std::cerr << "打不开日志文件: " << options.logPath << '\n';
        return 2;
    }

    std::vector<Event> events;
    std::uint64_t malformed = 0;
    std::string line;
    while (std::getline(input, line)) {
        Event event;
        bool bad = false;
        if (parseLine(line, event, bad)) {
            events.push_back(std::move(event));
        } else if (bad) {
            ++malformed;
        }
    }

    attachRetype(events);

    if (options.sample) {
        const int sampleStatus = writeSample(events, options);
        if (sampleStatus != 0) {
            return sampleStatus;
        }
    }

    if (!options.statsPath.empty()) {
        return runStats(events, malformed, options);
    }

    if (options.hasDiff) {
        return runDiff(events, options);
    }

    if (options.wideCost) {
        return runWideCost(events, options);
    }

    // --retype-audit 单给时只跑审计；同时给了 --mode 就先审计再照常回放。
    if (options.retypeAudit && !options.modeGiven) {
        return runRetypeAudit(events, &options);
    }

    Report report;
    if (!report.open(options.reportPath, options.mode == Mode::Full,
                     options.reportDetail)) {
        std::cerr << "打不开报表文件: " << options.reportPath << '\n';
        return 2;
    }

    switch (options.mode) {
    case Mode::Logged:
        if (options.retypeAudit && runRetypeAudit(events, &options) != 0) {
            return 1;
        }
        return runLogged(events, malformed, options, report);
    case Mode::Base:
        if (options.retypeAudit && runRetypeAudit(events, &options) != 0) {
            return 1;
        }
        return runBase(events, options, report);
    case Mode::Session:
    case Mode::Full:
        // 审计先打；审计本身失败时仍跑完回放，最后以审计的退出码报错。
        {
            const int auditStatus =
                options.retypeAudit ? runRetypeAudit(events, &options) : 0;
            const int replayStatus = runSession(events, options, report);
            if (replayStatus != 0) {
                return replayStatus;
            }
            return auditStatus;
        }
    }
    return 2;
}
