// huixin-settings：配置项与短语表的命令行入口。
// list / get / set 走 huixin::loadConfig、saveConfig；
// reload 只调外部命令，不在自检里执行。
// 退出码：0 成功，1 取值或 IO 失败，2 用法错误，4 learn drop 找不到条目。

#include "core/config.h"
#include "core/global_learner.h"
#include "core/phrase_table.h"
#include "core/pinyin_core.h"
#include "config_keys.h"
#include "fcitx5/config.h"
#include "import_core.h"

#include <fcitx-config/rawconfig.h>

#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_set>
#include <vector>

int main(int argc, char **argv);

namespace {

constexpr int kExitOk = 0;
constexpr int kExitFail = 1;
constexpr int kExitUsage = 2;
constexpr int kExitNotFound = 4;

std::string joinArgs(const std::vector<std::string> &args) {
    std::string out;
    for (const auto &arg : args) {
        if (!out.empty()) {
            out.push_back(' ');
        }
        out += arg;
    }
    return out;
}

/// 配置里没有的键走默认值，读失败也按默认值继续（list / get 都要能跑）。
void loadOrDefaults(huixin::HuixinConfig &config, const std::string &path) {
    huixin::loadConfig(config, path);
}

std::string descField(const fcitx::RawConfig &desc, const std::string &key,
                      const char *field) {
    // dumpDescription 把整份配置挂在类型名那一层，先取出根名字。
    const auto roots = desc.subItems();
    if (roots.empty()) {
        return {};
    }
    const std::string *value =
        desc.valueByPath(roots.front() + "/" + key + "/" + field);
    return value ? *value : std::string();
}

std::string defaultOf(const fcitx::RawConfig &desc, const std::string &key) {
    std::string value = descField(desc, key, "DefaultValue");
    if (huixin_cli::isBoolKey(key)) {
        bool flag = false;
        if (huixin_cli::parseBool(value, flag)) {
            value = flag ? "true" : "false";
        }
    }
    return value;
}

std::string tooltipOf(const fcitx::RawConfig &desc, const std::string &key) {
    std::string text = descField(desc, key, "Tooltip");
    if (text.empty()) {
        text = descField(desc, key, "Description");
    }
    return text;
}

void writeJsonString(std::string_view text, std::ostream &out);

int listConfig(const std::string &path, std::ostream &out, bool json = false,
               bool quiet = false) {
    huixin::HuixinConfig config;
    loadOrDefaults(config, path);
    fcitx::RawConfig desc;
    config.dumpDescription(desc);
    const auto keys = huixin_cli::configKeys();

    if (json) {
        out << "{\"entries\":" << keys.size() << ",\"rows\":[";
        bool first = true;
        for (const auto &key : keys) {
            std::string current;
            if (!huixin_cli::readKeyValue(config, key, current)) {
                current = "?";
            }
            if (!first) {
                out << ',';
            }
            first = false;
            out << "{\"key\":";
            writeJsonString(key, out);
            out << ",\"value\":";
            writeJsonString(current, out);
            out << ",\"default\":";
            writeJsonString(defaultOf(desc, key), out);
            out << ",\"tip\":";
            writeJsonString(tooltipOf(desc, key), out);
            out << '}';
        }
        out << "]}\n";
        return kExitOk;
    }

    if (quiet) {
        out << "entries=" << keys.size() << '\n';
        return kExitOk;
    }

    out << "名称\t当前值\t默认值\t说明\n";
    for (const auto &key : keys) {
        std::string current;
        if (!huixin_cli::readKeyValue(config, key, current)) {
            current = "?";
        }
        out << key << '\t' << current << '\t' << defaultOf(desc, key) << '\t'
            << tooltipOf(desc, key) << '\n';
    }
    return kExitOk;
}

int getConfig(const std::string &path, const std::string &name,
              std::ostream &out, std::ostream &err, bool json = false) {
    const std::string key = huixin_cli::canonicalKey(name);
    if (key.empty()) {
        err << "未知配置项: " << name << '\n';
        return kExitFail;
    }
    huixin::HuixinConfig config;
    loadOrDefaults(config, path);
    std::string value;
    if (!huixin_cli::readKeyValue(config, key, value)) {
        err << "读不出配置项: " << key << '\n';
        return kExitFail;
    }
    if (json) {
        out << "{\"key\":";
        writeJsonString(key, out);
        out << ",\"value\":";
        writeJsonString(value, out);
        out << "}\n";
        return kExitOk;
    }
    out << value << '\n';
    return kExitOk;
}

bool applyBool(huixin::HuixinConfig &config, const std::string &key,
               bool value) {
    if (key == "DualTrack") {
        config.DualTrack.setValue(value);
    } else if (key == "Learning") {
        config.Learning.setValue(value);
    } else if (key == "Migration") {
        config.Migration.setValue(value);
    } else if (key == "EventLog") {
        config.EventLog.setValue(value);
    } else if (key == "ClearLearning") {
        config.ClearLearning.setValue(value);
    } else if (key == "ShowFullPinyin") {
        config.ShowFullPinyin.setValue(value);
    } else if (key == "Traditional") {
        config.Traditional.setValue(value);
    } else if (key == "Punctuation") {
        config.Punctuation.setValue(value);
    } else if (key == "SmartPunctuation") {
        config.SmartPunctuation.setValue(value);
    } else if (key == "Assoc") {
        config.Assoc.setValue(value);
    } else if (key == "FuzzyZhiChiShi") {
        config.FuzzyZhiChiShi.setValue(value);
    } else if (key == "FuzzyNL") {
        config.FuzzyNL.setValue(value);
    } else if (key == "FuzzyNasal") {
        config.FuzzyNasal.setValue(value);
    } else if (key == "FuzzyDelay") {
        config.FuzzyDelay.setValue(value);
    } else if (key == "TypoFix") {
        config.TypoFix.setValue(value);
    } else if (key == "ProfCode") {
        config.ProfCode.setValue(value);
    } else if (key == "ProfMed") {
        config.ProfMed.setValue(value);
    } else if (key == "ProfLaw") {
        config.ProfLaw.setValue(value);
    } else if (key == "Money") {
        config.Money.setValue(value);
    } else {
        return false;
    }
    return true;
}

/// 先校验再改内存，调用方失败时不会走到 saveConfig。
bool applyValue(huixin::HuixinConfig &config, const std::string &key,
                const std::string &raw, std::string &reason) {
    if (key == "PageSize") {
        int value = 0;
        if (!huixin_cli::parseInt(raw, value)) {
            reason = "PageSize 必须是整数: " + raw;
            return false;
        }
        if (value < huixin::kPageSizeMin || value > huixin::kPageSizeMax) {
            reason = "PageSize 必须在 3–9 之间: " + raw;
            return false;
        }
        config.PageSize.setValue(value);
        return true;
    }
    if (key == "RetopSeconds") {
        int value = 0;
        if (!huixin_cli::parseInt(raw, value)) {
            reason = "RetopSeconds 必须是整数: " + raw;
            return false;
        }
        if (value < huixin::kRetopSecondsMin ||
            value > huixin::kRetopSecondsMax) {
            reason = "RetopSeconds 必须在 0–600 之间: " + raw;
            return false;
        }
        config.RetopSeconds.setValue(value);
        return true;
    }
    if (key == "ContextWeight") {
        if (raw.empty()) {
            reason = "ContextWeight 必须是数字: " + raw;
            return false;
        }
        char *end = nullptr;
        const double parsed = std::strtod(raw.c_str(), &end);
        if (end == raw.c_str() || end == nullptr || *end != '\0' ||
            !std::isfinite(parsed)) {
            reason = "ContextWeight 必须是数字: " + raw;
            return false;
        }
        if (parsed < huixin::kContextWeightMin ||
            parsed > huixin::kContextWeightMax) {
            reason = "ContextWeight 必须在 0–5 之间: " + raw;
            return false;
        }
        config.ContextWeight.setValue(parsed);
        return true;
    }
    if (key == "GreedyDecayMode") {
        huixin::GreedyDecayType mode = huixin::GreedyDecayType::chars;
        if (!huixin::parseGreedyDecayMode(raw, mode)) {
            reason = "GreedyDecayMode 只认 off / time / chars: " + raw;
            return false;
        }
        config.GreedyDecayMode.setValue(mode);
        return true;
    }
    if (key == "GreedyDecayTime") {
        int value = 0;
        if (!huixin_cli::parseInt(raw, value)) {
            reason = "GreedyDecayTime 必须是整数: " + raw;
            return false;
        }
        if (value < huixin::kGreedyDecayTimeMin ||
            value > huixin::kGreedyDecayTimeMax) {
            reason = "GreedyDecayTime 必须在 1–2592000 之间: " + raw;
            return false;
        }
        config.GreedyDecayTime.setValue(value);
        return true;
    }
    if (key == "GreedyDecayChars") {
        int value = 0;
        if (!huixin_cli::parseInt(raw, value)) {
            reason = "GreedyDecayChars 必须是整数: " + raw;
            return false;
        }
        if (value < huixin::kGreedyDecayCharsMin ||
            value > huixin::kGreedyDecayCharsMax) {
            reason = "GreedyDecayChars 必须在 1–1000000 之间: " + raw;
            return false;
        }
        config.GreedyDecayChars.setValue(value);
        return true;
    }
    if (key == "Shuangpin") {
        if (raw == "none") {
            config.Shuangpin.setValue(huixin::ShuangpinScheme::none);
        } else if (raw == "flypy") {
            config.Shuangpin.setValue(huixin::ShuangpinScheme::flypy);
        } else if (raw == "ms") {
            config.Shuangpin.setValue(huixin::ShuangpinScheme::ms);
        } else if (raw == "abc") {
            config.Shuangpin.setValue(huixin::ShuangpinScheme::abc);
        } else {
            reason = "Shuangpin 只认 none / flypy / ms / abc: " + raw;
            return false;
        }
        return true;
    }
    if (huixin_cli::isBoolKey(key)) {
        bool value = false;
        if (!huixin_cli::parseBoolStrict(raw, value)) {
            reason = "布尔值只认 true / false / 1 / 0: " + raw;
            return false;
        }
        return applyBool(config, key, value);
    }
    reason = "未知配置项: " + key;
    return false;
}

int setConfig(const std::string &path, const std::string &name,
              const std::string &raw, std::ostream &out, std::ostream &err,
              bool json = false) {
    const std::string key = huixin_cli::canonicalKey(name);
    if (key.empty()) {
        err << "未知配置项: " << name << '\n';
        return kExitFail;
    }
    huixin::HuixinConfig config;
    loadOrDefaults(config, path);
    std::string reason;
    if (!applyValue(config, key, raw, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    // set 不自动 reload；要生效由用户跑 reload，或引擎下次启动读。
    if (!huixin::saveConfig(config, path)) {
        err << "写不进配置: " << path << '\n';
        return kExitFail;
    }
    if (json) {
        std::string value;
        if (!huixin_cli::readKeyValue(config, key, value)) {
            err << "读不出配置项: " << key << '\n';
            return kExitFail;
        }
        out << "{\"key\":";
        writeJsonString(key, out);
        out << ",\"value\":";
        writeJsonString(value, out);
        out << "}\n";
    }
    return kExitOk;
}

// ---- 短语表 ----

struct PhraseDocument {
    std::vector<std::string> lines;
    bool finalNewline = true;
    bool exists = false;
};

bool isBlankChar(char ch) {
    return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
}

std::string_view trim(std::string_view text) {
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && isBlankChar(text[begin])) {
        ++begin;
    }
    while (end > begin && isBlankChar(text[end - 1])) {
        --end;
    }
    return text.substr(begin, end - begin);
}

/// 与 src/phrase_table.cpp 的读法一致：先找制表符，再找首个空白。
bool parsePhraseLine(std::string_view line, std::string &key,
                     std::string &text) {
    const std::string_view trimmed = trim(line);
    if (trimmed.empty() || trimmed.front() == '#') {
        return false;
    }
    std::size_t split = trimmed.find('\t');
    if (split == std::string_view::npos) {
        for (std::size_t i = 0; i < trimmed.size(); ++i) {
            if (isBlankChar(trimmed[i])) {
                split = i;
                break;
            }
        }
    }
    if (split == std::string_view::npos) {
        return false;
    }
    const std::string_view left = trim(trimmed.substr(0, split));
    const std::string_view right = trim(trimmed.substr(split + 1));
    if (left.empty() || right.empty()) {
        return false;
    }
    key.assign(left);
    text.assign(right);
    return true;
}

bool readPhraseDocument(const std::string &path, PhraseDocument &doc,
                        std::string &reason) {
    doc = PhraseDocument();
    std::error_code ec;
    doc.exists = std::filesystem::exists(path, ec);
    if (!doc.exists) {
        return true;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        reason = "打不开短语表: " + path;
        return false;
    }
    std::string content((std::istreambuf_iterator<char>(in)),
                        std::istreambuf_iterator<char>());
    doc.finalNewline = !content.empty() && content.back() == '\n';
    std::size_t start = 0;
    while (start <= content.size()) {
        const std::size_t newline = content.find('\n', start);
        if (newline == std::string::npos) {
            if (start < content.size()) {
                doc.lines.push_back(content.substr(start));
            }
            break;
        }
        doc.lines.push_back(content.substr(start, newline - start));
        start = newline + 1;
        if (start == content.size()) {
            break;
        }
    }
    return true;
}

bool writePhraseDocument(const std::string &path, const PhraseDocument &doc,
                         std::string &reason) {
    const std::filesystem::path target(path);
    std::error_code ec;
    if (!target.parent_path().empty()) {
        std::filesystem::create_directories(target.parent_path(), ec);
        if (ec) {
            reason = "建不了短语表目录: " + target.parent_path().string();
            return false;
        }
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        reason = "写不了短语表: " + path;
        return false;
    }
    for (std::size_t i = 0; i < doc.lines.size(); ++i) {
        out << doc.lines[i];
        if (i + 1 < doc.lines.size() || doc.finalNewline) {
            out << '\n';
        }
    }
    if (!out.good()) {
        reason = "写短语表失败: " + path;
        return false;
    }
    return true;
}

/// 键与整段都不能带换行；键不能带空白或制表符，否则写进去读不回来。
bool validPhraseKey(std::string_view key, std::string &reason) {
    if (key.empty()) {
        reason = "短语键不能为空";
        return false;
    }
    if (key.front() == '#') {
        reason = "短语键不能以 # 开头";
        return false;
    }
    for (const char ch : key) {
        if (isBlankChar(ch)) {
            reason = "短语键不能含空白: " + std::string(key);
            return false;
        }
    }
    return true;
}

bool validPhraseText(std::string_view text, std::string &reason) {
    if (text.empty()) {
        reason = "短语内容不能为空";
        return false;
    }
    for (const char ch : text) {
        if (ch == '\n' || ch == '\r') {
            reason = "短语内容不能含换行";
            return false;
        }
    }
    return true;
}

void writeJsonString(std::string_view text, std::ostream &out);

int phraseList(const std::string &path, std::ostream &out, std::ostream &err,
               bool json = false, bool quiet = false) {
    PhraseDocument doc;
    std::string reason;
    if (!readPhraseDocument(path, doc, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    if (json) {
        std::vector<std::pair<std::string, std::string>> rows;
        for (const auto &line : doc.lines) {
            std::string key;
            std::string text;
            if (parsePhraseLine(line, key, text)) {
                rows.emplace_back(std::move(key), std::move(text));
            }
        }
        out << "{\"entries\":" << rows.size() << ",\"rows\":[";
        for (std::size_t i = 0; i < rows.size(); ++i) {
            if (i > 0) {
                out << ',';
            }
            out << "{\"key\":";
            writeJsonString(rows[i].first, out);
            out << ",\"text\":";
            writeJsonString(rows[i].second, out);
            out << '}';
        }
        out << "]}\n";
        return kExitOk;
    }
    std::size_t entries = 0;
    for (const auto &line : doc.lines) {
        std::string key;
        std::string text;
        if (parsePhraseLine(line, key, text)) {
            if (quiet) {
                ++entries;
            } else {
                out << key << '\t' << text << '\n';
            }
        }
    }
    if (quiet) {
        out << "entries=" << entries << '\n';
    }
    return kExitOk;
}

int phraseAdd(const std::string &path, const std::string &key,
              const std::string &text, std::ostream &out, std::ostream &err,
              bool json = false) {
    std::string reason;
    if (!validPhraseKey(key, reason) || !validPhraseText(text, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    PhraseDocument doc;
    if (!readPhraseDocument(path, doc, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    doc.lines.push_back(key + '\t' + text);
    doc.finalNewline = true;
    if (!writePhraseDocument(path, doc, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    if (json) {
        out << "{\"key\":";
        writeJsonString(key, out);
        out << ",\"text\":";
        writeJsonString(text, out);
        out << ",\"added\":1}\n";
    }
    return kExitOk;
}

int phraseDel(const std::string &path, const std::string &key,
              const std::string &text, std::ostream &out, std::ostream &err,
              bool json = false) {
    std::string reason;
    if (!validPhraseKey(key, reason) || !validPhraseText(text, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    PhraseDocument doc;
    if (!readPhraseDocument(path, doc, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    if (!doc.exists) {
        err << "短语表不存在: " << path << '\n';
        return kExitFail;
    }
    std::size_t removed = 0;
    auto iter = doc.lines.begin();
    while (iter != doc.lines.end()) {
        std::string lineKey;
        std::string lineText;
        if (parsePhraseLine(*iter, lineKey, lineText) && lineKey == key &&
            lineText == text) {
            iter = doc.lines.erase(iter);
            ++removed;
        } else {
            ++iter;
        }
    }
    if (removed == 0) {
        err << "没有匹配的短语: " << key << '\t' << text << '\n';
        return kExitFail;
    }
    if (!writePhraseDocument(path, doc, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    if (json) {
        out << "{\"key\":";
        writeJsonString(key, out);
        out << ",\"text\":";
        writeJsonString(text, out);
        out << ",\"removed\":" << removed << "}\n";
    }
    return kExitOk;
}

/// 导出文件的头行，import 必须原样见到它。
constexpr const char *kPhrasesHeader = "# huixin-phrases v1";

void writeJsonString(std::string_view text, std::ostream &out);

/// 去掉行尾 \r，方便处理从 Windows 拷来的文件。
std::string_view stripCr(std::string_view line) {
    if (!line.empty() && line.back() == '\r') {
        line.remove_suffix(1);
    }
    return line;
}

/// 把短语表写成导出格式：头行 + 数据行，注释与空行不导出。
/// 先写 <文件>.tmp 再 rename；父目录不存在也不自建。
int phraseExport(const std::string &path, const std::string &file,
                 std::ostream &out, std::ostream &err, bool json = false) {
    PhraseDocument doc;
    std::string reason;
    if (!readPhraseDocument(path, doc, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    std::vector<std::string> rows;
    if (doc.exists) {
        for (const auto &line : doc.lines) {
            std::string key;
            std::string text;
            if (parsePhraseLine(line, key, text)) {
                rows.push_back(key + '\t' + text);
            }
        }
    }
    const std::string tmp = file + ".tmp";
    {
        std::ofstream stream(tmp, std::ios::out | std::ios::trunc |
                                      std::ios::binary);
        if (!stream) {
            err << "写不进: " << tmp << '\n';
            return kExitFail;
        }
        stream << kPhrasesHeader << '\n';
        for (const auto &row : rows) {
            stream << row << '\n';
        }
        stream.flush();
        if (!stream) {
            stream.close();
            std::error_code removeEc;
            std::filesystem::remove(tmp, removeEc);
            err << "写不进: " << tmp << '\n';
            return kExitFail;
        }
    }
    std::error_code ec;
    std::filesystem::rename(tmp, file, ec);
    if (ec) {
        std::error_code ignored;
        std::filesystem::remove(tmp, ignored);
        err << "改名失败: " << file << ": " << ec.message() << '\n';
        return kExitFail;
    }
    std::error_code absEc;
    const auto absolute = std::filesystem::absolute(file, absEc);
    const std::string absolutePath = absEc ? file : absolute.string();
    if (json) {
        out << "{\"entries\":" << rows.size() << ",\"file\":";
        writeJsonString(absolutePath, out);
        out << "}\n";
    } else {
        out << "entries=" << rows.size() << " file=" << absolutePath << '\n';
    }
    return kExitOk;
}

/// 读入导出文件，按 (缩写, 内容) 去重合并进短语表。
/// 头行不对直接退 2，盘上一个字节都不动。
int phraseImport(const std::string &path, const std::string &file,
                 std::ostream &out, std::ostream &err, bool json = false) {
    std::error_code existsEc;
    if (!std::filesystem::exists(file, existsEc)) {
        err << "文件不存在: " << file << '\n';
        return kExitFail;
    }
    std::ifstream input(file, std::ios::in | std::ios::binary);
    if (!input) {
        err << "读不了: " << file << '\n';
        return kExitFail;
    }
    std::string text((std::istreambuf_iterator<char>(input)),
                     std::istreambuf_iterator<char>());
    std::string_view body = text;
    if (body.rfind("\xEF\xBB\xBF", 0) == 0) {
        body.remove_prefix(3);
    }
    const auto newline = body.find('\n');
    const std::string header(
        stripCr(newline == std::string_view::npos ? body
                                                  : body.substr(0, newline)));
    if (header != kPhrasesHeader) {
        err << "头行不是 " << kPhrasesHeader << ": " << file << '\n';
        return kExitUsage;
    }
    body.remove_prefix(newline == std::string_view::npos ? body.size()
                                                         : newline + 1);

    PhraseDocument doc;
    std::string reason;
    if (!readPhraseDocument(path, doc, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    // 现有键集合；原文件里的坏行不算已存在。
    std::unordered_set<std::string> present;
    for (const auto &line : doc.lines) {
        std::string key;
        std::string text;
        if (parsePhraseLine(line, key, text)) {
            present.insert(key + '\t' + text);
        }
    }

    std::size_t added = 0;
    std::size_t skipped = 0;
    std::size_t bad = 0;
    std::size_t start = 0;
    while (start <= body.size()) {
        const auto lineEnd = body.find('\n', start);
        const std::string_view line = stripCr(
            lineEnd == std::string_view::npos
                ? body.substr(start)
                : body.substr(start, lineEnd - start));
        // 注释与空行照学 learn import：跳过，不算坏行。
        const std::string_view trimmed = trim(line);
        if (trimmed.empty() || trimmed.front() == '#') {
            if (lineEnd == std::string_view::npos) {
                break;
            }
            start = lineEnd + 1;
            continue;
        }
        std::string key;
        std::string phraseText;
        std::string keyReason;
        if (!parsePhraseLine(line, key, phraseText) ||
            !validPhraseKey(key, keyReason) ||
            !validPhraseText(phraseText, keyReason)) {
            ++bad;
        } else if (!present.insert(key + '\t' + phraseText).second) {
            ++skipped;
        } else {
            doc.lines.push_back(key + '\t' + phraseText);
            ++added;
        }
        if (lineEnd == std::string_view::npos) {
            break;
        }
        start = lineEnd + 1;
    }

    if (added > 0) {
        doc.finalNewline = true;
        if (!writePhraseDocument(path, doc, reason)) {
            err << reason << '\n';
            return kExitFail;
        }
    }
    if (json) {
        out << "{\"added\":" << added << ",\"skipped\":" << skipped
            << ",\"bad\":" << bad << "}\n";
    } else {
        out << "added=" << added << " skipped=" << skipped << " bad=" << bad
            << '\n';
    }
    return kExitOk;
}

// ---- reload ----

bool executableOnPath(std::string_view name, std::string_view pathEnv) {
    std::string_view::size_type start = 0;
    for (;;) {
        const std::string_view::size_type colon = pathEnv.find(':', start);
        const std::string_view dir =
            colon == std::string_view::npos
                ? pathEnv.substr(start)
                : pathEnv.substr(start, colon - start);
        const std::string full =
            dir.empty() ? std::string(name)
                        : std::string(dir) + "/" + std::string(name);
        struct stat info {};
        if (::stat(full.c_str(), &info) == 0 && S_ISREG(info.st_mode) &&
            ::access(full.c_str(), X_OK) == 0) {
            return true;
        }
        if (colon == std::string_view::npos) {
            return false;
        }
        start = colon + 1;
    }
}

/// 按 PATH 挑 reload 命令。自检只比这个结果，不执行。
std::vector<std::string> reloadCommand(std::string_view pathEnv) {
    // ReloadConfig 只重读 fcitx5 全局配置，不会重新加载 addon 的 huixin.conf；
    // 必须调 ReloadAddonConfig("huixin")，引擎的 reloadConfig() 才会重读配置。
    if (executableOnPath("dbus-send", pathEnv)) {
        return {"dbus-send",
                "--session",
                "--type=method_call",
                "--dest=org.fcitx.Fcitx5",
                "/controller",
                "org.fcitx.Fcitx.Controller1.ReloadAddonConfig",
                "string:huixin"};
    }
    if (executableOnPath("fcitx5-remote", pathEnv)) {
        return {"fcitx5-remote", "-r"};
    }
    return {};
}

/// reload 成功后的单行 JSON；元素逐个转义，键序固定。
void writeReloadJson(const std::vector<std::string> &argv, std::ostream &out) {
    out << "{\"command\":[";
    for (std::size_t i = 0; i < argv.size(); ++i) {
        if (i > 0) {
            out << ',';
        }
        writeJsonString(argv[i], out);
    }
    out << "],\"reloaded\":true}\n";
}

int reloadConfig(std::ostream &out, std::ostream &err, bool json = false) {
    const char *pathEnv = std::getenv("PATH");
    const auto argv = reloadCommand(pathEnv ? pathEnv : "");
    if (argv.empty()) {
        err << "找不到 fcitx5-remote 或 dbus-send；请重启 fcitx5 使配置生效。\n";
        return kExitFail;
    }
    if (!json) {
        out << "执行: " << joinArgs(argv) << '\n';
        out.flush();
    }

    std::vector<char *> raw;
    raw.reserve(argv.size() + 1);
    for (const auto &arg : argv) {
        raw.push_back(const_cast<char *>(arg.c_str()));
    }
    raw.push_back(nullptr);

    const pid_t pid = ::fork();
    if (pid < 0) {
        err << "fork 失败: " << std::strerror(errno) << '\n';
        return kExitFail;
    }
    if (pid == 0) {
        ::execvp(raw[0], raw.data());
        ::_exit(127);
    }
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) {
            err << "等待子进程失败: " << std::strerror(errno) << '\n';
            return kExitFail;
        }
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        err << "reload 命令执行失败；请重启 fcitx5 使配置生效。\n";
        return kExitFail;
    }
    if (json) {
        writeReloadJson(argv, out);
    }
    return kExitOk;
}

// ---- migrate ----

void migrateGuide(std::ostream &out) {
    out << "从现用输入法迁移学习数据。\n"
           "来源目录只读；默认只做演练，只打印计数，不打印内容。\n"
           "写盘前先在设置面板打开 Migration，"
           "或运行 huixin-settings set Migration true。\n"
           "用法: huixin-settings migrate --from <目录> [--to <数据根>] [--apply]\n"
           "  --from <目录>  现用输入法的 learning 目录\n"
           "  --to <数据根>  缺省 ~/.local/share/huixin\n"
           "  --apply        真正写入 <数据根>/learning/\n";
}

struct MigrateOptions {
    std::string from;
    std::string to;
    bool apply = false;
    bool help = false;
    bool json = false;
};

int runMigrate(const MigrateOptions &options, std::ostream &out,
               std::ostream &err) {
    std::string to = options.to;
    if (to.empty()) {
        to = huixin::importer::defaultDataHome();
    }
    if (to.empty()) {
        err << "找不到数据目录：给 --to\n";
        return kExitUsage;
    }

    if (options.apply) {
        const std::string confPath = huixin::defaultConfigPath();
        huixin::HuixinConfig config;
        if (!confPath.empty()) {
            huixin::loadConfig(config, confPath);
        }
        if (!config.Migration.value()) {
            err << "迁移开关未开；先运行 huixin-settings set Migration true\n";
            return kExitFail;
        }
    }

    huixin::importer::ImportOptions import;
    import.from = options.from;
    import.to = to;
    import.dryRun = !options.apply;
    huixin::importer::ImportResult result;
    std::string reason;
    if (!huixin::importer::runImport(import, result, reason)) {
        err << reason << '\n';
        return kExitUsage;
    }
    if (options.json) {
        out << "{\"choices\":" << result.choices << ",\"ngram\":" << result.ngram
            << ",\"words\":" << result.words << ",\"apply\":"
            << (options.apply ? "true" : "false") << "}\n";
    } else {
        out << "choices=" << result.choices << " ngram=" << result.ngram
            << " words=" << result.words << '\n';
    }
    return kExitOk;
}

int runMigrateArgs(int argc, char **argv) {
    MigrateOptions options;
    for (int i = 2; i < argc; ++i) {
        const std::string arg = argv[i];
        auto value = [&](std::string &out) -> bool {
            if (i + 1 >= argc) {
                return false;
            }
            out = argv[++i];
            return true;
        };
        if (arg == "--from") {
            if (!value(options.from)) {
                migrateGuide(std::cerr);
                return kExitUsage;
            }
        } else if (arg.rfind("--from=", 0) == 0) {
            options.from = arg.substr(7);
        } else if (arg == "--to") {
            if (!value(options.to)) {
                migrateGuide(std::cerr);
                return kExitUsage;
            }
        } else if (arg.rfind("--to=", 0) == 0) {
            options.to = arg.substr(5);
        } else if (arg == "--apply") {
            options.apply = true;
        } else if (arg == "--json") {
            options.json = true;
        } else if (arg == "--help" || arg == "-h") {
            options.help = true;
        } else {
            std::cerr << "未知参数: " << arg << '\n';
            migrateGuide(std::cerr);
            return kExitUsage;
        }
    }
    if (options.help) {
        migrateGuide(std::cout);
        return kExitUsage;
    }
    if (options.from.empty()) {
        migrateGuide(std::cerr);
        return kExitUsage;
    }
    return runMigrate(options, std::cout, std::cerr);
}

// ---- learn ----

/// 导出文件的头行，import 必须原样见到它。
constexpr const char *kWeightsHeader = "# huixin-weights v1";

void usage(std::ostream &out);

void writeJsonString(std::string_view text, std::ostream &out) {
    static const char kHex[] = "0123456789abcdef";
    out << '"';
    for (const char ch : text) {
        const unsigned char byte = static_cast<unsigned char>(ch);
        if (byte == '"') {
            out << "\\\"";
        } else if (byte == '\\') {
            out << "\\\\";
        } else if (byte < 0x20) {
            out << "\\u00" << kHex[byte >> 4] << kHex[byte & 0x0F];
        } else {
            out << static_cast<char>(byte);
        }
    }
    out << '"';
}

/// 只读列全表。limit 为负表示不限；构造时 enabled=true 才会读盘。
int learnList(const std::string &root, long limit, std::ostream &out,
              std::ostream &err, bool json = false, bool quiet = false) {
    huixin::LearnConfig config;
    config.dir = root;
    config.enabled = true;
    huixin::GlobalLearner learner(config);
    if (!learner.enabled()) {
        err << "学习数据打不开: " << root << '\n';
        return kExitFail;
    }
    const auto rows = learner.listEntries();
    char number[32];
    long shown = 0;
    if (json) {
        out << "{\"entries\":[";
        for (const auto &row : rows) {
            if (limit >= 0 && shown >= limit) {
                break;
            }
            if (shown > 0) {
                out << ',';
            }
            std::snprintf(number, sizeof(number), "%.4f", row.w);
            out << "{\"pattern\":";
            writeJsonString(row.pattern, out);
            out << ",\"target\":";
            writeJsonString(row.target, out);
            out << ",\"w\":" << number << ",\"nEff\":" << row.nEff
                << ",\"sessions\":" << row.sessions << ",\"source\":";
            writeJsonString(row.source, out);
            out << '}';
            ++shown;
        }
        out << "],\"source\":";
        writeJsonString(learner.loadSource(), out);
        out << ",\"total\":" << rows.size() << "}\n";
        return kExitOk;
    }
    if (quiet) {
        out << "total=" << rows.size() << '\n';
        return kExitOk;
    }
    for (const auto &row : rows) {
        if (limit >= 0 && shown >= limit) {
            break;
        }
        std::snprintf(number, sizeof(number), "%.4f", row.w);
        out << row.pattern << '\t' << row.target << '\t' << number << '\t'
            << row.nEff << '\t' << row.sessions << '\t' << row.source << '\n';
        ++shown;
    }
    out << "source=" << learner.loadSource() << '\n';
    out << "total=" << rows.size() << '\n';
    return kExitOk;
}

/// 按串摊开正向与抑制两张表；target 非空时只看这一对。只读，不写盘。
/// 串先按权重表的旧规则去掉音节分隔符，`ji'an` 与 `jian` 命中同一组。
int learnExplain(const std::string &root, const std::string &pattern,
                 const std::string &target, std::ostream &out,
                 std::ostream &err, bool json = false, bool quiet = false) {
    huixin::LearnConfig config;
    config.dir = root;
    config.enabled = true;
    huixin::GlobalLearner learner(config);
    if (!learner.enabled()) {
        err << "学习数据打不开: " << root << '\n';
        return kExitFail;
    }
    const std::string key = huixin::stripKeySeparators(pattern);
    char number[32];
    if (target.empty()) {
        std::vector<huixin::LearnedRecord> positives;
        for (const auto &row : learner.listEntries()) {
            if (row.pattern == key) {
                positives.push_back(row);
            }
        }
        std::vector<huixin::LearnedRecord> suppressions;
        for (const auto &row : learner.listSuppressions()) {
            if (row.pattern == key) {
                suppressions.push_back(row);
            }
        }
        const std::size_t cap = huixin::LearnConfig{}.maxTargetsPerPattern;
        const bool truncated = positives.size() > cap;
        if (json) {
            out << "{\"pattern\":";
            writeJsonString(pattern, out);
            out << ",\"positive\":" << positives.size()
                << ",\"suppress\":" << suppressions.size()
                << ",\"truncated\":" << (truncated ? 1 : 0) << ",\"pos\":[";
            for (std::size_t i = 0; i < positives.size(); ++i) {
                const auto &row = positives[i];
                if (i > 0) {
                    out << ',';
                }
                std::snprintf(number, sizeof(number), "%.4f", row.w);
                out << "{\"target\":";
                writeJsonString(row.target, out);
                out << ",\"w\":" << number << ",\"nEff\":" << row.nEff
                    << ",\"sessions\":" << row.sessions << ",\"first\":";
                writeJsonString(row.first, out);
                out << ",\"last\":";
                writeJsonString(row.last, out);
                out << ",\"source\":";
                writeJsonString(row.source, out);
                out << '}';
            }
            out << "],\"sup\":[";
            for (std::size_t i = 0; i < suppressions.size(); ++i) {
                const auto &row = suppressions[i];
                if (i > 0) {
                    out << ',';
                }
                std::snprintf(number, sizeof(number), "%.4f", row.w);
                out << "{\"target\":";
                writeJsonString(row.target, out);
                out << ",\"w\":" << number << ",\"first\":";
                writeJsonString(row.first, out);
                out << ",\"last\":";
                writeJsonString(row.last, out);
                out << '}';
            }
            out << "]}\n";
            return positives.empty() && suppressions.empty() ? kExitNotFound
                                                             : kExitOk;
        }
        out << "pattern=" << pattern << '\n'
            << "positive=" << positives.size()
            << "\tsuppress=" << suppressions.size()
            << "\ttruncated=" << (truncated ? "yes" : "no")
            << '\n';
        // 两张表各按 w 降序，顺序沿用 listEntries / listSuppressions。
        if (!quiet) {
            for (const auto &row : positives) {
                std::snprintf(number, sizeof(number), "%.4f", row.w);
                out << "P\t" << row.target << '\t' << number << '\t'
                    << row.nEff << '\t' << row.sessions << '\t' << row.first
                    << '\t' << row.last << '\t' << row.source << '\n';
            }
            for (const auto &row : suppressions) {
                std::snprintf(number, sizeof(number), "%.4f", row.w);
                out << "S\t" << row.target << '\t' << number << '\t'
                    << row.first << '\t' << row.last << '\n';
            }
        }
        return positives.empty() && suppressions.empty() ? kExitNotFound
                                                         : kExitOk;
    }
    const std::optional<huixin::LearnedRecord> record =
        learner.find(pattern, target);
    const double suppress = learner.suppression(pattern, target);
    char suppressText[32];
    std::snprintf(number, sizeof(number), "%.4f", record ? record->w : 0.0);
    std::snprintf(suppressText, sizeof(suppressText), "%.4f", suppress);
    const std::string first = record ? record->first : "-";
    const std::string last = record ? record->last : "-";
    const std::string source = record ? record->source : "-";
    if (json) {
        out << "{\"pattern\":";
        writeJsonString(pattern, out);
        out << ",\"target\":";
        writeJsonString(target, out);
        out << ",\"positive\":" << (record ? 1 : 0) << ",\"w\":" << number
            << ",\"nEff\":" << (record ? record->nEff : 0)
            << ",\"sessions\":" << (record ? record->sessions : 0)
            << ",\"first\":";
        writeJsonString(first, out);
        out << ",\"last\":";
        writeJsonString(last, out);
        out << ",\"source\":";
        writeJsonString(source, out);
        out << ",\"suppress\":" << suppressText
            << ",\"visible\":" << (record ? 1 : 0) << "}\n";
        if (!record && suppress <= 0.0) {
            return kExitNotFound;
        }
        return kExitOk;
    }
    out << "pattern=" << pattern << "\ttarget=" << target << '\n'
        << "positive=" << (record ? 1 : 0) << "\tw=" << number
        << "\tnEff=" << (record ? record->nEff : 0)
        << "\tsessions=" << (record ? record->sessions : 0)
        << "\tfirst=" << first << "\tlast=" << last
        << "\tsource=" << source << '\n'
        << "suppress=" << suppressText
        << "\tvisible=" << (record ? "yes" : "no") << '\n';
    if (!record && suppress <= 0.0) {
        return kExitNotFound;
    }
    return kExitOk;
}

/// 删一条并立即落盘；没有这条返回 kExitNotFound。
int learnDrop(const std::string &root, const std::string &pattern,
              const std::string &target, std::ostream &out,
              std::ostream &err, bool json = false) {
    huixin::LearnConfig config;
    config.dir = root;
    config.enabled = true;
    huixin::GlobalLearner learner(config);
    if (!learner.enabled()) {
        err << "学习数据打不开: " << root << '\n';
        return kExitFail;
    }
    const bool removed = learner.undo(pattern, target);
    if (json) {
        out << "{\"pattern\":";
        writeJsonString(pattern, out);
        out << ",\"target\":";
        writeJsonString(target, out);
        out << ",\"removed\":" << (removed ? 1 : 0) << "}\n";
    } else {
        out << "removed=" << (removed ? 1 : 0) << '\n';
    }
    return removed ? kExitOk : kExitNotFound;
}

/// 回滚最近一条学习并立即落盘；栈空返回 kExitNotFound，不碰盘。
int learnUndo(const std::string &root, std::ostream &out, std::ostream &err,
              bool json = false) {
    huixin::LearnConfig config;
    config.dir = root;
    config.enabled = true;
    huixin::GlobalLearner learner(config);
    if (!learner.enabled()) {
        err << "学习数据打不开: " << root << '\n';
        return kExitFail;
    }
    const huixin::UndoResult result = learner.undoLast();
    if (!result.found) {
        out << (json ? "{\"found\":0}\n" : "found=0\n");
        return kExitNotFound;
    }
    // undoLast() 只置脏，等后台写完才算数。
    learner.flush();
    if (json) {
        char number[32];
        std::snprintf(number, sizeof(number), "%.4f", result.w);
        out << "{\"found\":1,\"pattern\":";
        writeJsonString(result.pattern, out);
        out << ",\"target\":";
        writeJsonString(result.target, out);
        out << ",\"removed\":" << (result.removed ? 1 : 0)
            << ",\"w\":" << number << "}\n";
        return kExitOk;
    }
    char number[32];
    std::snprintf(number, sizeof(number), "%.4f", result.w);
    out << "found=1\tpattern=" << result.pattern
        << "\ttarget=" << result.target
        << "\tremoved=" << (result.removed ? 1 : 0) << "\tw=" << number
        << '\n';
    return kExitOk;
}

/// 看撤销栈：先给总深度，再按回滚顺序列前 limit 条。只读，不写盘。
int learnHistory(const std::string &root, std::size_t limit,
                 std::ostream &out, std::ostream &err, bool json = false,
                 bool quiet = false) {
    huixin::LearnConfig config;
    config.dir = root;
    config.enabled = true;
    huixin::GlobalLearner learner(config);
    if (!learner.enabled()) {
        err << "学习数据打不开: " << root << '\n';
        return kExitFail;
    }
    const auto rows = learner.undoHistory(limit);
    char number[32];
    char suppressNumber[32];
    if (json) {
        out << "{\"depth\":" << learner.historySize() << ",\"rows\":[";
        for (std::size_t i = 0; i < rows.size(); ++i) {
            if (i > 0) {
                out << ',';
            }
            std::snprintf(number, sizeof(number), "%.4f", rows[i].w);
            std::snprintf(suppressNumber, sizeof(suppressNumber), "%.4f",
                          rows[i].suppressW);
            out << "{\"n\":" << (i + 1) << ",\"pattern\":";
            writeJsonString(rows[i].pattern, out);
            out << ",\"target\":";
            writeJsonString(rows[i].target, out);
            out << ",\"existed\":" << (rows[i].existed ? 1 : 0)
                << ",\"w\":" << number
                << ",\"suppress\":" << (rows[i].hadSuppress ? 1 : 0)
                << ",\"s_w\":" << suppressNumber << '}';
        }
        out << "]}\n";
        return kExitOk;
    }
    out << "depth=" << learner.historySize() << '\n';
    if (quiet) {
        return kExitOk;
    }
    for (std::size_t i = 0; i < rows.size(); ++i) {
        std::snprintf(number, sizeof(number), "%.4f", rows[i].w);
        std::snprintf(suppressNumber, sizeof(suppressNumber), "%.4f",
                      rows[i].suppressW);
        out << '#' << (i + 1) << " pattern=" << rows[i].pattern
            << " target=" << rows[i].target
            << " existed=" << (rows[i].existed ? 1 : 0) << " w=" << number
            << " suppress=" << (rows[i].hadSuppress ? 1 : 0)
            << " s_w=" << suppressNumber << '\n';
    }
    return kExitOk;
}

/// dump() 每行一条数据、行尾带 \n；空串算 0 条。
std::size_t countDataLines(std::string_view text) {
    std::size_t count = 0;
    std::string::size_type start = 0;
    while (start < text.size()) {
        const auto newline = text.find('\n', start);
        const auto end = newline == std::string_view::npos ? text.size()
                                                           : newline;
        if (end > start) {
            ++count;
        }
        if (newline == std::string_view::npos) {
            break;
        }
        start = newline + 1;
    }
    return count;
}

/// 把整份学习数据写到目标文件：头行 + dump() 原样。先写 .tmp 再 rename。
int learnExport(const std::string &root, const std::string &file,
                std::ostream &out, std::ostream &err, bool json = false) {
    huixin::LearnConfig config;
    config.dir = root;
    config.enabled = true;
    huixin::GlobalLearner learner(config);
    if (!learner.enabled()) {
        err << "学习数据打不开: " << root << '\n';
        return kExitFail;
    }
    const std::string body = learner.dump();
    const std::size_t entries = countDataLines(body);
    const std::string tmp = file + ".tmp";
    {
        std::ofstream stream(tmp, std::ios::out | std::ios::trunc |
                                      std::ios::binary);
        if (!stream) {
            err << "写不进: " << tmp << '\n';
            return kExitFail;
        }
        stream << kWeightsHeader << '\n' << body;
        stream.flush();
        if (!stream) {
            stream.close();
            std::error_code removeEc;
            std::filesystem::remove(tmp, removeEc);
            err << "写不进: " << tmp << '\n';
            return kExitFail;
        }
    }
    std::error_code ec;
    std::filesystem::rename(tmp, file, ec);
    if (ec) {
        std::error_code ignored;
        std::filesystem::remove(tmp, ignored);
        err << "改名失败: " << file << ": " << ec.message() << '\n';
        return kExitFail;
    }
    std::error_code absEc;
    const auto absolute = std::filesystem::absolute(file, absEc);
    if (json) {
        out << "{\"entries\":" << entries << ",\"file\":";
        writeJsonString(absEc ? file : absolute.string(), out);
        out << "}\n";
    } else {
        out << "entries=" << entries << " file="
            << (absEc ? file : absolute.string()) << '\n';
    }
    return kExitOk;
}

/// 读入导出文件。头行不对直接退 2，盘上一个字节都不动。
int learnImport(const std::string &root, const std::string &file,
                std::ostream &out, std::ostream &err, bool json = false) {
    std::error_code existsEc;
    if (!std::filesystem::exists(file, existsEc)) {
        err << "文件不存在: " << file << '\n';
        return kExitFail;
    }
    std::ifstream input(file, std::ios::in | std::ios::binary);
    if (!input) {
        err << "读不了: " << file << '\n';
        return kExitFail;
    }
    std::string text((std::istreambuf_iterator<char>(input)),
                     std::istreambuf_iterator<char>());
    std::string_view body = text;
    if (body.rfind("\xEF\xBB\xBF", 0) == 0) {
        body.remove_prefix(3);
    }
    const auto newline = body.find('\n');
    std::string header(newline == std::string_view::npos
                           ? body
                           : body.substr(0, newline));
    if (!header.empty() && header.back() == '\r') {
        header.pop_back();
    }
    if (header != kWeightsHeader) {
        err << "头行不是 " << kWeightsHeader << ": " << file << '\n';
        return kExitUsage;
    }
    body.remove_prefix(newline == std::string_view::npos ? body.size()
                                                         : newline + 1);
    huixin::LearnConfig config;
    config.dir = root;
    config.enabled = true;
    huixin::GlobalLearner learner(config);
    if (!learner.enabled()) {
        err << "学习数据打不开: " << root << '\n';
        return kExitFail;
    }
    const auto stats = learner.load(body);
    if (json) {
        out << "{\"added\":" << stats.added << ",\"merged\":" << stats.merged
            << ",\"bad\":" << stats.bad << "}\n";
    } else {
        out << "added=" << stats.added << " merged=" << stats.merged
            << " bad=" << stats.bad << '\n';
    }
    return kExitOk;
}

/// 清空学习数据。不带 --yes 只报条数、不删；带 --yes 调 clear()。
int learnReset(const std::string &root, bool confirmed, std::ostream &out,
               std::ostream &err, bool json = false) {
    huixin::LearnConfig config;
    config.dir = root;
    config.enabled = true;
    huixin::GlobalLearner learner(config);
    if (!learner.enabled()) {
        err << "学习数据打不开: " << root << '\n';
        return kExitFail;
    }
    if (!confirmed) {
        err << "要删 " << learner.listEntries().size()
            << " 条学习数据，加 --yes 才执行\n";
        return kExitUsage;
    }
    const auto removed = learner.clear();
    if (json) {
        out << "{\"removed\":" << removed << "}\n";
    } else {
        out << "removed=" << removed << '\n';
    }
    return kExitOk;
}

/// 一条体检明细。suppressRow 决定 --fix 删哪张表。
struct DoctorRow {
    std::string pattern;
    std::string target;
    double w = 0.0;
    std::string source;
    bool suppressRow = false;
};

/// 一档体检结果。rows 按 w 升序，front 就是该档权重最低的一条。
struct DoctorBucket {
    std::size_t count = 0;
    std::vector<DoctorRow> rows;
};

/// 只读体检：conflict / truncated / mixed / bad 四档。
/// --fix 每档只删权重最低的一条（mixed 删抑制那条），立即落盘。
int learnDoctor(const std::string &root, bool fix, long limit,
                std::ostream &out, std::ostream &err, bool json = false,
                bool quiet = false) {
    huixin::LearnConfig config;
    config.dir = root;
    config.enabled = true;
    huixin::GlobalLearner learner(config);
    if (!learner.enabled()) {
        err << "学习数据打不开: " << root << '\n';
        return kExitFail;
    }
    const auto positives = learner.listEntries();
    const auto suppressions = learner.listSuppressions();

    // 正向表按 pattern 归组。listEntries 已按 w 降序，组内顺序可直接用。
    std::map<std::string, std::vector<huixin::LearnedRecord>> groups;
    for (const auto &row : positives) {
        groups[row.pattern].push_back(row);
    }

    DoctorBucket conflict;
    DoctorBucket truncated;
    DoctorBucket mixed;
    for (const auto &[pattern, rows] : groups) {
        // 组内 [0]、[1] 就是权重最高的两条。
        if (rows.size() >= 2 && rows[0].w - rows[1].w <= 0.05 + 1e-9) {
            ++conflict.count;
            conflict.rows.push_back(
                {pattern, rows[1].target, rows[1].w, rows[1].source, false});
        }
        if (rows.size() > config.maxTargetsPerPattern) {
            ++truncated.count;
            const auto &lowest = rows.back();
            truncated.rows.push_back({pattern, lowest.target, lowest.w,
                                      lowest.source, false});
        }
    }
    for (const auto &row : suppressions) {
        const auto group = groups.find(row.pattern);
        if (group == groups.end()) {
            continue;
        }
        const bool sameTarget =
            std::any_of(group->second.begin(), group->second.end(),
                        [&row](const huixin::LearnedRecord &positive) {
                            return positive.target == row.target;
                        });
        if (!sameTarget) {
            continue;
        }
        ++mixed.count;
        mixed.rows.push_back({row.pattern, row.target, row.w, row.source,
                              true});
    }

    const auto sortRows = [](DoctorBucket &bucket) {
        std::sort(bucket.rows.begin(), bucket.rows.end(),
                  [](const DoctorRow &a, const DoctorRow &b) {
                      if (a.w != b.w) {
                          return a.w < b.w;
                      }
                      if (a.pattern != b.pattern) {
                          return a.pattern < b.pattern;
                      }
                      return a.target < b.target;
                  });
    };
    sortRows(conflict);
    sortRows(truncated);
    sortRows(mixed);

    if (json) {
        const std::size_t bad = learner.badLineCount();
        std::size_t fixed = 0;
        if (fix) {
            const auto dropOne = [&learner, &fixed](const DoctorBucket &bucket) {
                if (bucket.rows.empty()) {
                    return;
                }
                const DoctorRow &row = bucket.rows.front();
                if (learner.dropEntry(row.pattern, row.target,
                                      row.suppressRow)) {
                    ++fixed;
                }
            };
            dropOne(conflict);
            dropOne(truncated);
            dropOne(mixed);
        }
        out << "{\"conflict\":" << conflict.count
            << ",\"truncated\":" << truncated.count
            << ",\"mixed\":" << mixed.count << ",\"bad\":" << bad
            << ",\"rows\":[";
        bool first = true;
        char number[32];
        const auto emitRows = [&](const char *name, const DoctorBucket &bucket) {
            long shown = 0;
            for (const auto &row : bucket.rows) {
                if (shown >= limit) {
                    break;
                }
                if (!first) {
                    out << ',';
                }
                first = false;
                std::snprintf(number, sizeof(number), "%.4f", row.w);
                out << "{\"bucket\":";
                writeJsonString(name, out);
                out << ",\"pattern\":";
                writeJsonString(row.pattern, out);
                out << ",\"target\":";
                writeJsonString(row.target, out);
                out << ",\"w\":" << number << ",\"source\":";
                writeJsonString(row.source, out);
                out << '}';
                ++shown;
            }
        };
        emitRows("conflict", conflict);
        emitRows("truncated", truncated);
        emitRows("mixed", mixed);
        out << "],\"fixed\":" << fixed << "}\n";
        return kExitOk;
    }

    const auto printBucket = [&out, limit, quiet](const char *name,
                                                  const DoctorBucket &bucket) {
        out << name << '=' << bucket.count << '\n';
        if (quiet) {
            return;
        }
        char number[32];
        long shown = 0;
        for (const auto &row : bucket.rows) {
            if (shown >= limit) {
                break;
            }
            std::snprintf(number, sizeof(number), "%.4f", row.w);
            out << row.pattern << '\t' << row.target << '\t' << number << '\t'
                << row.source << '\n';
            ++shown;
        }
    };
    printBucket("conflict", conflict);
    printBucket("truncated", truncated);
    printBucket("mixed", mixed);
    out << "bad=" << learner.badLineCount() << '\n';

    if (fix) {
        std::size_t fixed = 0;
        const auto dropOne = [&learner, &fixed](const DoctorBucket &bucket) {
            if (bucket.rows.empty()) {
                return;
            }
            const DoctorRow &row = bucket.rows.front();
            if (learner.dropEntry(row.pattern, row.target, row.suppressRow)) {
                ++fixed;
            }
        };
        dropOne(conflict);
        dropOne(truncated);
        dropOne(mixed);
        out << "fixed=" << fixed << '\n';
    }
    return kExitOk;
}

/// 按地板清理正向表：先摊开会删什么，--yes 才真删。
/// 干跑只用 belowFloor()，不写盘；确认后走 pruneBelow() 的原子写路径。
int learnPrune(const std::string &root, double floor, bool confirmed,
               std::ostream &out, std::ostream &err, bool json = false,
               bool quiet = false) {
    huixin::LearnConfig config;
    config.dir = root;
    config.enabled = true;
    huixin::GlobalLearner learner(config);
    if (!learner.enabled()) {
        err << "学习数据打不开: " << root << '\n';
        return kExitFail;
    }
    const std::size_t entries = learner.listEntries().size();
    const auto below = learner.belowFloor(floor);
    const std::size_t kept = entries - below.size();
    char floorText[32];
    std::snprintf(floorText, sizeof(floorText), "%.4f", floor);
    const std::size_t top = std::min<std::size_t>(below.size(), 5);
    if (json) {
        char number[32];
        out << "{\"floor\":" << floorText << ",\"below\":" << below.size()
            << ",\"entries\":" << entries << ",\"kept\":" << kept
            << ",\"rows\":[";
        for (std::size_t i = 0; i < top; ++i) {
            if (i != 0) {
                out << ',';
            }
            std::snprintf(number, sizeof(number), "%.4f", below[i].w);
            out << "{\"pattern\":";
            writeJsonString(below[i].pattern, out);
            out << ",\"target\":";
            writeJsonString(below[i].target, out);
            out << ",\"w\":" << number << ",\"last\":";
            writeJsonString(below[i].last, out);
            out << '}';
        }
        const std::size_t removed = confirmed ? learner.pruneBelow(floor) : 0;
        out << "],\"removed\":" << removed << "}\n";
        return kExitOk;
    }
    out << "floor=" << floorText << "\tbelow=" << below.size()
        << "\tentries=" << entries << "\tkept=" << kept << '\n';
    char number[32];
    if (!quiet) {
        for (std::size_t i = 0; i < top; ++i) {
            std::snprintf(number, sizeof(number), "%.4f", below[i].w);
            out << "D\t" << below[i].pattern << '\t' << below[i].target
                << '\t' << number << '\t' << below[i].last << '\n';
        }
    }
    const std::size_t removed = confirmed ? learner.pruneBelow(floor) : 0;
    out << "removed=" << removed << '\n';
    return kExitOk;
}

/// 只读总览：一共学了多条、散在多少串、前 5 个串是谁。
/// 只调 listEntries / listSuppressions，不写盘。
int learnStats(const std::string &root, std::ostream &out,
               std::ostream &err, bool json = false, bool quiet = false) {
    huixin::LearnConfig config;
    config.dir = root;
    config.enabled = true;
    huixin::GlobalLearner learner(config);
    if (!learner.enabled()) {
        err << "学习数据打不开: " << root << '\n';
        return kExitFail;
    }
    const auto positives = learner.listEntries();
    const auto suppressions = learner.listSuppressions();

    // 每个串的正向条数与最高权重。
    struct PatternRow {
        std::string pattern;
        std::size_t count = 0;
        double best = 0.0;
    };
    std::map<std::string, PatternRow> groups;
    for (const auto &row : positives) {
        auto &group = groups[row.pattern];
        group.pattern = row.pattern;
        ++group.count;
        if (row.w > group.best) {
            group.best = row.w;
        }
    }
    std::vector<PatternRow> ranked;
    ranked.reserve(groups.size());
    for (const auto &[pattern, row] : groups) {
        ranked.push_back(row);
    }
    std::sort(ranked.begin(), ranked.end(),
              [](const PatternRow &a, const PatternRow &b) {
                  if (a.count != b.count) {
                      return a.count > b.count;
                  }
                  return a.pattern < b.pattern;
              });

    // path 一律给绝对路径；拿不到就用原串。
    const std::string raw = learner.path();
    std::error_code absEc;
    const auto absolute = std::filesystem::absolute(raw, absEc);
    const std::string path = absEc ? raw : absolute.string();

    char number[32];
    const std::size_t top = std::min<std::size_t>(ranked.size(), 5);
    if (json) {
        out << "{\"path\":";
        writeJsonString(path, out);
        out << ",\"entries\":" << positives.size()
            << ",\"max\":" << config.maxEntries
            << ",\"suppress\":" << suppressions.size()
            << ",\"bad\":" << learner.badLineCount()
            << ",\"patterns\":" << ranked.size()
            << ",\"top\":[";
        for (std::size_t i = 0; i < top; ++i) {
            if (i > 0) {
                out << ',';
            }
            std::snprintf(number, sizeof(number), "%.4f", ranked[i].best);
            out << "{\"pattern\":";
            writeJsonString(ranked[i].pattern, out);
            out << ",\"count\":" << ranked[i].count << ",\"best\":" << number
                << '}';
        }
        out << "]}\n";
        return kExitOk;
    }
    if (quiet) {
        out << "entries=" << positives.size()
            << " max=" << config.maxEntries
            << " suppress=" << suppressions.size()
            << " bad=" << learner.badLineCount()
            << " patterns=" << ranked.size() << '\n';
        return kExitOk;
    }
    out << "path=" << path << '\n'
        << "entries=" << positives.size()
        << "\tmax=" << config.maxEntries
        << "\tsuppress=" << suppressions.size()
        << "\tbad=" << learner.badLineCount() << '\n'
        << "patterns=" << ranked.size() << '\n';
    for (std::size_t i = 0; i < top; ++i) {
        std::snprintf(number, sizeof(number), "%.4f", ranked[i].best);
        out << "top\t" << ranked[i].pattern << '\t' << ranked[i].count
            << '\t' << number << '\n';
    }
    return kExitOk;
}

int runLearn(int argc, char **argv) {
    // 摘掉 --data-dir，子命令的 argc 精确计数照旧。
    std::vector<std::string> storage;
    storage.push_back(argv[0]);
    storage.push_back(argv[1]);
    std::string dataDir;
    bool hasDataDir = false;
    for (int i = 2; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--data-dir") {
            if (i + 1 >= argc) {
                usage(std::cerr);
                return kExitUsage;
            }
            const std::string value = argv[++i];
            if (value.empty()) {
                usage(std::cerr);
                return kExitUsage;
            }
            dataDir = value;
            hasDataDir = true;
            continue;
        }
        if (arg.rfind("--data-dir=", 0) == 0) {
            const std::string value = arg.substr(11);
            if (value.empty()) {
                usage(std::cerr);
                return kExitUsage;
            }
            dataDir = value;
            hasDataDir = true;
            continue;
        }
        storage.push_back(arg);
    }
    std::vector<char *> args;
    args.reserve(storage.size());
    for (auto &arg : storage) {
        args.push_back(arg.data());
    }
    argc = static_cast<int>(args.size());
    argv = args.data();
    if (argc < 3) {
        usage(std::cerr);
        return kExitUsage;
    }
    const std::string command = argv[2];
    std::string root;
    if (hasDataDir) {
        std::error_code ec;
        const bool exists = std::filesystem::exists(dataDir, ec);
        const bool directory =
            !ec && std::filesystem::is_directory(dataDir, ec);
        if (ec || !exists || !directory) {
            std::cerr << "数据目录不存在: " << dataDir << '\n';
            return kExitFail;
        }
        root = dataDir;
    } else {
        root = huixin::GlobalLearner::configFromEnv().dir;
        if (root.empty()) {
            std::cerr << "找不到用户数据目录\n";
            return kExitFail;
        }
    }
    if (command == "stats") {
        bool json = false;
        bool quiet = false;
        for (int i = 3; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--json") {
                json = true;
                continue;
            } else if (arg == "--quiet") {
                quiet = true;
                continue;
            }
            std::cerr << "未知参数: " << arg << '\n';
            usage(std::cerr);
            return kExitUsage;
        }
        return learnStats(root, std::cout, std::cerr, json, quiet);
    }
    if (command == "list") {
        long limit = -1;
        bool json = false;
        bool quiet = false;
        for (int i = 3; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--json") {
                json = true;
                continue;
            }
            if (arg == "--quiet") {
                quiet = true;
                continue;
            }
            std::string value;
            if (arg == "--limit") {
                if (i + 1 >= argc) {
                    usage(std::cerr);
                    return kExitUsage;
                }
                value = argv[++i];
            } else if (arg.rfind("--limit=", 0) == 0) {
                value = arg.substr(8);
            } else {
                std::cerr << "未知参数: " << arg << '\n';
                usage(std::cerr);
                return kExitUsage;
            }
            char *end = nullptr;
            errno = 0;
            const long parsed = std::strtol(value.c_str(), &end, 10);
            // 0 与非法值都是用法错误，不给「列 0 条」的假成功。
            if (end == value.c_str() || *end != '\0' || errno != 0 ||
                parsed <= 0) {
                std::cerr << "--limit 只认正整数: " << value << '\n';
                return kExitUsage;
            }
            limit = parsed;
        }
        return learnList(root, limit, std::cout, std::cerr, json, quiet);
    }
    if (command == "drop") {
        bool json = false;
        std::vector<std::string> positional;
        for (int i = 3; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--json") {
                json = true;
                continue;
            }
            if (arg.rfind("--", 0) == 0) {
                std::cerr << "未知参数: " << arg << '\n';
                usage(std::cerr);
                return kExitUsage;
            }
            positional.push_back(arg);
        }
        if (positional.size() != 2) {
            usage(std::cerr);
            return kExitUsage;
        }
        return learnDrop(root, positional[0], positional[1], std::cout,
                         std::cerr, json);
    }
    if (command == "undo") {
        bool json = false;
        for (int i = 3; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--json") {
                json = true;
                continue;
            }
            if (arg.rfind("--", 0) == 0) {
                std::cerr << "未知参数: " << arg << '\n';
            }
            usage(std::cerr);
            return kExitUsage;
        }
        return learnUndo(root, std::cout, std::cerr, json);
    }
    if (command == "history") {
        // 缺省看 10 条；0 只给深度，最多 kUndoDepth 条。
        long limit = 10;
        bool haveLimit = false;
        bool json = false;
        bool quiet = false;
        for (int i = 3; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--json") {
                json = true;
                continue;
            }
            if (arg == "--quiet") {
                quiet = true;
                continue;
            }
            if (arg != "--limit") {
                std::cerr << "未知参数: " << arg << '\n';
                usage(std::cerr);
                return kExitUsage;
            }
            // 只认一个 --limit，且后面要跟着值。
            if (haveLimit || i + 1 >= argc) {
                usage(std::cerr);
                return kExitUsage;
            }
            const std::string value = argv[++i];
            char *end = nullptr;
            errno = 0;
            const long parsed = std::strtol(value.c_str(), &end, 10);
            if (end == value.c_str() || *end != '\0' || errno != 0 ||
                parsed < 0 || parsed > 32) {
                std::cerr << "--limit 只认 0..32 的整数: " << value << '\n';
                usage(std::cerr);
                return kExitUsage;
            }
            limit = parsed;
            haveLimit = true;
        }
        return learnHistory(root, static_cast<std::size_t>(limit),
                            std::cout, std::cerr, json, quiet);
    }
    if (command == "export" || command == "import") {
        bool json = false;
        std::vector<std::string> positional;
        for (int i = 3; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--json") {
                json = true;
            } else if (arg.rfind("--", 0) == 0) {
                std::cerr << "未知参数: " << arg << '\n';
                usage(std::cerr);
                return kExitUsage;
            } else {
                positional.push_back(arg);
            }
        }
        if (positional.size() != 1) {
            usage(std::cerr);
            return kExitUsage;
        }
        if (command == "export") {
            return learnExport(root, positional[0], std::cout, std::cerr,
                               json);
        }
        return learnImport(root, positional[0], std::cout, std::cerr, json);
    }
    if (command == "prune") {
        bool confirmed = false;
        bool json = false;
        bool quiet = false;
        // 默认地板与抑制表同一个：0.01。
        double floor = huixin::GlobalLearner::kSuppressFloor;
        // --yes / --floor 最多两个；--json 与 --quiet 是布尔项，不计入上限。
        int seen = 0;
        for (int i = 3; i < argc; ++i) {
            const std::string arg = argv[i];
            std::string value;
            if (arg == "--json") {
                json = true;
                continue;
            }
            if (arg == "--quiet") {
                quiet = true;
                continue;
            }
            if (arg == "--yes") {
                if (++seen > 2) {
                    usage(std::cerr);
                    return kExitUsage;
                }
                confirmed = true;
                continue;
            }
            if (arg == "--floor") {
                if (i + 1 >= argc) {
                    usage(std::cerr);
                    return kExitUsage;
                }
                value = argv[++i];
            } else if (arg.rfind("--floor=", 0) == 0) {
                value = arg.substr(8);
            } else {
                std::cerr << "未知参数: " << arg << '\n';
                usage(std::cerr);
                return kExitUsage;
            }
            if (++seen > 2) {
                usage(std::cerr);
                return kExitUsage;
            }
            char *end = nullptr;
            errno = 0;
            const double parsed = std::strtod(value.c_str(), &end);
            // 地板只认 (0, 1]：0 会删光，>1 永远删不到，都给用法错误。
            if (end == value.c_str() || *end != '\0' || errno != 0 ||
                !(parsed > 0.0 && parsed <= 1.0)) {
                std::cerr << "--floor 只认 (0, 1]: " << value << '\n';
                return kExitUsage;
            }
            floor = parsed;
        }
        return learnPrune(root, floor, confirmed, std::cout, std::cerr, json,
                          quiet);
    }
    if (command == "doctor") {
        bool fix = false;
        bool json = false;
        bool quiet = false;
        long limit = 10;
        for (int i = 3; i < argc; ++i) {
            const std::string arg = argv[i];
            std::string value;
            if (arg == "--fix") {
                fix = true;
                continue;
            }
            if (arg == "--json") {
                json = true;
                continue;
            }
            if (arg == "--quiet") {
                quiet = true;
                continue;
            }
            if (arg == "--limit") {
                if (i + 1 >= argc) {
                    usage(std::cerr);
                    return kExitUsage;
                }
                value = argv[++i];
            } else if (arg.rfind("--limit=", 0) == 0) {
                value = arg.substr(8);
            } else {
                std::cerr << "未知参数: " << arg << '\n';
                usage(std::cerr);
                return kExitUsage;
            }
            char *end = nullptr;
            errno = 0;
            const long parsed = std::strtol(value.c_str(), &end, 10);
            if (end == value.c_str() || *end != '\0' || errno != 0 ||
                parsed <= 0) {
                std::cerr << "--limit 只认正整数: " << value << '\n';
                return kExitUsage;
            }
            limit = parsed;
        }
        return learnDoctor(root, fix, limit, std::cout, std::cerr, json, quiet);
    }
    if (command == "explain") {
        bool json = false;
        bool quiet = false;
        std::vector<std::string> positional;
        for (int i = 3; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--json") {
                json = true;
            } else if (arg == "--quiet") {
                quiet = true;
                continue;
            } else if (arg.rfind("--", 0) == 0) {
                std::cerr << "未知参数: " << arg << '\n';
                usage(std::cerr);
                return kExitUsage;
            } else {
                positional.push_back(arg);
            }
        }
        // 最多 1 个缩写、1 个词；0 个或超过 2 个都是用法错误。
        if (positional.empty() || positional.size() > 2) {
            usage(std::cerr);
            return kExitUsage;
        }
        const std::string target =
            positional.size() == 2 ? positional[1] : std::string();
        return learnExplain(root, positional[0], target, std::cout, std::cerr,
                            json, quiet);
    }
    if (command == "reset") {
        bool confirmed = false;
        bool json = false;
        for (int i = 3; i < argc; ++i) {
            if (std::strcmp(argv[i], "--yes") == 0) {
                confirmed = true;
            } else if (std::strcmp(argv[i], "--json") == 0) {
                json = true;
            } else {
                std::cerr << "未知参数: " << argv[i] << '\n';
                usage(std::cerr);
                return kExitUsage;
            }
        }
        return learnReset(root, confirmed, std::cout, std::cerr, json);
    }
    usage(std::cerr);
    return kExitUsage;
}

// ---- 自检 ----

struct Harness {
    int total = 0;
    int pass = 0;
    int fail = 0;

    void check(const std::string &name, bool ok,
               const std::string &detail = std::string()) {
        ++total;
        if (ok) {
            ++pass;
            std::cout << "PASS\t" << name << '\n';
            return;
        }
        ++fail;
        std::cout << "FAIL\t" << name;
        if (!detail.empty()) {
            std::cout << '\t' << detail;
        }
        std::cout << '\n';
    }
};

std::string readAll(const std::string &path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return {};
    }
    return std::string((std::istreambuf_iterator<char>(in)),
                       std::istreambuf_iterator<char>());
}

void writeAll(const std::string &path, const std::string &content) {
    const std::filesystem::path target(path);
    std::error_code ec;
    if (!target.parent_path().empty()) {
        std::filesystem::create_directories(target.parent_path(), ec);
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << content;
}

/// 自检要一个「刚刚」的时间戳：抑制权重按 last 衰减，写死旧日期会衰到 0。
std::string isoNow() {
    const std::time_t secs = std::time(nullptr);
    std::tm tm{};
    localtime_r(&secs, &tm);
    char stamp[32];
    std::strftime(stamp, sizeof(stamp), "%Y-%m-%dT%H:%M:%S", &tm);
    return stamp;
}

/// 自检要「N 天前」的时间戳，用来造衰减到地板以下的老条目。
std::string isoDaysAgo(int days) {
    const std::time_t secs =
        std::time(nullptr) - static_cast<std::time_t>(days) * 86400;
    std::tm tm{};
    localtime_r(&secs, &tm);
    char stamp[32];
    std::strftime(stamp, sizeof(stamp), "%Y-%m-%dT%H:%M:%S", &tm);
    return stamp;
}

bool setOk(const std::string &path, const std::string &name,
           const std::string &value) {
    std::ostringstream out;
    std::ostringstream err;
    return setConfig(path, name, value, out, err) == kExitOk;
}

/// 自检用的导入夹具目录；构建时注入源码根。
std::string tinyImportDir() {
#ifdef HUIXIN_SOURCE_DIR
    return std::string(HUIXIN_SOURCE_DIR) + "/tests/import/tiny";
#else
    return "tests/import/tiny";
#endif
}

std::string getValue(const std::string &path, const std::string &name,
                     int &code) {
    std::ostringstream out;
    std::ostringstream err;
    code = getConfig(path, name, out, err);
    return out.str();
}

bool getEquals(const std::string &path, const std::string &name,
               const std::string &want) {
    int code = kExitFail;
    return getValue(path, name, code) == want + "\n" && code == kExitOk;
}

std::vector<std::string> splitLines(const std::string &text) {
    std::vector<std::string> lines;
    std::size_t start = 0;
    while (start < text.size()) {
        const std::size_t newline = text.find('\n', start);
        if (newline == std::string::npos) {
            lines.push_back(text.substr(start));
            break;
        }
        lines.push_back(text.substr(start, newline - start));
        start = newline + 1;
    }
    return lines;
}

bool makeExecutable(const std::string &path) {
    writeAll(path, "#!/bin/sh\nexit 0\n");
    return ::chmod(path.c_str(), 0755) == 0;
}

int runPhrase(int argc, char **argv);

int selftest() {
    std::error_code ec;
    const auto tempBase =
        std::filesystem::temp_directory_path(ec).string();
    if (ec) {
        std::cerr << "拿不到临时目录\n";
        return kExitFail;
    }
    std::string tmpl = tempBase + "/huixin-settings-selftest-XXXXXX";
    std::vector<char> buffer(tmpl.begin(), tmpl.end());
    buffer.push_back('\0');
    if (::mkdtemp(buffer.data()) == nullptr) {
        std::cerr << "建不了临时 HOME: " << std::strerror(errno) << '\n';
        return kExitFail;
    }
    const std::string home(buffer.data());
    ::setenv("HOME", home.c_str(), 1);
    ::unsetenv("XDG_CONFIG_HOME");

    Harness harness;
    const std::string conf =
        home + "/.config/fcitx5/conf/huixin.conf";
    const std::string phrases = huixin::defaultPhrasesPath();
    {
        std::error_code removeEc;
        std::filesystem::remove(conf, removeEc);
    }

    // 1. 读写回环
    {
        std::error_code removeEc;
        std::filesystem::remove(conf, removeEc);
        const bool ok = setOk(conf, "PageSize", "7") &&
                        getEquals(conf, "PageSize", "7") &&
                        setOk(conf, "Learning", "TRUE") &&
                        getEquals(conf, "Learning", "true");
        harness.check("读写回环", ok);
    }

    // 2. PageSize 越界不写盘
    {
        std::error_code removeEc;
        std::filesystem::remove(conf, removeEc);
        const bool outOfRange =
            !setOk(conf, "PageSize", "10") &&
            !std::filesystem::exists(conf);
        bool lowerBound = false;
        if (setOk(conf, "PageSize", "7")) {
            const std::string before = readAll(conf);
            lowerBound = !setOk(conf, "PageSize", "2") &&
                         std::filesystem::exists(conf) &&
                         readAll(conf) == before;
        }
        harness.check("PageSize 越界不写盘", outOfRange && lowerBound);
    }

    // 3. 布尔坏值
    {
        std::error_code removeEc;
        std::filesystem::remove(conf, removeEc);
        const bool badWord =
            !setOk(conf, "Learning", "maybe") &&
            !std::filesystem::exists(conf);
        const bool yesRejected =
            !setOk(conf, "Learning", "yes") &&
            !std::filesystem::exists(conf);
        const bool goodUpper = setOk(conf, "Assoc", "TRUE") &&
                               getEquals(conf, "Assoc", "true");
        harness.check("布尔坏值", badWord && yesRejected && goodUpper);
    }

    // 4. Shuangpin 非法值
    {
        std::error_code removeEc;
        std::filesystem::remove(conf, removeEc);
        const bool badScheme =
            !setOk(conf, "Shuangpin", "ziranma") &&
            !std::filesystem::exists(conf);
        const bool badCase =
            !setOk(conf, "Shuangpin", "FLYPY") &&
            !std::filesystem::exists(conf);
        const bool goodScheme = setOk(conf, "Shuangpin", "ms") &&
                                getEquals(conf, "Shuangpin", "ms");
        harness.check("Shuangpin 非法值", badScheme && badCase && goodScheme);
    }

    // 5. list 含全部配置项（行数 = 表头 + 键数，不写死数字）
    {
        std::ostringstream out;
        const int code = listConfig(conf, out);
        const auto lines = splitLines(out.str());
        std::vector<std::string> seen;
        bool complete = true;
        bool tips = true;
        for (std::size_t i = 1; i < lines.size(); ++i) {
            const auto fields = [&lines, i]() {
                std::vector<std::string> parts;
                std::string::size_type start = 0;
                for (;;) {
                    const auto tab = lines[i].find('\t', start);
                    if (tab == std::string::npos) {
                        parts.push_back(lines[i].substr(start));
                        return parts;
                    }
                    parts.push_back(lines[i].substr(start, tab - start));
                    start = tab + 1;
                }
            }();
            if (fields.size() != 4) {
                complete = false;
                continue;
            }
            if (fields[3].empty()) {
                tips = false;
            }
            seen.push_back(fields[0]);
        }
        bool keysMatch = seen.size() == huixin_cli::configKeys().size();
        for (const auto &key : huixin_cli::configKeys()) {
            if (std::find(seen.begin(), seen.end(), key) == seen.end()) {
                keysMatch = false;
            }
        }
        harness.check("list 含全部配置项",
                      code == kExitOk &&
                          lines.size() == huixin_cli::configKeys().size() + 1 &&
                          keysMatch && complete && tips);
    }

    // 6. get 未知键报错
    {
        std::ostringstream out;
        std::ostringstream err;
        const int code = getConfig(conf, "NoSuchKey", out, err);
        harness.check("get 未知键报错",
                      code != kExitOk && out.str().empty() &&
                          !err.str().empty());
    }

    // 7. 短语 add/list/del
    {
        std::error_code removeEc;
        std::filesystem::remove(phrases, removeEc);
        std::ostringstream out;
        std::ostringstream err;
        const bool added = phraseAdd(phrases, "waijian", "外检", std::cout, err) == kExitOk;
        out.str("");
        out.clear();
        const bool listed = phraseList(phrases, out, err) == kExitOk &&
                            out.str() == "waijian\t外检\n";
        const bool deleted =
            phraseDel(phrases, "waijian", "外检", std::cout, err) == kExitOk;
        out.str("");
        out.clear();
        const bool empty = phraseList(phrases, out, err) == kExitOk &&
                           out.str().empty();
        harness.check("短语 add/list/del",
                      added && listed && deleted && empty);
    }

    // 8. 短语文件注释保留
    {
        const std::string original =
            "# 注释一\nwaijian\t外检\n# 注释二\nbaobao\t宝宝";
        writeAll(phrases, original);
        std::ostringstream err;
        const bool added = phraseAdd(phrases, "ceshi", "测试", std::cout, err) == kExitOk;
        const std::string afterAdd = readAll(phrases);
        const bool appended = afterAdd.rfind(original, 0) == 0 &&
                              afterAdd.find("ceshi\t测试") !=
                                  std::string::npos;
        const bool removed =
            phraseDel(phrases, "baobao", "宝宝", std::cout, err) == kExitOk;
        const std::string afterDel = readAll(phrases);
        const bool kept =
            afterDel.find("# 注释一") != std::string::npos &&
            afterDel.find("# 注释二") != std::string::npos &&
            afterDel.find("waijian\t外检") != std::string::npos &&
            afterDel.find("baobao\t宝宝") == std::string::npos &&
            afterDel.find("ceshi\t测试") != std::string::npos;
        harness.check("短语文件注释保留", added && appended && removed && kept);
    }

    // 9. 文件缺失时用默认值
    {
        std::error_code removeEc;
        std::filesystem::remove(conf, removeEc);
        std::ostringstream out;
        const bool ok = getEquals(conf, "PageSize", "5") &&
                        getEquals(conf, "Punctuation", "true") &&
                        getEquals(conf, "DualTrack", "true") &&
                        getEquals(conf, "GreedyDecayMode", "chars") &&
                        getEquals(conf, "Shuangpin", "none") &&
                        listConfig(conf, out) == kExitOk;
        harness.check("文件缺失时用默认值", ok);
    }

    // 10. reload 命令拼装 dry-run
    {
        const std::string binRemote = home + "/bin-remote";
        const std::string binDbus = home + "/bin-dbus";
        const std::string binEmpty = home + "/bin-empty";
        std::error_code makeEc;
        std::filesystem::create_directories(binRemote, makeEc);
        std::filesystem::create_directories(binDbus, makeEc);
        std::filesystem::create_directories(binEmpty, makeEc);
        const bool made = makeExecutable(binRemote + "/fcitx5-remote") &&
                          makeExecutable(binDbus + "/dbus-send");
        const auto remote = reloadCommand(binRemote);
        const auto dbus = reloadCommand(binDbus);
        const auto none = reloadCommand(binEmpty);
        const std::vector<std::string> wantRemote = {"fcitx5-remote", "-r"};
        const std::vector<std::string> wantDbus = {
            "dbus-send",
            "--session",
            "--type=method_call",
            "--dest=org.fcitx.Fcitx5",
            "/controller",
            "org.fcitx.Fcitx.Controller1.ReloadAddonConfig",
            "string:huixin"};
        // 有 dbus-send 时优先 ReloadAddonConfig（重载 addon 配置）；
        // 只有 fcitx5-remote 时退回 -r。
        harness.check("reload 命令拼装 dry-run",
                      made && remote == wantRemote && dbus == wantDbus &&
                          none.empty());
    }

    // 11. 写盘后 loadConfig 读回一致
    {
        std::error_code removeEc;
        std::filesystem::remove(conf, removeEc);
        const bool wrote = setOk(conf, "PageSize", "8") &&
                           setOk(conf, "Learning", "1") &&
                           setOk(conf, "Shuangpin", "ms") &&
                           setOk(conf, "FuzzyNL", "true");
        huixin::HuixinConfig config;
        const bool loaded = huixin::loadConfig(config, conf);
        const bool same = config.PageSize.value() == 8 &&
                          config.Learning.value() &&
                          config.Shuangpin.value() ==
                              huixin::ShuangpinScheme::ms &&
                          config.FuzzyNL.value();
        harness.check("写盘后 loadConfig 读回一致", wrote && loaded && same);
    }

    // 12. 写盘不动其它文件
    {
        const std::string dir = home + "/case12/fcitx5/conf";
        const std::string own = dir + "/huixin.conf";
        const std::string other = dir + "/other.conf";
        const std::string keep = dir + "/keep.txt";
        const std::string otherText = "other=1\n";
        const std::string keepText = "keep me\n";
        writeAll(other, otherText);
        writeAll(keep, keepText);
        const bool wrote = setOk(own, "PageSize", "7");
        const bool untouched = readAll(other) == otherText &&
                               readAll(keep) == keepText &&
                               std::filesystem::exists(keep);
        bool noTemp = true;
        std::error_code scanEc;
        for (const auto &entry :
             std::filesystem::directory_iterator(dir, scanEc)) {
            if (entry.path().filename().string().find(".tmp") !=
                std::string::npos) {
                noTemp = false;
            }
        }
        harness.check("写盘不动其它文件", wrote && untouched && noTemp &&
                                             !scanEc);
    }

    // 13. 迁移开关默认关，可写可读
    {
        std::error_code removeEc;
        std::filesystem::remove(conf, removeEc);
        const bool defaults = getEquals(conf, "Migration", "false");
        const bool wrote = setOk(conf, "Migration", "true") &&
                           getEquals(conf, "Migration", "true");
        harness.check("迁移开关默认关", defaults && wrote);
    }

    // 14. migrate 干跑不写盘
    {
        const std::string root = home + "/dry-root";
        MigrateOptions options;
        options.from = tinyImportDir();
        options.to = root;
        std::ostringstream out;
        std::ostringstream err;
        const int code = runMigrate(options, out, err);
        const bool counts = out.str() == "choices=3 ngram=2 words=3\n";
        const bool untouched = !std::filesystem::exists(root);
        harness.check("migrate 干跑不写盘", code == kExitOk && counts &&
                                               untouched);
    }

    // 15. migrate 未开开关拒绝
    {
        std::error_code removeEc;
        std::filesystem::remove(conf, removeEc);
        const std::string root = home + "/deny-root";
        MigrateOptions options;
        options.from = tinyImportDir();
        options.to = root;
        options.apply = true;
        std::ostringstream out;
        std::ostringstream err;
        const int code = runMigrate(options, out, err);
        harness.check("migrate 未开开关拒绝",
                      code == kExitFail && out.str().empty() &&
                          err.str().find("set Migration true") !=
                              std::string::npos &&
                          !std::filesystem::exists(root));
    }

    // 16. migrate 开开关后写盘
    {
        std::error_code removeEc;
        std::filesystem::remove(conf, removeEc);
        const std::string root = home + "/apply-root";
        const bool enabled = setOk(conf, "Migration", "true");
        MigrateOptions options;
        options.from = tinyImportDir();
        options.to = root;
        options.apply = true;
        std::ostringstream out;
        std::ostringstream err;
        const int code = runMigrate(options, out, err);
        const auto learning = std::filesystem::path(root) / "learning";
        const bool wrote = std::filesystem::exists(learning / "weights.tsv") &&
                           std::filesystem::exists(learning / "ngram.tsv");
        const bool counts = out.str() == "choices=3 ngram=2 words=3\n";
        harness.check("migrate 开开关后写盘",
                      enabled && code == kExitOk && wrote && counts);
    }

    // 17. learn list 空表
    {
        const std::string root = home + "/learn-empty";
        std::ostringstream out;
        std::ostringstream err;
        const int code = learnList(root, -1, out, err);
        harness.check("learn list 空表",
                      code == kExitOk &&
                          out.str() == "source=none\ntotal=0\n");
    }

    // 18. learn list 按 w 降序
    {
        const std::string root = home + "/learn-two";
        writeAll(root + "/learning/weights.tsv",
                 "jian\t见\t0.0800\t1\t1\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tselect\t1\n"
                 "ni\t你\t0.3000\t2\t2\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tretract\t0\n");
        std::ostringstream out;
        std::ostringstream err;
        const int code = learnList(root, -1, out, err);
        const auto lines = splitLines(out.str());
        const bool ok =
            code == kExitOk && lines.size() == 4 &&
            lines[0] == "ni\t你\t0.3000\t2\t2\tretract" &&
            lines[1] == "jian\t见\t0.0800\t1\t1\tselect" &&
            lines[2] == "source=main" && lines[3] == "total=2";
        harness.check("learn list 按 w 降序", ok, out.str());
    }

    // 19. learn list --quiet 只打 total
    {
        const std::string root = home + "/learn-two";
        std::ostringstream out;
        std::ostringstream err;
        const int code = learnList(root, -1, out, err, false, true);
        std::ostringstream fullOut;
        std::ostringstream fullErr;
        const int fullCode = learnList(root, -1, fullOut, fullErr);
        const auto lines = splitLines(fullOut.str());
        const bool ok =
            code == kExitOk && err.str().empty() && out.str() == "total=2\n" &&
            fullCode == kExitOk && !lines.empty() &&
            lines.back() + "\n" == out.str() &&
            out.str().find("source=") == std::string::npos;
        harness.check("learn list --quiet 只打 total", ok, out.str());
    }

    // 20. learn list --quiet 空表
    {
        const std::string root = home + "/learn-empty";
        std::ostringstream out;
        std::ostringstream err;
        const int code = learnList(root, -1, out, err, false, true);
        harness.check("learn list --quiet 空表",
                      code == kExitOk && err.str().empty() &&
                          out.str() == "total=0\n");
    }

    // 21. learn list --quiet 与 limit/json 组合
    {
        const std::string root = home + "/learn-two";
        std::ostringstream limited;
        std::ostringstream err;
        const int limitedCode =
            learnList(root, 1, limited, err, false, true);
        std::ostringstream j1;
        std::ostringstream j2;
        std::ostringstream jerr;
        const int j1Code = learnList(root, -1, j1, jerr, true);
        const int j2Code = learnList(root, -1, j2, jerr, true, true);
        std::ostringstream plain;
        std::ostringstream plainErr;
        const int plainCode = learnList(root, -1, plain, plainErr);
        const std::string suffix = "source=main\ntotal=2\n";
        const bool endsWith =
            plain.str().size() >= suffix.size() &&
            plain.str().compare(plain.str().size() - suffix.size(),
                                suffix.size(), suffix) == 0;
        const bool ok =
            limitedCode == kExitOk && limited.str() == "total=2\n" &&
            j1Code == kExitOk && j2Code == kExitOk && j1.str() == j2.str() &&
            plainCode == kExitOk && endsWith;
        harness.check("learn list --quiet 组合", ok);
    }

    // 19. learn drop 后少一条，再删同一条返回 4
    {
        const std::string root = home + "/learn-drop";
        writeAll(root + "/learning/weights.tsv",
                 "jian\t见\t0.0800\t1\t1\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tselect\t1\n"
                 "ni\t你\t0.3000\t2\t2\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tretract\t0\n");
        std::ostringstream err;
        std::ostringstream out;
        const bool dropped = learnDrop(root, "ni", "你", out, err) == kExitOk &&
                             out.str() == "removed=1\n";
        std::ostringstream listOut;
        const bool one = learnList(root, -1, listOut, err) == kExitOk &&
                         listOut.str().find("total=1\n") !=
                             std::string::npos &&
                         listOut.str().find("ni\t你") == std::string::npos;
        out.str("");
        out.clear();
        const bool again =
            learnDrop(root, "ni", "你", out, err) == kExitNotFound &&
            out.str() == "removed=0\n";
        harness.check("learn drop 再删返回 4", dropped && one && again);
    }

    // 20. learn export 的头行与条数
    {
        const std::string root = home + "/learn-export";
        writeAll(root + "/learning/weights.tsv",
                 "jian\t见\t0.0800\t1\t1\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tselect\t1\n"
                 "ni\t你\t0.3000\t2\t2\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tretract\t0\n");
        const std::string file = home + "/learn-export/out.tsv";
        std::ostringstream out;
        std::ostringstream err;
        const int code = learnExport(root, file, out, err);
        const std::string text = readAll(file);
        harness.check("learn export 头行",
                      code == kExitOk &&
                          text.rfind(std::string(kWeightsHeader) + "\n", 0) ==
                              0 &&
                          out.str() == "entries=2 file=" + file + "\n" &&
                          !std::filesystem::exists(file + ".tmp"),
                      out.str());
    }

    // 21. export → reset → import 后两次导出字节数相同
    {
        const std::string root = home + "/learn-roundtrip";
        writeAll(root + "/learning/weights.tsv",
                 "jian\t见\t0.0800\t1\t2\t2026-01-01T00:00:00\t"
                 "2026-01-03T00:00:00\tselect\t1\n"
                 "ni\t你\t0.3000\t2\t4\t2025-12-01T00:00:00\t"
                 "2026-01-05T00:00:00\tretract\t0\n"
                 "zhongguo\t中国\t0.5200\t3\t5\t2025-11-01T00:00:00\t"
                 "2026-02-01T00:00:00\tassemble\t2\n");
        const std::string fileA = root + "/a.tsv";
        const std::string fileB = root + "/b.tsv";
        std::ostringstream out;
        std::ostringstream err;
        const bool exportedA =
            learnExport(root, fileA, out, err) == kExitOk;
        const auto sizeA = std::filesystem::file_size(fileA);
        out.str("");
        out.clear();
        const bool reset = learnReset(root, true, out, err) == kExitOk &&
                           out.str() == "removed=3\n";
        out.str("");
        out.clear();
        const bool imported =
            learnImport(root, fileA, out, err) == kExitOk &&
            out.str() == "added=3 merged=0 bad=0\n";
        out.str("");
        out.clear();
        const bool exportedB =
            learnExport(root, fileB, out, err) == kExitOk;
        const auto sizeB = std::filesystem::file_size(fileB);
        harness.check("export 往返字节数相同", exportedA && reset && imported &&
                                                   exportedB && sizeA == sizeB,
                      out.str());
    }

    // 22. import 缺头行退出码 2，盘上字节不变
    {
        const std::string root = home + "/learn-noheader";
        const std::string weights = root + "/learning/weights.tsv";
        writeAll(weights,
                 "ni\t你\t0.3000\t2\t2\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tretract\t0\n");
        const std::string before = readAll(weights);
        const std::string file = root + "/nope.tsv";
        writeAll(file,
                 "jian\t见\t0.0800\t1\t1\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tselect\t1\n");
        std::ostringstream out;
        std::ostringstream err;
        const int code = learnImport(root, file, out, err);
        harness.check("import 缺头行不改盘",
                      code == kExitUsage && out.str().empty() &&
                          !err.str().empty() && readAll(weights) == before);
    }

    // 23. import 有 1 行坏数据：bad=1，其余行进表
    {
        const std::string root = home + "/learn-badrow";
        const std::string file = root + "/mixed.tsv";
        writeAll(file,
                 std::string(kWeightsHeader) + "\n"
                 "jian\t见\t0.0800\t1\t1\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tselect\t1\n"
                 "ni\t你\tw=abc\t2\t2\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tretract\t0\n");
        std::ostringstream out;
        std::ostringstream err;
        const bool imported =
            learnImport(root, file, out, err) == kExitOk &&
            out.str() == "added=1 merged=0 bad=1\n";
        std::ostringstream listOut;
        const bool listed = learnList(root, -1, listOut, err) == kExitOk &&
                            listOut.str().find("jian\t见") !=
                                std::string::npos &&
                            listOut.str().find("total=1\n") !=
                                std::string::npos;
        harness.check("import 坏行只跳过自己", imported && listed,
                      out.str());
    }

    // 24. import 空文件算成功
    {
        const std::string root = home + "/learn-empty-import";
        const std::string file = root + "/empty.tsv";
        writeAll(file, std::string(kWeightsHeader) + "\n");
        std::ostringstream out;
        std::ostringstream err;
        const bool ok = learnImport(root, file, out, err) == kExitOk &&
                        out.str() == "added=0 merged=0 bad=0\n";
        harness.check("import 空文件成功", ok, out.str());
    }

    // 25. import 同键合并：w 取大、first 取早，source 保留本机
    {
        const std::string root = home + "/learn-merge";
        writeAll(root + "/learning/weights.tsv",
                 "ni\t你\t0.3000\t2\t3\t2026-01-05T00:00:00\t"
                 "2026-01-06T00:00:00\tselect\t4\n");
        const std::string file = root + "/more.tsv";
        writeAll(file,
                 std::string(kWeightsHeader) + "\n"
                 "ni\t你\t0.6000\t1\t2\t2025-12-01T00:00:00\t"
                 "2026-02-01T00:00:00\tassemble\t1\n");
        std::ostringstream out;
        std::ostringstream err;
        const bool imported =
            learnImport(root, file, out, err) == kExitOk &&
            out.str() == "added=0 merged=1 bad=0\n";
        huixin::LearnConfig config;
        config.dir = root;
        config.enabled = true;
        huixin::GlobalLearner learner(config);
        const auto record = learner.find("ni", "你");
        const bool merged =
            record && record->w == 0.6000 && record->nEff == 2 &&
            record->sessions == 3 && record->source == "select" &&
            record->first == "2025-12-01T00:00:00" &&
            record->last == "2026-02-01T00:00:00";
        harness.check("import 同键合并规则", imported && merged, out.str());
    }

    // 26. reset 不带 --yes 拒绝且条数不变
    {
        const std::string root = home + "/learn-reset-deny";
        const std::string weights = root + "/learning/weights.tsv";
        writeAll(weights,
                 "jian\t见\t0.0800\t1\t1\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tselect\t1\n"
                 "ni\t你\t0.3000\t2\t2\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tretract\t0\n");
        const std::string before = readAll(weights);
        std::ostringstream out;
        std::ostringstream err;
        const int code = learnReset(root, false, out, err);
        std::ostringstream listOut;
        const bool listed = learnList(root, -1, listOut, err) == kExitOk &&
                            listOut.str().find("total=2\n") !=
                                std::string::npos;
        harness.check("reset 不带 --yes 拒绝",
                      code == kExitUsage && out.str().empty() &&
                          err.str().find("2") != std::string::npos &&
                          listed && readAll(weights) == before);
    }

    // 27. reset 带 --yes：removed 等于 reset 前条数
    {
        const std::string root = home + "/learn-reset-yes";
        writeAll(root + "/learning/weights.tsv",
                 "jian\t见\t0.0800\t1\t1\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tselect\t1\n"
                 "ni\t你\t0.3000\t2\t2\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tretract\t0\n"
                 "zhongguo\t中国\t0.5200\t3\t5\t2025-11-01T00:00:00\t"
                 "2026-02-01T00:00:00\tassemble\t2\n");
        huixin::LearnConfig config;
        config.dir = root;
        config.enabled = true;
        huixin::GlobalLearner probe(config);
        const std::size_t before = probe.listEntries().size();
        std::ostringstream out;
        std::ostringstream err;
        const bool reset = learnReset(root, true, out, err) == kExitOk &&
                           out.str() == "removed=" +
                                             std::to_string(before) + "\n";
        std::ostringstream listOut;
        const bool empty = learnList(root, -1, listOut, err) == kExitOk &&
                           listOut.str() == "source=none\ntotal=0\n";
        harness.check("reset 带 --yes 删干净", before == 3 && reset && empty,
                      out.str());
    }

    // 28. export 父目录不存在不建、退出码 1
    {
        const std::string root = home + "/learn-export-missing";
        writeAll(root + "/learning/weights.tsv",
                 "ni\t你\t0.3000\t2\t2\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tretract\t0\n");
        const std::string file = root + "/nope/out.tsv";
        std::ostringstream out;
        std::ostringstream err;
        const int code = learnExport(root, file, out, err);
        harness.check("export 父目录不存在报错",
                      code == kExitFail && out.str().empty() &&
                          !err.str().empty() &&
                          !std::filesystem::exists(root + "/nope"));
    }

    // 29. import 文件不存在退出码 1
    {
        const std::string root = home + "/learn-import-missing";
        const std::string file = root + "/missing.tsv";
        std::ostringstream out;
        std::ostringstream err;
        const int code = learnImport(root, file, out, err);
        harness.check("import 文件不存在报错",
                      code == kExitFail && out.str().empty() &&
                          !err.str().empty() && !std::filesystem::exists(file));
    }

    // 30. phrase export 头行
    {
        std::error_code removeEc;
        std::filesystem::remove(phrases, removeEc);
        std::ostringstream err;
        const bool added = phraseAdd(phrases, "waijian", "外检", std::cout, err) == kExitOk &&
                           phraseAdd(phrases, "youxiang",
                                     "a@example.com", std::cout, err) == kExitOk;
        const std::string file = home + "/phrase-export/a.txt";
        std::filesystem::create_directories(home + "/phrase-export");
        std::ostringstream out;
        std::ostringstream exportErr;
        const int code = phraseExport(phrases, file, out, exportErr);
        const auto lines = splitLines(readAll(file));
        const bool header = !lines.empty() &&
                            lines.front() == "# huixin-phrases v1";
        const bool body = lines.size() == 3 &&
                          lines[1] == "waijian\t外检" &&
                          lines[2] == "youxiang\ta@example.com";
        const bool reported =
            out.str() == "entries=2 file=" + std::filesystem::absolute(file).string() +
                             "\n";
        harness.check("phrase export 头行",
                      added && code == kExitOk && exportErr.str().empty() &&
                          header && body && reported);
    }

    // 31. phrase export → 清空数据行（留注释）→ import → 再 export，字节相同
    {
        std::error_code removeEc;
        std::filesystem::remove(phrases, removeEc);
        writeAll(phrases,
                 "# 注释一\n\nwaijian\t外检\nyouxiang\ta@example.com\n# 注释二\n");
        const std::string fileA = home + "/phrase-rt/a.txt";
        const std::string fileB = home + "/phrase-rt/b.txt";
        std::filesystem::create_directories(home + "/phrase-rt");
        std::ostringstream out;
        std::ostringstream err;
        const bool exported = phraseExport(phrases, fileA, out, err) == kExitOk;
        writeAll(phrases, "# 注释一\n\n# 注释二\n");
        out.str("");
        out.clear();
        err.str("");
        err.clear();
        const bool imported = phraseImport(phrases, fileA, out, err) == kExitOk &&
                              out.str() == "added=2 skipped=0 bad=0\n";
        out.str("");
        out.clear();
        const bool reExported =
            phraseExport(phrases, fileB, out, err) == kExitOk;
        harness.check("phrase 导出往返字节相同",
                      exported && imported && reExported &&
                          readAll(fileA) == readAll(fileB));
    }

    // 32. phrase import 缺头行不改盘
    {
        std::error_code removeEc;
        std::filesystem::remove(phrases, removeEc);
        writeAll(phrases, "# 注释一\nwaijian\t外检\n");
        const std::string before = readAll(phrases);
        const std::string file = home + "/phrase-noheader/bad.txt";
        writeAll(file, "nope\nyaoxie\t要写\n");
        std::ostringstream out;
        std::ostringstream err;
        const int code = phraseImport(phrases, file, out, err);
        harness.check("phrase import 缺头行不改盘",
                      code == kExitUsage && out.str().empty() &&
                          !err.str().empty() && readAll(phrases) == before);
    }

    // 33. phrase import 坏行只跳过自己
    {
        std::error_code removeEc;
        std::filesystem::remove(phrases, removeEc);
        writeAll(phrases, "# 注释一\nwaijian\t外检\n");
        const std::string file = home + "/phrase-badrow/one.txt";
        writeAll(file, "# huixin-phrases v1\n"
                       "badline\n"
                       "# 中间注释\n"
                       "\n"
                       "haoma\t110\n");
        std::ostringstream out;
        std::ostringstream err;
        const bool ok = phraseImport(phrases, file, out, err) == kExitOk &&
                        out.str() == "added=1 skipped=0 bad=1\n";
        std::ostringstream listOut;
        const bool listed = phraseList(phrases, listOut, err) == kExitOk &&
                            listOut.str() == "waijian\t外检\nhaoma\t110\n";
        harness.check("phrase import 坏行只跳过自己", ok && listed);
    }

    // 34. phrase import 重复行计入 skipped，表里不出现重复
    {
        std::error_code removeEc;
        std::filesystem::remove(phrases, removeEc);
        writeAll(phrases, "waijian\t外检\n");
        const std::string file = home + "/phrase-dup/dup.txt";
        writeAll(file, "# huixin-phrases v1\n"
                       "waijian\t外检\n"
                       "waijian\t外检\n"
                       "waijian\t外检\n"
                       "youxiang\ta@example.com\n");
        std::ostringstream out;
        std::ostringstream err;
        const bool ok = phraseImport(phrases, file, out, err) == kExitOk &&
                        out.str() == "added=1 skipped=3 bad=0\n";
        std::ostringstream listOut;
        const bool listed = phraseList(phrases, listOut, err) == kExitOk &&
                            listOut.str() ==
                                "waijian\t外检\nyouxiang\ta@example.com\n";
        harness.check("phrase import 重复行省略",
                      ok && listed &&
                          readAll(phrases).find("waijian\t外检\nwaijian") ==
                              std::string::npos);
    }

    // 35. phrase import 保留原文件注释与空行
    {
        std::error_code removeEc;
        std::filesystem::remove(phrases, removeEc);
        const std::string original = "# 注释一\n\nwaijian\t外检\n# 注释二";
        writeAll(phrases, original);
        const std::string file = home + "/phrase-comments/add.txt";
        writeAll(file, "# huixin-phrases v1\nhaoma\t110\n");
        std::ostringstream out;
        std::ostringstream err;
        const bool ok = phraseImport(phrases, file, out, err) == kExitOk &&
                        out.str() == "added=1 skipped=0 bad=0\n";
        harness.check("phrase import 保留注释与空行",
                      ok && readAll(phrases) == original + "\nhaoma\t110\n");
    }

    // 36. phrase export 父目录不存在退出码 1
    {
        std::error_code removeEc;
        std::filesystem::remove(phrases, removeEc);
        const std::string file = home + "/phrase-missing/nope/out.txt";
        std::ostringstream out;
        std::ostringstream err;
        const int code = phraseExport(phrases, file, out, err);
        harness.check("phrase export 父目录不存在报错",
                      code == kExitFail && out.str().empty() &&
                          !err.str().empty() &&
                          !std::filesystem::exists(file) &&
                          !std::filesystem::exists(file + ".tmp"));
    }

    // 37. 短语表不存在时 export：entries=0，退出码 0，只写头行
    {
        std::error_code removeEc;
        std::filesystem::remove(phrases, removeEc);
        const std::string file = home + "/phrase-empty/e.txt";
        std::filesystem::create_directories(home + "/phrase-empty");
        std::ostringstream out;
        std::ostringstream err;
        const int code = phraseExport(phrases, file, out, err);
        const bool reported =
            out.str() ==
            "entries=0 file=" + std::filesystem::absolute(file).string() + "\n";
        harness.check("phrase export 空表成功",
                      code == kExitOk && err.str().empty() && reported &&
                          readAll(file) == "# huixin-phrases v1\n");
    }

    // 38. phrase import 文件不存在退出码 1
    {
        const std::string file = home + "/phrase-import-missing/none.txt";
        std::ostringstream out;
        std::ostringstream err;
        const int code = phraseImport(phrases, file, out, err);
        harness.check("phrase import 文件不存在报错",
                      code == kExitFail && out.str().empty() &&
                          !err.str().empty());
    }

    // 39. phrase import 只有头行的空文件成功
    {
        std::error_code removeEc;
        std::filesystem::remove(phrases, removeEc);
        const std::string file = home + "/phrase-empty-import/empty.txt";
        writeAll(file, "# huixin-phrases v1\n");
        std::ostringstream out;
        std::ostringstream err;
        const int code = phraseImport(phrases, file, out, err);
        harness.check("phrase import 空文件成功",
                      code == kExitOk && err.str().empty() &&
                          out.str() == "added=0 skipped=0 bad=0\n" &&
                          !std::filesystem::exists(phrases));
    }

    // 40. learn doctor 四档计数与 --fix 每档只删一条
    {
        const std::string root = home + "/learn-doctor";
        const std::string weights = root + "/learning/weights.tsv";
        writeAll(weights,
                 "pian\t片\t0.5000\t1\t1\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tselect\t1\n"
                 "pian\t便\t0.4800\t1\t1\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tselect\t1\n"
                 "chang\t长\t0.4000\t1\t1\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tselect\t1\n"
                 "chang\t厂\t0.2000\t1\t1\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tselect\t1\n"
                 "chang\t场\t0.1900\t1\t1\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tselect\t1\n"
                 "chang\t常\t0.1800\t1\t1\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tselect\t1\n"
                 "chang\t唱\t0.1700\t1\t1\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tselect\t1\n"
                 "chang\t尝\t0.1600\t1\t1\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tselect\t1\n"
                 "chang\t昌\t0.1500\t1\t1\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tselect\t1\n"
                 "chang\t畅\t0.1400\t1\t1\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tselect\t1\n"
                 "chang\t肠\t0.1300\t1\t1\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tselect\t1\n"
                 "jian\t件\t0.2000\t1\t1\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tselect\t1\n"
                 "jian\t件\t0.3000\t0\t0\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tsuppress\t0\n"
                 "broken\trow\n");
        std::ostringstream out;
        std::ostringstream err;
        const int before = learnDoctor(root, false, 10, out, err);
        const bool counted =
            before == kExitOk &&
            out.str() ==
                "conflict=1\n"
                "pian\t便\t0.4800\tselect\n"
                "truncated=1\n"
                "chang\t肠\t0.1300\tselect\n"
                "mixed=1\n"
                "jian\t件\t0.3000\tsuppress\n"
                "bad=1\n";
        out.str("");
        out.clear();
        const int fixedCode = learnDoctor(root, true, 10, out, err);
        const bool fixed = fixedCode == kExitOk &&
                           out.str().find("fixed=3\n") != std::string::npos;
        out.str("");
        out.clear();
        const int after = learnDoctor(root, false, 10, out, err);
        const bool healed =
            after == kExitOk &&
            out.str() == "conflict=0\ntruncated=0\nmixed=0\nbad=0\n";
        harness.check("learn doctor 四档与 --fix", counted && fixed && healed,
                      out.str());
    }

    // 41. learn explain 摊开两张表、给词下钻、查不到返回 4、全程不写盘
    {
        const std::string root = home + "/learn-explain";
        const std::string weights = root + "/learning/weights.tsv";
        const std::string stamp = "2026-01-01T00:00:00";
        const std::string fresh = isoNow();
        writeAll(weights,
                 "pian\t便\t0.5000\t1\t1\t" + stamp + "\t" + stamp +
                     "\tselect\t1\n"
                     "pian\t片\t0.1200\t1\t1\t" + stamp + "\t" + stamp +
                     "\tselect\t1\n"
                     "pian\t片\t0.3000\t0\t0\t" + fresh + "\t" + fresh +
                     "\tsuppress\t0\n"
                     "chang\t肠\t0.1300\t1\t1\t" + stamp + "\t" + stamp +
                     "\tselect\t1\n");
        std::ostringstream listBefore;
        std::ostringstream listErr;
        const bool listedBefore =
            learnList(root, -1, listBefore, listErr) == kExitOk;

        std::ostringstream out;
        std::ostringstream err;
        const int byPattern = learnExplain(root, "pian", "", out, err);
        const auto lines = splitLines(out.str());
        std::size_t pRows = 0;
        std::size_t sRows = 0;
        for (const auto &line : lines) {
            if (line.rfind("P\t", 0) == 0) {
                ++pRows;
            }
            if (line.rfind("S\t", 0) == 0) {
                ++sRows;
            }
        }
        const bool patternOk =
            byPattern == kExitOk && err.str().empty() && pRows == 2 &&
            sRows == 1 && lines.size() == 5 &&
            lines[0] == "pattern=pian" &&
            lines[1] == "positive=2\tsuppress=1\ttruncated=no" &&
            lines[2] == "P\t便\t0.5000\t1\t1\t" + stamp + "\t" + stamp +
                            "\tselect" &&
            lines[3] == "P\t片\t0.1200\t1\t1\t" + stamp + "\t" + stamp +
                            "\tselect" &&
            lines[4] == "S\t片\t0.3000\t" + fresh + "\t" + fresh;

        out.str("");
        out.clear();
        err.str("");
        err.clear();
        const int byTarget = learnExplain(root, "pian", "片", out, err);
        const std::string wantPrefix =
            "pattern=pian\ttarget=片\n"
            "positive=1\tw=0.1200\tnEff=1\tsessions=1\tfirst=" +
            stamp + "\tlast=" + stamp + "\tsource=select\n";
        const bool targetOk =
            byTarget == kExitOk && err.str().empty() &&
            out.str().rfind(wantPrefix, 0) == 0 &&
            out.str().find("suppress=0.3") != std::string::npos &&
            out.str().find("visible=yes") != std::string::npos;

        out.str("");
        out.clear();
        err.str("");
        err.clear();
        const int missing = learnExplain(root, "pian", "没有", out, err);
        const bool missingOk =
            missing == kExitNotFound &&
            out.str().find("positive=0") != std::string::npos &&
            out.str().find("suppress=0.0000") != std::string::npos &&
            out.str().find("visible=no") != std::string::npos;

        std::ostringstream listAfter;
        const bool listedAfter =
            learnList(root, -1, listAfter, listErr) == kExitOk;
        const bool readOnly = listBefore.str() == listAfter.str();
        harness.check("learn explain 两张表与只读",
                      listedBefore && patternOk && targetOk && missingOk &&
                          listedAfter && readOnly,
                      out.str());
    }

    // 42. learn stats 总览计数、top 排序与只读
    {
        const std::string root = home + "/learn-stats";
        const std::string weights = root + "/learning/weights.tsv";
        const std::string stamp = "2026-01-01T00:00:00";
        const std::string fresh = isoNow();
        writeAll(weights,
                 "pian\t便\t0.5000\t1\t1\t" + stamp + "\t" + stamp +
                     "\tselect\t1\n"
                 "pian\t片\t0.2000\t1\t1\t" + stamp + "\t" + stamp +
                     "\tselect\t1\n"
                 "pian\t篇\t0.1000\t1\t1\t" + stamp + "\t" + stamp +
                     "\tselect\t1\n"
                 "chang\t长\t0.4800\t1\t1\t" + stamp + "\t" + stamp +
                     "\tselect\t1\n"
                 "chang\t厂\t0.0700\t1\t1\t" + stamp + "\t" + stamp +
                     "\tselect\t1\n"
                 "guo\t过\t0.0100\t1\t1\t" + stamp + "\t" + stamp +
                     "\tselect\t1\n"
                 "guo\t国\t0.3000\t0\t0\t" + fresh + "\t" + fresh +
                     "\tsuppress\t0\n");
        std::ostringstream listBefore;
        std::ostringstream listErr;
        const bool listedBefore =
            learnList(root, -1, listBefore, listErr) == kExitOk;

        std::ostringstream out;
        std::ostringstream err;
        const int code = learnStats(root, out, err);
        const auto lines = splitLines(out.str());
        const std::string wantPath =
            "path=" + std::filesystem::absolute(weights).string();
        const bool counted =
            code == kExitOk && err.str().empty() && lines.size() == 6 &&
            lines[0] == wantPath &&
            lines[1] == "entries=6\tmax=2000\tsuppress=1\tbad=0" &&
            lines[2] == "patterns=3" &&
            lines[3] == "top\tpian\t3\t0.5000" &&
            lines[4] == "top\tchang\t2\t0.4800" &&
            lines[5] == "top\tguo\t1\t0.0100";

        std::ostringstream listAfter;
        const bool listedAfter =
            learnList(root, -1, listAfter, listErr) == kExitOk;
        const bool readOnly = listBefore.str() == listAfter.str();

        // 空数据根：patterns=0，一行 top 都没有。
        const std::string emptyRoot = home + "/learn-stats-empty";
        std::ostringstream emptyOut;
        std::ostringstream emptyErr;
        const int emptyCode = learnStats(emptyRoot, emptyOut, emptyErr);
        const bool emptyOk =
            emptyCode == kExitOk && emptyErr.str().empty() &&
            emptyOut.str().find("patterns=0\n") != std::string::npos &&
            emptyOut.str().find("top\t") == std::string::npos;
        harness.check("learn stats 总览与只读",
                      listedBefore && counted && listedAfter && readOnly &&
                          emptyOk,
                      out.str());
    }

    // 43. learn prune 干跑不写盘、--yes 只删地板以下的、幂等
    {
        const std::string root = home + "/learn-prune";
        const std::string weights = root + "/learning/weights.tsv";
        const std::string fresh = isoNow();
        const std::string old = isoDaysAgo(400);
        // 0.5000 近期（衰减后仍在地板以上）与 0.0005 四百天前（衰减后更低）。
        writeAll(weights,
                 "pian\t片\t0.5000\t1\t1\t" + fresh + "\t" + fresh +
                     "\tselect\t1\n"
                     "pian\t便\t0.0005\t1\t1\t" + old + "\t" + old +
                     "\tselect\t1\n");
        const std::string before = readAll(weights);
        std::ostringstream out;
        std::ostringstream err;
        const int dryCode = learnPrune(root, 0.01, false, out, err);
        const std::string dry = out.str();
        const bool dryOk =
            dryCode == kExitOk && err.str().empty() &&
            dry.rfind("floor=0.0100\tbelow=1\tentries=2\tkept=1\n", 0) == 0 &&
            dry.find("D\tpian\t便\t") != std::string::npos &&
            dry.find("removed=0\n") != std::string::npos &&
            readAll(weights) == before;

        out.str("");
        out.clear();
        const int yesCode = learnPrune(root, 0.01, true, out, err);
        const std::string yes = out.str();
        huixin::LearnConfig config;
        config.dir = root;
        config.enabled = true;
        huixin::GlobalLearner probe(config);
        const bool yesOk =
            yesCode == kExitOk &&
            yes.find("below=1\tentries=2\tkept=1\n") != std::string::npos &&
            yes.find("removed=1\n") != std::string::npos &&
            probe.size() == 1 && probe.find("pian", "片").has_value() &&
            !probe.find("pian", "便").has_value();

        out.str("");
        out.clear();
        const int againCode = learnPrune(root, 0.01, true, out, err);
        const bool againOk =
            againCode == kExitOk &&
            out.str().rfind("floor=0.0100\tbelow=0\tentries=1\tkept=1\n", 0) ==
                0 &&
            out.str().find("removed=0\n") != std::string::npos &&
            probe.size() == 1;
        harness.check("learn prune 干跑与 --yes", dryOk && yesOk && againOk,
                      dry + yes + out.str());
    }

    // 44. learn undo 跨进程回滚一条，栈空返回 4
    {
        const std::string root = home + "/learn-undo";
        {
            huixin::LearnConfig config;
            config.dir = root;
            config.enabled = true;
            huixin::GlobalLearner a(config);
            huixin::WeakSelection selection;
            selection.pattern = "cs";
            selection.target = "测试";
            selection.session = 1;
            a.noteSelection(selection);
            a.flush();
        }

        // B 模拟新进程：构造时读盘，栈随 undo.tsv 一起载回。
        huixin::LearnConfig config;
        config.dir = root;
        config.enabled = true;
        huixin::GlobalLearner b(config);

        std::ostringstream out;
        std::ostringstream err;
        const int code = learnUndo(root, out, err);
        const bool undone =
            code == kExitOk &&
            out.str() ==
                "found=1\tpattern=cs\ttarget=测试\tremoved=1\tw=0.0000\n";

        out.str("");
        out.clear();
        b.reload();
        const bool empty = b.listEntries().empty();
        const int againCode = learnUndo(root, out, err);
        const bool gone = againCode == kExitNotFound &&
                          out.str() == "found=0\n" && err.str().empty();
        harness.check("learn undo 跨进程回滚与栈空",
                      undone && empty && gone, out.str());
    }

    // 45. learn history 只读、按回滚顺序，命令前后两份文件不变
    {
        const std::string root = home + "/learn-history";
        const std::string weights = root + "/learning/weights.tsv";
        const std::string journal = root + "/learning/undo.tsv";
        const std::string stamp = isoNow();
        // 先铺两条已有学习：两次选择的快照才是 existed=1。
        writeAll(weights,
                 "cs\t测试\t0.0800\t1\t1\t" + stamp + "\t" + stamp +
                     "\tselect\t1\n"
                     "wm\t我们\t0.0800\t1\t1\t" + stamp + "\t" + stamp +
                     "\tselect\t1\n");
        {
            huixin::LearnConfig config;
            config.dir = root;
            config.enabled = true;
            huixin::GlobalLearner a(config);
            huixin::WeakSelection first;
            first.pattern = "cs";
            first.target = "测试";
            first.session = 1;
            a.noteSelection(first);
            huixin::WeakSelection second;
            second.pattern = "wm";
            second.target = "我们";
            second.session = 1;
            a.noteSelection(second);
            a.flush();
        }
        const std::string weightsBefore = readAll(weights);
        const std::string journalBefore = readAll(journal);

        // B 模拟新进程，栈随 undo.tsv 载回；只看不写。
        huixin::LearnConfig config;
        config.dir = root;
        config.enabled = true;
        huixin::GlobalLearner b(config);
        const auto top = b.undoHistory(1);
        const bool topOk = b.historySize() == 2 && top.size() == 1 &&
                           top[0].pattern == "wm" &&
                           top[0].target == "我们" && top[0].existed &&
                           top[0].w > 0.0 && !top[0].hadSuppress &&
                           top[0].suppressW == 0.0;
        const bool zeroOk = b.undoHistory(0).empty();
        const bool allOk = b.undoHistory(99).size() == 2;

        std::ostringstream out;
        std::ostringstream err;
        const int code = learnHistory(root, 1, out, err);
        const std::string text = out.str();
        const bool commandOk =
            code == kExitOk && err.str().empty() &&
            text.rfind("depth=2\n", 0) == 0 &&
            text.find("#1 pattern=wm target=我们 existed=1 w=0.0800 "
                      "suppress=0 s_w=0.0000\n") != std::string::npos;
        const bool untouched = readAll(weights) == weightsBefore &&
                               readAll(journal) == journalBefore;
        harness.check("learn history 只读清单与撤销栈顺序",
                      topOk && zeroOk && allOk && commandOk && untouched,
                      text);
    }

    // 46. learn --data-dir 与 XDG_DATA_HOME 同口径，错误路径与缺省不变
    {
        const std::string parent = home + "/learn-data-dir-xdg";
        const std::string root = parent + "/huixin";
        const std::string weights = root + "/learning/weights.tsv";
        const std::string stamp = isoNow();
        writeAll(weights,
                 "zg\t这个\t0.9000\t3\t3\t" + stamp + "\t" + stamp +
                     "\tselect\t0\n"
                 "shi\t是\t0.5000\t2\t1\t" + stamp + "\t" + stamp +
                     "\tselect\t0\n");

        auto invoke = [](const std::vector<std::string> &tokens,
                         std::string &out, std::string &err) {
            std::vector<std::string> argvStorage = {"huixin-settings",
                                                    "learn"};
            argvStorage.insert(argvStorage.end(), tokens.begin(), tokens.end());
            std::vector<char *> ptrs;
            ptrs.reserve(argvStorage.size());
            for (auto &token : argvStorage) {
                ptrs.push_back(token.data());
            }
            std::ostringstream outBuffer;
            std::ostringstream errBuffer;
            std::streambuf *oldOut = std::cout.rdbuf(outBuffer.rdbuf());
            std::streambuf *oldErr = std::cerr.rdbuf(errBuffer.rdbuf());
            const int code =
                runLearn(static_cast<int>(ptrs.size()), ptrs.data());
            std::cout.rdbuf(oldOut);
            std::cerr.rdbuf(oldErr);
            out = outBuffer.str();
            err = errBuffer.str();
            return code;
        };

        const char *previousXdg = std::getenv("XDG_DATA_HOME");
        const bool hadXdg = previousXdg != nullptr;
        const std::string savedXdg = hadXdg ? previousXdg : std::string();
        ::setenv("XDG_DATA_HOME", parent.c_str(), 1);

        std::string envStats;
        std::string envStatsErr;
        const int envStatsCode = invoke({"stats"}, envStats, envStatsErr);
        std::string stats;
        std::string statsErr;
        const int statsCode =
            invoke({"stats", "--data-dir", root}, stats, statsErr);
        std::string statsEq;
        std::string statsEqErr;
        const int statsEqCode =
            invoke({"stats", "--data-dir=" + root}, statsEq, statsEqErr);
        std::string statsBeforeCmd;
        std::string statsBeforeErr;
        const int statsBeforeCode = invoke({"--data-dir", root, "stats"},
                                          statsBeforeCmd, statsBeforeErr);

        std::string envList;
        std::string envListErr;
        const int envListCode =
            invoke({"list", "--limit", "3"}, envList, envListErr);
        std::string list;
        std::string listErr;
        const int listCode =
            invoke({"list", "--limit", "3", "--data-dir", root}, list, listErr);
        std::string listBefore;
        std::string listBeforeErr;
        const int listBeforeCode = invoke(
            {"--data-dir", root, "list", "--limit", "3"}, listBefore,
            listBeforeErr);
        std::string listEq;
        std::string listEqErr;
        const int listEqCode = invoke(
            {"list", "--data-dir=" + root, "--limit", "3"}, listEq, listEqErr);

        const bool envOk =
            envStatsCode == kExitOk && envStatsErr.empty() &&
            envStats.find("entries=2\tmax=2000\tsuppress=0\tbad=0\n") !=
                std::string::npos &&
            envStats.find("top\tzg\t1\t0.9000\n") != std::string::npos &&
            envStats.find("top\tshi\t1\t0.5000\n") != std::string::npos;
        const bool statsSame =
            statsCode == kExitOk && statsErr.empty() && stats == envStats &&
            statsEqCode == kExitOk && statsEqErr.empty() &&
            statsEq == envStats && statsBeforeCode == kExitOk &&
            statsBeforeErr.empty() && statsBeforeCmd == envStats;
        const bool listSame =
            envListCode == kExitOk && envListErr.empty() &&
            envList.find("total=2\n") != std::string::npos &&
            listCode == kExitOk && listErr.empty() && list == envList &&
            listBeforeCode == kExitOk && listBeforeErr.empty() &&
            listBefore == envList && listEqCode == kExitOk &&
            listEqErr.empty() && listEq == envList;

        std::string emptyOut;
        std::string emptyErr;
        const int emptyCode =
            invoke({"stats", "--data-dir="}, emptyOut, emptyErr);
        const bool emptyOk =
            emptyCode == kExitUsage && emptyOut.empty() &&
            emptyErr.rfind("用法: huixin-settings <命令>\n", 0) == 0;

        std::string missingOut;
        std::string missingErr;
        const int missingCode =
            invoke({"stats", "--data-dir"}, missingOut, missingErr);
        const bool missingOk =
            missingCode == kExitUsage && missingOut.empty() &&
            missingErr.rfind("用法: huixin-settings <命令>\n", 0) == 0;

        const std::string absent = home + "/learn-data-dir-absent";
        std::string absentOut;
        std::string absentErr;
        const int absentCode =
            invoke({"stats", "--data-dir", absent}, absentOut, absentErr);
        const bool absentOk =
            absentCode == kExitFail && absentOut.empty() &&
            absentErr == "数据目录不存在: " + absent + "\n";

        if (hadXdg) {
            ::setenv("XDG_DATA_HOME", savedXdg.c_str(), 1);
        } else {
            ::unsetenv("XDG_DATA_HOME");
        }
        harness.check("learn --data-dir 与 XDG_DATA_HOME 同口径",
                      envOk && statsSame && listSame, stats + list);
        harness.check("learn --data-dir 错误路径与缺省不变",
                      emptyOk && missingOk && absentOk &&
                          statsCode == kExitOk && listCode == kExitOk,
                      emptyErr + missingErr + absentErr);
    }

    // 47. phrase list --json 单行、转义与只读
    {
        std::error_code removeEc;
        std::filesystem::remove(phrases, removeEc);
        writeAll(phrases,
                 "waijian\t外检\nyouxiang\ta\"b\\c\nbadline\n");
        const std::string before = readAll(phrases);
        std::ostringstream textOut;
        std::ostringstream err;
        const int textCode = phraseList(phrases, textOut, err);
        std::ostringstream jsonOut;
        const int jsonCode = phraseList(phrases, jsonOut, err, true);
        const std::string expected =
            "{\"entries\":2,\"rows\":[{\"key\":\"waijian\",\"text\":\"外检\"},"
            "{\"key\":\"youxiang\",\"text\":\"a\\\"b\\\\c\"}]}\n";
        const bool ok =
            textCode == kExitOk && jsonCode == kExitOk && err.str().empty() &&
            textOut.str() == "waijian\t外检\nyouxiang\ta\"b\\c\n" &&
            jsonOut.str() == expected &&
            jsonOut.str().find("badline") == std::string::npos &&
            readAll(phrases) == before;
        harness.check("短语 list --json", ok, jsonOut.str());
    }

    // 48. learn doctor --json 单行、计数/明细与文本一致、只读
    {
        const std::string root = home + "/learn-doctor-json";
        const std::string weights = root + "/learning/weights.tsv";
        writeAll(weights,
                 "pian\t片\t0.5000\t1\t1\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tselect\t1\n"
                 "pian\t便\t0.4800\t1\t1\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tselect\t1\n"
                 "chang\t长\t0.4000\t1\t1\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tselect\t1\n"
                 "chang\t厂\t0.2000\t1\t1\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tselect\t1\n"
                 "chang\t场\t0.1900\t1\t1\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tselect\t1\n"
                 "chang\t常\t0.1800\t1\t1\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tselect\t1\n"
                 "chang\t唱\t0.1700\t1\t1\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tselect\t1\n"
                 "chang\t尝\t0.1600\t1\t1\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tselect\t1\n"
                 "chang\t昌\t0.1500\t1\t1\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tselect\t1\n"
                 "chang\t畅\t0.1400\t1\t1\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tselect\t1\n"
                 "chang\t肠\t0.1300\t1\t1\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tselect\t1\n"
                 "jian\t件\t0.2000\t1\t1\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tselect\t1\n"
                 "jian\t件\t0.3000\t0\t0\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tsuppress\t0\n"
                 "broken\trow\n");
        const std::string before = readAll(weights);
        std::ostringstream textOut;
        std::ostringstream jsonOut;
        std::ostringstream err;
        const int textCode = learnDoctor(root, false, 10, textOut, err);
        const int jsonCode = learnDoctor(root, false, 10, jsonOut, err, true);
        const std::string expectedText =
            "conflict=1\n"
            "pian\t便\t0.4800\tselect\n"
            "truncated=1\n"
            "chang\t肠\t0.1300\tselect\n"
            "mixed=1\n"
            "jian\t件\t0.3000\tsuppress\n"
            "bad=1\n";
        const std::string expectedJson =
            "{\"conflict\":1,\"truncated\":1,\"mixed\":1,\"bad\":1,\"rows\":["
            "{\"bucket\":\"conflict\",\"pattern\":\"pian\",\"target\":\"便\","
            "\"w\":0.4800,\"source\":\"select\"},"
            "{\"bucket\":\"truncated\",\"pattern\":\"chang\",\"target\":\"肠\","
            "\"w\":0.1300,\"source\":\"select\"},"
            "{\"bucket\":\"mixed\",\"pattern\":\"jian\",\"target\":\"件\","
            "\"w\":0.3000,\"source\":\"suppress\"}],\"fixed\":0}\n";
        const bool readonlyOk =
            textCode == kExitOk && jsonCode == kExitOk && err.str().empty() &&
            textOut.str() == expectedText && jsonOut.str() == expectedJson &&
            readAll(weights) == before;
        jsonOut.str("");
        jsonOut.clear();
        const int fixCode = learnDoctor(root, true, 10, jsonOut, err, true);
        const std::string expectedFixed =
            "{\"conflict\":1,\"truncated\":1,\"mixed\":1,\"bad\":1,\"rows\":["
            "{\"bucket\":\"conflict\",\"pattern\":\"pian\",\"target\":\"便\","
            "\"w\":0.4800,\"source\":\"select\"},"
            "{\"bucket\":\"truncated\",\"pattern\":\"chang\",\"target\":\"肠\","
            "\"w\":0.1300,\"source\":\"select\"},"
            "{\"bucket\":\"mixed\",\"pattern\":\"jian\",\"target\":\"件\","
            "\"w\":0.3000,\"source\":\"suppress\"}],\"fixed\":3}\n";
        std::ostringstream afterErr;
        std::ostringstream afterOut;
        const int afterCode = learnDoctor(root, false, 10, afterOut, afterErr);
        const bool fixOk =
            fixCode == kExitOk && jsonOut.str() == expectedFixed &&
            afterCode == kExitOk &&
            afterOut.str() ==
                "conflict=0\ntruncated=0\nmixed=0\nbad=0\n";
        harness.check("learn doctor --json", readonlyOk && fixOk,
                      jsonOut.str());
    }

    // 49. learn prune --json 单行、与文本一致、干跑只读、--yes 真删
    {
        const std::string root = home + "/learn-prune-json";
        const std::string weights = root + "/learning/weights.tsv";
        const std::string fresh = isoNow();
        const std::string old = isoDaysAgo(400);
        // 与第 43 项同款两行夹具：一条近期、一条四百天前。
        writeAll(weights,
                 "pian\t片\t0.5000\t1\t1\t" + fresh + "\t" + fresh +
                     "\tselect\t1\n"
                     "pian\t便\t0.0005\t1\t1\t" + old + "\t" + old +
                     "\tselect\t1\n");
        const std::string before = readAll(weights);
        std::ostringstream jsonOut;
        std::ostringstream jsonErr;
        const int jsonCode =
            learnPrune(root, 0.01, false, jsonOut, jsonErr, true);
        const std::string json = jsonOut.str();
        const std::string jsonPrefix =
            "{\"floor\":0.0100,\"below\":1,\"entries\":2,\"kept\":1,"
            "\"rows\":[{\"pattern\":\"pian\",\"target\":\"便\",\"w\":";
        const auto endsWith = [](const std::string &text,
                                 const std::string &suffix) {
            return text.size() >= suffix.size() &&
                   text.compare(text.size() - suffix.size(), suffix.size(),
                                suffix) == 0;
        };
        const bool jsonDryOk =
            jsonCode == kExitOk && jsonErr.str().empty() &&
            json.rfind(jsonPrefix, 0) == 0 &&
            json.find(",\"last\":\"") != std::string::npos &&
            !json.empty() && json.find('\n') == json.size() - 1 &&
            endsWith(json, "],\"removed\":0}\n") &&
            readAll(weights) == before;

        std::ostringstream textOut;
        std::ostringstream textErr;
        const int textCode = learnPrune(root, 0.01, false, textOut, textErr);
        const std::string text = textOut.str();
        const bool textOk =
            textCode == kExitOk && textErr.str().empty() &&
            text.rfind("floor=0.0100\tbelow=1\tentries=2\tkept=1\n", 0) == 0 &&
            text.find("D\tpian\t便\t") != std::string::npos &&
            text.find("removed=0\n") != std::string::npos &&
            readAll(weights) == before;

        jsonOut.str("");
        jsonOut.clear();
        const int yesCode =
            learnPrune(root, 0.01, true, jsonOut, jsonErr, true);
        const std::string yes = jsonOut.str();
        huixin::LearnConfig config;
        config.dir = root;
        config.enabled = true;
        huixin::GlobalLearner probe(config);
        const bool yesOk =
            yesCode == kExitOk && endsWith(yes, "\"removed\":1}\n") &&
            probe.size() == 1 && probe.find("pian", "片").has_value() &&
            !probe.find("pian", "便").has_value();

        jsonOut.str("");
        jsonOut.clear();
        const int againCode =
            learnPrune(root, 0.01, true, jsonOut, jsonErr, true);
        const std::string again = jsonOut.str();
        const bool againOk =
            againCode == kExitOk &&
            again.find("\"below\":0") != std::string::npos &&
            endsWith(again, "\"removed\":0}\n") && probe.size() == 1;
        harness.check("learn prune --json", jsonDryOk && textOk && yesOk &&
                                                 againOk,
                      json + text + again);
    }

    // 50. phrase export/import --json 单行、字段与文本一致、错误路径不变
    {
        std::error_code removeEc;
        std::filesystem::remove(phrases, removeEc);
        std::ostringstream seedErr;
        const bool seeded =
            phraseAdd(phrases, "waijian", "外检", std::cout, seedErr) == kExitOk &&
            phraseAdd(phrases, "youxiang", "a@example.com", std::cout, seedErr) ==
                kExitOk;
        const std::string dir = home + "/phrase-json";
        std::filesystem::create_directories(dir);
        const std::string exportFile = dir + "/out.txt";
        const std::string absolute =
            std::filesystem::absolute(exportFile).string();

        std::ostringstream jsonOut;
        std::ostringstream jsonErr;
        const int exportJsonCode =
            phraseExport(phrases, exportFile, jsonOut, jsonErr, true);
        const std::string exportJson = jsonOut.str();
        const bool exportJsonOk =
            exportJsonCode == kExitOk && jsonErr.str().empty() &&
            exportJson ==
                "{\"entries\":2,\"file\":\"" + absolute + "\"}\n";

        std::ostringstream textOut;
        std::ostringstream textErr;
        const int exportTextCode =
            phraseExport(phrases, exportFile, textOut, textErr);
        const std::string exportText = textOut.str();
        const bool exportTextOk =
            exportTextCode == kExitOk && textErr.str().empty() &&
            exportText == "entries=2 file=" + absolute + "\n";

        const std::string importFile = dir + "/in.txt";
        writeAll(importFile, "# huixin-phrases v1\n"
                             "haoma\t110\n"
                             "waijian\t外检\n"
                             "badline\n");
        std::ostringstream importJsonOut;
        std::ostringstream importJsonErr;
        const int importJsonCode = phraseImport(
            phrases, importFile, importJsonOut, importJsonErr, true);
        const std::string importJson = importJsonOut.str();
        std::ostringstream listOut;
        const bool importJsonOk =
            importJsonCode == kExitOk && importJsonErr.str().empty() &&
            importJson == "{\"added\":1,\"skipped\":1,\"bad\":1}\n" &&
            phraseList(phrases, listOut, seedErr) == kExitOk &&
            listOut.str() ==
                "waijian\t外检\nyouxiang\ta@example.com\nhaoma\t110\n";

        const std::string importTextFile = dir + "/in-text.txt";
        writeAll(importTextFile, "# huixin-phrases v1\n"
                                 "haoma\t110\n"
                                 "xinpian\t新片\n");
        std::ostringstream importTextOut;
        std::ostringstream importTextErr;
        const int importTextCode = phraseImport(
            phrases, importTextFile, importTextOut, importTextErr);
        const std::string importText = importTextOut.str();
        const bool importTextOk =
            importTextCode == kExitOk && importTextErr.str().empty() &&
            importText == "added=1 skipped=1 bad=0\n";

        const std::string badFile = dir + "/bad.txt";
        writeAll(badFile, "nope\nhaoma\t110\n");
        const std::string before = readAll(phrases);
        std::ostringstream badOut;
        std::ostringstream badErr;
        const int badCode =
            phraseImport(phrases, badFile, badOut, badErr, true);
        const bool badOk = badCode == kExitUsage && badOut.str().empty() &&
                           !badErr.str().empty() &&
                           readAll(phrases) == before;

        harness.check("phrase export/import --json",
                      seeded && exportJsonOk && exportTextOk && importJsonOk &&
                          importTextOk && badOk,
                      exportJson + exportText + importJson + importText);
    }

    // 51. learn export/import/reset --json 单行、字段与文本一致、错误路径不变
    {
        const std::string root = home + "/learn-json";
        const std::string weights =
            "jian\t见\t0.0800\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-01T00:00:00\tselect\t1\n"
            "ni\t你\t0.3000\t2\t2\t2026-01-01T00:00:00\t"
            "2026-01-01T00:00:00\tretract\t0\n";
        writeAll(root + "/learning/weights.tsv", weights);
        const std::string exportFile = root + "/out.tsv";
        const std::string absolute =
            std::filesystem::absolute(exportFile).string();
        std::ostringstream jsonOut;
        std::ostringstream jsonErr;
        const int exportJsonCode =
            learnExport(root, exportFile, jsonOut, jsonErr, true);
        const std::string exportJson = jsonOut.str();
        std::ostringstream textOut;
        std::ostringstream textErr;
        const int exportTextCode =
            learnExport(root, exportFile, textOut, textErr);
        const std::string exportText = textOut.str();
        const bool exportOk =
            exportJsonCode == kExitOk && jsonErr.str().empty() &&
            exportJson ==
                "{\"entries\":2,\"file\":\"" + absolute + "\"}\n" &&
            exportTextCode == kExitOk && textErr.str().empty() &&
            exportText == "entries=2 file=" + absolute + "\n";

        const std::string importBody =
            std::string(kWeightsHeader) + "\n"
            "jian\t见\t0.0800\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-01T00:00:00\tselect\t1\n"
            "hao\t好\t0.4000\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-01T00:00:00\tselect\t1\n"
            "badline\n";
        const std::string importFile = root + "/in.tsv";
        writeAll(importFile, importBody);
        std::ostringstream importJsonOut;
        std::ostringstream importJsonErr;
        const int importJsonCode =
            learnImport(root, importFile, importJsonOut, importJsonErr, true);
        const std::string importJson = importJsonOut.str();

        const std::string textRoot = home + "/learn-json-text";
        writeAll(textRoot + "/learning/weights.tsv", weights);
        std::ostringstream importTextOut;
        std::ostringstream importTextErr;
        const int importTextCode =
            learnImport(textRoot, importFile, importTextOut, importTextErr);
        const std::string importTextLine = importTextOut.str();
        const bool importOk =
            importJsonCode == kExitOk && importJsonErr.str().empty() &&
            importJson == "{\"added\":1,\"merged\":1,\"bad\":1}\n" &&
            importTextCode == kExitOk && importTextErr.str().empty() &&
            importTextLine == "added=1 merged=1 bad=1\n";

        std::ostringstream denyOut;
        std::ostringstream denyErr;
        const int denyCode = learnReset(root, false, denyOut, denyErr, true);
        const bool denyOk =
            denyCode == kExitUsage && denyOut.str().empty() &&
            denyErr.str() == "要删 3 条学习数据，加 --yes 才执行\n";

        std::ostringstream resetJsonOut;
        std::ostringstream resetJsonErr;
        const int resetJsonCode =
            learnReset(root, true, resetJsonOut, resetJsonErr, true);
        huixin::LearnConfig config;
        config.dir = root;
        config.enabled = true;
        huixin::GlobalLearner probe(config);
        std::ostringstream resetTextOut;
        std::ostringstream resetTextErr;
        const int resetTextCode =
            learnReset(textRoot, true, resetTextOut, resetTextErr);
        const bool resetOk =
            resetJsonCode == kExitOk && resetJsonErr.str().empty() &&
            resetJsonOut.str() == "{\"removed\":3}\n" &&
            resetTextCode == kExitOk && resetTextErr.str().empty() &&
            resetTextOut.str() == "removed=3\n" && probe.size() == 0;

        const std::string badFile = root + "/bad.tsv";
        writeAll(badFile, "nope\n");
        writeAll(root + "/learning/weights.tsv", weights);
        const std::string before = readAll(root + "/learning/weights.tsv");
        std::ostringstream badOut;
        std::ostringstream badErr;
        const int badCode =
            learnImport(root, badFile, badOut, badErr, true);
        const bool badOk = badCode == kExitUsage && badOut.str().empty() &&
                           !badErr.str().empty() &&
                           readAll(root + "/learning/weights.tsv") == before;

        harness.check("learn export/import/reset --json",
                      exportOk && importOk && denyOk && resetOk && badOk,
                      exportJson + exportText + importJson + importTextLine +
                          resetJsonOut.str());
    }

    // 52. learn drop/undo --json 单行、字段与文本一致、错误路径不变
    {
        const std::string weights =
            "jian\t见\t0.0800\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-01T00:00:00\tselect\t1\n"
            "ni\t你\t0.3000\t2\t2\t2026-01-01T00:00:00\t"
            "2026-01-01T00:00:00\tretract\t0\n";
        const std::string root = home + "/learn-drop-undo-json";
        writeAll(root + "/learning/weights.tsv", weights);
        std::ostringstream dropJsonOut;
        std::ostringstream dropJsonErr;
        const int dropJsonCode = learnDrop(
            root, "jian", "见", dropJsonOut, dropJsonErr, true);
        const std::string dropJson = dropJsonOut.str();
        std::ostringstream dropMissOut;
        std::ostringstream dropMissErr;
        const int dropMissCode = learnDrop(
            root, "jian", "见", dropMissOut, dropMissErr, true);
        const bool dropJsonOk =
            dropJsonCode == kExitOk && dropJsonErr.str().empty() &&
            dropJson == "{\"pattern\":\"jian\",\"target\":\"见\",\"removed\":1}\n" &&
            dropMissCode == kExitNotFound && dropMissErr.str().empty() &&
            dropMissOut.str() ==
                "{\"pattern\":\"jian\",\"target\":\"见\",\"removed\":0}\n";

        const std::string textRoot = home + "/learn-drop-undo-json-text";
        writeAll(textRoot + "/learning/weights.tsv", weights);
        std::ostringstream dropTextOut;
        std::ostringstream dropTextErr;
        const int dropTextCode = learnDrop(
            textRoot, "jian", "见", dropTextOut, dropTextErr);
        std::ostringstream dropTextMissOut;
        std::ostringstream dropTextMissErr;
        const int dropTextMissCode = learnDrop(
            textRoot, "jian", "见", dropTextMissOut, dropTextMissErr);
        const bool dropTextOk =
            dropTextCode == kExitOk && dropTextErr.str().empty() &&
            dropTextOut.str() == "removed=1\n" &&
            dropTextMissCode == kExitNotFound && dropTextMissErr.str().empty() &&
            dropTextMissOut.str() == "removed=0\n";

        const std::string undoRoot = home + "/learn-drop-undo-json-stack";
        writeAll(undoRoot + "/learning/weights.tsv", weights);
        std::ostringstream undoEmptyOut;
        std::ostringstream undoEmptyErr;
        const int undoEmptyCode =
            learnUndo(undoRoot, undoEmptyOut, undoEmptyErr, true);
        const bool undoEmptyOk =
            undoEmptyCode == kExitNotFound && undoEmptyErr.str().empty() &&
            undoEmptyOut.str() == "{\"found\":0}\n";

        std::ostringstream dropStackOut;
        std::ostringstream dropStackErr;
        const int dropStackCode = learnDrop(
            undoRoot, "jian", "见", dropStackOut, dropStackErr);
        std::ostringstream undoJsonOut;
        std::ostringstream undoJsonErr;
        const int undoJsonCode =
            learnUndo(undoRoot, undoJsonOut, undoJsonErr, true);
        const std::string undoJson = undoJsonOut.str();
        const bool undoJsonOk =
            dropStackCode == kExitOk && dropStackErr.str().empty() &&
            undoJsonCode == kExitOk && undoJsonErr.str().empty() &&
            undoJson ==
                "{\"found\":1,\"pattern\":\"jian\",\"target\":\"见\","
                "\"removed\":0,\"w\":0.0800}\n";

        std::ostringstream undoTextOut;
        std::ostringstream undoTextErr;
        const int undoTextCode = learnDrop(
            textRoot, "ni", "你", undoTextOut, undoTextErr);
        std::ostringstream undoTextRealOut;
        std::ostringstream undoTextRealErr;
        const int undoTextRealCode =
            learnUndo(textRoot, undoTextRealOut, undoTextRealErr);
        const std::string undoText = undoTextRealOut.str();
        const bool undoTextOk =
            undoTextCode == kExitOk && undoTextErr.str().empty() &&
            undoTextRealCode == kExitOk && undoTextRealErr.str().empty() &&
            undoText ==
                "found=1\tpattern=ni\ttarget=你\tremoved=0\tw=0.3000\n";

        // 根是普通文件时 learning/ 建不出来，enabled() 为假。
        const std::string badRoot = home + "/learn-drop-undo-notdir";
        writeAll(badRoot, "x\n");
        std::ostringstream badDropOut;
        std::ostringstream badDropErr;
        const int badDropCode =
            learnDrop(badRoot, "jian", "见", badDropOut, badDropErr, true);
        std::ostringstream badUndoOut;
        std::ostringstream badUndoErr;
        const int badUndoCode =
            learnUndo(badRoot, badUndoOut, badUndoErr, true);
        const std::string badErrLine =
            "学习数据打不开: " + badRoot + "\n";
        const bool badOk =
            badDropCode == kExitFail && badDropOut.str().empty() &&
            badDropErr.str() == badErrLine && badUndoCode == kExitFail &&
            badUndoOut.str().empty() && badUndoErr.str() == badErrLine;

        harness.check("learn drop/undo --json",
                      dropJsonOk && dropTextOk && undoEmptyOk && undoJsonOk &&
                          undoTextOk && badOk,
                      dropJson + dropMissOut.str() + dropTextOut.str() +
                          undoEmptyOut.str() + undoJson + undoText);
    }

    // 53. phrase add/del --json 单行、字段与磁盘副作用一致、错误路径不变
    {
        const std::string dir = home + "/phrase-add-del-json";
        std::filesystem::create_directories(dir);
        const std::string path = dir + "/phrases";

        // add --json：单行 JSON、退 0、多一行；文本模式 stdout 为空。
        std::ostringstream addJsonOut;
        std::ostringstream addJsonErr;
        const int addJsonCode =
            phraseAdd(path, "waijian", "外检", addJsonOut, addJsonErr, true);
        const std::string addJson = addJsonOut.str();
        const std::string addJsonWant =
            "{\"key\":\"waijian\",\"text\":\"外检\",\"added\":1}\n";
        const std::string afterJsonAdd = readAll(path);
        const bool addJsonOk = addJsonCode == kExitOk &&
                               addJsonErr.str().empty() &&
                               addJson == addJsonWant &&
                               afterJsonAdd == "waijian\t外检\n";

        std::ostringstream addTextOut;
        std::ostringstream addTextErr;
        const int addTextCode =
            phraseAdd(path, "ceshi", "测试", addTextOut, addTextErr);
        const bool addTextOk = addTextCode == kExitOk &&
                               addTextErr.str().empty() &&
                               addTextOut.str().empty() &&
                               readAll(path) == "waijian\t外检\nceshi\t测试\n";

        // 引号与反斜杠转义。
        std::ostringstream escOut;
        std::ostringstream escErr;
        const std::string escPath = dir + "/escape";
        const int escCode =
            phraseAdd(escPath, "esc", "a\"b\\c", escOut, escErr, true);
        const std::string esc = escOut.str();
        const bool escOk =
            escCode == kExitOk && escErr.str().empty() &&
            esc == "{\"key\":\"esc\",\"text\":\"a\\\"b\\\\c\",\"added\":1}\n";

        // 非法 key 与空内容：stdout 为空、stderr 非空、退 1。
        std::ostringstream badKeyOut;
        std::ostringstream badKeyErr;
        const int badKeyCode =
            phraseAdd(path, "#bad", "内容", badKeyOut, badKeyErr, true);
        std::ostringstream badTextOut;
        std::ostringstream badTextErr;
        const int badTextCode =
            phraseAdd(path, "good", "", badTextOut, badTextErr, true);
        const bool badAddOk =
            badKeyCode == kExitFail && badKeyOut.str().empty() &&
            !badKeyErr.str().empty() && badTextCode == kExitFail &&
            badTextOut.str().empty() && !badTextErr.str().empty();

        // del --json：命中删一行、退 0、其余行保留；再删落空退 1。
        std::ostringstream delJsonOut;
        std::ostringstream delJsonErr;
        const int delJsonCode =
            phraseDel(path, "waijian", "外检", delJsonOut, delJsonErr, true);
        const std::string delJson = delJsonOut.str();
        const bool delJsonOk =
            delJsonCode == kExitOk && delJsonErr.str().empty() &&
            delJson == "{\"key\":\"waijian\",\"text\":\"外检\",\"removed\":1}\n" &&
            readAll(path) == "ceshi\t测试\n";

        std::ostringstream delMissOut;
        std::ostringstream delMissErr;
        const int delMissCode =
            phraseDel(path, "waijian", "外检", delMissOut, delMissErr, true);
        const bool delMissOk =
            delMissCode == kExitFail && delMissOut.str().empty() &&
            delMissErr.str() == "没有匹配的短语: waijian\t外检\n";

        // 重复行全删：removed 为 2，其余行保留。
        const std::string dupPath = dir + "/dup";
        writeAll(dupPath, "dup\t重复\nother\t留\n\ndup\t重复\n");
        std::ostringstream dupOut;
        std::ostringstream dupErr;
        const int dupCode =
            phraseDel(dupPath, "dup", "重复", dupOut, dupErr, true);
        const std::string dup = dupOut.str();
        const bool dupOk = dupCode == kExitOk && dupErr.str().empty() &&
                           dup == "{\"key\":\"dup\",\"text\":\"重复\",\"removed\":2}\n" &&
                           readAll(dupPath) == "other\t留\n\n";

        // 表不存在：stderr 原句、stdout 为空、退 1。
        const std::string missingPath = dir + "/missing";
        std::ostringstream missingOut;
        std::ostringstream missingErr;
        const int missingCode =
            phraseDel(missingPath, "kx", "内容", missingOut, missingErr, true);
        const bool missingOk =
            missingCode == kExitFail && missingOut.str().empty() &&
            missingErr.str() == "短语表不存在: " + missingPath + "\n";

        // 文本模式 del 成功：stdout 为空、退 0。
        std::ostringstream delTextOut;
        std::ostringstream delTextErr;
        const int delTextCode =
            phraseDel(path, "ceshi", "测试", delTextOut, delTextErr);
        const bool delTextOk =
            delTextCode == kExitOk && delTextErr.str().empty() &&
            delTextOut.str().empty() && readAll(path).empty();

        harness.check("phrase add/del --json",
                      addJsonOk && addTextOk && escOk && badAddOk &&
                          delJsonOk && delMissOk && dupOk && missingOk &&
                          delTextOk,
                      addJson + addTextOut.str() + esc + delJson + dup);
    }

    // 54. list/get/set --json 单行、字段与磁盘副作用一致、错误路径不变
    {
        const std::string dir = home + "/list-get-set-json";
        std::filesystem::create_directories(dir);
        const std::string conf = dir + "/huixin.conf";
        const auto keys = huixin_cli::configKeys();

        // list --json：单行、entries、rows 与文本模式同一来源。
        std::ostringstream listJsonOut;
        const int listJsonCode = listConfig(conf, listJsonOut, true);
        const std::string listJson = listJsonOut.str();
        const bool singleLine =
            !listJson.empty() && listJson.back() == '\n' &&
            listJson.find('\n') == listJson.size() - 1;
        const std::string entriesWant =
            "{\"entries\":" + std::to_string(keys.size()) + ",\"rows\":[";
        std::size_t keyMarks = 0;
        for (std::size_t at = listJson.find("\"key\":");
             at != std::string::npos;
             at = listJson.find("\"key\":", at + 6)) {
            ++keyMarks;
        }
        const bool hasPageSize =
            listJson.find(R"("key":"PageSize","value":"5","default":"5","tip":"每页候选数)") !=
            std::string::npos;
        const bool listJsonOk =
            listJsonCode == kExitOk && singleLine &&
            listJson.rfind(entriesWant, 0) == 0 &&
            keyMarks == keys.size() &&
            listJson.size() >= 3 &&
            listJson.compare(listJson.size() - 3, 3, "]}\n") == 0 &&
            hasPageSize;

        std::ostringstream listTextOut;
        const int listTextCode = listConfig(conf, listTextOut);
        const bool listTextOk =
            listTextCode == kExitOk &&
            listTextOut.str().rfind("名称\t当前值\t默认值\t说明\n", 0) == 0;

        // get --json：规范键名、两种写法一致、未知键原句退 1。
        std::ostringstream getJsonOut;
        std::ostringstream getJsonErr;
        const int getJsonCode =
            getConfig(conf, "PageSize", getJsonOut, getJsonErr, true);
        const bool getJsonOk =
            getJsonCode == kExitOk && getJsonErr.str().empty() &&
            getJsonOut.str() == "{\"key\":\"PageSize\",\"value\":\"5\"}\n";

        std::ostringstream getAliasOut;
        std::ostringstream getAliasErr;
        const int getAliasCode =
            getConfig(conf, "page-size", getAliasOut, getAliasErr, true);
        const bool getAliasOk =
            getAliasCode == kExitOk && getAliasErr.str().empty() &&
            getAliasOut.str() == "{\"key\":\"PageSize\",\"value\":\"5\"}\n";

        std::ostringstream getBadOut;
        std::ostringstream getBadErr;
        const int getBadCode =
            getConfig(conf, "NoSuchKey", getBadOut, getBadErr, true);
        const bool getBadOk =
            getBadCode == kExitFail && getBadOut.str().empty() &&
            getBadErr.str() == "未知配置项: NoSuchKey\n";

        // set --json：回读规范值、写盘生效、坏值退 1 且 stdout 为空、文本模式无输出。
        std::ostringstream setOut;
        std::ostringstream setErr;
        const int setCode =
            setConfig(conf, "PageSize", "7", setOut, setErr, true);
        const bool setJsonOk =
            setCode == kExitOk && setErr.str().empty() &&
            setOut.str() == "{\"key\":\"PageSize\",\"value\":\"7\"}\n";

        std::ostringstream setBackOut;
        std::ostringstream setBackErr;
        const int setBackCode =
            getConfig(conf, "PageSize", setBackOut, setBackErr, true);
        const bool setBackOk =
            setBackCode == kExitOk && setBackErr.str().empty() &&
            setBackOut.str() == "{\"key\":\"PageSize\",\"value\":\"7\"}\n";

        std::ostringstream boolOut;
        std::ostringstream boolErr;
        const int boolCode =
            setConfig(conf, "DualTrack", "TRUE", boolOut, boolErr, true);
        const bool boolOk =
            boolCode == kExitOk && boolErr.str().empty() &&
            boolOut.str() == "{\"key\":\"DualTrack\",\"value\":\"true\"}\n";

        std::ostringstream setBadOut;
        std::ostringstream setBadErr;
        const int setBadCode =
            setConfig(conf, "PageSize", "99", setBadOut, setBadErr, true);
        const bool setBadOk =
            setBadCode == kExitFail && setBadOut.str().empty() &&
            !setBadErr.str().empty();

        std::ostringstream setTextOut;
        std::ostringstream setTextErr;
        const int setTextCode =
            setConfig(conf, "PageSize", "6", setTextOut, setTextErr);
        const bool setTextOk =
            setTextCode == kExitOk && setTextErr.str().empty() &&
            setTextOut.str().empty();

        // 引号、反斜杠、控制字符转义。
        std::ostringstream escOut;
        writeJsonString("a\"b\\c\n", escOut);
        const bool escOk = escOut.str() == "\"a\\\"b\\\\c\\u000a\"";

        harness.check("list/get/set --json",
                      listJsonOk && listTextOk && getJsonOk && getAliasOk &&
                          getBadOk && setJsonOk && setBackOk && boolOk &&
                          setBadOk && setTextOk && escOk,
                      listJson + listTextOut.str() + getJsonOut.str() +
                          getAliasOut.str() + setOut.str() + boolOut.str());
    }

    // 55. reload/migrate --json：单行、字段、转义与错误路径
    {
        const std::string dir = home + "/reload-migrate-json";
        std::filesystem::create_directories(dir);

        std::ostringstream reloadOut;
        writeReloadJson({"fcitx5-remote", "-r"}, reloadOut);
        const bool reloadOk =
            reloadOut.str() ==
            "{\"command\":[\"fcitx5-remote\",\"-r\"],\"reloaded\":true}\n";

        std::ostringstream escOut;
        writeReloadJson({"a\"b\\c"}, escOut);
        const bool reloadEscOk =
            escOut.str() ==
            "{\"command\":[\"a\\\"b\\\\c\"],\"reloaded\":true}\n";

        // 干跑 --json：目标根不创建。
        const std::string dryRoot = dir + "/dry";
        MigrateOptions dryJson;
        dryJson.from = tinyImportDir();
        dryJson.to = dryRoot;
        dryJson.json = true;
        std::ostringstream dryJsonOut;
        std::ostringstream dryJsonErr;
        const int dryJsonCode = runMigrate(dryJson, dryJsonOut, dryJsonErr);
        const bool dryJsonOk =
            dryJsonCode == kExitOk && dryJsonErr.str().empty() &&
            dryJsonOut.str() ==
                "{\"choices\":3,\"ngram\":2,\"words\":3,\"apply\":false}\n" &&
            !std::filesystem::exists(dryRoot);

        // 文本模式同夹具不变。
        MigrateOptions dryText;
        dryText.from = tinyImportDir();
        dryText.to = dryRoot;
        std::ostringstream dryTextOut;
        std::ostringstream dryTextErr;
        const int dryTextCode = runMigrate(dryText, dryTextOut, dryTextErr);
        const bool dryTextOk =
            dryTextCode == kExitOk && dryTextErr.str().empty() &&
            dryTextOut.str() == "choices=3 ngram=2 words=3\n" &&
            !std::filesystem::exists(dryRoot);

        // --apply --json：开关开、落盘两个文件。
        {
            std::error_code removeEc;
            std::filesystem::remove(conf, removeEc);
        }
        const bool enabled = setOk(conf, "Migration", "true");
        const std::string applyRoot = dir + "/apply";
        MigrateOptions applyJson;
        applyJson.from = tinyImportDir();
        applyJson.to = applyRoot;
        applyJson.apply = true;
        applyJson.json = true;
        std::ostringstream applyJsonOut;
        std::ostringstream applyJsonErr;
        const int applyJsonCode =
            runMigrate(applyJson, applyJsonOut, applyJsonErr);
        const auto learning = std::filesystem::path(applyRoot) / "learning";
        const bool applyWrote =
            std::filesystem::exists(learning / "weights.tsv") &&
            std::filesystem::exists(learning / "ngram.tsv");
        const bool applyJsonOk =
            enabled && applyJsonCode == kExitOk && applyJsonErr.str().empty() &&
            applyJsonOut.str() ==
                "{\"choices\":3,\"ngram\":2,\"words\":3,\"apply\":true}\n" &&
            applyWrote;

        // --apply --json 且开关关：stdout 为空、stderr 原句、不建目标根。
        {
            std::error_code removeEc;
            std::filesystem::remove(conf, removeEc);
        }
        const std::string denyRoot = dir + "/deny";
        MigrateOptions denyJson;
        denyJson.from = tinyImportDir();
        denyJson.to = denyRoot;
        denyJson.apply = true;
        denyJson.json = true;
        std::ostringstream denyJsonOut;
        std::ostringstream denyJsonErr;
        const int denyJsonCode = runMigrate(denyJson, denyJsonOut, denyJsonErr);
        const bool denyJsonOk =
            denyJsonCode == kExitFail && denyJsonOut.str().empty() &&
            denyJsonErr.str().find("set Migration true") !=
                std::string::npos &&
            !std::filesystem::exists(denyRoot);

        harness.check("reload/migrate --json",
                      reloadOk && reloadEscOk && dryJsonOk && dryTextOk &&
                          applyJsonOk && denyJsonOk,
                      reloadOut.str() + escOut.str() + dryJsonOut.str() +
                          dryTextOut.str() + applyJsonOut.str());
    }

    // 56. phrase --path …
    {
        auto invoke = [](const std::vector<std::string> &tokens,
                         std::string &out, std::string &err) {
            std::vector<std::string> argvStorage = {"huixin-settings",
                                                    "phrase"};
            argvStorage.insert(argvStorage.end(), tokens.begin(), tokens.end());
            std::vector<char *> ptrs;
            ptrs.reserve(argvStorage.size());
            for (auto &token : argvStorage) {
                ptrs.push_back(token.data());
            }
            std::ostringstream outBuffer;
            std::ostringstream errBuffer;
            std::streambuf *oldOut = std::cout.rdbuf(outBuffer.rdbuf());
            std::streambuf *oldErr = std::cerr.rdbuf(errBuffer.rdbuf());
            const int code =
                runPhrase(static_cast<int>(ptrs.size()), ptrs.data());
            std::cout.rdbuf(oldOut);
            std::cerr.rdbuf(oldErr);
            out = outBuffer.str();
            err = errBuffer.str();
            return code;
        };

        const std::string dir = home + "/phrase-path";
        std::error_code dirEc;
        std::filesystem::create_directories(dir, dirEc);
        const std::string table = dir + "/phrases.txt";
        const std::string exported = dir + "/export.txt";
        const std::string imported = dir + "/imported.txt";
        const std::string defaultPath = huixin::defaultPhrasesPath();
        std::error_code existsEc;
        const bool defaultExistedBefore =
            std::filesystem::exists(defaultPath, existsEc);
        const std::string defaultBefore = readAll(defaultPath);

        std::string addOut;
        std::string addErr;
        const int addCode =
            invoke({"add", "waijian", "外检", "--path", table, "--json"},
                   addOut, addErr);
        const bool addOk =
            addCode == kExitOk && addErr.empty() &&
            addOut == "{\"key\":\"waijian\",\"text\":\"外检\",\"added\":1}\n" &&
            addOut.find('\n') == addOut.size() - 1 &&
            std::filesystem::exists(table);

        std::string listTextOut;
        std::string listTextErr;
        const int listTextCode =
            invoke({"list", "--path", table}, listTextOut, listTextErr);
        std::string listEqOut;
        std::string listEqErr;
        const int listEqCode =
            invoke({"list", "--path=" + table, "--json"}, listEqOut,
                   listEqErr);
        std::string listJsonOut;
        std::string listJsonErr;
        const int listJsonCode =
            invoke({"list", "--json", "--path", table}, listJsonOut,
                   listJsonErr);
        const std::string listJsonExpected =
            "{\"entries\":1,\"rows\":[{\"key\":\"waijian\",\"text\":\"外检\"}]}\n";
        const bool listOk =
            listTextCode == kExitOk && listTextErr.empty() &&
            listTextOut == "waijian\t外检\n" && listEqCode == kExitOk &&
            listEqErr.empty() && listEqOut == listJsonExpected &&
            listJsonCode == kExitOk && listJsonErr.empty() &&
            listJsonOut == listJsonExpected;

        const char *previousHome = std::getenv("HOME");
        const bool hadHome = previousHome != nullptr;
        const std::string savedHome = hadHome ? previousHome : std::string();
        const char *previousXdg = std::getenv("XDG_CONFIG_HOME");
        const bool hadXdg = previousXdg != nullptr;
        const std::string savedXdg = hadXdg ? previousXdg : std::string();
        ::unsetenv("HOME");
        ::unsetenv("XDG_CONFIG_HOME");
        std::string envOut;
        std::string envErr;
        const int envCode = invoke({"list", "--path", table}, envOut, envErr);
        if (hadHome) {
            ::setenv("HOME", savedHome.c_str(), 1);
        } else {
            ::unsetenv("HOME");
        }
        if (hadXdg) {
            ::setenv("XDG_CONFIG_HOME", savedXdg.c_str(), 1);
        } else {
            ::unsetenv("XDG_CONFIG_HOME");
        }
        const bool envOk = envCode == kExitOk && envErr.empty() &&
                           envOut == "waijian\t外检\n";

        std::string delOut;
        std::string delErr;
        const int delCode = invoke(
            {"del", "waijian", "外检", "--path=" + table, "--json"}, delOut,
            delErr);
        const bool delOk =
            delCode == kExitOk && delErr.empty() &&
            delOut ==
                "{\"key\":\"waijian\",\"text\":\"外检\",\"removed\":1}\n";

        std::string readdOut;
        std::string readdErr;
        const int readdCode = invoke(
            {"--path=" + table, "add", "waijian", "外检"}, readdOut, readdErr);
        const bool readdOk = readdCode == kExitOk && readdErr.empty();

        std::string exportOut;
        std::string exportErr;
        const int exportCode =
            invoke({"export", exported, "--path", table, "--json"}, exportOut,
                   exportErr);
        const bool exportOk =
            exportCode == kExitOk && exportErr.empty() &&
            exportOut.find("\"entries\":1") != std::string::npos &&
            std::filesystem::exists(exported);

        std::string importOut;
        std::string importErr;
        const int importCode = invoke(
            {"import", exported, "--path", imported, "--json"}, importOut,
            importErr);
        std::string importedOut;
        std::string importedErr;
        const int importedCode = invoke(
            {"list", "--path=" + imported, "--json"}, importedOut,
            importedErr);
        const bool importOk =
            importCode == kExitOk && importErr.empty() &&
            importOut == "{\"added\":1,\"skipped\":0,\"bad\":0}\n" &&
            importedCode == kExitOk && importedErr.empty() &&
            importedOut == listJsonExpected;

        std::string missingOut;
        std::string missingErr;
        const int missingCode =
            invoke({"list", "--path"}, missingOut, missingErr);
        std::string emptyOut;
        std::string emptyErr;
        const int emptyCode =
            invoke({"list", "--path="}, emptyOut, emptyErr);
        const bool badPathOk =
            missingCode == kExitUsage && missingOut.empty() &&
            missingErr.rfind("未知参数: --path\n", 0) == 0 &&
            emptyCode == kExitUsage && emptyOut.empty() &&
            emptyErr.rfind("未知参数: --path\n", 0) == 0;

        std::error_code afterEc;
        const bool defaultExistsAfter =
            std::filesystem::exists(defaultPath, afterEc);
        const bool defaultOk =
            defaultExistsAfter == defaultExistedBefore &&
            readAll(defaultPath) == defaultBefore;

        harness.check("phrase --path",
                      addOk && listOk && envOk && delOk && readdOk &&
                          exportOk && importOk && badPathOk && defaultOk,
                      addOut + listTextOut + listEqOut + listJsonOut + envOut +
                          delOut + readdOut + exportOut + importOut +
                          importedOut);
    }

    // 57. learn stats --quiet 单行汇总、空表与参数面
    {
        const std::string root = home + "/learn-stats";
        const std::string emptyRoot = home + "/learn-stats-empty";
        std::error_code mkEc;
        std::filesystem::create_directories(emptyRoot, mkEc);
        const std::string wantQuiet =
            "entries=6 max=2000 suppress=1 bad=0 patterns=3\n";
        const std::string wantEmpty =
            "entries=0 max=2000 suppress=0 bad=0 patterns=0\n";

        std::ostringstream out;
        std::ostringstream err;
        const int code = learnStats(root, out, err, false, true);
        const bool oneLine = splitLines(out.str()).size() == 1;
        const bool quietOk =
            code == kExitOk && err.str().empty() && out.str() == wantQuiet &&
            oneLine && out.str().find("path=") == std::string::npos &&
            out.str().find("top\t") == std::string::npos;
        std::ostringstream plainOut;
        std::ostringstream plainErr;
        const int plainCode = learnStats(root, plainOut, plainErr);
        const auto plainLines = splitLines(plainOut.str());
        const bool plainOk =
            plainCode == kExitOk && plainErr.str().empty() &&
            plainLines.size() == 6 &&
            plainLines[1] == "entries=6\tmax=2000\tsuppress=1\tbad=0" &&
            plainLines[2] == "patterns=3" && quietOk;
        harness.check("learn stats --quiet 单行汇总", plainOk, out.str());

        std::ostringstream emptyOut;
        std::ostringstream emptyErr;
        const int emptyCode =
            learnStats(emptyRoot, emptyOut, emptyErr, false, true);
        harness.check("learn stats --quiet 空表",
                      emptyCode == kExitOk && emptyErr.str().empty() &&
                          emptyOut.str() == wantEmpty,
                      emptyOut.str());

        auto invoke = [](const std::vector<std::string> &tokens,
                         std::string &outText, std::string &errText) {
            std::vector<std::string> argvStorage = {"huixin-settings",
                                                    "learn"};
            argvStorage.insert(argvStorage.end(), tokens.begin(), tokens.end());
            std::vector<char *> ptrs;
            ptrs.reserve(argvStorage.size());
            for (auto &token : argvStorage) {
                ptrs.push_back(token.data());
            }
            std::ostringstream outBuffer;
            std::ostringstream errBuffer;
            std::streambuf *oldOut = std::cout.rdbuf(outBuffer.rdbuf());
            std::streambuf *oldErr = std::cerr.rdbuf(errBuffer.rdbuf());
            const int exitCode =
                runLearn(static_cast<int>(ptrs.size()), ptrs.data());
            std::cout.rdbuf(oldOut);
            std::cerr.rdbuf(oldErr);
            outText = outBuffer.str();
            errText = errBuffer.str();
            return exitCode;
        };

        std::string afterDir;
        std::string afterDirErr;
        const int afterDirCode = invoke(
            {"stats", "--data-dir", root, "--quiet"}, afterDir, afterDirErr);
        std::string beforeDir;
        std::string beforeDirErr;
        const int beforeDirCode = invoke(
            {"stats", "--quiet", "--data-dir", root}, beforeDir,
            beforeDirErr);
        std::string twice;
        std::string twiceErr;
        const int twiceCode = invoke(
            {"stats", "--data-dir", root, "--quiet", "--quiet"}, twice,
            twiceErr);
        std::string cliJsonQuiet;
        std::string cliJsonQuietErr;
        const int cliJsonQuietCode =
            invoke({"stats", "--data-dir", root, "--json", "--quiet"},
                   cliJsonQuiet, cliJsonQuietErr);
        std::string cliJson;
        std::string cliJsonErr;
        const int cliJsonCode =
            invoke({"stats", "--data-dir", root, "--json"}, cliJson,
                   cliJsonErr);
        std::ostringstream jsonQuietOut;
        std::ostringstream jsonQuietErr;
        std::ostringstream jsonPlainOut;
        std::ostringstream jsonPlainErr;
        const int jsonQuietCode =
            learnStats(root, jsonQuietOut, jsonQuietErr, true, true);
        const int jsonPlainCode =
            learnStats(root, jsonPlainOut, jsonPlainErr, true, false);
        const bool jsonOk =
            jsonQuietCode == kExitOk && jsonPlainCode == kExitOk &&
            jsonQuietErr.str().empty() && jsonPlainErr.str().empty() &&
            jsonQuietOut.str() == jsonPlainOut.str() &&
            jsonQuietOut.str().find("\"entries\":6") != std::string::npos &&
            cliJsonQuietCode == kExitOk && cliJsonCode == kExitOk &&
            cliJsonQuietErr.empty() && cliJsonErr.empty() &&
            cliJsonQuiet == cliJson && cliJsonQuiet == jsonPlainOut.str();
        std::string badOut;
        std::string badErr;
        const int badCode = invoke(
            {"stats", "--data-dir", root, "--quiet=1"}, badOut, badErr);
        std::string emptyCliOut;
        std::string emptyCliErr;
        const int emptyCliCode = invoke(
            {"stats", "--data-dir", emptyRoot, "--quiet"}, emptyCliOut,
            emptyCliErr);
        const bool argsOk =
            afterDirCode == kExitOk && afterDirErr.empty() &&
            beforeDirCode == kExitOk && beforeDirErr.empty() &&
            afterDir == wantQuiet && beforeDir == wantQuiet &&
            twiceCode == kExitOk && twiceErr.empty() && twice == wantQuiet &&
            badCode == kExitUsage && badOut.empty() &&
            badErr.rfind("未知参数: --quiet=1\n", 0) == 0 &&
            emptyCliCode == kExitOk && emptyCliErr.empty() &&
            emptyCliOut == wantEmpty;
        harness.check("learn stats --quiet 参数面与 --json", jsonOk && argsOk,
                      afterDir + beforeDir + twice + cliJsonQuiet);
    }

    // 58. phrase list --quiet 单行汇总与参数面
    {
        writeAll(phrases,
                 "waijian\t外检\nyouxiang\ta\"b\\c\nbadline\n");
        const std::string phrasesBefore = readAll(phrases);
        std::ostringstream quietOut;
        std::ostringstream quietErr;
        const int quietCode =
            phraseList(phrases, quietOut, quietErr, false, true);
        const std::string quietWant = "entries=2\n";
        const bool quietOk =
            quietCode == kExitOk && quietErr.str().empty() &&
            quietOut.str() == quietWant &&
            quietOut.str().find("waijian") == std::string::npos &&
            quietOut.str().find('\t') == std::string::npos;

        std::ostringstream textOut;
        std::ostringstream textErr;
        const int textCode = phraseList(phrases, textOut, textErr);
        const std::string textWant = "waijian\t外检\nyouxiang\ta\"b\\c\n";
        const bool textOk =
            textCode == kExitOk && textErr.str().empty() &&
            textOut.str() == textWant &&
            readAll(phrases) == phrasesBefore;
        harness.check("phrase list --quiet 单行汇总", quietOk && textOk,
                      quietOut.str() + textOut.str());

        const std::string emptyPath = home + "/phrases-empty.txt";
        writeAll(emptyPath, "# 只有注释\n");
        std::ostringstream emptyOut;
        std::ostringstream emptyErr;
        const int emptyCode =
            phraseList(emptyPath, emptyOut, emptyErr, false, true);
        const bool emptyOk = emptyCode == kExitOk && emptyErr.str().empty() &&
                             emptyOut.str() == "entries=0\n";
        harness.check("phrase list --quiet 只有注释表", emptyOk,
                      emptyOut.str() + emptyErr.str());

        auto invoke = [](const std::vector<std::string> &tokens,
                         std::string &out, std::string &err) {
            std::vector<std::string> argvStorage = {"huixin-settings",
                                                    "phrase"};
            argvStorage.insert(argvStorage.end(), tokens.begin(), tokens.end());
            std::vector<char *> ptrs;
            ptrs.reserve(argvStorage.size());
            for (auto &token : argvStorage) {
                ptrs.push_back(token.data());
            }
            std::ostringstream outBuffer;
            std::ostringstream errBuffer;
            std::streambuf *oldOut = std::cout.rdbuf(outBuffer.rdbuf());
            std::streambuf *oldErr = std::cerr.rdbuf(errBuffer.rdbuf());
            const int code =
                runPhrase(static_cast<int>(ptrs.size()), ptrs.data());
            std::cout.rdbuf(oldOut);
            std::cerr.rdbuf(oldErr);
            out = outBuffer.str();
            err = errBuffer.str();
            return code;
        };

        std::string beforePathOut;
        std::string beforePathErr;
        const int beforePathCode =
            invoke({"list", "--path", phrases, "--quiet"}, beforePathOut,
                   beforePathErr);
        std::string beforeQuietOut;
        std::string beforeQuietErr;
        const int beforeQuietCode =
            invoke({"list", "--quiet", "--path", phrases}, beforeQuietOut,
                   beforeQuietErr);
        std::string twiceOut;
        std::string twiceErr;
        const int twiceCode =
            invoke({"list", "--path", phrases, "--quiet", "--quiet"}, twiceOut,
                   twiceErr);

        std::ostringstream jsonQuietOut;
        std::ostringstream jsonQuietErr;
        const int jsonQuietCode =
            phraseList(phrases, jsonQuietOut, jsonQuietErr, true, true);
        std::ostringstream jsonPlainOut;
        std::ostringstream jsonPlainErr;
        const int jsonPlainCode =
            phraseList(phrases, jsonPlainOut, jsonPlainErr, true, false);
        std::string cliJsonQuietOut;
        std::string cliJsonQuietErr;
        const int cliJsonQuietCode =
            invoke({"list", "--path", phrases, "--quiet", "--json"},
                   cliJsonQuietOut, cliJsonQuietErr);
        std::string cliJsonOut;
        std::string cliJsonErr;
        const int cliJsonCode = invoke({"list", "--path", phrases, "--json"},
                                       cliJsonOut, cliJsonErr);

        std::string badOut;
        std::string badErr;
        const int badCode =
            invoke({"list", "--path", phrases, "--quiet=1"}, badOut, badErr);

        const std::string absentPath = home + "/phrases-absent.txt";
        std::error_code absentEc;
        std::filesystem::remove(absentPath, absentEc);
        std::string absentOut;
        std::string absentErr;
        const int absentCode =
            invoke({"list", "--path", absentPath, "--quiet"}, absentOut,
                   absentErr);

        const bool argsOk =
            beforePathCode == kExitOk && beforePathErr.empty() &&
            beforePathOut == quietWant &&
            beforeQuietCode == kExitOk && beforeQuietErr.empty() &&
            beforeQuietOut == quietWant &&
            twiceCode == kExitOk && twiceErr.empty() && twiceOut == quietWant &&
            jsonQuietCode == kExitOk && jsonPlainCode == kExitOk &&
            jsonQuietErr.str().empty() && jsonPlainErr.str().empty() &&
            jsonQuietOut.str() == jsonPlainOut.str() &&
            cliJsonQuietCode == kExitOk && cliJsonCode == kExitOk &&
            cliJsonQuietErr.empty() && cliJsonErr.empty() &&
            cliJsonQuietOut == cliJsonOut &&
            cliJsonQuietOut == jsonPlainOut.str() &&
            badCode == kExitUsage && badOut.empty() &&
            badErr.rfind("未知参数: --quiet=1\n", 0) == 0 &&
            absentCode == kExitOk && absentErr.empty() &&
            absentOut == "entries=0\n";
        harness.check("phrase list --quiet 参数面与 --json", argsOk,
                      beforePathOut + beforeQuietOut + twiceOut +
                          jsonQuietOut.str() + cliJsonQuietOut + badErr);
    }

    // 59. list --quiet：单行汇总、--json 等价与参数面
    {
        const std::string dir = home + "/list-quiet";
        std::filesystem::create_directories(dir);
        const std::string conf = dir + "/huixin.conf";
        const auto keys = huixin_cli::configKeys();
        const bool existedBefore = std::filesystem::exists(conf);
        const std::string bytesBefore =
            existedBefore ? readAll(conf) : std::string();

        std::ostringstream quietOut;
        const int quietCode = listConfig(conf, quietOut, false, true);
        const std::string wantQuiet =
            "entries=" + std::to_string(keys.size()) + "\n";

        std::ostringstream textOut;
        const int textCode = listConfig(conf, textOut);
        const std::string text = textOut.str();
        const std::size_t newlines =
            static_cast<std::size_t>(std::count(text.begin(), text.end(), '\n'));

        const bool existedAfter = std::filesystem::exists(conf);
        const std::string bytesAfter =
            existedAfter ? readAll(conf) : std::string();
        const bool outOk =
            quietCode == kExitOk && textCode == kExitOk &&
            quietOut.str() == wantQuiet &&
            quietOut.str().find('\t') == std::string::npos &&
            text.rfind("名称\t当前值\t默认值\t说明\n", 0) == 0 &&
            newlines == keys.size() + 1 && existedAfter == existedBefore &&
            bytesAfter == bytesBefore;
        harness.check("list --quiet 单行汇总", outOk,
                      quietOut.str() + text.substr(0, 80));

        std::ostringstream jsonQuietOut;
        std::ostringstream jsonOut;
        const int jsonQuietCode = listConfig(conf, jsonQuietOut, true, true);
        const int jsonCode = listConfig(conf, jsonOut, true);
        const bool jsonOk = jsonQuietCode == kExitOk && jsonCode == kExitOk &&
                            jsonQuietOut.str() == jsonOut.str();
        harness.check("list --quiet 与 --json 逐字节相同", jsonOk,
                      jsonQuietOut.str().substr(0, 120));

        auto invoke = [](const std::vector<std::string> &tokens,
                         std::string &out, std::string &err) {
            std::vector<std::string> argvStorage = {"huixin-settings"};
            argvStorage.insert(argvStorage.end(), tokens.begin(), tokens.end());
            std::vector<char *> ptrs;
            ptrs.reserve(argvStorage.size());
            for (auto &token : argvStorage) {
                ptrs.push_back(token.data());
            }
            std::ostringstream outBuffer;
            std::ostringstream errBuffer;
            std::streambuf *oldOut = std::cout.rdbuf(outBuffer.rdbuf());
            std::streambuf *oldErr = std::cerr.rdbuf(errBuffer.rdbuf());
            const int code =
                main(static_cast<int>(ptrs.size()), ptrs.data());
            std::cout.rdbuf(oldOut);
            std::cerr.rdbuf(oldErr);
            out = outBuffer.str();
            err = errBuffer.str();
            return code;
        };

        std::string cliQuietOut;
        std::string cliQuietErr;
        const int cliQuietCode =
            invoke({"list", "--quiet"}, cliQuietOut, cliQuietErr);
        std::string cliTwiceOut;
        std::string cliTwiceErr;
        const int cliTwiceCode =
            invoke({"list", "--quiet", "--quiet"}, cliTwiceOut, cliTwiceErr);
        std::string cliJsonQuietOut;
        std::string cliJsonQuietErr;
        const int cliJsonQuietCode = invoke({"list", "--json", "--quiet"},
                                            cliJsonQuietOut, cliJsonQuietErr);
        std::string cliJsonOut;
        std::string cliJsonErr;
        const int cliJsonCode =
            invoke({"list", "--json"}, cliJsonOut, cliJsonErr);
        std::string badOut;
        std::string badErr;
        const int badCode = invoke({"list", "--quiet=1"}, badOut, badErr);
        std::string getBadOut;
        std::string getBadErr;
        const int getBadCode =
            invoke({"get", "PageSize", "--quiet"}, getBadOut, getBadErr);

        const bool argsOk =
            cliQuietCode == kExitOk && cliQuietErr.empty() &&
            cliQuietOut == wantQuiet && cliTwiceCode == kExitOk &&
            cliTwiceErr.empty() && cliTwiceOut == wantQuiet &&
            cliJsonQuietCode == kExitOk && cliJsonCode == kExitOk &&
            cliJsonQuietErr.empty() && cliJsonErr.empty() &&
            cliJsonQuietOut == cliJsonOut &&
            cliJsonQuietOut == jsonOut.str() &&
            badCode == kExitUsage && badOut.empty() &&
            badErr.rfind("未知参数: --quiet=1\n", 0) == 0 &&
            getBadCode == kExitUsage && getBadOut.empty() &&
            getBadErr.rfind("未知参数: --quiet\n", 0) == 0;
        harness.check("list --quiet 参数面", argsOk,
                      cliQuietOut + cliTwiceOut + badErr + getBadErr);
    }

    // 60. learn history --quiet 单行汇总与参数面
    {
        const std::string root = home + "/learn-history-quiet";
        const std::string weights = root + "/learning/weights.tsv";
        const std::string journal = root + "/learning/undo.tsv";
        const std::string stamp = isoNow();
        writeAll(weights,
                 "cs\t测试\t0.0800\t1\t1\t" + stamp + "\t" + stamp +
                     "\tselect\t1\n"
                     "wm\t我们\t0.0800\t1\t1\t" + stamp + "\t" + stamp +
                     "\tselect\t1\n");
        {
            huixin::LearnConfig config;
            config.dir = root;
            config.enabled = true;
            huixin::GlobalLearner a(config);
            huixin::WeakSelection first;
            first.pattern = "cs";
            first.target = "测试";
            first.session = 1;
            a.noteSelection(first);
            huixin::WeakSelection second;
            second.pattern = "wm";
            second.target = "我们";
            second.session = 1;
            a.noteSelection(second);
            a.flush();
        }
        const std::string weightsBefore = readAll(weights);
        const std::string journalBefore = readAll(journal);

        std::ostringstream quietOut;
        std::ostringstream quietErr;
        const int quietCode =
            learnHistory(root, 1, quietOut, quietErr, false, true);
        const bool quietOk = quietCode == kExitOk && quietErr.str().empty() &&
                             quietOut.str() == "depth=2\n" &&
                             quietOut.str().find("#1") == std::string::npos &&
                             quietOut.str().find("pattern=") ==
                                 std::string::npos &&
                             quietOut.str().find("target=") ==
                                 std::string::npos;

        std::ostringstream textOut;
        std::ostringstream textErr;
        const int textCode = learnHistory(root, 1, textOut, textErr);
        const std::string text = textOut.str();
        const bool textOk =
            textCode == kExitOk && textErr.str().empty() &&
            text.rfind("depth=2\n", 0) == 0 &&
            text.find("#1 pattern=wm target=我们") != std::string::npos;
        const bool untouched = readAll(weights) == weightsBefore &&
                               readAll(journal) == journalBefore;
        harness.check("learn history --quiet 单行汇总与只读",
                      quietOk && textOk && untouched, quietOut.str() + text);

        std::ostringstream jsonQuietOut;
        std::ostringstream jsonQuietErr;
        std::ostringstream jsonOut;
        std::ostringstream jsonErr;
        const int jsonQuietCode =
            learnHistory(root, 1, jsonQuietOut, jsonQuietErr, true, true);
        const int jsonCode = learnHistory(root, 1, jsonOut, jsonErr, true);
        const bool jsonOk =
            jsonQuietCode == kExitOk && jsonCode == kExitOk &&
            jsonQuietErr.str().empty() && jsonErr.str().empty() &&
            jsonQuietOut.str() == jsonOut.str();
        harness.check("learn history --quiet 与 --json 逐字节相同", jsonOk,
                      jsonQuietOut.str());

        auto invoke = [](const std::vector<std::string> &tokens,
                         std::string &out, std::string &err) {
            std::vector<std::string> argvStorage = {"huixin-settings",
                                                    "learn"};
            argvStorage.insert(argvStorage.end(), tokens.begin(), tokens.end());
            std::vector<char *> ptrs;
            ptrs.reserve(argvStorage.size());
            for (auto &token : argvStorage) {
                ptrs.push_back(token.data());
            }
            std::ostringstream outBuffer;
            std::ostringstream errBuffer;
            std::streambuf *oldOut = std::cout.rdbuf(outBuffer.rdbuf());
            std::streambuf *oldErr = std::cerr.rdbuf(errBuffer.rdbuf());
            const int code = main(static_cast<int>(ptrs.size()), ptrs.data());
            std::cout.rdbuf(oldOut);
            std::cerr.rdbuf(oldErr);
            out = outBuffer.str();
            err = errBuffer.str();
            return code;
        };

        std::string cliQuietOut;
        std::string cliQuietErr;
        const int cliQuietCode = invoke(
            {"history", "--data-dir", root, "--quiet"}, cliQuietOut,
            cliQuietErr);
        std::string limitFirstOut;
        std::string limitFirstErr;
        const int limitFirstCode = invoke(
            {"history", "--data-dir", root, "--limit", "1", "--quiet"},
            limitFirstOut, limitFirstErr);
        std::string quietFirstOut;
        std::string quietFirstErr;
        const int quietFirstCode = invoke(
            {"history", "--data-dir", root, "--quiet", "--limit", "1"},
            quietFirstOut, quietFirstErr);
        std::string twiceOut;
        std::string twiceErr;
        const int twiceCode = invoke(
            {"history", "--data-dir", root, "--quiet", "--quiet"}, twiceOut,
            twiceErr);
        std::string cliJsonQuietOut;
        std::string cliJsonQuietErr;
        const int cliJsonQuietCode = invoke(
            {"history", "--data-dir", root, "--json", "--quiet"},
            cliJsonQuietOut, cliJsonQuietErr);
        std::string cliJsonOut;
        std::string cliJsonErr;
        const int cliJsonCode = invoke(
            {"history", "--data-dir", root, "--json"}, cliJsonOut,
            cliJsonErr);
        std::string badOut;
        std::string badErr;
        const int badCode = invoke(
            {"history", "--data-dir", root, "--quiet=1"}, badOut, badErr);
        std::string plainLimitOut;
        std::string plainLimitErr;
        const int plainLimitCode = invoke(
            {"history", "--data-dir", root, "--limit", "1"}, plainLimitOut,
            plainLimitErr);

        const bool argsOk =
            cliQuietCode == kExitOk && cliQuietErr.empty() &&
            cliQuietOut == "depth=2\n" &&
            limitFirstCode == kExitOk && limitFirstErr.empty() &&
            limitFirstOut == "depth=2\n" &&
            quietFirstCode == kExitOk && quietFirstErr.empty() &&
            quietFirstOut == "depth=2\n" &&
            limitFirstOut == quietFirstOut &&
            twiceCode == kExitOk && twiceErr.empty() &&
            twiceOut == "depth=2\n" &&
            cliJsonQuietCode == kExitOk && cliJsonCode == kExitOk &&
            cliJsonQuietErr.empty() && cliJsonErr.empty() &&
            cliJsonQuietOut == cliJsonOut &&
            badCode == kExitUsage && badOut.empty() &&
            badErr.rfind("未知参数: --quiet=1\n", 0) == 0 &&
            plainLimitCode == kExitOk && plainLimitErr.empty() &&
            plainLimitOut.find("#1 pattern=wm target=我们") !=
                std::string::npos;
        harness.check("learn history --quiet 参数面", argsOk,
                      cliQuietOut + limitFirstOut + twiceOut +
                          cliJsonQuietOut + badErr + plainLimitOut);
    }

    // 61. learn doctor --quiet 文本省略四档明细行、保留计数与参数面
    {
        const std::string fixture =
            "pian\t片\t0.5000\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-01T00:00:00\tselect\t1\n"
            "pian\t便\t0.4800\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-01T00:00:00\tselect\t1\n"
            "chang\t长\t0.4000\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-01T00:00:00\tselect\t1\n"
            "chang\t厂\t0.2000\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-01T00:00:00\tselect\t1\n"
            "chang\t场\t0.1900\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-01T00:00:00\tselect\t1\n"
            "chang\t常\t0.1800\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-01T00:00:00\tselect\t1\n"
            "chang\t唱\t0.1700\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-01T00:00:00\tselect\t1\n"
            "chang\t尝\t0.1600\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-01T00:00:00\tselect\t1\n"
            "chang\t昌\t0.1500\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-01T00:00:00\tselect\t1\n"
            "chang\t畅\t0.1400\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-01T00:00:00\tselect\t1\n"
            "chang\t肠\t0.1300\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-01T00:00:00\tselect\t1\n"
            "jian\t件\t0.2000\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-01T00:00:00\tselect\t1\n"
            "jian\t件\t0.3000\t0\t0\t2026-01-01T00:00:00\t"
            "2026-01-01T00:00:00\tsuppress\t0\n"
            "broken\trow\n";
        const std::string counts =
            "conflict=1\ntruncated=1\nmixed=1\nbad=1\n";
        const std::string root = home + "/learn-doctor-quiet";
        const std::string weights = root + "/learning/weights.tsv";
        writeAll(weights, fixture);
        const std::string before = readAll(weights);
        std::ostringstream out;
        std::ostringstream err;
        const int quietCode =
            learnDoctor(root, false, 10, out, err, false, true);
        const std::string quietText = out.str();
        const bool quietOk =
            quietCode == kExitOk && err.str().empty() && quietText == counts &&
            quietText.find("pian\t便") == std::string::npos &&
            quietText.find("select") == std::string::npos;
        std::ostringstream textOut;
        std::ostringstream textErr;
        const int textCode =
            learnDoctor(root, false, 10, textOut, textErr);
        const bool textOk =
            textCode == kExitOk && textErr.str().empty() &&
            textOut.str().find("pian\t便\t0.4800\tselect") !=
                std::string::npos;
        const bool readonlyOk = readAll(weights) == before;
        harness.check("learn doctor --quiet 文本只保留四档计数",
                      quietOk && textOk && readonlyOk,
                      quietText + textOut.str());

        std::ostringstream fixOut;
        std::ostringstream fixErr;
        const int fixCode =
            learnDoctor(root, true, 10, fixOut, fixErr, false, true);
        const bool fixedOk = fixCode == kExitOk && fixErr.str().empty() &&
                             fixOut.str() ==
                                 "conflict=1\ntruncated=1\nmixed=1\n"
                                 "bad=1\nfixed=3\n";
        std::ostringstream afterOut;
        std::ostringstream afterErr;
        const int afterCode =
            learnDoctor(root, false, 10, afterOut, afterErr, false, true);
        const bool afterOk =
            afterCode == kExitOk && afterErr.str().empty() &&
            afterOut.str() ==
                "conflict=0\ntruncated=0\nmixed=0\nbad=0\n";
        harness.check("learn doctor --quiet --fix 保留 fixed 计数",
                      fixedOk && afterOk, fixOut.str() + afterOut.str());

        const std::string root2 = home + "/learn-doctor-quiet-cli";
        writeAll(root2 + "/learning/weights.tsv", fixture);
        std::ostringstream jsonQuietOut;
        std::ostringstream jsonQuietErr;
        std::ostringstream jsonOut;
        std::ostringstream jsonErr;
        const int jsonQuietCode =
            learnDoctor(root2, false, 10, jsonQuietOut, jsonQuietErr, true,
                        true);
        const int jsonCode =
            learnDoctor(root2, false, 10, jsonOut, jsonErr, true);
        const bool jsonOk =
            jsonQuietCode == kExitOk && jsonCode == kExitOk &&
            jsonQuietErr.str().empty() && jsonErr.str().empty() &&
            !jsonQuietOut.str().empty() &&
            jsonQuietOut.str() == jsonOut.str();

        auto invoke = [](const std::vector<std::string> &tokens,
                         std::string &outText, std::string &errText) {
            std::vector<std::string> argvStorage = {"huixin-settings",
                                                    "learn"};
            argvStorage.insert(argvStorage.end(), tokens.begin(), tokens.end());
            std::vector<char *> ptrs;
            ptrs.reserve(argvStorage.size());
            for (auto &token : argvStorage) {
                ptrs.push_back(token.data());
            }
            std::ostringstream outBuffer;
            std::ostringstream errBuffer;
            std::streambuf *oldOut = std::cout.rdbuf(outBuffer.rdbuf());
            std::streambuf *oldErr = std::cerr.rdbuf(errBuffer.rdbuf());
            const int code = main(static_cast<int>(ptrs.size()), ptrs.data());
            std::cout.rdbuf(oldOut);
            std::cerr.rdbuf(oldErr);
            outText = outBuffer.str();
            errText = errBuffer.str();
            return code;
        };

        std::string cliQuietOut;
        std::string cliQuietErr;
        const int cliQuietCode = invoke(
            {"doctor", "--data-dir", root2, "--quiet"}, cliQuietOut,
            cliQuietErr);
        std::string limitFirstOut;
        std::string limitFirstErr;
        const int limitFirstCode = invoke(
            {"doctor", "--data-dir", root2, "--limit", "1", "--quiet"},
            limitFirstOut, limitFirstErr);
        std::string quietFirstOut;
        std::string quietFirstErr;
        const int quietFirstCode = invoke(
            {"doctor", "--data-dir", root2, "--quiet", "--limit", "1"},
            quietFirstOut, quietFirstErr);
        std::string twiceOut;
        std::string twiceErr;
        const int twiceCode = invoke(
            {"doctor", "--data-dir", root2, "--quiet", "--quiet"}, twiceOut,
            twiceErr);
        std::string cliJsonQuietOut;
        std::string cliJsonQuietErr;
        const int cliJsonQuietCode = invoke(
            {"doctor", "--data-dir", root2, "--json", "--quiet"},
            cliJsonQuietOut, cliJsonQuietErr);
        std::string cliJsonOut;
        std::string cliJsonErr;
        const int cliJsonCode =
            invoke({"doctor", "--data-dir", root2, "--json"}, cliJsonOut,
                   cliJsonErr);
        std::string badOut;
        std::string badErr;
        const int badCode = invoke(
            {"doctor", "--data-dir", root2, "--quiet=1"}, badOut, badErr);
        std::string plainLimitOut;
        std::string plainLimitErr;
        const int plainLimitCode = invoke(
            {"doctor", "--data-dir", root2, "--limit", "1"}, plainLimitOut,
            plainLimitErr);

        const std::string fixRoot = home + "/learn-doctor-quiet-fix";
        writeAll(fixRoot + "/learning/weights.tsv", fixture);
        std::string cliFixOut;
        std::string cliFixErr;
        const int cliFixCode = invoke(
            {"doctor", "--data-dir", fixRoot, "--fix", "--quiet"}, cliFixOut,
            cliFixErr);

        const bool argsOk =
            cliQuietCode == kExitOk && cliQuietErr.empty() &&
            cliQuietOut == counts &&
            limitFirstCode == kExitOk && limitFirstErr.empty() &&
            limitFirstOut == counts &&
            quietFirstCode == kExitOk && quietFirstErr.empty() &&
            quietFirstOut == counts && limitFirstOut == quietFirstOut &&
            twiceCode == kExitOk && twiceErr.empty() && twiceOut == counts &&
            cliJsonQuietCode == kExitOk && cliJsonCode == kExitOk &&
            cliJsonQuietErr.empty() && cliJsonErr.empty() &&
            cliJsonQuietOut == cliJsonOut &&
            badCode == kExitUsage && badOut.empty() &&
            badErr.rfind("未知参数: --quiet=1\n", 0) == 0 &&
            plainLimitCode == kExitOk && plainLimitErr.empty() &&
            plainLimitOut.find("pian\t便\t0.4800\tselect") !=
                std::string::npos &&
            cliFixCode == kExitOk && cliFixErr.empty() &&
            cliFixOut.find("fixed=3\n") != std::string::npos;
        harness.check("learn doctor --quiet 与 --json 及参数面",
                      jsonOk && argsOk,
                      cliQuietOut + limitFirstOut + twiceOut +
                          cliJsonQuietOut + badErr + plainLimitOut + cliFixOut);
    }

    // 62. learn explain --quiet 文本只保留两行汇总与参数面
    {
        const std::string root = home + "/learn-explain-quiet";
        const std::string weights = root + "/learning/weights.tsv";
        const std::string stamp = "2026-01-01T00:00:00";
        const std::string fresh = isoNow();
        writeAll(weights,
                 "pian\t便\t0.5000\t1\t1\t" + stamp + "\t" + stamp +
                     "\tselect\t1\n"
                     "pian\t片\t0.1200\t1\t1\t" + stamp + "\t" + stamp +
                     "\tselect\t1\n"
                     "pian\t片\t0.3000\t0\t0\t" + fresh + "\t" + fresh +
                     "\tsuppress\t0\n"
                     "chang\t肠\t0.1300\t1\t1\t" + stamp + "\t" + stamp +
                     "\tselect\t1\n");
        const std::string before = readAll(weights);
        const std::string summary =
            "pattern=pian\npositive=2\tsuppress=1\ttruncated=no\n";

        std::ostringstream quietOut;
        std::ostringstream quietErr;
        const int quietCode =
            learnExplain(root, "pian", "", quietOut, quietErr, false, true);
        const bool quietOk =
            quietCode == kExitOk && quietErr.str().empty() &&
            quietOut.str() == summary &&
            quietOut.str().find("P\t") == std::string::npos &&
            quietOut.str().find("S\t") == std::string::npos;

        std::ostringstream textOut;
        std::ostringstream textErr;
        const int textCode =
            learnExplain(root, "pian", "", textOut, textErr);
        const bool plainOk =
            textCode == kExitOk && textErr.str().empty() &&
            textOut.str().find("P\t便\t") != std::string::npos &&
            textOut.str().find("S\t片\t") != std::string::npos;
        const bool readOnly = !before.empty() && readAll(weights) == before;
        harness.check("learn explain --quiet 文本只保留两行汇总",
                      quietOk && plainOk && readOnly, quietOut.str());

        std::ostringstream tqOut;
        std::ostringstream tOut;
        std::ostringstream tErr;
        const int tqCode =
            learnExplain(root, "pian", "片", tqOut, tErr, false, true);
        const int tCode = learnExplain(root, "pian", "片", tOut, tErr);
        std::ostringstream missOut;
        const int missCode =
            learnExplain(root, "pian", "没有", missOut, tErr, false, true);
        std::ostringstream noneOut;
        std::ostringstream noneErr;
        const int noneCode =
            learnExplain(root, "zzz", "", noneOut, noneErr, false, true);
        const bool targetOk =
            tqCode == kExitOk && tCode == kExitOk && tErr.str().empty() &&
            tqOut.str() == tOut.str() && missCode == kExitNotFound &&
            noneCode == kExitNotFound && noneErr.str().empty() &&
            noneOut.str() ==
                "pattern=zzz\npositive=0\tsuppress=0\ttruncated=no\n";
        harness.check("learn explain --quiet 给词与查不到", targetOk,
                      tqOut.str() + noneOut.str());

        auto invoke = [](const std::vector<std::string> &tokens,
                         std::string &out, std::string &err) {
            std::vector<std::string> argvStorage = {"huixin-settings",
                                                    "learn"};
            argvStorage.insert(argvStorage.end(), tokens.begin(), tokens.end());
            std::vector<char *> ptrs;
            ptrs.reserve(argvStorage.size());
            for (auto &token : argvStorage) {
                ptrs.push_back(token.data());
            }
            std::ostringstream outBuffer;
            std::ostringstream errBuffer;
            std::streambuf *oldOut = std::cout.rdbuf(outBuffer.rdbuf());
            std::streambuf *oldErr = std::cerr.rdbuf(errBuffer.rdbuf());
            const int code = main(static_cast<int>(ptrs.size()), ptrs.data());
            std::cout.rdbuf(oldOut);
            std::cerr.rdbuf(oldErr);
            out = outBuffer.str();
            err = errBuffer.str();
            return code;
        };
        std::string q1Out, q1Err, q2Out, q2Err, q3Out, q3Err, jqOut, jqErr,
            jOut, jErr, badOut, badErr, wqOut, wqErr, wOut, wErr, plainOut,
            plainErr;
        const int q1Code =
            invoke({"explain", "--data-dir", root, "pian", "--quiet"}, q1Out,
                   q1Err);
        const int q2Code =
            invoke({"explain", "--data-dir", root, "--quiet", "pian"}, q2Out,
                   q2Err);
        const int q3Code = invoke(
            {"explain", "--data-dir", root, "pian", "--quiet", "--quiet"},
            q3Out, q3Err);
        const int jqCode = invoke(
            {"explain", "--data-dir", root, "pian", "--json", "--quiet"},
            jqOut, jqErr);
        const int jCode =
            invoke({"explain", "--data-dir", root, "pian", "--json"}, jOut,
                   jErr);
        const int badCode = invoke(
            {"explain", "--data-dir", root, "pian", "--quiet=1"}, badOut,
            badErr);
        const int wqCode = invoke(
            {"explain", "--data-dir", root, "pian", "片", "--quiet"}, wqOut,
            wqErr);
        const int wCode =
            invoke({"explain", "--data-dir", root, "pian", "片"}, wOut, wErr);
        const int plainCode =
            invoke({"explain", "--data-dir", root, "pian"}, plainOut,
                   plainErr);
        const bool argsOk =
            q1Code == kExitOk && q1Err.empty() && q1Out == summary &&
            q2Code == kExitOk && q2Err.empty() && q2Out == summary &&
            q3Code == kExitOk && q3Err.empty() && q3Out == summary &&
            jqCode == kExitOk && jqErr.empty() && jCode == kExitOk &&
            jErr.empty() && jqOut == jOut && badCode == kExitUsage &&
            badOut.empty() && badErr.rfind("未知参数: --quiet=1\n", 0) == 0 &&
            wqCode == kExitOk && wqErr.empty() && wCode == kExitOk &&
            wErr.empty() && wqOut == wOut &&
            plainCode == kExitOk && plainErr.empty() &&
            plainOut.find("P\t便") != std::string::npos;
        harness.check("learn explain --quiet 参数面与 --json", argsOk,
                      q1Out + q2Out + q3Out + jqOut + badErr + wqOut +
                          plainOut);
    }

    // 63. learn prune --quiet 省略 D 明细、--yes 照删、参数面
    {
        const std::string fresh = isoNow();
        const std::string old = isoDaysAgo(400);
        const std::string rows =
            "pian\t片\t0.5000\t1\t1\t" + fresh + "\t" + fresh +
            "\tselect\t1\n"
            "pian\t便\t0.0005\t1\t1\t" + old + "\t" + old +
            "\tselect\t1\n";
        const std::string root = home + "/learn-prune-quiet";
        const std::string weights = root + "/learning/weights.tsv";
        writeAll(weights, rows);
        const std::string before = readAll(weights);
        const std::string summary =
            "floor=0.0100\tbelow=1\tentries=2\tkept=1\nremoved=0\n";

        std::ostringstream quietOut;
        std::ostringstream quietErr;
        const int quietCode =
            learnPrune(root, 0.01, false, quietOut, quietErr, false, true);
        std::ostringstream plainOut;
        std::ostringstream plainErr;
        const int plainCode =
            learnPrune(root, 0.01, false, plainOut, plainErr, false);
        const bool dryOk =
            quietCode == kExitOk && quietErr.str().empty() &&
            quietOut.str() == summary &&
            quietOut.str().find("D\t") == std::string::npos &&
            plainCode == kExitOk && plainErr.str().empty() &&
            plainOut.str().find("D\tpian\t便\t") != std::string::npos &&
            plainOut.str().find("removed=0\n") != std::string::npos &&
            readAll(weights) == before;
        harness.check("learn prune --quiet 文本只保留汇总与 removed", dryOk,
                      quietOut.str() + plainOut.str());

        const std::string root2 = home + "/learn-prune-quiet-yes";
        const std::string weights2 = root2 + "/learning/weights.tsv";
        writeAll(weights2, rows);
        std::ostringstream yesOut;
        std::ostringstream yesErr;
        const int yesCode =
            learnPrune(root2, 0.01, true, yesOut, yesErr, false, true);
        huixin::LearnConfig config2;
        config2.dir = root2;
        config2.enabled = true;
        huixin::GlobalLearner probe2(config2);
        const bool yesOk =
            yesCode == kExitOk && yesErr.str().empty() &&
            yesOut.str() ==
                "floor=0.0100\tbelow=1\tentries=2\tkept=1\nremoved=1\n" &&
            yesOut.str().find("D\t") == std::string::npos &&
            probe2.size() == 1 && probe2.find("pian", "片").has_value() &&
            !probe2.find("pian", "便").has_value();
        std::ostringstream againOut;
        std::ostringstream againErr;
        const int againCode =
            learnPrune(root2, 0.01, true, againOut, againErr, false, true);
        const bool againOk =
            againCode == kExitOk && againErr.str().empty() &&
            againOut.str() ==
                "floor=0.0100\tbelow=0\tentries=1\tkept=1\nremoved=0\n" &&
            againOut.str().find("D\t") == std::string::npos;
        harness.check("learn prune --yes --quiet 真删并只保留汇总",
                      yesOk && againOk, yesOut.str() + againOut.str());

        auto invoke = [](const std::vector<std::string> &tokens,
                         std::string &out, std::string &err) {
            std::vector<std::string> argvStorage = {"huixin-settings",
                                                    "learn"};
            argvStorage.insert(argvStorage.end(), tokens.begin(), tokens.end());
            std::vector<char *> ptrs;
            ptrs.reserve(argvStorage.size());
            for (auto &token : argvStorage) {
                ptrs.push_back(token.data());
            }
            std::ostringstream outBuffer;
            std::ostringstream errBuffer;
            std::streambuf *oldOut = std::cout.rdbuf(outBuffer.rdbuf());
            std::streambuf *oldErr = std::cerr.rdbuf(errBuffer.rdbuf());
            const int code = main(static_cast<int>(ptrs.size()), ptrs.data());
            std::cout.rdbuf(oldOut);
            std::cerr.rdbuf(oldErr);
            out = outBuffer.str();
            err = errBuffer.str();
            return code;
        };
        std::string q1Out, q1Err, q2Out, q2Err, q3Out, q3Err, q4Out, q4Err,
            jqOut, jqErr, jOut, jErr, badOut, badErr;
        const int q1Code =
            invoke({"prune", "--data-dir", root, "--quiet"}, q1Out, q1Err);
        const int q2Code = invoke(
            {"prune", "--data-dir", root, "--quiet", "--floor", "0.01"},
            q2Out, q2Err);
        const int q3Code = invoke(
            {"prune", "--data-dir", root, "--floor", "0.01", "--quiet"},
            q3Out, q3Err);
        const int q4Code = invoke(
            {"prune", "--data-dir", root, "--quiet", "--quiet"}, q4Out,
            q4Err);
        const int jqCode = invoke(
            {"prune", "--data-dir", root, "--json", "--quiet"}, jqOut, jqErr);
        const int jCode =
            invoke({"prune", "--data-dir", root, "--json"}, jOut, jErr);
        const int badCode =
            invoke({"prune", "--data-dir", root, "--quiet=1"}, badOut, badErr);
        const bool rootArgsOk =
            q1Code == kExitOk && q1Err.empty() && q1Out == summary &&
            q2Code == kExitOk && q2Err.empty() && q3Code == kExitOk &&
            q3Err.empty() && q2Out == q3Out && q4Code == kExitOk &&
            q4Err.empty() && q4Out == summary && jqCode == kExitOk &&
            jqErr.empty() && jCode == kExitOk && jErr.empty() &&
            jqOut == jOut && badCode == kExitUsage && badOut.empty() &&
            badErr.rfind("未知参数: --quiet=1\n", 0) == 0 &&
            readAll(weights) == before;

        const std::string root3 = home + "/learn-prune-quiet-cli-yes";
        const std::string weights3 = root3 + "/learning/weights.tsv";
        writeAll(weights3, rows);
        std::string y1Out, y1Err, y2Out, y2Err, y3Out, y3Err;
        const int y1Code = invoke(
            {"prune", "--data-dir", root3, "--yes", "--quiet"}, y1Out, y1Err);
        huixin::LearnConfig config3;
        config3.dir = root3;
        config3.enabled = true;
        huixin::GlobalLearner probe3(config3);
        const bool y1Ok =
            y1Code == kExitOk && y1Err.empty() &&
            y1Out ==
                "floor=0.0100\tbelow=1\tentries=2\tkept=1\nremoved=1\n" &&
            probe3.size() == 1 && probe3.find("pian", "片").has_value() &&
            !probe3.find("pian", "便").has_value();
        writeAll(weights3, rows);
        const int y2Code = invoke(
            {"prune", "--data-dir", root3, "--quiet", "--yes"}, y2Out, y2Err);
        huixin::LearnConfig config4;
        config4.dir = root3;
        config4.enabled = true;
        huixin::GlobalLearner probe4(config4);
        const bool y2Ok =
            y2Code == kExitOk && y2Err.empty() && y2Out == y1Out &&
            probe4.size() == 1 && probe4.find("pian", "片").has_value() &&
            !probe4.find("pian", "便").has_value();
        writeAll(weights3, rows);
        const int y3Code = invoke(
            {"prune", "--data-dir", root3, "--yes", "--floor", "0.01",
             "--quiet"},
            y3Out, y3Err);
        huixin::LearnConfig config5;
        config5.dir = root3;
        config5.enabled = true;
        huixin::GlobalLearner probe5(config5);
        const bool y3Ok =
            y3Code == kExitOk && y3Err.empty() && y3Out == y1Out &&
            probe5.size() == 1 && probe5.find("pian", "片").has_value() &&
            !probe5.find("pian", "便").has_value();
        const bool argsOk = rootArgsOk && y1Ok && y2Ok && y3Ok;
        harness.check("learn prune --quiet 参数面与 --json", argsOk,
                      q1Out + q2Out + q3Out + q4Out + jqOut + badErr +
                          y1Out + y2Out + y3Out);
    }

    // 82. --version --json 输出裸版本号单行 JSON 且不建目录
    {
        std::error_code txEc;
        const std::string probe = home + "/ver-probe";
        std::filesystem::create_directories(probe, txEc);
        const std::string conf = home + "/ver-conf";
        const std::string data = home + "/ver-data";
        const std::string self =
            std::filesystem::read_symlink("/proc/self/exe", txEc).string();
        const auto shellQuote = [](const std::string &text) {
            std::string quoted = "'";
            for (const char ch : text) {
                if (ch == '\'') {
                    quoted += "'\\''";
                } else {
                    quoted += ch;
                }
            }
            quoted += "'";
            return quoted;
        };
        int seq = 0;
        const auto runCli = [&](const std::string &args, std::string &outText,
                                std::string &errText, int &code) {
            const std::string tag = std::to_string(++seq);
            const std::string outFile = probe + "/out-" + tag;
            const std::string errFile = probe + "/err-" + tag;
            const std::string rcFile = probe + "/rc-" + tag;
            const std::string cmd =
                "env XDG_CONFIG_HOME=" + shellQuote(conf) +
                " XDG_DATA_HOME=" + shellQuote(data) + " " +
                shellQuote(self) + " " + args + " > " + shellQuote(outFile) +
                " 2> " + shellQuote(errFile) + "; echo $? > " +
                shellQuote(rcFile);
            if (self.empty() || std::system(cmd.c_str()) == -1) {
                return false;
            }
            const std::string rcText = readAll(rcFile);
            if (rcText.empty()) {
                return false;
            }
            code = std::atoi(rcText.c_str());
            outText = readAll(outFile);
            errText = readAll(errFile);
            return true;
        };
        const std::string ver = HUIXIN_VERSION;
        const std::string textLine = "huixin-settings " + ver + "\n";
        const std::string jsonLine = "{\"version\":\"" + ver + "\"}\n";
        bool ok = !self.empty();
        std::string detail;
        const auto expect = [&](const std::string &label,
                                const std::string &args, int wantCode,
                                const std::string &wantOut,
                                bool wantErrEmpty) {
            std::string outText;
            std::string errText;
            int code = -1;
            const bool ran = runCli(args, outText, errText, code);
            const bool pass = ran && code == wantCode &&
                              outText == wantOut &&
                              (wantErrEmpty ? errText.empty()
                                            : !errText.empty());
            if (!pass) {
                ok = false;
                detail += " " + label + ":rc=" + std::to_string(code) +
                          ",out=" + outText +
                          ",errlen=" + std::to_string(errText.size());
            }
        };
        expect("version", "--version", kExitOk, textLine, true);
        expect("version-json", "--version --json", kExitOk, jsonLine, true);
        expect("json-version", "--json --version", kExitOk, jsonLine, true);
        expect("version-json-quiet", "--version --json --quiet", kExitOk,
               jsonLine, true);
        expect("json-learn-list-version",
               "--json learn list --version", kExitOk, jsonLine, true);
        expect("version-json-eq", "--version --json=1", kExitOk, textLine,
               true);
        expect("version-eq", "--version=1", kExitUsage, "", false);
        if (std::filesystem::exists(conf) || std::filesystem::exists(data)) {
            ok = false;
            detail += " conf-or-data-created";
        }
        harness.check("--version --json 输出裸版本号单行 JSON 且不建目录", ok,
                      detail);
        std::filesystem::remove_all(probe, txEc);
        if (std::filesystem::exists(conf) || std::filesystem::exists(data)) {
            std::filesystem::remove_all(conf, txEc);
            std::filesystem::remove_all(data, txEc);
        }
    }

    std::filesystem::remove_all(home, ec);
    std::cout << "total=" << harness.total << " pass=" << harness.pass
              << " fail=" << harness.fail << '\n';
    return harness.fail == 0 ? kExitOk : kExitFail;
}

void usage(std::ostream &out) {
    out << "用法: huixin-settings <命令>\n"
           "  --version          打版本号（配合 --json 输出单行 JSON {\"version\":\"…\"}）\n"
           "  list [--quiet] [--json]\n"
           "  get <名称> [--json]\n"
           "  set <名称> <值> [--json]\n"
           "  reload [--json]\n"
           "  migrate --from <目录> [--to <数据根>] [--apply] [--json]\n"
           "  phrase list [--path <文件>] [--quiet] [--json]\n"
           "  phrase add <缩写> <内容> [--path <文件>] [--json]\n"
           "  phrase del <缩写> <内容> [--path <文件>] [--json]\n"
           "  phrase export <文件> [--path <文件>] [--json]\n"
           "  phrase import <文件> [--path <文件>] [--json]\n"
           "  learn 各子命令可加 --data-dir <目录>（缺省用运行时的数据目录）\n"
           "  learn list [--limit N] [--quiet] [--json]\n"
           "  learn stats [--quiet] [--json]（只读总览）\n"
           "  learn drop <缩写> <词> [--json]（删不到时退出码 4）\n"
           "  learn undo [--json]（回滚最近一条学习，栈空退出码 4）\n"
           "  learn history [--limit N] [--quiet] [--json]（看撤销栈，只读；第 1 条是下一次 undo 的对象）\n"
           "  learn export <文件> [--json]\n"
           "  learn import <文件> [--json]\n"
           "  learn reset [--yes] [--json]\n"
           "  learn doctor [--fix] [--limit N] [--quiet] [--json]\n"
           "  learn explain <缩写> [<词>] [--quiet] [--json]（查不到时退出码 4）\n"
           "  learn prune [--yes] [--floor F] [--quiet] [--json]（默认干跑，--yes 才删）\n"
           "  --selftest\n"
           "名称认 PageSize 与 page-size 两种写法。set 不自动 reload。\n"
           "learn list 只读数据根下的 learning/weights.tsv，不改盘；\n"
           "learn list --json 输出单行 JSON，含 entries、source、total；\n"
           "learn list --quiet 文本只输出汇总行 total=<n>；\n"
           "learn stats 给总条数、串数与前 5 个串，只读不写盘；\n"
           "learn stats --json 输出单行 JSON，含 path、entries、max、suppress、bad、patterns、top；\n"
           "learn stats --quiet 文本只输出一行汇总 entries=… max=… suppress=… bad=… patterns=…；\n"
           "learn history --json 输出单行 JSON，含 depth、rows；\n"
           "learn history --quiet 文本只输出一行汇总 depth=<n>；\n"
           "learn explain 按串摊开正向与抑制两张表，给了词就只看这一对；\n"
           "learn explain --json 输出单行 JSON，含 positive、pos、sup 或 target、visible；\n"
           "learn explain --quiet 文本只输出汇总行（pattern、positive），省略 P/S 明细行；\n"
           "  P 行是 learn list 能看到的正向条目，S 行只来自抑制表，\n"
           "learn doctor 列 conflict / truncated / mixed / bad 四档，\n"
           "每档最多 N 条明细（默认 10），只读不写盘；\n"
           "--fix 每档只删权重最低的一条（mixed 删抑制那条），立即落盘，\n"
           "输出 fixed=<n>，没问题时 fixed=0 且退出码 0。\n"
           "learn doctor --json 输出单行 JSON，含 conflict、truncated、mixed、bad 计数，rows（bucket、pattern、target、w、source）与 fixed；\n"
           "learn doctor --quiet 文本省略四档明细行，只保留 conflict/truncated/mixed/bad 计数；\n"
           "learn prune --json 输出单行 JSON，含 floor、below、entries、kept，rows（pattern、target、w、last）与 removed；\n"
           "learn prune --quiet 文本省略 D 明细行，只保留汇总行与 removed= 行；\n"
           "learn drop 删一条并立即写盘；learn export 导出全部学习数据，\n"
           "learn undo 回滚最近一条学习并立即写盘；\n"
           "learn import 按 (pattern, target) 合并导入，learn reset 清空。\n"
           "learn export --json 输出单行 JSON，含 entries 与 file；\n"
           "learn import --json 输出单行 JSON，含 added、merged、bad；\n"
           "learn reset --json 输出单行 JSON，含 removed；\n"
           "learn drop --json 输出单行 JSON，含 pattern、target、removed；\n"
           "learn undo --json 输出单行 JSON，含 found，成功时附 pattern、target、removed、w；\n"
           "phrase list --json 输出单行 JSON，含 entries、rows（key、text）；\n"
           "phrase list --quiet 文本只输出一行汇总 entries=<n>；\n"
           "phrase export --json 输出单行 JSON，含 entries 与 file；\n"
           "phrase import --json 输出单行 JSON，含 added、skipped、bad；\n"
           "phrase add --json 输出单行 JSON，含 key、text、added；\n"
           "phrase del --json 输出单行 JSON，含 key、text、removed；\n"
           "list --json 输出单行 JSON，含 entries、rows（key、value、default、tip）；\n"
           "list --quiet 文本只输出一行汇总 entries=<n>；\n"
           "get --json 输出单行 JSON，含 key、value；\n"
           "set --json 输出单行 JSON，含 key、value（写入后回读的规范值）；\n"
           "reload --json 输出单行 JSON，含 command（argv 数组）、reloaded；\n"
           "migrate --json 输出单行 JSON，含 choices、ngram、words、apply；\n"
           "phrase 各子命令可加 --path <文件>（缺省用配置目录下的 phrases.txt）；\n"
           "phrase export 写出头行 # huixin-phrases v1，phrase import\n"
           "按 (缩写, 内容) 合并导入，缺头行返回 2、不动短语表。\n"
           "学习数据根认 XDG_DATA_HOME 或 ~/.local/share，再拼 huixin。\n"
           "退出码: 0 成功，1 读写失败，2 用法错误，4 找不到条目\n";
}

int runPhrase(int argc, char **argv) {
    std::string explicitPath;
    bool hasPath = false;
    std::vector<std::string> rest;
    for (int i = 2; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--path") {
            if (i + 1 >= argc || argv[i + 1][0] == '\0') {
                std::cerr << "未知参数: --path\n";
                usage(std::cerr);
                return kExitUsage;
            }
            explicitPath = argv[++i];
            hasPath = true;
            continue;
        }
        if (arg.rfind("--path=", 0) == 0) {
            const std::string value = arg.substr(7);
            if (value.empty()) {
                std::cerr << "未知参数: --path\n";
                usage(std::cerr);
                return kExitUsage;
            }
            explicitPath = value;
            hasPath = true;
            continue;
        }
        rest.push_back(arg);
    }
    std::size_t cmdIndex = 0;
    bool leadingJson = false;
    while (cmdIndex < rest.size() && rest[cmdIndex] == "--json") {
        leadingJson = true;
        ++cmdIndex;
    }
    if (cmdIndex >= rest.size()) {
        usage(std::cerr);
        return kExitUsage;
    }
    const std::string command = rest[cmdIndex];
    std::string path;
    if (hasPath) {
        path = explicitPath;
    } else {
        path = huixin::defaultPhrasesPath();
        if (path.empty()) {
            std::cerr << "找不到用户配置目录\n";
            return kExitFail;
        }
    }
    if (command == "list") {
        bool json = leadingJson;
        bool quiet = false;
        for (std::size_t i = cmdIndex + 1; i < rest.size(); ++i) {
            const std::string &arg = rest[i];
            if (arg == "--json") {
                json = true;
                continue;
            }
            if (arg == "--quiet") {
                quiet = true;
                continue;
            }
            if (arg.rfind("--", 0) == 0) {
                std::cerr << "未知参数: " << arg << '\n';
                usage(std::cerr);
                return kExitUsage;
            }
            usage(std::cerr);
            return kExitUsage;
        }
        return phraseList(path, std::cout, std::cerr, json, quiet);
    }
    if (command == "add" || command == "del") {
        if (leadingJson) {
            usage(std::cerr);
            return kExitUsage;
        }
        bool json = false;
        std::vector<std::string> positional;
        for (std::size_t i = cmdIndex + 1; i < rest.size(); ++i) {
            const std::string &arg = rest[i];
            if (arg == "--json") {
                json = true;
                continue;
            }
            if (arg.rfind("--", 0) == 0) {
                std::cerr << "未知参数: " << arg << '\n';
                usage(std::cerr);
                return kExitUsage;
            }
            positional.push_back(arg);
        }
        if (positional.size() != 2) {
            usage(std::cerr);
            return kExitUsage;
        }
        if (command == "add") {
            return phraseAdd(path, positional[0], positional[1], std::cout,
                             std::cerr, json);
        }
        return phraseDel(path, positional[0], positional[1], std::cout,
                         std::cerr, json);
    }
    if (command == "export" || command == "import") {
        bool json = leadingJson;
        std::string file;
        int positional = 0;
        for (std::size_t i = cmdIndex + 1; i < rest.size(); ++i) {
            const std::string &arg = rest[i];
            if (arg == "--json") {
                json = true;
                continue;
            }
            if (arg.rfind("--", 0) == 0) {
                std::cerr << "未知参数: " << arg << '\n';
                usage(std::cerr);
                return kExitUsage;
            }
            ++positional;
            if (positional == 1) {
                file = arg;
            }
        }
        if (positional != 1) {
            usage(std::cerr);
            return kExitUsage;
        }
        if (command == "export") {
            return phraseExport(path, file, std::cout, std::cerr, json);
        }
        return phraseImport(path, file, std::cout, std::cerr, json);
    }
    usage(std::cerr);
    return kExitUsage;
}

} // namespace

int main(int argc, char **argv) {
    bool hasVersion = false;
    bool hasJson = false;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--version") {
            hasVersion = true;
        } else if (arg == "--json") {
            hasJson = true;
        }
    }
    if (hasVersion) {
        if (hasJson) {
            std::cout << "{\"version\":\"" << HUIXIN_VERSION << "\"}\n";
        } else {
            std::cout << "huixin-settings " << HUIXIN_VERSION << '\n';
        }
        return kExitOk;
    }
    if (argc < 2) {
        usage(std::cerr);
        return kExitUsage;
    }
    const std::string command = argv[1];
    if (command == "--help" || command == "-h") {
        usage(std::cout);
        return kExitOk;
    }
    if (command == "--selftest") {
        return selftest();
    }
    if (command == "list" || command == "get" || command == "set") {
        bool json = false;
        bool quiet = false;
        std::vector<std::string> positional;
        for (int i = 2; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--json") {
                json = true;
                continue;
            }
            if (command == "list" && arg == "--quiet") {
                quiet = true;
                continue;
            }
            if (arg.rfind("--", 0) == 0) {
                std::cerr << "未知参数: " << arg << '\n';
                usage(std::cerr);
                return kExitUsage;
            }
            positional.push_back(arg);
        }
        const std::size_t want = command == "list"
                                     ? 0
                                     : (command == "get" ? 1 : 2);
        if (positional.size() != want) {
            usage(std::cerr);
            return kExitUsage;
        }
        const std::string path = huixin::defaultConfigPath();
        if (path.empty()) {
            std::cerr << "找不到用户配置目录\n";
            return kExitFail;
        }
        if (command == "list") {
            return listConfig(path, std::cout, json, quiet);
        }
        if (command == "get") {
            return getConfig(path, positional[0], std::cout, std::cerr, json);
        }
        return setConfig(path, positional[0], positional[1], std::cout,
                         std::cerr, json);
    }
    if (command == "reload") {
        const bool json = argc == 3 && std::string(argv[2]) == "--json";
        if (argc != 2 && !json) {
            usage(std::cerr);
            return kExitUsage;
        }
        return reloadConfig(std::cout, std::cerr, json);
    }
    if (command == "phrase") {
        return runPhrase(argc, argv);
    }
    if (command == "learn") {
        return runLearn(argc, argv);
    }
    if (command == "migrate") {
        return runMigrateArgs(argc, argv);
    }
    usage(std::cerr);
    return kExitUsage;
}
