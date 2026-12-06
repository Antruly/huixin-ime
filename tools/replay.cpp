// huixin-replay：离线回放事件日志，算出首选率 / top3 / MRR / 平均名次。
// 只读 JSONL 文件，不依赖 fcitx5。

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <string>
#include <string_view>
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

struct Stats {
    std::uint64_t valid = 0;
    std::uint64_t skipped = 0;
    std::uint64_t commits = 0;
    std::uint64_t top1 = 0;
    std::uint64_t top3 = 0;
    std::uint64_t retype = 0;
    std::uint64_t retract = 0;
    double mrr = 0;
    double rank = 0;
};

bool isBlank(std::string_view line) {
    for (const char c : line) {
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n') {
            return false;
        }
    }
    return true;
}

void printUsage() {
    std::cerr << "用法: huixin-replay --log <path>\n";
}

int run(const std::string &path) {
    std::ifstream input(path);
    if (!input) {
        std::cerr << "打不开日志文件: " << path << '\n';
        return 2;
    }

    Stats stats;
    std::string line;
    while (std::getline(input, line)) {
        if (isBlank(line)) {
            continue;
        }
        std::map<std::string, Value> object;
        Parser parser(line);
        if (!parser.parseObject(object)) {
            ++stats.skipped;
            continue;
        }

        const auto eventIt = object.find("event");
        if (eventIt == object.end() ||
            eventIt->second.type != Value::Type::String) {
            ++stats.skipped;
            continue;
        }
        ++stats.valid;

        const std::string &event = eventIt->second.text;
        if (event == "retype") {
            ++stats.retype;
        } else if (event == "retract") {
            ++stats.retract;
        } else if (event == "commit") {
            const auto indexIt = object.find("index");
            if (indexIt == object.end() ||
                indexIt->second.type != Value::Type::Number ||
                indexIt->second.number < 0) {
                ++stats.skipped;
                continue;
            }
            const auto rank =
                static_cast<std::uint64_t>(indexIt->second.number);
            ++stats.commits;
            stats.rank += static_cast<double>(rank);
            stats.mrr += 1.0 / static_cast<double>(rank + 1);
            if (rank == 0) {
                ++stats.top1;
            }
            if (rank < 3) {
                ++stats.top3;
            }
        }
    }

    if (stats.valid == 0 || stats.commits == 0) {
        std::cerr << "没有可用的记录: " << path << '\n';
        return 2;
    }

    const double count = static_cast<double>(stats.commits);
    std::cout << "commits=" << stats.commits << std::fixed
              << std::setprecision(3) << " top1="
              << static_cast<double>(stats.top1) / count << " top3="
              << static_cast<double>(stats.top3) / count
              << " mrr=" << stats.mrr / count
              << " avg_rank=" << stats.rank / count << '\n';
    std::cout << "retype=" << stats.retype << " retract=" << stats.retract
              << '\n';

    if (stats.skipped != 0) {
        std::cerr << "skipped=" << stats.skipped << '\n';
    }
    return 0;
}

} // namespace

int main(int argc, char **argv) {
    std::string path;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--log") {
            if (i + 1 >= argc) {
                printUsage();
                return 2;
            }
            path = argv[++i];
        } else if (arg.rfind("--log=", 0) == 0) {
            path = arg.substr(6);
        } else if (arg == "--help" || arg == "-h") {
            printUsage();
            return 0;
        } else {
            std::cerr << "未知参数: " << arg << '\n';
            printUsage();
            return 2;
        }
    }

    if (path.empty()) {
        printUsage();
        return 2;
    }
    return run(path);
}
