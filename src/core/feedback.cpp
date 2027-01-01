#include "feedback.h"

#include "platform.h"

#include <cstdio>
#include <filesystem>
#include <string>
#include <utility>

namespace huixin {

namespace {

std::size_t utf8SequenceLength(unsigned char lead) {
    if (lead < 0x80) {
        return 1;
    }
    if ((lead & 0xE0) == 0xC0) {
        return 2;
    }
    if ((lead & 0xF0) == 0xE0) {
        return 3;
    }
    if ((lead & 0xF8) == 0xF0) {
        return 4;
    }
    return 1;
}

/// 从字节串位置 i 解一个 UTF-8 码点；坏字节按单字节跳过。
std::uint32_t nextCodepoint(std::string_view text, std::size_t &i) {
    if (i >= text.size()) {
        return 0;
    }
    const auto lead = static_cast<unsigned char>(text[i]);
    const std::size_t length = utf8SequenceLength(lead);
    if (i + length > text.size()) {
        ++i;
        return 0;
    }
    for (std::size_t k = 1; k < length; ++k) {
        if ((static_cast<unsigned char>(text[i + k]) & 0xC0) != 0x80) {
            ++i;
            return 0;
        }
    }
    std::uint32_t cp = 0;
    if (length == 1) {
        cp = lead;
    } else if (length == 2) {
        cp = ((lead & 0x1Fu) << 6) |
             (static_cast<unsigned char>(text[i + 1]) & 0x3Fu);
    } else if (length == 3) {
        cp = ((lead & 0x0Fu) << 12) |
             ((static_cast<unsigned char>(text[i + 1]) & 0x3Fu) << 6) |
             (static_cast<unsigned char>(text[i + 2]) & 0x3Fu);
    } else {
        cp = ((lead & 0x07u) << 18) |
             ((static_cast<unsigned char>(text[i + 1]) & 0x3Fu) << 12) |
             ((static_cast<unsigned char>(text[i + 2]) & 0x3Fu) << 6) |
             (static_cast<unsigned char>(text[i + 3]) & 0x3Fu);
    }
    i += length;
    return cp;
}

std::string stampForFile(std::chrono::system_clock::time_point now) {
    const std::string iso = platform::formatLocalIso(now);
    if (iso.size() < 19) {
        return "00000000-000000";
    }
    std::string stamp;
    stamp.reserve(15);
    stamp += iso.substr(0, 4);
    stamp += iso.substr(5, 2);
    stamp += iso.substr(8, 2);
    stamp += '-';
    stamp += iso.substr(11, 2);
    stamp += iso.substr(14, 2);
    stamp += iso.substr(17, 2);
    return stamp;
}

void appendEscaped(std::string &out, std::string_view text) {
    out += '"';
    out += feedbackJsonEscape(text);
    out += '"';
}

std::string serializeRecent(const FeedbackEvent &event) {
    std::string out;
    out.reserve(192);
    out += "{\"ts\":";
    appendEscaped(out, event.ts);
    out += ",\"kind\":";
    appendEscaped(out, event.kind);
    out += ",\"app\":";
    appendEscaped(out, event.app);
    out += ",\"keys\":";
    appendEscaped(out, event.keys);
    out += ",\"pinyin\":";
    appendEscaped(out, event.pinyin);
    out += ",\"text\":";
    appendEscaped(out, event.text);
    out += ",\"index\":";
    out += std::to_string(event.index);
    out += ",\"corrected\":";
    out += event.corrected ? "true" : "false";
    out += ",\"source\":";
    appendEscaped(out, event.source);
    out += ",\"ms\":";
    out += std::to_string(event.ms);
    out += ",\"top\":[";
    for (std::size_t i = 0; i < event.top.size(); ++i) {
        if (i != 0) {
            out += ',';
        }
        appendEscaped(out, event.top[i]);
    }
    out += "],\"before\":";
    appendEscaped(out, event.before);
    out += ",\"after\":";
    appendEscaped(out, event.after);
    out += ",\"key\":";
    appendEscaped(out, event.key);
    out += ",\"chosen\":";
    appendEscaped(out, event.chosen);
    out += '}';
    return out;
}

std::string serializeFollowup(const FeedbackFollowup &item) {
    std::string out;
    out.reserve(96);
    out += "{\"ts\":";
    appendEscaped(out, item.ts);
    out += ",\"app\":";
    appendEscaped(out, item.app);
    out += ",\"text\":";
    appendEscaped(out, item.text);
    out += ",\"keys\":";
    appendEscaped(out, item.keys);
    out += ",\"source\":";
    appendEscaped(out, item.source);
    out += '}';
    return out;
}

/// 从 JSON 文本位置 i 解析一个字符串，i 指向开头引号；返回解码后的内容。
std::string parseJsonString(std::string_view json, std::size_t &i) {
    std::string out;
    if (i >= json.size() || json[i] != '"') {
        return out;
    }
    ++i;
    while (i < json.size()) {
        const char ch = json[i++];
        if (ch == '"') {
            break;
        }
        if (ch != '\\') {
            out += ch;
            continue;
        }
        if (i >= json.size()) {
            break;
        }
        const char esc = json[i++];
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
            if (i + 4 > json.size()) {
                break;
            }
            unsigned int code = 0;
            for (int k = 0; k < 4; ++k) {
                const char hex = json[i + static_cast<std::size_t>(k)];
                code <<= 4;
                if (hex >= '0' && hex <= '9') {
                    code |= static_cast<unsigned int>(hex - '0');
                } else if (hex >= 'a' && hex <= 'f') {
                    code |= static_cast<unsigned int>(hex - 'a' + 10);
                } else if (hex >= 'A' && hex <= 'F') {
                    code |= static_cast<unsigned int>(hex - 'A' + 10);
                }
            }
            i += 4;
            if (code < 0x80) {
                out += static_cast<char>(code);
            } else if (code < 0x800) {
                out += static_cast<char>(0xC0 | (code >> 6));
                out += static_cast<char>(0x80 | (code & 0x3F));
            } else {
                out += static_cast<char>(0xE0 | (code >> 12));
                out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
                out += static_cast<char>(0x80 | (code & 0x3F));
            }
            break;
        }
        default:
            out += esc;
            break;
        }
    }
    return out;
}

} // namespace

std::string defaultFeedbackDir() {
    const std::string root = platform::dataDir();
    if (root.empty()) {
        return {};
    }
    return (std::filesystem::path(root) / "feedback").string();
}

std::string utf8Head(std::string_view text, std::size_t maxChars) {
    std::size_t i = 0;
    std::size_t count = 0;
    while (i < text.size() && count < maxChars) {
        nextCodepoint(text, i);
        ++count;
    }
    return std::string(text.substr(0, i));
}

std::string utf8Tail(std::string_view text, std::size_t maxChars) {
    std::size_t start = text.size();
    std::size_t count = 0;
    while (start > 0 && count < maxChars) {
        --start;
        while (start > 0 &&
               (static_cast<unsigned char>(text[start]) & 0xC0) == 0x80) {
            --start;
        }
        ++count;
    }
    return std::string(text.substr(start));
}

std::size_t countCjkChars(std::string_view text) {
    std::size_t count = 0;
    std::size_t i = 0;
    while (i < text.size()) {
        const std::uint32_t cp = nextCodepoint(text, i);
        if ((cp >= 0x4E00 && cp <= 0x9FFF) ||
            (cp >= 0x3400 && cp <= 0x4DBF)) {
            ++count;
        }
    }
    return count;
}

std::string feedbackJsonEscape(std::string_view text) {
    std::string out;
    out.reserve(text.size() + 8);
    for (const char ch : text) {
        const auto c = static_cast<unsigned char>(ch);
        switch (c) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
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
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                out += buf;
            } else {
                out += ch;
            }
            break;
        }
    }
    return out;
}

std::string feedbackJsonStringField(std::string_view json,
                                    std::string_view key) {
    const std::string pattern = "\"" + std::string(key) + "\"";
    std::size_t searchFrom = 0;
    while (searchFrom < json.size()) {
        const std::size_t pos = json.find(pattern, searchFrom);
        if (pos == std::string_view::npos) {
            return {};
        }
        std::size_t i = pos + pattern.size();
        while (i < json.size() &&
               (json[i] == ' ' || json[i] == '\t' || json[i] == '\r' ||
                json[i] == '\n')) {
            ++i;
        }
        if (i >= json.size() || json[i] != ':') {
            searchFrom = pos + pattern.size();
            continue;
        }
        ++i;
        while (i < json.size() &&
               (json[i] == ' ' || json[i] == '\t' || json[i] == '\r' ||
                json[i] == '\n')) {
            ++i;
        }
        if (i >= json.size() || json[i] != '"') {
            return {};
        }
        return parseJsonString(json, i);
    }
    return {};
}

std::int64_t feedbackJsonIntField(std::string_view json,
                                  std::string_view key, std::int64_t fallback) {
    const std::string pattern = "\"" + std::string(key) + "\"";
    const std::size_t pos = json.find(pattern);
    if (pos == std::string_view::npos) {
        return fallback;
    }
    std::size_t i = pos + pattern.size();
    while (i < json.size() &&
           (json[i] == ' ' || json[i] == '\t' || json[i] == '\r' ||
            json[i] == '\n')) {
        ++i;
    }
    if (i >= json.size() || json[i] != ':') {
        return fallback;
    }
    ++i;
    while (i < json.size() &&
           (json[i] == ' ' || json[i] == '\t' || json[i] == '\r' ||
            json[i] == '\n')) {
        ++i;
    }
    bool negative = false;
    if (i < json.size() && json[i] == '-') {
        negative = true;
        ++i;
    }
    if (i >= json.size() || json[i] < '0' || json[i] > '9') {
        return fallback;
    }
    std::int64_t value = 0;
    while (i < json.size() && json[i] >= '0' && json[i] <= '9') {
        value = value * 10 + (json[i] - '0');
        ++i;
    }
    return negative ? -value : value;
}

FeedbackRecorder::FeedbackRecorder(std::string dir)
    : dir_(dir.empty() ? defaultFeedbackDir() : std::move(dir)) {}

void FeedbackRecorder::setDir(std::string dir) {
    dir_ = std::move(dir);
}

std::string FeedbackRecorder::serialize(
    const std::string &version, const std::string &status,
    const std::string &app, const std::string &markedAt,
    const std::string &completedAt, const std::string &contextBefore,
    const std::string &contextAfter,
    const std::vector<FeedbackEvent> &recent,
    const std::vector<FeedbackFollowup> &followup,
    std::size_t followupChars) const {
    std::string out;
    out.reserve(512 + recent.size() * 160 + followup.size() * 80);
    out += "{\"schema\":1,\"version\":";
    appendEscaped(out, version);
    out += ",\"status\":";
    appendEscaped(out, status);
    out += ",\"app\":";
    appendEscaped(out, app);
    out += ",\"marked_at\":";
    appendEscaped(out, markedAt);
    out += ",\"completed_at\":";
    appendEscaped(out, completedAt);
    out += ",\"followup_target\":";
    out += std::to_string(kFeedbackFollowupTarget);
    out += ",\"followup_chars\":";
    out += std::to_string(followupChars);
    out += ",\"context\":{\"before\":";
    appendEscaped(out, contextBefore);
    out += ",\"after\":";
    appendEscaped(out, contextAfter);
    out += "},\"recent\":[";
    for (std::size_t i = 0; i < recent.size(); ++i) {
        if (i != 0) {
            out += ',';
        }
        out += serializeRecent(recent[i]);
    }
    out += "],\"followup\":[";
    for (std::size_t i = 0; i < followup.size(); ++i) {
        if (i != 0) {
            out += ',';
        }
        out += serializeFollowup(followup[i]);
    }
    out += "]}\n";
    return out;
}

std::string FeedbackRecorder::currentJson() const {
    return serialize(version_, status_, app_, markedAt_, completedAt_,
                     contextBefore_, contextAfter_, markRecent_, followup_,
                     followupChars_);
}

bool FeedbackRecorder::writeCurrent() {
    if (dir_.empty()) {
        dir_ = defaultFeedbackDir();
        if (dir_.empty()) {
            return false;
        }
    }
    if (path_.empty()) {
        return false;
    }
    return platform::writeTextFile(path_, currentJson(), true);
}

void FeedbackRecorder::recordRecent(const FeedbackEvent &event) {
    FeedbackEvent copy = event;
    if (copy.ts.empty()) {
        copy.ts = platform::formatLocalIso(platform::systemNow());
    }
    recent_.push_back(std::move(copy));
    while (recent_.size() > kFeedbackRecentMax) {
        recent_.erase(recent_.begin());
    }
}

void FeedbackRecorder::recordOutput(
    FeedbackEvent event,
    std::optional<std::chrono::system_clock::time_point> now) {
    const auto time = now.value_or(platform::systemNow());
    if (event.ts.empty()) {
        event.ts = platform::formatLocalIso(time);
    }
    recordRecent(event);
    if (!collecting()) {
        return;
    }
    if (!event.text.empty()) {
        FeedbackFollowup item;
        item.ts = event.ts;
        item.app = event.app;
        item.text = event.text;
        item.keys = event.keys;
        item.source = event.source;
        followup_.push_back(std::move(item));
        followupChars_ += countCjkChars(event.text);
    }
    if (followupChars_ >= kFeedbackFollowupTarget) {
        status_ = "complete";
        active_ = false;
        completedAt_ = platform::formatLocalIso(time);
        writeCurrent();
        return;
    }
    if (followup_.size() >= kFeedbackFollowupBlocksMax ||
        time - markedTime_ >
            std::chrono::seconds(kFeedbackTimeoutSeconds)) {
        status_ = "timeout";
        active_ = false;
        completedAt_ = platform::formatLocalIso(time);
        writeCurrent();
        return;
    }
    writeCurrent();
}

bool FeedbackRecorder::startMark(
    const std::string &app, const std::string &version,
    const std::string &contextBefore, const std::string &contextAfter,
    std::chrono::system_clock::time_point now) {
    if (dir_.empty()) {
        dir_ = defaultFeedbackDir();
    }
    if (dir_.empty()) {
        return false;
    }
    // 上一条还在收集：先标成 replaced 并写最终状态，再开新的一条。
    if (active_ && status_ == "collecting") {
        status_ = "replaced";
        completedAt_ = platform::formatLocalIso(now);
        writeCurrent();
    }
    version_ = version;
    app_ = app;
    markedAt_ = platform::formatLocalIso(now);
    completedAt_.clear();
    status_ = "collecting";
    contextBefore_ = contextBefore;
    contextAfter_ = contextAfter;
    markRecent_ = recent_;
    followup_.clear();
    followupChars_ = 0;
    markedTime_ = now;
    if (!platform::createDirectories(dir_)) {
        active_ = false;
        path_.clear();
        return false;
    }
    const std::filesystem::path baseDir(dir_);
    const std::string base = "feedback-" + stampForFile(now);
    std::string candidate =
        (baseDir / (base + ".json")).string();
    for (int suffix = 2; platform::pathExists(candidate); ++suffix) {
        candidate = (baseDir / (base + "-" + std::to_string(suffix) + ".json"))
                        .string();
    }
    path_ = candidate;
    active_ = true;
    return writeCurrent();
}

bool FeedbackRecorder::tick(std::chrono::system_clock::time_point now) {
    if (!collecting()) {
        return false;
    }
    if (followupChars_ >= kFeedbackFollowupTarget) {
        status_ = "complete";
        active_ = false;
        completedAt_ = platform::formatLocalIso(now);
        writeCurrent();
        return false;
    }
    if (followup_.size() >= kFeedbackFollowupBlocksMax ||
        now - markedTime_ >
            std::chrono::seconds(kFeedbackTimeoutSeconds)) {
        status_ = "timeout";
        active_ = false;
        completedAt_ = platform::formatLocalIso(now);
        writeCurrent();
        return true;
    }
    return false;
}

} // namespace huixin
