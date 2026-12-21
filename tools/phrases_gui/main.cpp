// huixin-phrases-gui：用户短语表图形编辑器。
// 只读写短语文件本身，不调用 fcitx5，也不发 D-Bus。

#include "single_instance.h"
#include "theme_palette.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QThread>
#include <QTimer>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QString>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>
#include <QWidget>

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

#include <unistd.h>

#ifndef HUIXIN_VERSION
#define HUIXIN_VERSION "0.0.0"
#endif

namespace {

using huixin::theme::Palette;
using huixin::theme::colorCss;

QString phrasesStyleSheet(const Palette &p) {
    const QString bg = colorCss(p.bg);
    const QString border = colorCss(p.border);
    const QString fg = colorCss(p.fg);
    const QString fgDim = colorCss(p.fgDim);
    const QString accent = colorCss(p.accent);
    const QString hlBg = colorCss(p.hlBg);
    const QString hover = colorCss(p.hover);
    const QString surface = colorCss(huixin::theme::surfaceColor(p));
    const QString subtle = colorCss(huixin::theme::subtleColor(p));
    const QString zebra = colorCss(huixin::theme::zebraColor(p));
    const QString inputBg =
        colorCss(p.light ? huixin::theme::mixRgb(p.bg, QColor(Qt::white), 0.72)
                         : huixin::theme::mixRgb(p.bg, p.fg, 0.05));
    const QString pressed = colorCss(
        p.light ? huixin::theme::mixRgb(p.bg, p.fg, 0.16)
                : huixin::theme::mixRgb(p.bg, p.fg, 0.18));
    return QStringLiteral(R"(
QWidget { background: %1; color: %3; font-size: 13px; }
QLabel { background: transparent; }
QLineEdit {
    background: %9; color: %3; border: 1px solid %2;
    border-radius: 5px; padding: 4px;
    selection-background-color: %6; selection-color: %3;
}
QPushButton {
    background: %11; color: %3; border: 1px solid %2;
    border-radius: 6px; padding: 6px 12px;
}
QPushButton:hover { background: %7; }
QPushButton:pressed { background: %8; }
QPushButton:disabled { color: %4; }
QLineEdit:focus, QPushButton:focus { border: 1px solid %5; }
QTableWidget {
    background: %10; alternate-background-color: %12;
    gridline-color: %11; border: 1px solid %2; border-radius: 8px;
    color: %3;
    selection-background-color: %6; selection-color: %3;
}
QTableWidget::item { padding: 4px; }
QTableWidget::item:selected { background: %6; color: %3; }
QHeaderView::section {
    background: %11; color: %3; border: none;
    border-bottom: 1px solid %2; padding: 4px;
}
)")
        .arg(bg)
        .arg(border)
        .arg(fg)
        .arg(fgDim)
        .arg(accent)
        .arg(hlBg)
        .arg(hover)
        .arg(pressed)
        .arg(inputBg)
        .arg(surface)
        .arg(subtle)
        .arg(zebra);
}

constexpr int kExitOk = 0;
constexpr int kExitFail = 1;
constexpr int kExitUsage = 2;

constexpr const char *kExportHeader = "# huixin-phrases v1";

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

/// 与 src/core/phrase_table.cpp 同口径：先找制表符，再找首个空白。
enum class LineKind { Skip, Bad, Entry };

LineKind parsePhraseLine(std::string_view line, std::string &code,
                         std::string &phrase) {
    const std::string_view trimmed = trim(line);
    if (trimmed.empty() || trimmed.front() == '#') {
        return LineKind::Skip;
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
        return LineKind::Bad;
    }
    const std::string_view left = trim(trimmed.substr(0, split));
    const std::string_view right = trim(trimmed.substr(split + 1));
    if (left.empty() || right.empty()) {
        return LineKind::Bad;
    }
    code.assign(left);
    phrase.assign(right);
    return LineKind::Entry;
}

struct Document {
    std::vector<std::string> lines;
    bool finalNewline = true;
    bool exists = false;
};

struct Entry {
    std::size_t lineIndex = 0;
    std::string code;
    std::string phrase;
};

/// 只看会写入文件的内容；exists 不算改动。
bool sameContent(const Document &a, const Document &b) {
    return a.finalNewline == b.finalNewline && a.lines == b.lines;
}

std::string defaultPhrasesPath() {
    const char *xdg = std::getenv("XDG_CONFIG_HOME");
    if (xdg && *xdg) {
        return (std::filesystem::path(xdg) / "huixin" / "phrases.txt").string();
    }
    const char *home = std::getenv("HOME");
    if (home && *home) {
        return (std::filesystem::path(home) / ".config" / "huixin" /
                "phrases.txt")
            .string();
    }
    return {};
}

bool readWholeFile(const std::string &path, std::string &content,
                   std::string &reason) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        reason = "打不开: " + path;
        return false;
    }
    content.assign(std::istreambuf_iterator<char>(in),
                   std::istreambuf_iterator<char>());
    if (!in.good() && !in.eof()) {
        reason = "读不了: " + path;
        return false;
    }
    return true;
}

bool loadDocument(const std::string &path, Document &doc, std::string &reason) {
    doc = Document();
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) {
        return true;
    }
    doc.exists = true;
    std::string content;
    if (!readWholeFile(path, content, reason)) {
        return false;
    }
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

std::vector<Entry> collectEntries(const Document &doc) {
    std::vector<Entry> out;
    for (std::size_t i = 0; i < doc.lines.size(); ++i) {
        Entry entry;
        if (parsePhraseLine(doc.lines[i], entry.code, entry.phrase) ==
            LineKind::Entry) {
            entry.lineIndex = i;
            out.push_back(std::move(entry));
        }
    }
    return out;
}

bool validateEntryFields(std::string_view code, std::string_view phrase,
                         std::string &reason) {
    if (phrase.empty()) {
        reason = "短语不能为空";
        return false;
    }
    if (code.empty()) {
        reason = "编码不能为空";
        return false;
    }
    if (code.front() == '#') {
        reason = "编码不能以 # 开头";
        return false;
    }
    for (const char ch : code) {
        if (isBlankChar(ch)) {
            reason = "编码不能含空白: " + std::string(code);
            return false;
        }
    }
    for (const char ch : phrase) {
        if (ch == '\n' || ch == '\r') {
            reason = "短语不能含换行";
            return false;
        }
    }
    return true;
}

/// 空短语、空编码、重复编码都会让整个保存失败，盘上一个字节都不动。
bool validateDocument(const Document &doc, std::string &reason) {
    std::unordered_set<std::string> seen;
    for (std::size_t i = 0; i < doc.lines.size(); ++i) {
        std::string code;
        std::string phrase;
        const LineKind kind = parsePhraseLine(doc.lines[i], code, phrase);
        if (kind == LineKind::Skip) {
            continue;
        }
        if (kind == LineKind::Bad) {
            reason = "第 " + std::to_string(i + 1) + " 行格式不对";
            return false;
        }
        if (!validateEntryFields(code, phrase, reason)) {
            reason = "第 " + std::to_string(i + 1) + " 行: " + reason;
            return false;
        }
        if (!seen.insert(code).second) {
            reason = "编码重复: " + code;
            return false;
        }
    }
    return true;
}

/// 临时文件 + rename 原子替换；target 已存在时先留一代 .bak。
bool writeBytesAtomic(const std::string &path, const std::string &content,
                      bool keepBackup, std::string &reason) {
    if (path.empty()) {
        reason = "路径为空";
        return false;
    }
    const std::filesystem::path target(path);
    if (!target.parent_path().empty()) {
        std::error_code ec;
        std::filesystem::create_directories(target.parent_path(), ec);
        if (ec) {
            reason = "建不了目录: " + target.parent_path().string();
            return false;
        }
    }
    const std::string tmp =
        path + ".tmp." + std::to_string(static_cast<long long>(::getpid()));
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) {
            reason = "写不了临时文件: " + tmp;
            return false;
        }
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        out.flush();
        if (!out) {
            out.close();
            std::error_code ec;
            std::filesystem::remove(tmp, ec);
            reason = "写临时文件失败: " + tmp;
            return false;
        }
    }
    std::error_code ec;
    if (keepBackup && std::filesystem::exists(target, ec)) {
        const std::string backup = path + ".bak";
        std::error_code copyEc;
        std::filesystem::copy_file(target, backup,
                                   std::filesystem::copy_options::overwrite_existing,
                                   copyEc);
        if (copyEc) {
            std::filesystem::remove(tmp, ec);
            reason = "写备份失败: " + backup;
            return false;
        }
    }
    std::filesystem::rename(tmp, target, ec);
    if (ec) {
        std::error_code ignored;
        std::filesystem::remove(tmp, ignored);
        reason = "改名失败: " + path + ": " + ec.message();
        return false;
    }
    return true;
}

bool saveDocument(const std::string &path, const Document &doc,
                  std::string &reason) {
    if (!validateDocument(doc, reason)) {
        return false;
    }
    std::string content;
    for (std::size_t i = 0; i < doc.lines.size(); ++i) {
        content += doc.lines[i];
        if (i + 1 < doc.lines.size() || doc.finalNewline) {
            content.push_back('\n');
        }
    }
    return writeBytesAtomic(path, content, true, reason);
}

struct Options {
    std::string path;
    bool hasPath = false;
    bool help = false;
    bool version = false;
    bool selftest = false;
};

/// 版本预扫：只认精确字面量 --version 与 --json。
/// 返回 >=0 表示已处理完、直接作为退出码；返回 -1 交给正常参数解析。
int handleVersionArgs(int argc, const char *const *argv, std::ostream &out) {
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
    if (!hasVersion) {
        return -1;
    }
    if (hasJson) {
        out << "{\"version\":\"" << HUIXIN_VERSION << "\"}\n";
    } else {
        out << "huixin-phrases-gui " << HUIXIN_VERSION << '\n';
    }
    return kExitOk;
}

void usage(std::ostream &out) {
    out << "用法: huixin-phrases-gui [--path <文件>] [--selftest]\n"
           "  --path <文件>  读写指定短语文件，缺省用配置目录下的 huixin/phrases.txt\n"
           "  --selftest     不开窗，验读写往返、坏行拒绝与 --path 生效\n"
           "  --version      打版本号（配合 --json 输出单行 JSON {\"version\":\"…\"}）\n"
           "  -h, --help     显示本帮助\n"
           "退出码: 0 成功，1 读写或自检失败，2 用法错误\n";
}

bool parseArgs(int argc, const char *const *argv, Options &opt,
               std::string &err) {
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--path") {
            if (i + 1 >= argc || argv[i + 1][0] == '\0') {
                err = "未知参数: --path（缺值）\n";
                return false;
            }
            opt.path = argv[++i];
            opt.hasPath = true;
            continue;
        }
        if (arg.rfind("--path=", 0) == 0) {
            const std::string value = arg.substr(7);
            if (value.empty()) {
                err = "未知参数: --path（空值）\n";
                return false;
            }
            opt.path = value;
            opt.hasPath = true;
            continue;
        }
        if (arg == "--selftest") {
            opt.selftest = true;
            continue;
        }
        if (arg == "--help" || arg == "-h") {
            opt.help = true;
            continue;
        }
        if (arg == "--version") {
            opt.version = true;
            continue;
        }
        err = "未知参数: " + arg + "\n";
        return false;
    }
    return true;
}

std::string resolvePath(const Options &opt) {
    if (opt.hasPath) {
        return opt.path;
    }
    return defaultPhrasesPath();
}

std::string makeTempDir() {
    const char *dir = std::getenv("TMPDIR");
    const std::string prefix = (dir && *dir) ? std::string(dir) : "/tmp";
    std::string pattern = prefix + "/huixin-phrases-gui-XXXXXX";
    std::vector<char> buffer(pattern.begin(), pattern.end());
    buffer.push_back('\0');
    char *made = ::mkdtemp(buffer.data());
    return made ? std::string(made) : std::string();
}

bool writeRaw(const std::string &path, const std::string &content) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        return false;
    }
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
    return static_cast<bool>(out);
}

int runSelftest() {
    int total = 0;
    int pass = 0;
    int fail = 0;
    auto check = [&](const char *name, bool ok, const std::string &detail) {
        ++total;
        if (ok) {
            ++pass;
            std::cout << "PASS " << name << " " << detail << "\n";
        } else {
            ++fail;
            std::cout << "FAIL " << name << " " << detail << "\n";
        }
    };

    const std::string dir = makeTempDir();
    if (dir.empty()) {
        check("temp-dir", false, "建不了临时目录");
        std::cout << "total=" << total << " pass=" << pass << " fail=" << fail
                  << "\n";
        return kExitFail;
    }

    // 1. 读写往返字节一致：带注释的文件经加载再原子保存后逐字节相同。
    {
        const std::string content =
            "# 注释\nwechat\t微信\nmail\tme@example.com\n\n";
        const std::string src = dir + "/roundtrip-src.txt";
        const std::string dst1 = dir + "/roundtrip-dst1.txt";
        const std::string dst2 = dir + "/roundtrip-dst2.txt";
        std::string reason;
        Document doc;
        Document reloaded;
        std::string got1;
        std::string got2;
        const bool ok = writeRaw(src, content) &&
                        loadDocument(src, doc, reason) &&
                        saveDocument(dst1, doc, reason) &&
                        readWholeFile(dst1, got1, reason) && got1 == content &&
                        loadDocument(dst1, reloaded, reason) &&
                        saveDocument(dst2, reloaded, reason) &&
                        readWholeFile(dst2, got2, reason) && got2 == content;
        check("roundtrip", ok,
              ok ? "bytes=" + std::to_string(content.size())
                 : "详情=" + reason);
    }

    // 2. 坏行被拒绝并保留原文件：重复编码与空短语都不落盘。
    {
        const std::string original = "wechat\t微信\n";
        const std::string target = dir + "/bad.txt";
        std::string reason;
        bool rejected = false;
        if (writeRaw(target, original)) {
            std::string loadReason;
            Document doc;
            if (loadDocument(target, doc, loadReason)) {
                Document dup = doc;
                dup.lines.push_back("wechat\t微信号");
                dup.finalNewline = true;
                std::string reason1;
                const bool ok1 =
                    !validateDocument(dup, reason1) && !reason1.empty();
                Document emptyPhrase = doc;
                emptyPhrase.lines.push_back("mail\t");
                emptyPhrase.finalNewline = true;
                std::string reason2;
                const bool ok2 =
                    !validateDocument(emptyPhrase, reason2) && !reason2.empty();
                std::string saveReason;
                const bool saveRejected =
                    !saveDocument(target, dup, saveReason);
                std::string got;
                std::string readReason;
                rejected = ok1 && ok2 && saveRejected &&
                           readWholeFile(target, got, readReason) &&
                           got == original;
                reason = rejected ? "原文件保留"
                                  : "坏行未被拒绝或原文件被改";
            } else {
                reason = loadReason;
            }
        } else {
            reason = "写夹具失败";
        }
        check("reject-bad-line", rejected, reason);
    }

    // 3. --path 生效：显式路径优先于默认路径，并真能写到该路径。
    {
        const std::string explicitPath = dir + "/explicit.txt";
        const char *argv1[] = {"huixin-phrases-gui", "--path",
                               explicitPath.c_str()};
        const std::string eqArg = "--path=" + explicitPath;
        const char *argv2[] = {"huixin-phrases-gui", eqArg.c_str()};
        Options opt1;
        Options opt2;
        std::string err1;
        std::string err2;
        const bool parsed =
            parseArgs(3, argv1, opt1, err1) && opt1.hasPath &&
            resolvePath(opt1) == explicitPath && parseArgs(2, argv2, opt2, err2) &&
            opt2.hasPath && resolvePath(opt2) == explicitPath;

        const std::string cfgBase = dir + "/cfg";
        const char *oldXdg = std::getenv("XDG_CONFIG_HOME");
        const std::string oldXdgValue = oldXdg ? oldXdg : "";
        const bool hadXdg = oldXdg != nullptr;
        ::setenv("XDG_CONFIG_HOME", cfgBase.c_str(), 1);
        Options defaultOpt;
        std::string defaultErr;
        const char *noArgs[] = {"huixin-phrases-gui"};
        const bool defaultOk = parseArgs(1, noArgs, defaultOpt, defaultErr) &&
                               resolvePath(defaultOpt) ==
                                   cfgBase + "/huixin/phrases.txt";
        if (hadXdg) {
            ::setenv("XDG_CONFIG_HOME", oldXdgValue.c_str(), 1);
        } else {
            ::unsetenv("XDG_CONFIG_HOME");
        }

        Document doc;
        doc.lines.push_back("demo\t示例");
        doc.finalNewline = true;
        std::string reason;
        const bool saved =
            saveDocument(explicitPath, doc, reason);
        std::string got;
        const bool wrote = saved && readWholeFile(explicitPath, got, reason) &&
                           got == "demo\t示例\n";
        const bool pathOk = parsed && defaultOk && wrote;
        check("path-option", pathOk,
              pathOk ? "显式路径与缺省路径均生效"
                     : "详情=" + (err1 + err2 + reason));
    }

    // 4. --version --json 与 --json --version：预扫输出裸版本号单行 JSON。
    {
        const std::string jsonLine =
            std::string("{\"version\":\"") + HUIXIN_VERSION + "\"}\n";
        std::ostringstream out1;
        std::ostringstream out2;
        const char *argv1[] = {"huixin-phrases-gui", "--version", "--json"};
        const char *argv2[] = {"huixin-phrases-gui", "--json", "--version"};
        const int rc1 = handleVersionArgs(3, argv1, out1);
        const int rc2 = handleVersionArgs(3, argv2, out2);
        const bool ok = rc1 == kExitOk && out1.str() == jsonLine &&
                        rc2 == kExitOk && out2.str() == jsonLine;
        check("version-json", ok,
              ok ? "单行 JSON"
                 : "rc=" + std::to_string(rc1) + "/" + std::to_string(rc2));
    }

    // 5. --version --json=1：--json=1 不算精确 --json，仍打文本。
    {
        const std::string textLine =
            std::string("huixin-phrases-gui ") + HUIXIN_VERSION + "\n";
        std::ostringstream out;
        const char *argv[] = {"huixin-phrases-gui", "--version", "--json=1"};
        const int rc = handleVersionArgs(3, argv, out);
        const bool ok = rc == kExitOk && out.str() == textLine;
        check("version-json-eq", ok,
              ok ? "仍打文本" : "rc=" + std::to_string(rc));
    }

    // 6. 保存按钮门控：未改动不算脏，改一行或换行尾就算脏。
    {
        Document base;
        base.lines = {"demo\t示例"};
        base.finalNewline = true;
        Document same = base;
        same.exists = true;
        Document edited = base;
        edited.lines[0] = "demo\t改过";
        Document tail = base;
        tail.finalNewline = false;
        const bool ok = sameContent(base, same) &&
                        !sameContent(base, edited) &&
                        !sameContent(base, tail);
        check("dirty-gate", ok,
              ok ? "未改动不脏，改动后才点亮保存"
                 : "dirty 判定不符");
    }

    // 6.5 主题调色板生成 QSS：六套主题都有配色，含表格/按钮/底色。
    {
        const char *themes[] = {"huixin", "huixin-ink", "huixin-ivory",
                                "huixin-contrast", "huixin-fresh",
                                "huixin-neon"};
        bool paletteOk = true;
        int count = 0;
        for (const char *theme : themes) {
            const Palette p =
                huixin::theme::paletteForTheme(QString::fromLatin1(theme));
            const QString qss = phrasesStyleSheet(p);
            const bool ok = !p.isFallback && p.bg.isValid() &&
                            qss.contains(colorCss(p.bg)) &&
                            qss.contains(colorCss(p.fg)) &&
                            qss.contains(colorCss(p.accent)) &&
                            qss.contains(QStringLiteral("QTableWidget")) &&
                            qss.contains(QStringLiteral("QPushButton"));
            if (ok) {
                ++count;
            }
            paletteOk = paletteOk && ok;
        }
        const QString huixinQss = phrasesStyleSheet(
            huixin::theme::paletteForTheme(QStringLiteral("huixin")));
        const QString neonQss = phrasesStyleSheet(
            huixin::theme::paletteForTheme(QStringLiteral("huixin-neon")));
        paletteOk = paletteOk &&
                    huixinQss.contains(QStringLiteral("#F4EEE2")) &&
                    huixinQss.contains(QStringLiteral("#1C2430")) &&
                    neonQss.contains(QStringLiteral("#0B1020")) &&
                    neonQss.contains(QStringLiteral("#2CF2FF"));
        check("palette", paletteOk,
              "themes=" + std::to_string(count) + "/6");
    }

    // 7. 单独 --json：预扫未处理，parseArgs 仍报未知参数。
    {
        std::ostringstream out;
        const char *argv[] = {"huixin-phrases-gui", "--json"};
        const int rc = handleVersionArgs(2, argv, out);
        Options opt;
        std::string err;
        const bool parsed = parseArgs(2, argv, opt, err);
        const bool ok = rc < 0 && out.str().empty() && !parsed &&
                        err == "未知参数: --json\n";
        check("json-alone", ok,
              ok ? "未处理且报未知参数"
                 : "rc=" + std::to_string(rc) + " err=" + err);
    }

    // 8. 单实例：第二实例只发 raise 请求，退出后清掉 socket/lock。
    {
        bool secondExits = false;
        bool raiseRequested = false;
        bool cleanupOk = false;
        bool secondWindowCreated = false;
        int raiseCalls = 0;
        {
            static int qtArgc = 1;
            static char arg0[] = "huixin-phrases-gui";
            static char *qtArgv[] = {arg0, nullptr};
            QCoreApplication app(qtArgc, qtArgv);
            const std::string socketPath = dir + "/phrases-instance.sock";
            const std::string lockPath = dir + "/phrases-instance.lock";
            {
                huixin::SingleInstanceGuard primary(
                    QString::fromStdString(socketPath),
                    QString::fromStdString(lockPath));
                QString instanceError;
                const auto firstResult = primary.acquire(&instanceError);
                primary.setRaiseHandler([&raiseRequested, &raiseCalls] {
                    raiseRequested = true;
                    ++raiseCalls;
                });
                huixin::SingleInstanceGuard second(
                    QString::fromStdString(socketPath),
                    QString::fromStdString(lockPath));
                const auto secondResult = second.acquire(&instanceError);
                if (secondResult ==
                    huixin::SingleInstanceGuard::AcquireResult::Primary) {
                    secondWindowCreated = true;
                }
                const bool notified =
                    secondResult ==
                        huixin::SingleInstanceGuard::AcquireResult::Existing &&
                    second.notifyExisting(&instanceError);
                QElapsedTimer timer;
                timer.start();
                while (raiseCalls == 0 && timer.elapsed() < 2000) {
                    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
                    QThread::msleep(5);
                }
                secondExits =
                    firstResult ==
                        huixin::SingleInstanceGuard::AcquireResult::Primary &&
                    secondResult ==
                        huixin::SingleInstanceGuard::AcquireResult::Existing &&
                    !secondWindowCreated && !second.isPrimary() && notified;
            }
            const bool socketGone = !QFileInfo::exists(
                QString::fromStdString(socketPath));
            const bool lockGone = !QFileInfo::exists(
                QString::fromStdString(lockPath));
            huixin::SingleInstanceGuard again(
                QString::fromStdString(socketPath),
                QString::fromStdString(lockPath));
            QString instanceError;
            const bool reacquired =
                again.acquire(&instanceError) ==
                huixin::SingleInstanceGuard::AcquireResult::Primary;
            cleanupOk = socketGone && lockGone && reacquired;
        }
        check("phrases-single-instance-second-exits", secondExits,
              secondExits ? "created=0" : "第二实例判定不符");
        check("phrases-single-instance-raise-requested",
              raiseRequested && raiseCalls >= 1,
              raiseRequested ? "raiseRequested=1" : "未收到 raise 请求");
        check("phrases-single-instance-cleanup", cleanupOk,
              cleanupOk ? "socket=0 lock=0 reacquire=1"
                        : "清理或再次获取失败");
    }

    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::cout << "total=" << total << " pass=" << pass << " fail=" << fail
              << "\n";
    return fail == 0 ? kExitOk : kExitFail;
}

class PhraseWindow : public QWidget {
public:
    explicit PhraseWindow(std::string path, QWidget *parent = nullptr)
        : QWidget(parent), path_(std::move(path)) {
        currentTheme_ = huixin::theme::readConfiguredTheme(
            huixin::theme::classicUiConfigPath());
        palette_ = huixin::theme::paletteForTheme(currentTheme_);
        buildUi();
        setStyleSheet(phrasesStyleSheet(palette_));
        setupThemeWatcher();
        reloadFromDisk();
    }

    bool applyConfiguredTheme() {
        const QString theme = huixin::theme::readConfiguredTheme(
            huixin::theme::classicUiConfigPath());
        if (theme == currentTheme_) {
            return false;
        }
        currentTheme_ = theme;
        palette_ = huixin::theme::paletteForTheme(theme);
        setStyleSheet(phrasesStyleSheet(palette_));
        if (hint_) {
            setHint(hint_->text(), hintError_);
        }
        return true;
    }

    QString currentTheme() const { return currentTheme_; }

    /// 已有实例收到 raise 请求时调用；也供自检断言 raiseRequested。
    void raiseToFront() {
        raiseRequested = true;
        huixin::bringWindowToFront(this);
    }

    bool raiseRequested = false;

private:
    void buildUi() {
        setWindowTitle(QStringLiteral("会心短语编辑器"));
        auto *layout = new QVBoxLayout(this);

        auto *form = new QHBoxLayout;
        phraseEdit_ = new QLineEdit(this);
        phraseEdit_->setPlaceholderText(QStringLiteral("短语内容"));
        codeEdit_ = new QLineEdit(this);
        codeEdit_->setPlaceholderText(QStringLiteral("编码（缩写）"));
        weightEdit_ = new QLineEdit(QStringLiteral("1"), this);
        weightEdit_->setPlaceholderText(QStringLiteral("权重"));
        weightEdit_->setToolTip(
            QStringLiteral("权重仅作界面校验，短语表为两列格式，不写入文件"));
        form->addWidget(new QLabel(QStringLiteral("短语"), this));
        form->addWidget(phraseEdit_, 2);
        form->addWidget(new QLabel(QStringLiteral("编码"), this));
        form->addWidget(codeEdit_, 1);
        form->addWidget(new QLabel(QStringLiteral("权重"), this));
        form->addWidget(weightEdit_, 1);
        layout->addLayout(form);

        auto *buttons = new QHBoxLayout;
        auto *addButton = new QPushButton(QStringLiteral("添加"), this);
        auto *delButton = new QPushButton(QStringLiteral("删除"), this);
        saveButton_ = new QPushButton(QStringLiteral("保存"), this);
        saveButton_->setEnabled(false);
        auto *importButton = new QPushButton(QStringLiteral("导入"), this);
        auto *exportButton = new QPushButton(QStringLiteral("导出"), this);
        buttons->addWidget(addButton);
        buttons->addWidget(delButton);
        buttons->addWidget(saveButton_);
        buttons->addStretch();
        buttons->addWidget(importButton);
        buttons->addWidget(exportButton);
        layout->addLayout(buttons);

        table_ = new QTableWidget(0, 2, this);
        table_->setHorizontalHeaderLabels(
            {QStringLiteral("短语"), QStringLiteral("编码")});
        table_->horizontalHeader()->setSectionResizeMode(
            0, QHeaderView::Stretch);
        table_->horizontalHeader()->setSectionResizeMode(
            1, QHeaderView::ResizeToContents);
        table_->verticalHeader()->setVisible(false);
        table_->setSelectionBehavior(QAbstractItemView::SelectRows);
        table_->setSelectionMode(QAbstractItemView::SingleSelection);
        table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        layout->addWidget(table_, 1);

        hint_ = new QLabel(this);
        hint_->setWordWrap(true);
        layout->addWidget(hint_);

        pathLabel_ = new QLabel(QString::fromStdString(path_), this);
        pathLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
        layout->addWidget(pathLabel_);

        connect(addButton, &QPushButton::clicked, this,
                [this] { onAdd(); });
        connect(delButton, &QPushButton::clicked, this,
                [this] { onDelete(); });
        connect(saveButton_, &QPushButton::clicked, this,
                [this] { onSave(); });
        connect(importButton, &QPushButton::clicked, this,
                [this] { onImport(); });
        connect(exportButton, &QPushButton::clicked, this,
                [this] { onExport(); });
        connect(table_, &QTableWidget::itemSelectionChanged, this,
                [this] { onSelectionChanged(); });

        resize(680, 440);
    }

    void setHint(const QString &text, bool error) {
        hintError_ = error;
        const QColor color =
            error ? huixin::theme::dangerColor(palette_) : palette_.fgDim;
        hint_->setStyleSheet(QStringLiteral("color: ") + colorCss(color) +
                             QLatin1Char(';'));
        hint_->setText(text);
    }

    void updateSaveButton() {
        if (saveButton_) {
            saveButton_->setEnabled(!sameContent(saved_, doc_));
        }
    }

    void reloadFromDisk() {
        doc_ = Document();
        std::string reason;
        if (!loadDocument(path_, doc_, reason)) {
            setHint(QString::fromStdString(reason), true);
            refreshTable();
            saved_ = doc_;
            updateSaveButton();
            return;
        }
        saved_ = doc_;
        refreshTable();
        updateSaveButton();
    }

    void refreshTable() {
        entries_ = collectEntries(doc_);
        table_->setRowCount(static_cast<int>(entries_.size()));
        for (int row = 0; row < static_cast<int>(entries_.size()); ++row) {
            const Entry &entry = entries_[static_cast<std::size_t>(row)];
            table_->setItem(
                row, 0,
                new QTableWidgetItem(QString::fromStdString(entry.phrase)));
            table_->setItem(
                row, 1,
                new QTableWidgetItem(QString::fromStdString(entry.code)));
        }
        table_->clearSelection();
        table_->setCurrentCell(-1, -1);
    }

    void onSelectionChanged() {
        const int row = table_->currentRow();
        if (row < 0 || row >= static_cast<int>(entries_.size())) {
            return;
        }
        const Entry &entry = entries_[static_cast<std::size_t>(row)];
        phraseEdit_->setText(QString::fromStdString(entry.phrase));
        codeEdit_->setText(QString::fromStdString(entry.code));
        weightEdit_->setText(QStringLiteral("1"));
    }

    bool checkInputs(std::string &phrase, std::string &code,
                     std::string &reason) const {
        const QString phraseText = phraseEdit_->text().trimmed();
        const QString codeText = codeEdit_->text().trimmed();
        const QString weightText = weightEdit_->text().trimmed();
        if (phraseText.isEmpty()) {
            reason = "短语不能为空";
            return false;
        }
        if (codeText.isEmpty()) {
            reason = "编码不能为空";
            return false;
        }
        if (!weightText.isEmpty()) {
            bool okInt = false;
            const int weight = weightText.toInt(&okInt);
            if (!okInt || weight <= 0) {
                reason = "权重必须是正整数";
                return false;
            }
        }
        phrase = phraseText.toUtf8().toStdString();
        code = codeText.toUtf8().toStdString();
        return validateEntryFields(code, phrase, reason);
    }

    void onAdd() {
        std::string phrase;
        std::string code;
        std::string reason;
        if (!checkInputs(phrase, code, reason)) {
            setHint(QString::fromStdString("未添加: " + reason), true);
            return;
        }
        const int selectedRow = table_->currentRow();
        const bool editing = selectedRow >= 0 &&
                             selectedRow < static_cast<int>(entries_.size());
        for (std::size_t i = 0; i < entries_.size(); ++i) {
            if (editing && static_cast<int>(i) == selectedRow) {
                continue;
            }
            if (entries_[i].code == code) {
                setHint(QString::fromStdString("编码重复: " + code), true);
                return;
            }
        }
        Document candidate = doc_;
        if (editing) {
            const std::size_t lineIndex =
                entries_[static_cast<std::size_t>(selectedRow)].lineIndex;
            candidate.lines[lineIndex] = code + "\t" + phrase;
        } else {
            candidate.lines.push_back(code + "\t" + phrase);
            candidate.finalNewline = true;
        }
        if (!validateDocument(candidate, reason)) {
            setHint(QString::fromStdString("未添加: " + reason), true);
            return;
        }
        doc_ = std::move(candidate);
        refreshTable();
        updateSaveButton();
        phraseEdit_->clear();
        codeEdit_->clear();
        setHint(editing ? QStringLiteral("已修改，点保存写入文件")
                        : QStringLiteral("已添加，点保存写入文件"),
                false);
    }

    void onDelete() {
        const int row = table_->currentRow();
        if (row < 0 || row >= static_cast<int>(entries_.size())) {
            setHint(QStringLiteral("先选中一行再删除"), true);
            return;
        }
        const std::size_t lineIndex =
            entries_[static_cast<std::size_t>(row)].lineIndex;
        doc_.lines.erase(doc_.lines.begin() +
                         static_cast<std::ptrdiff_t>(lineIndex));
        refreshTable();
        updateSaveButton();
        setHint(QStringLiteral("已删除，点保存写入文件"), false);
    }

    void onSave() {
        std::string reason;
        if (!validateDocument(doc_, reason)) {
            setHint(QString::fromStdString("未写入: " + reason), true);
            return;
        }
        if (!saveDocument(path_, doc_, reason)) {
            setHint(QString::fromStdString("保存失败: " + reason), true);
            return;
        }
        doc_.exists = true;
        saved_ = doc_;
        updateSaveButton();
        setHint(QStringLiteral("已保存 %1 条").arg(static_cast<int>(entries_.size())), false);
    }

    void onImport() {
        const QString file = QFileDialog::getOpenFileName(
            this, QStringLiteral("导入短语"), QString(),
            QStringLiteral("短语文件 (*.txt);;所有文件 (*)"));
        if (file.isEmpty()) {
            return;
        }
        std::string reason;
        Document incoming;
        if (!loadDocument(file.toUtf8().toStdString(), incoming, reason)) {
            setHint(QString::fromStdString("导入失败: " + reason), true);
            return;
        }
        std::unordered_set<std::string> presentCodes;
        std::unordered_set<std::string> presentPairs;
        for (const auto &entry : entries_) {
            presentCodes.insert(entry.code);
            presentPairs.insert(entry.code + "\t" + entry.phrase);
        }
        Document candidate = doc_;
        std::size_t added = 0;
        std::size_t skipped = 0;
        std::size_t bad = 0;
        for (const std::string &line : incoming.lines) {
            std::string code;
            std::string phrase;
            const LineKind kind = parsePhraseLine(line, code, phrase);
            if (kind == LineKind::Skip) {
                continue;
            }
            std::string fieldReason;
            if (kind == LineKind::Bad ||
                !validateEntryFields(code, phrase, fieldReason)) {
                ++bad;
                continue;
            }
            const std::string pair = code + "\t" + phrase;
            if (presentCodes.count(code) != 0 ||
                presentPairs.count(pair) != 0) {
                ++skipped;
                continue;
            }
            candidate.lines.push_back(pair);
            candidate.finalNewline = true;
            presentCodes.insert(code);
            presentPairs.insert(pair);
            ++added;
        }
        if (added > 0) {
            doc_ = std::move(candidate);
            refreshTable();
            updateSaveButton();
        }
        setHint(QStringLiteral("导入: 新增 %1 跳过 %2 坏行 %3，点保存写入文件")
                    .arg(static_cast<int>(added))
                    .arg(static_cast<int>(skipped))
                    .arg(static_cast<int>(bad)),
                bad > 0);
    }

    void onExport() {
        const QString file = QFileDialog::getSaveFileName(
            this, QStringLiteral("导出短语"), QStringLiteral("phrases.txt"),
            QStringLiteral("短语文件 (*.txt);;所有文件 (*)"));
        if (file.isEmpty()) {
            return;
        }
        std::string content = std::string(kExportHeader) + "\n";
        for (const auto &entry : entries_) {
            content += entry.code + "\t" + entry.phrase + "\n";
        }
        std::string reason;
        if (!writeBytesAtomic(file.toUtf8().toStdString(), content, false,
                              reason)) {
            setHint(QString::fromStdString("导出失败: " + reason), true);
            return;
        }
        setHint(QStringLiteral("已导出 %1 条").arg(static_cast<int>(entries_.size())), false);
    }

    void watchThemeFile() {
        if (!themeWatcher_) {
            return;
        }
        const QString path = huixin::theme::classicUiConfigPath();
        if (QFileInfo::exists(path) &&
            !themeWatcher_->files().contains(path)) {
            themeWatcher_->addPath(path);
        }
        const QString dir = QFileInfo(path).absolutePath();
        if (QFileInfo(dir).isDir() &&
            !themeWatcher_->directories().contains(dir)) {
            themeWatcher_->addPath(dir);
        }
    }

    void setupThemeWatcher() {
        themeWatcher_ = new QFileSystemWatcher(this);
        connect(themeWatcher_, &QFileSystemWatcher::fileChanged, this,
                [this](const QString &) {
                    applyConfiguredTheme();
                    watchThemeFile();
                });
        connect(themeWatcher_, &QFileSystemWatcher::directoryChanged, this,
                [this](const QString &) {
                    watchThemeFile();
                    applyConfiguredTheme();
                });
        watchThemeFile();
        themeTimer_ = new QTimer(this);
        themeTimer_->setInterval(1000);
        connect(themeTimer_, &QTimer::timeout, this,
                [this] { applyConfiguredTheme(); });
        themeTimer_->start();
    }

    std::string path_;
    Document doc_;
    /// 上次读盘或保存的内容，用来判断保存按钮是否该亮。
    Document saved_;
    std::vector<Entry> entries_;
    QLineEdit *phraseEdit_ = nullptr;
    QLineEdit *codeEdit_ = nullptr;
    QLineEdit *weightEdit_ = nullptr;
    QTableWidget *table_ = nullptr;
    QLabel *hint_ = nullptr;
    QLabel *pathLabel_ = nullptr;
    QPushButton *saveButton_ = nullptr;
    QString currentTheme_;
    Palette palette_;
    bool hintError_ = false;
    QFileSystemWatcher *themeWatcher_ = nullptr;
    QTimer *themeTimer_ = nullptr;
};

} // namespace

int main(int argc, char **argv) {
    const int versionStatus = handleVersionArgs(argc, argv, std::cout);
    if (versionStatus >= 0) {
        return versionStatus;
    }
    Options options;
    std::string parseError;
    if (!parseArgs(argc, argv, options, parseError)) {
        std::cerr << parseError;
        usage(std::cerr);
        return kExitUsage;
    }
    if (options.help) {
        usage(std::cout);
        return kExitOk;
    }
    if (options.version) {
        std::cout << "huixin-phrases-gui " << HUIXIN_VERSION << '\n';
        return kExitOk;
    }
    if (options.selftest) {
        return runSelftest();
    }

    int qtArgc = 1;
    char *qtArgv[] = {argv[0], nullptr};
    QApplication app(qtArgc, qtArgv);
    app.setApplicationName(QStringLiteral("huixin-phrases-gui"));
    app.setApplicationDisplayName(QStringLiteral("会心短语编辑器"));
    huixin::SingleInstanceGuard instance(
        QStringLiteral("huixin-phrases-gui"));
    QString instanceError;
    const auto acquired = instance.acquire(&instanceError);
    if (acquired == huixin::SingleInstanceGuard::AcquireResult::Existing) {
        if (!instance.notifyExisting(&instanceError) &&
            !instanceError.isEmpty()) {
            std::cerr << "huixin-phrases-gui: "
                      << instanceError.toStdString() << '\n';
        }
        return kExitOk;
    }
    if (acquired == huixin::SingleInstanceGuard::AcquireResult::Error) {
        std::cerr << "huixin-phrases-gui: 无法建立单实例通道: "
                  << instanceError.toStdString() << '\n';
        return kExitFail;
    }

    const std::string path = resolvePath(options);
    if (path.empty()) {
        std::cerr << "找不到用户配置目录\n";
        return kExitFail;
    }
    PhraseWindow window(path);
    instance.setRaiseHandler([&window] { window.raiseToFront(); });
    window.show();
    return app.exec();
}
