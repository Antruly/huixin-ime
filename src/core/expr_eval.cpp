#include "expr_eval.h"

#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string>
#include <string_view>

namespace huixin {

namespace {

bool isDigit(char ch) { return ch >= '0' && ch <= '9'; }

bool isArithChar(char ch) {
    return isDigit(ch) || ch == '.' || ch == '+' || ch == '-' || ch == '*' ||
           ch == '/' || ch == '(' || ch == ')' || ch == '%';
}

bool isFullwidthOpenAt(std::string_view text, std::size_t end) {
    return end >= 3 &&
           static_cast<unsigned char>(text[end - 3]) == 0xEF &&
           static_cast<unsigned char>(text[end - 2]) == 0xBC &&
           static_cast<unsigned char>(text[end - 1]) == 0x88;
}

bool isFullwidthCloseAt(std::string_view text, std::size_t end) {
    return end >= 3 &&
           static_cast<unsigned char>(text[end - 3]) == 0xEF &&
           static_cast<unsigned char>(text[end - 2]) == 0xBC &&
           static_cast<unsigned char>(text[end - 1]) == 0x89;
}

class Parser {
public:
    explicit Parser(std::string_view text) : text_(text) {}

    bool ok() const { return ok_; }
    bool hasBinary() const { return binary_; }
    std::size_t pos() const { return pos_; }

    double parseExpr() {
        double value = parseTerm();
        while (ok_ && pos_ < text_.size()) {
            const char op = text_[pos_];
            if (op != '+' && op != '-') {
                break;
            }
            ++pos_;
            binary_ = true;
            const double rhs = parseTerm();
            value = op == '+' ? value + rhs : value - rhs;
        }
        return value;
    }

private:
    double parseTerm() {
        double value = parseUnary();
        while (ok_ && pos_ < text_.size()) {
            const char op = text_[pos_];
            if (op != '*' && op != '/' && op != '%') {
                break;
            }
            ++pos_;
            binary_ = true;
            const double rhs = parseUnary();
            if (!ok_) {
                return 0.0;
            }
            if (op == '*') {
                value *= rhs;
            } else if (rhs == 0.0) {
                ok_ = false;
                return 0.0;
            } else if (op == '/') {
                value /= rhs;
            } else {
                value = std::fmod(value, rhs);
            }
        }
        return value;
    }

    double parseUnary() {
        if (ok_ && pos_ < text_.size() &&
            (text_[pos_] == '+' || text_[pos_] == '-')) {
            const char op = text_[pos_++];
            const double value = parseUnary();
            return op == '-' ? -value : value;
        }
        return parsePrimary();
    }

    double parsePrimary() {
        if (!ok_) {
            return 0.0;
        }
        if (pos_ >= text_.size()) {
            ok_ = false;
            return 0.0;
        }
        if (text_[pos_] == '(') {
            if (++depth_ > kArithMaxLength) {
                ok_ = false;
                return 0.0;
            }
            ++pos_;
            const double value = parseExpr();
            if (!ok_) {
                return 0.0;
            }
            if (pos_ >= text_.size() || text_[pos_] != ')') {
                ok_ = false;
                return 0.0;
            }
            ++pos_;
            --depth_;
            return value;
        }
        return parseNumber();
    }

    double parseNumber() {
        const std::size_t start = pos_;
        while (pos_ < text_.size() && isDigit(text_[pos_])) {
            ++pos_;
        }
        if (pos_ < text_.size() && text_[pos_] == '.') {
            ++pos_;
            while (pos_ < text_.size() && isDigit(text_[pos_])) {
                ++pos_;
            }
        }
        if (pos_ == start ||
            (pos_ == start + 1 && text_[start] == '.')) {
            ok_ = false;
            return 0.0;
        }
        const std::string token(text_.substr(start, pos_ - start));
        char *end = nullptr;
        const double value = std::strtod(token.c_str(), &end);
        if (end != token.c_str() + token.size()) {
            ok_ = false;
            return 0.0;
        }
        return value;
    }

    std::string_view text_;
    std::size_t pos_ = 0;
    std::size_t depth_ = 0;
    bool ok_ = true;
    bool binary_ = false;
};

std::optional<std::string> formatResult(double value) {
    if (!std::isfinite(value)) {
        return std::nullopt;
    }
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::fixed << std::setprecision(4) << value;
    std::string text = out.str();
    if (text.find('.') != std::string::npos) {
        while (!text.empty() && text.back() == '0') {
            text.pop_back();
        }
        if (!text.empty() && text.back() == '.') {
            text.pop_back();
        }
    }
    if (text == "-0") {
        text = "0";
    }
    return text;
}

} // namespace

std::optional<std::string> evalArith(std::string_view expr) {
    if (expr.empty() || expr.size() > kArithMaxLength) {
        return std::nullopt;
    }
    for (const char ch : expr) {
        if (!isArithChar(ch)) {
            return std::nullopt;
        }
    }
    Parser parser(expr);
    const double value = parser.parseExpr();
    if (!parser.ok() || !parser.hasBinary() || parser.pos() != expr.size()) {
        return std::nullopt;
    }
    return formatResult(value);
}

std::optional<std::string_view> arithTailBefore(std::string_view beforeCursor) {
    if (beforeCursor.empty()) {
        return std::nullopt;
    }
    const std::size_t end = beforeCursor.size();
    const char last = beforeCursor[end - 1];
    if (!isDigit(last) && last != ')' &&
        !isFullwidthCloseAt(beforeCursor, end)) {
        return std::nullopt;
    }
    std::size_t start = end;
    std::size_t chars = 0;
    while (start > 0) {
        if (isArithChar(beforeCursor[start - 1])) {
            --start;
        } else if (isFullwidthCloseAt(beforeCursor, start)) {
            start -= 3;
        } else if (isFullwidthOpenAt(beforeCursor, start)) {
            start -= 3;
        } else {
            break;
        }
        if (++chars > kArithMaxLength) {
            return std::nullopt;
        }
    }
    return beforeCursor.substr(start);
}

std::optional<std::string> normalizeArith(std::string_view expr) {
    std::string out;
    out.reserve(expr.size());
    for (std::size_t i = 0; i < expr.size();) {
        const char ch = expr[i];
        if (isArithChar(ch)) {
            out.push_back(ch);
            ++i;
        } else if (i + 3 <= expr.size() &&
                   isFullwidthOpenAt(expr, i + 3)) {
            out.push_back('(');
            i += 3;
        } else if (i + 3 <= expr.size() &&
                   isFullwidthCloseAt(expr, i + 3)) {
            out.push_back(')');
            i += 3;
        } else {
            return std::nullopt;
        }
    }
    return out;
}

} // namespace huixin
