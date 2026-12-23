// huixin-settings-ui：会心输入法的自有设置中心窗口。
// 八个页面：常规 / 学习 / 短语 / 皮肤 / 词库导入 / 关于 / 自定义 / 修复。
// 配置直接读写 huixin.conf；皮肤调用 huixin-theme；不启动 fcitx5-configtool。

#include "config_keys.h"
#include "doctor.h"
#include "repair.h"
#include "single_instance.h"
#include "theme_palette.h"
#include "core/platform.h"
#include "core/session_rank.h"
#include "core/user_dict.h"
#include "fcitx5/config.h"

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QColor>
#include <QColorDialog>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QImage>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMap>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QSlider>
#include <QStringList>
#include <QPainter>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollArea>
#include <QSet>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStyle>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <functional>
#include <map>
#include <set>
#include <tuple>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

#ifndef HUIXIN_VERSION
#define HUIXIN_VERSION "0.0.0"
#endif

namespace {

constexpr int kExitOk = 0;
constexpr int kExitFail = 1;
constexpr int kExitUsage = 2;

constexpr char kRepositoryUrl[] = "https://github.com/Antruly/huixin-ime";

void usage(std::ostream &out) {
    out << "用法: huixin-settings-ui [--page <页面>] [--selftest]\n"
           "  --page <页面>      启动时打开指定页：general/0、learn/1、phrase/2、"
           "skin/3、dict/4、about/5、custom/自定义/6、repair/修复/7\n"
           "  --version          打版本号（配合 --json 输出单行 JSON {\"version\":\"…\"}）\n"
           "  --selftest         不开窗，验八页构造、学习页读写、配置写盘、"
           "皮肤卡片、词库导入、自定义用户表与修复页\n"
           "  -h, --help         显示本帮助\n"
           "退出码: 0 成功，1 自检失败，2 用法错误\n";
}

QString homeDir() {
    const QByteArray home = qgetenv("HOME");
    if (!home.isEmpty()) {
        return QString::fromLocal8Bit(home);
    }
    return QDir::homePath();
}

QString xdgDir(const char *variable, const char *fallback) {
    const QByteArray value = qgetenv(variable);
    if (!value.isEmpty() && QDir::isAbsolutePath(QString::fromLocal8Bit(value))) {
        return QString::fromLocal8Bit(value);
    }
    return homeDir() + QLatin1Char('/') + QLatin1String(fallback);
}

QString configBaseDir() { return xdgDir("XDG_CONFIG_HOME", ".config"); }

namespace ui_theme {

using huixin::theme::Palette;
using huixin::theme::colorCss;

void setRole(QWidget *widget, const char *role) {
    if (widget) {
        widget->setProperty("hxRole", QString::fromLatin1(role));
    }
}

void setErrorState(QWidget *widget, bool error) {
    if (!widget) {
        return;
    }
    if (widget->property("hxError").toBool() == error &&
        widget->property("hxError").isValid()) {
        return;
    }
    widget->setProperty("hxError", error);
    if (QStyle *style = widget->style()) {
        style->unpolish(widget);
        style->polish(widget);
    }
    widget->update();
}

QString windowStyleSheet(const Palette &p) {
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
    const QColor pressedColor =
        p.light ? huixin::theme::mixRgb(p.bg, p.fg, 0.16)
                : huixin::theme::mixRgb(p.bg, p.fg, 0.18);
    const QString pressed = colorCss(pressedColor);
    const QColor red(QStringLiteral("#B00020"));
    const QString danger = colorCss(huixin::theme::dangerColor(p));
    const QString dangerBg = colorCss(
        huixin::theme::mixRgb(p.bg, red, p.light ? 0.08 : 0.22));
    const QString dangerBorder = colorCss(
        huixin::theme::mixRgb(p.border, red, p.light ? 0.45 : 0.55));
    return QStringLiteral(R"(
QWidget { background: %1; color: %3; font-size: 13px; }
QLabel { background: transparent; }
QLabel[hxRole="brandTitle"] { font-size: 16px; font-weight: bold; color: %5; }
QLabel[hxRole="pageTitle"] { font-size: 18px; font-weight: bold; color: %3; }
QLabel[hxRole="sectionTitle"] { font-size: 14px; font-weight: bold; color: %3; }
QLabel[hxRole="subTitle"] { font-size: 15px; font-weight: bold; color: %3; }
QLabel[hxRole="metric"] { font-size: 20px; font-weight: bold; color: %3; }
QLabel[hxRole="accentMetric"] { font-size: 22px; font-weight: bold; color: %5; }
QLabel[hxRole="muted"] { color: %4; }
QLabel[hxRole="mutedSmall"] { color: %4; font-size: 12px; }
QLabel[hxError="true"] { color: %13; }
QFrame#learnCard {
    background: %10; border: 1px solid %2; border-radius: 8px;
}
QListWidget#settingsTabs {
    background: %11; border: none; outline: 0; padding: 6px;
    border-radius: 8px;
}
QListWidget#settingsTabs::item {
    padding: 10px 12px; border-radius: 6px; margin: 2px 0;
}
QListWidget#settingsTabs::item:selected {
    background: %6; color: %5; font-weight: bold;
}
QListWidget#settingsTabs::item:hover:!selected { background: %7; }
QPushButton {
    background: %11; color: %3; border: 1px solid %2;
    border-radius: 6px; padding: 6px 12px;
}
QPushButton:hover { background: %7; }
QPushButton:pressed { background: %8; }
QPushButton:disabled { color: %4; }
QPushButton[danger="true"] {
    background: %14; border-color: %15; color: %13;
}
QLineEdit, QSpinBox, QDoubleSpinBox, QComboBox, QPlainTextEdit,
QTableWidget, QSlider {
    background: %9; color: %3; border: 1px solid %2;
    border-radius: 5px; padding: 3px;
    selection-background-color: %6; selection-color: %3;
}
QTableWidget {
    alternate-background-color: %12;
    gridline-color: %11; border-radius: 8px;
    background: %10;
}
QTableWidget::item { padding: 4px; }
QTableWidget::item:selected { background: %6; color: %3; }
QTabWidget#learnTabs::pane {
    border: 1px solid %2; border-radius: 8px;
    background: %10; top: -1px;
}
QTabBar::tab {
    background: %11; color: %4; border: none;
    border-radius: 6px; padding: 6px 12px; margin-right: 4px;
}
QTabBar::tab:selected {
    background: %6; color: %5; font-weight: bold;
}
QSlider::groove:horizontal {
    height: 6px; background: %11; border-radius: 3px;
}
QSlider::handle:horizontal {
    width: 16px; height: 16px; margin: -6px 0;
    background: %5; border-radius: 8px;
}
QHeaderView::section {
    background: %11; color: %3; border: none;
    border-bottom: 1px solid %2; padding: 4px;
}
QCheckBox { spacing: 8px; }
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
        .arg(zebra)
        .arg(danger)
        .arg(dangerBg)
        .arg(dangerBorder);
}

} // namespace ui_theme

QString defaultConfigFile() {
    const std::string path = huixin::defaultConfigPath();
    if (!path.empty()) {
        return QString::fromStdString(path);
    }
    return configBaseDir() + QStringLiteral("/fcitx5/conf/huixin.conf");
}

QString defaultPhrasesFile() {
    return configBaseDir() + QStringLiteral("/huixin/phrases.txt");
}

QString defaultUserTableDir() {
    return configBaseDir() + QStringLiteral("/huixin");
}

QString displayHomePath(const QString &path) {
    const QString home = homeDir();
    if (!home.isEmpty() && path.startsWith(home)) {
        return QLatin1Char('~') + path.mid(home.size());
    }
    return path;
}

QString defaultClassicUiFile() {
    return configBaseDir() + QStringLiteral("/fcitx5/conf/classicui.conf");
}

QString defaultUserDictFile() {
    const std::string path = huixin::defaultUserDictPath();
    if (!path.empty()) {
        return QString::fromStdString(path);
    }
    return xdgDir("XDG_DATA_HOME", ".local/share") +
           QStringLiteral("/huixin/userdict.txt");
}

QString toolExecutable(const QString &name) {
    const QString local =
        QCoreApplication::applicationDirPath() + QLatin1Char('/') + name;
    if (QFileInfo(local).isExecutable()) {
        return local;
    }
    return QStandardPaths::findExecutable(name);
}

QString readTopLevelTheme(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return {};
    }
    const QStringList lines =
        QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'));
    bool inSection = false;
    QString found;
    for (QString line : lines) {
        line.remove(QLatin1Char('\r'));
        const QString trimmed = line.trimmed();
        if (trimmed.startsWith(QLatin1Char('['))) {
            inSection = true;
            continue;
        }
        if (inSection) {
            continue;
        }
        const int eq = line.indexOf(QLatin1Char('='));
        if (eq < 0 || line.left(eq).trimmed() != QLatin1String("Theme")) {
            continue;
        }
        QString value = line.mid(eq + 1).trimmed();
        if (value.size() >= 2 && value.startsWith(QLatin1Char('"')) &&
            value.endsWith(QLatin1Char('"'))) {
            value = value.mid(1, value.size() - 2);
        }
        found = value;
    }
    return found;
}

bool readFileUtf8(const QString &path, std::string &out) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QByteArray bytes = file.readAll();
    out.assign(bytes.constData(), static_cast<std::size_t>(bytes.size()));
    return true;
}

bool writeFileUtf8(const QString &path, const std::string &content) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    file.write(content.data(), static_cast<qint64>(content.size()));
    return file.commit();
}

QString defaultLearningDir() {
    const std::string data = huixin::platform::dataDir();
    if (!data.empty()) {
        return QString::fromStdString(data) + QStringLiteral("/learning");
    }
    return xdgDir("XDG_DATA_HOME", ".local/share") +
           QStringLiteral("/huixin/learning");
}

bool requestSettingsReload(QString *error) {
    const QString exe = toolExecutable(QStringLiteral("huixin-settings"));
    if (exe.isEmpty()) {
        if (error) {
            *error = QStringLiteral("未找到 huixin-settings");
        }
        return false;
    }
    QProcess process;
    process.start(exe, {QStringLiteral("reload")});
    if (!process.waitForStarted(1500) || !process.waitForFinished(3000) ||
        process.exitStatus() != QProcess::NormalExit ||
        process.exitCode() != 0) {
        if (process.state() != QProcess::NotRunning) {
            process.kill();
            process.waitForFinished(500);
        }
        if (error) {
            *error = QStringLiteral("reload 失败");
        }
        return false;
    }
    return true;
}

// ---- 学习页数据存取 ----

bool parseDoubleStrict(const std::string &text, double &out) {
    if (text.empty()) {
        return false;
    }
    char *end = nullptr;
    const double value = std::strtod(text.c_str(), &end);
    if (end == text.c_str() || end == nullptr || *end != '\0' ||
        !std::isfinite(value)) {
        return false;
    }
    out = value;
    return true;
}

bool parseLongStrict(const std::string &text, long long &out) {
    if (text.empty()) {
        return false;
    }
    char *end = nullptr;
    const long long value = std::strtoll(text.c_str(), &end, 10);
    if (end == text.c_str() || end == nullptr || *end != '\0') {
        return false;
    }
    out = value;
    return true;
}

std::vector<std::string> splitTabFields(std::string_view line) {
    std::vector<std::string> fields;
    std::size_t start = 0;
    for (;;) {
        const std::size_t tab = line.find('\t', start);
        if (tab == std::string_view::npos) {
            fields.emplace_back(line.substr(start));
            return fields;
        }
        fields.emplace_back(line.substr(start, tab - start));
        start = tab + 1;
    }
}

std::string joinTabFields(const std::vector<std::string> &fields) {
    std::string out;
    for (std::size_t i = 0; i < fields.size(); ++i) {
        if (i > 0) {
            out.push_back('\t');
        }
        out += fields[i];
    }
    return out;
}

std::string stripSeparatorsUi(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char ch : text) {
        if (ch != '\'') {
            out.push_back(ch);
        }
    }
    return out;
}

std::string formatWeight(double value) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.4f", value);
    return buffer;
}

std::string cleanFieldLine(std::string line) {
    if (!line.empty() && line.back() == '\r') {
        line.pop_back();
    }
    return line;
}

struct LearningFile {
    std::vector<std::string> lines;
    bool finalNewline = true;
    bool exists = false;

    bool load(const QString &path) {
        lines.clear();
        finalNewline = true;
        exists = QFileInfo::exists(path);
        if (!exists) {
            return true;
        }
        std::string content;
        if (!readFileUtf8(path, content)) {
            return false;
        }
        finalNewline = !content.empty() && content.back() == '\n';
        std::size_t start = 0;
        while (start < content.size()) {
            const std::size_t newline = content.find('\n', start);
            if (newline == std::string::npos) {
                lines.push_back(content.substr(start));
                break;
            }
            lines.push_back(content.substr(start, newline - start));
            start = newline + 1;
        }
        return true;
    }

    bool save(const QString &path, bool backup = true) {
        if (backup && QFileInfo::exists(path)) {
            QFile::remove(path + QStringLiteral(".bak"));
            QFile::copy(path, path + QStringLiteral(".bak"));
        }
        std::string content;
        for (std::size_t i = 0; i < lines.size(); ++i) {
            content += lines[i];
            if (i + 1 < lines.size() || finalNewline) {
                content.push_back('\n');
            }
        }
        if (!writeFileUtf8(path, content)) {
            return false;
        }
        exists = true;
        return true;
    }
};

struct GlobalWeightRow {
    int line = -1;
    std::string pattern;
    std::string target;
    double w = 0.0;
    long long nEff = 0;
    long long sessions = 0;
    long long picks = 0;
    std::string first;
    std::string last;
    std::string source;
    bool suppress = false;
};

struct AppWeightRow {
    int line = -1;
    std::string app;
    std::string pattern;
    std::string target;
    double w = 0.0;
    long long nEff = 0;
    long long sessions = 0;
    long long picks = 0;
    std::string first;
    std::string last;
    std::string source;
};

struct NgramRow {
    std::string next;
    long long count = 0;
};

struct DecayRow {
    std::string word;
    std::string pattern;
    double weight = 0.0;
    double factor = 0.0;
    double effective = 0.0;
    bool pinned = false;
    double elapsedSeconds = 0.0;
    long long chars = 0;
};

std::vector<GlobalWeightRow>
parseGlobalRows(const LearningFile &file) {
    std::vector<GlobalWeightRow> rows;
    for (std::size_t i = 0; i < file.lines.size(); ++i) {
        const std::string line = cleanFieldLine(file.lines[i]);
        if (line.empty() || line.front() == '#') {
            continue;
        }
        const auto fields = splitTabFields(line);
        if (fields.size() < 8) {
            continue;
        }
        GlobalWeightRow row;
        row.line = static_cast<int>(i);
        row.pattern = stripSeparatorsUi(fields[0]);
        row.target = fields[1];
        row.first = fields[5];
        row.last = fields[6];
        row.source = fields[7];
        row.suppress = row.source == "suppress";
        if (!parseDoubleStrict(fields[2], row.w) || row.w <= 0.0 ||
            !parseLongStrict(fields[3], row.nEff) ||
            !parseLongStrict(fields[4], row.sessions)) {
            continue;
        }
        if (fields.size() > 8) {
            if (!parseLongStrict(fields[8], row.picks)) {
                continue;
            }
        }
        if (row.pattern.empty() || row.target.empty()) {
            continue;
        }
        rows.push_back(std::move(row));
    }
    return rows;
}

std::vector<AppWeightRow> parseAppRows(const LearningFile &file) {
    std::vector<AppWeightRow> rows;
    for (std::size_t i = 0; i < file.lines.size(); ++i) {
        const std::string line = cleanFieldLine(file.lines[i]);
        if (line.empty() || line.front() == '#') {
            continue;
        }
        const auto fields = splitTabFields(line);
        if (fields.size() < 10) {
            continue;
        }
        AppWeightRow row;
        row.line = static_cast<int>(i);
        row.app = fields[0];
        row.pattern = stripSeparatorsUi(fields[1]);
        row.target = fields[2];
        row.first = fields[6];
        row.last = fields[7];
        row.source = fields[8];
        if (row.app.empty() || row.pattern.empty() || row.target.empty() ||
            !parseDoubleStrict(fields[3], row.w) || row.w <= 0.0 ||
            !parseLongStrict(fields[4], row.nEff) ||
            !parseLongStrict(fields[5], row.sessions) ||
            !parseLongStrict(fields[9], row.picks)) {
            continue;
        }
        rows.push_back(std::move(row));
    }
    return rows;
}

std::vector<NgramRow> parseNgramRows(const LearningFile &file) {
    std::vector<NgramRow> rows;
    for (const std::string &raw : file.lines) {
        const std::string line = cleanFieldLine(raw);
        if (line.empty() || line.front() == '#') {
            continue;
        }
        const auto fields = splitTabFields(line);
        if (fields.size() < 3 || fields.size() > 4) {
            continue;
        }
        NgramRow row;
        if (!parseLongStrict(fields.back(), row.count) || row.count <= 0) {
            continue;
        }
        row.next = fields[fields.size() - 2];
        if (row.next.empty()) {
            continue;
        }
        rows.push_back(std::move(row));
    }
    return rows;
}

QString decaySocketPathUi() {
    const QString cache = xdgDir("XDG_CACHE_HOME", ".cache");
    return cache + QStringLiteral("/huixin/panel-pick.sock");
}

/// 往插件本地 socket 发一行命令并读回包；收发都有超时，失败不抛。
bool unixSocketExchange(const QString &path, const std::string &command,
                        std::string *response, QString *reason) {
    response->clear();
    const QByteArray encoded = path.toLocal8Bit();
    if (encoded.isEmpty() ||
        static_cast<std::size_t>(encoded.size()) >=
            sizeof(sockaddr_un::sun_path)) {
        if (reason) {
            *reason = QStringLiteral("socket 路径无效");
        }
        return false;
    }
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        if (reason) {
            *reason = QStringLiteral("socket 打不开");
        }
        return false;
    }
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::memcpy(addr.sun_path, encoded.constData(),
                static_cast<std::size_t>(encoded.size()) + 1);
    if (::connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) !=
        0) {
        ::close(fd);
        if (reason) {
            *reason = QStringLiteral("连接失败");
        }
        return false;
    }
    timeval timeout{};
    timeout.tv_sec = 0;
    timeout.tv_usec = 200 * 1000;
    ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
    std::string line(command);
    line.push_back('\n');
    std::size_t sent = 0;
    while (sent < line.size()) {
        const ssize_t n = ::send(fd, line.data() + sent, line.size() - sent,
                                 MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            ::close(fd);
            if (reason) {
                *reason = QStringLiteral("命令发不出去");
            }
            return false;
        }
        if (n == 0) {
            break;
        }
        sent += static_cast<std::size_t>(n);
    }
    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::milliseconds(1500);
    bool complete = false;
    char buffer[4096];
    while (std::chrono::steady_clock::now() < deadline) {
        pollfd waiter{fd, POLLIN, 0};
        const int ready = ::poll(&waiter, 1, 100);
        if (ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }
        if (ready == 0) {
            continue;
        }
        const ssize_t n = ::recv(fd, buffer, sizeof(buffer), 0);
        if (n > 0) {
            response->append(buffer, static_cast<std::size_t>(n));
            if (response->size() > 4 * 1024 * 1024) {
                break;
            }
            continue;
        }
        if (n == 0) {
            complete = true;
            break;
        }
        if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
            continue;
        }
        break;
    }
    ::close(fd);
    if (response->empty()) {
        if (reason) {
            *reason = QStringLiteral("没有回包");
        }
        return false;
    }
    (void)complete;
    return true;
}

bool parseDecayListReply(const std::string &response,
                         std::vector<DecayRow> *rows, QString *reason) {
    rows->clear();
    std::size_t pos = 0;
    bool sawEnd = false;
    while (pos < response.size()) {
        const std::size_t nl = response.find('\n', pos);
        std::string line = nl == std::string::npos
                               ? response.substr(pos)
                               : response.substr(pos, nl - pos);
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        pos = nl == std::string::npos ? response.size() : nl + 1;
        if (line.empty()) {
            continue;
        }
        if (line == "end") {
            sawEnd = true;
            break;
        }
        if (line.rfind("err ", 0) == 0) {
            if (reason) {
                *reason = QString::fromStdString(line.substr(4));
            }
            return false;
        }
        const auto fields = splitTabFields(line);
        if (fields.size() < 8) {
            if (reason) {
                *reason = QStringLiteral("回包字段不足");
            }
            return false;
        }
        DecayRow row;
        row.word = fields[0];
        row.pattern = stripSeparatorsUi(fields[1]);
        row.pinned = fields[5] == "1";
        if (row.word.empty() ||
            !parseDoubleStrict(fields[2], row.weight) ||
            !parseDoubleStrict(fields[3], row.factor) ||
            !parseDoubleStrict(fields[4], row.effective) ||
            !parseDoubleStrict(fields[6], row.elapsedSeconds) ||
            !parseLongStrict(fields[7], row.chars)) {
            if (reason) {
                *reason = QStringLiteral("回包字段无法解析");
            }
            return false;
        }
        rows->push_back(std::move(row));
    }
    if (!sawEnd) {
        if (reason) {
            *reason = QStringLiteral("回包未以 end 结束");
        }
        return false;
    }
    return true;
}

bool parseDecayCommandReply(const std::string &response, QString *reason) {
    const std::size_t nl = response.find('\n');
    std::string line =
        nl == std::string::npos ? response : response.substr(0, nl);
    if (!line.empty() && line.back() == '\r') {
        line.pop_back();
    }
    if (line == "ok") {
        return true;
    }
    if (line.rfind("err", 0) == 0) {
        *reason = QString::fromStdString(
            line.size() > 4 ? line.substr(4) : line);
    } else {
        *reason = QString::fromStdString(line);
    }
    return false;
}

std::vector<std::string> utf8UnitsOf(std::string_view text) {
    std::vector<std::string> units;
    std::size_t pos = 0;
    while (pos < text.size()) {
        const unsigned char lead = static_cast<unsigned char>(text[pos]);
        std::size_t length = 1;
        if ((lead & 0xE0) == 0xC0) {
            length = 2;
        } else if ((lead & 0xF0) == 0xE0) {
            length = 3;
        } else if ((lead & 0xF8) == 0xF0) {
            length = 4;
        }
        if (pos + length > text.size()) {
            length = 1;
        }
        units.emplace_back(text.substr(pos, length));
        pos += length;
    }
    return units;
}

int sourceRankUi(std::string_view source) {
    if (source == "retype" || source == "retract") {
        return 3;
    }
    if (source == "assemble") {
        return 2;
    }
    if (source == "sibling" || source == "select") {
        return 1;
    }
    return 0;
}

bool splitFullPinyinUi(std::string_view pattern, std::size_t syllables,
                       std::vector<std::string> &out) {
    if (pattern.empty() || syllables == 0 || syllables > 4) {
        return false;
    }
    for (const char ch : pattern) {
        if (ch < 'a' || ch > 'z') {
            return false;
        }
    }
    const auto parsed = huixin::parseSyllables(pattern);
    if (parsed.size() != syllables) {
        return false;
    }
    out = parsed;
    return true;
}

bool keysConsumeReadingUi(std::string_view keys,
                          const std::vector<std::string> &syllables) {
    if (keys.empty() || syllables.empty()) {
        return false;
    }
    for (const char ch : keys) {
        if (ch < 'a' || ch > 'z') {
            return false;
        }
    }
    std::vector<bool> reach(keys.size() + 1, false);
    reach[0] = true;
    for (const std::string &syllable : syllables) {
        std::vector<bool> next(keys.size() + 1, false);
        for (std::size_t pos = 0; pos < keys.size(); ++pos) {
            if (!reach[pos]) {
                continue;
            }
            const std::size_t limit =
                std::min(syllable.size(), keys.size() - pos);
            for (std::size_t take = 1; take <= limit; ++take) {
                if (keys.substr(pos, take) != syllable.substr(0, take)) {
                    break;
                }
                next[pos + take] = true;
            }
        }
        reach = std::move(next);
    }
    return reach[keys.size()];
}

struct AbbrevEntry {
    std::string key;
    std::string word;
    double weight = 0.0;
    std::string source;
    std::set<int> lines;
};

std::vector<AbbrevEntry>
deriveAbbrevEntries(const std::vector<GlobalWeightRow> &rows) {
    std::map<std::string, std::vector<const GlobalWeightRow *>> groups;
    for (const auto &row : rows) {
        if (row.suppress) {
            continue;
        }
        groups[row.target].push_back(&row);
    }
    std::map<std::string, AbbrevEntry> entries;
    for (const auto &[word, group] : groups) {
        const auto units = utf8UnitsOf(word);
        if (units.size() < 2 || units.size() > 4) {
            continue;
        }
        double bestW = 0.0;
        int bestRank = -1;
        std::string bestSource;
        for (const GlobalWeightRow *row : group) {
            const int rank = sourceRankUi(row->source);
            if (rank > bestRank || (rank == bestRank && row->w > bestW)) {
                bestRank = rank;
                bestW = row->w;
                bestSource = row->source;
            }
        }
        std::vector<std::string> anchorSyllables;
        bool hasAnchor = false;
        for (const GlobalWeightRow *row : group) {
            std::vector<std::string> split;
            if (splitFullPinyinUi(row->pattern, units.size(), split)) {
                anchorSyllables = std::move(split);
                hasAnchor = true;
                break;
            }
        }
        std::map<std::string, std::set<int>> keyLines;
        if (hasAnchor) {
            std::string initials;
            for (const std::string &syllable : anchorSyllables) {
                if (!syllable.empty()) {
                    initials.push_back(syllable.front());
                }
            }
            if (initials.size() >= 2 && initials.size() <= 6) {
                for (const GlobalWeightRow *row : group) {
                    keyLines[initials].insert(row->line);
                }
            }
            for (const GlobalWeightRow *row : group) {
                if (row->source == "manual") {
                    if (row->pattern.size() >= 2 && row->pattern.size() <= 6) {
                        keyLines[row->pattern].insert(row->line);
                    }
                    continue;
                }
                if (row->pattern.size() < 2 || row->pattern.size() > 6) {
                    continue;
                }
                if (!huixin::isAbbreviatedKeys(row->pattern)) {
                    continue;
                }
                if (keysConsumeReadingUi(row->pattern, anchorSyllables)) {
                    keyLines[row->pattern].insert(row->line);
                }
            }
        } else {
            for (const GlobalWeightRow *row : group) {
                const bool manual = row->source == "manual";
                if (manual || huixin::isAbbreviatedKeys(row->pattern)) {
                    if (row->pattern.size() >= 2 && row->pattern.size() <= 6) {
                        keyLines[row->pattern].insert(row->line);
                    }
                }
            }
        }
        for (const auto &[key, lines] : keyLines) {
            AbbrevEntry entry;
            entry.key = key;
            entry.word = word;
            entry.weight = bestW;
            entry.source = bestSource;
            entry.lines = lines;
            for (const GlobalWeightRow *row : group) {
                if (row->pattern == key) {
                    entry.weight = row->w;
                    entry.source = row->source;
                    break;
                }
            }
            entries[key + "\t" + word] = std::move(entry);
        }
    }
    std::vector<AbbrevEntry> out;
    out.reserve(entries.size());
    for (auto &[key, entry] : entries) {
        (void)key;
        out.push_back(std::move(entry));
    }
    std::sort(out.begin(), out.end(),
              [](const AbbrevEntry &a, const AbbrevEntry &b) {
                  if (a.key != b.key) {
                      return a.key < b.key;
                  }
                  return a.word < b.word;
              });
    return out;
}

std::map<std::string, long long>
correctionCounts(const std::vector<GlobalWeightRow> &rows) {
    std::map<std::string, long long> counts;
    for (const auto &row : rows) {
        long long add = 0;
        if (row.source == "retype" || row.source == "retract") {
            add = row.nEff;
        } else if (row.suppress) {
            add = 1;
        }
        if (add > 0) {
            counts[row.pattern + "\t" + row.target] += add;
        }
    }
    return counts;
}

struct WordAggregate {
    std::string pattern;
    std::string target;
    double globalW = -1.0;
    std::string globalSource;
    long long globalPicks = -1;
    std::map<std::string, double> appW;
    std::map<std::string, long long> appPicks;
    double contextW = -1.0;
    long long picks = -1;
    std::string last;
};

std::map<std::string, WordAggregate>
buildAggregates(const std::vector<GlobalWeightRow> &globalRows,
                const std::vector<AppWeightRow> &appRows,
                const std::vector<NgramRow> &ngramRows) {
    std::map<std::string, WordAggregate> out;
    for (const auto &row : globalRows) {
        if (row.suppress) {
            continue;
        }
        const std::string key = row.pattern + "\t" + row.target;
        auto &agg = out[key];
        agg.pattern = row.pattern;
        agg.target = row.target;
        if (row.w > agg.globalW) {
            agg.globalW = row.w;
            agg.globalSource = row.source;
        }
        if (row.picks > agg.globalPicks) {
            agg.globalPicks = row.picks;
        }
        if (row.last > agg.last) {
            agg.last = row.last;
        }
    }
    for (const auto &row : appRows) {
        const std::string key = row.pattern + "\t" + row.target;
        auto &agg = out[key];
        agg.pattern = row.pattern;
        agg.target = row.target;
        auto &slot = agg.appW[row.app];
        if (row.w > slot) {
            slot = row.w;
        }
        auto &picks = agg.appPicks[row.app];
        if (row.picks > picks) {
            picks = row.picks;
        }
        if (row.last > agg.last) {
            agg.last = row.last;
        }
    }
    std::map<std::string, long long> nextCounts;
    long long maxCount = 0;
    for (const auto &row : ngramRows) {
        auto &slot = nextCounts[row.next];
        slot += row.count;
        if (slot > maxCount) {
            maxCount = slot;
        }
    }
    for (auto &[key, agg] : out) {
        (void)key;
        if (agg.globalPicks < 0) {
            long long best = -1;
            for (const auto &[app, picks] : agg.appPicks) {
                (void)app;
                if (picks > best) {
                    best = picks;
                }
            }
            agg.picks = best;
        } else {
            agg.picks = agg.globalPicks;
        }
        const auto iter = nextCounts.find(agg.target);
        if (iter != nextCounts.end() && maxCount > 0) {
            agg.contextW = static_cast<double>(iter->second) /
                           static_cast<double>(maxCount);
        }
    }
    return out;
}

class NumericItem : public QTableWidgetItem {
public:
    NumericItem(const QString &text, double value)
        : QTableWidgetItem(text), value_(value) {}

    bool operator<(const QTableWidgetItem &other) const override {
        const auto *numeric = dynamic_cast<const NumericItem *>(&other);
        if (numeric != nullptr) {
            return value_ < numeric->value_;
        }
        return QTableWidgetItem::operator<(other);
    }

private:
    double value_ = 0.0;
};

class CorrectionBarChart : public QWidget {
public:
    explicit CorrectionBarChart(QWidget *parent = nullptr)
        : QWidget(parent),
          palette_(huixin::theme::paletteForTheme(QStringLiteral("huixin"))) {
        setObjectName(QStringLiteral("learnBarChart"));
        setMinimumHeight(120);
        setCursor(Qt::PointingHandCursor);
    }

    void setThemePalette(const huixin::theme::Palette &palette) {
        palette_ = palette;
        update();
    }

    void setRows(const std::vector<std::pair<QString, int>> &rows) {
        rows_ = rows;
        selected_ = -1;
        updateGeometry();
        update();
    }

    int selected() const { return selected_; }

    void setSelected(int index) {
        selected_ = index;
        update();
    }

    std::function<void(int)> onSelect;

    QSize sizeHint() const override {
        const int height = std::max(120, 24 + static_cast<int>(rows_.size()) * 26);
        return QSize(760, height);
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const huixin::theme::Palette &p = palette_;
        painter.fillRect(rect(), huixin::theme::surfaceColor(p));
        if (rows_.empty()) {
            painter.setPen(p.fgDim);
            painter.drawText(rect(), Qt::AlignCenter,
                             QStringLiteral("暂无退格 / 纠正记录"));
            return;
        }
        int maxCount = 1;
        for (const auto &row : rows_) {
            maxCount = std::max(maxCount, row.second);
        }
        const int top = 12;
        const int rowHeight = 26;
        const int labelWidth = 170;
        const int countWidth = 52;
        const int barArea = std::max(40, width() - labelWidth - countWidth - 24);
        QFont labelFont = font();
        labelFont.setPixelSize(12);
        painter.setFont(labelFont);
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            const int y = top + static_cast<int>(i) * rowHeight;
            const QRect rowRect(4, y, width() - 8, rowHeight - 2);
            if (static_cast<int>(i) == selected_) {
                painter.setPen(Qt::NoPen);
                painter.setBrush(p.hlBg);
                painter.drawRoundedRect(rowRect, 4, 4);
            }
            const QString &label = rows_[i].first;
            const int count = rows_[i].second;
            painter.setPen(p.fg);
            const QString elided = QFontMetrics(labelFont).elidedText(
                label, Qt::ElideRight, labelWidth - 12);
            painter.drawText(QRect(12, y, labelWidth - 16, rowHeight - 2),
                             Qt::AlignLeft | Qt::AlignVCenter, elided);
            const qreal ratio =
                static_cast<qreal>(count) / static_cast<qreal>(maxCount);
            const qreal barWidth = std::max<qreal>(4.0, ratio * barArea);
            const QRectF bar(8 + labelWidth, y + 6, barWidth, rowHeight - 14);
            painter.setPen(Qt::NoPen);
            painter.setBrush(p.accent);
            painter.drawRoundedRect(bar, 4, 4);
            painter.setPen(p.fgDim);
            painter.drawText(
                QRect(8 + labelWidth + barArea + 6, y, countWidth, rowHeight - 2),
                Qt::AlignRight | Qt::AlignVCenter, QString::number(count));
        }
    }

    void mousePressEvent(QMouseEvent *event) override {
        if (event->button() != Qt::LeftButton) {
            return;
        }
        const int index = (event->pos().y() - 12) / 26;
        if (index < 0 || index >= static_cast<int>(rows_.size())) {
            return;
        }
        selected_ = index;
        update();
        if (onSelect) {
            onSelect(index);
        }
    }

private:
    std::vector<std::pair<QString, int>> rows_;
    huixin::theme::Palette palette_;
    int selected_ = -1;
};

// ---- 常规页 ----

bool applyConfigValue(huixin::HuixinConfig &config, const QString &key,
                      const QString &raw, QString &reason) {
    const std::string canonical =
        huixin_cli::canonicalKey(key.toUtf8().toStdString());
    if (canonical.empty()) {
        reason = QStringLiteral("未知配置项: ") + key;
        return false;
    }
    const std::string text = raw.trimmed().toUtf8().toStdString();
    if (canonical == "PageSize") {
        int value = 0;
        if (!huixin_cli::parseInt(text, value) ||
            value < huixin::kPageSizeMin || value > huixin::kPageSizeMax) {
            reason = QStringLiteral("PageSize 必须在 3–9 之间");
            return false;
        }
        config.PageSize.setValue(value);
        return true;
    }
    if (canonical == "RetopSeconds") {
        int value = 0;
        if (!huixin_cli::parseInt(text, value) ||
            value < huixin::kRetopSecondsMin ||
            value > huixin::kRetopSecondsMax) {
            reason = QStringLiteral("RetopSeconds 必须在 0–600 之间");
            return false;
        }
        config.RetopSeconds.setValue(value);
        return true;
    }
    if (canonical == "SmartSetSeconds") {
        int value = 0;
        if (!huixin_cli::parseInt(text, value) ||
            value < huixin::kSmartSetSecondsMin ||
            value > huixin::kSmartSetSecondsMax) {
            reason = QStringLiteral("SmartSetSeconds 必须在 1–10 之间");
            return false;
        }
        config.SmartSetSeconds.setValue(value);
        return true;
    }
    if (canonical == "GreedyDecayMode") {
        huixin::GreedyDecayType mode = huixin::GreedyDecayType::chars;
        if (!huixin::parseGreedyDecayMode(text, mode)) {
            reason = QStringLiteral("GreedyDecayMode 只认 off / time / chars");
            return false;
        }
        config.GreedyDecayMode.setValue(mode);
        return true;
    }
    if (canonical == "GreedyDecayTime") {
        int value = 0;
        if (!huixin_cli::parseInt(text, value) ||
            value < huixin::kGreedyDecayTimeMin ||
            value > huixin::kGreedyDecayTimeMax) {
            reason = QStringLiteral("GreedyDecayTime 必须在 1–2592000 之间");
            return false;
        }
        config.GreedyDecayTime.setValue(value);
        return true;
    }
    if (canonical == "GreedyDecayChars") {
        int value = 0;
        if (!huixin_cli::parseInt(text, value) ||
            value < huixin::kGreedyDecayCharsMin ||
            value > huixin::kGreedyDecayCharsMax) {
            reason = QStringLiteral("GreedyDecayChars 必须在 1–1000000 之间");
            return false;
        }
        config.GreedyDecayChars.setValue(value);
        return true;
    }
    if (canonical == "Shuangpin") {
        if (text == "none") {
            config.Shuangpin.setValue(huixin::ShuangpinScheme::none);
        } else if (text == "flypy") {
            config.Shuangpin.setValue(huixin::ShuangpinScheme::flypy);
        } else if (text == "ms") {
            config.Shuangpin.setValue(huixin::ShuangpinScheme::ms);
        } else if (text == "abc") {
            config.Shuangpin.setValue(huixin::ShuangpinScheme::abc);
        } else {
            reason = QStringLiteral("Shuangpin 只认 none / flypy / ms / abc");
            return false;
        }
        return true;
    }
    bool flag = false;
    if (!huixin_cli::parseBoolStrict(text, flag)) {
        reason = QStringLiteral("布尔值只认 true / false");
        return false;
    }
    if (canonical == "DualTrack") {
        config.DualTrack.setValue(flag);
    } else if (canonical == "Traditional") {
        config.Traditional.setValue(flag);
    } else if (canonical == "Learning") {
        config.Learning.setValue(flag);
    } else if (canonical == "Migration") {
        config.Migration.setValue(flag);
    } else if (canonical == "EventLog") {
        config.EventLog.setValue(flag);
    } else if (canonical == "ClearLearning") {
        config.ClearLearning.setValue(flag);
    } else if (canonical == "ShowFullPinyin") {
        config.ShowFullPinyin.setValue(flag);
    } else if (canonical == "Punctuation") {
        config.Punctuation.setValue(flag);
    } else if (canonical == "SmartPunctuation") {
        config.SmartPunctuation.setValue(flag);
    } else if (canonical == "Assoc") {
        config.Assoc.setValue(flag);
    } else if (canonical == "Money") {
        config.Money.setValue(flag);
    } else if (canonical == "SmartSet") {
        config.SmartSet.setValue(flag);
    } else if (canonical == "FuzzyZhiChiShi") {
        config.FuzzyZhiChiShi.setValue(flag);
    } else if (canonical == "FuzzyNL") {
        config.FuzzyNL.setValue(flag);
    } else if (canonical == "FuzzyNasal") {
        config.FuzzyNasal.setValue(flag);
    } else if (canonical == "FuzzyDelay") {
        config.FuzzyDelay.setValue(flag);
    } else if (canonical == "TypoFix") {
        config.TypoFix.setValue(flag);
    } else if (canonical == "ProfCode") {
        config.ProfCode.setValue(flag);
    } else if (canonical == "ProfMed") {
        config.ProfMed.setValue(flag);
    } else if (canonical == "ProfLaw") {
        config.ProfLaw.setValue(flag);
    } else {
        reason = QStringLiteral("未知配置项: ") + key;
        return false;
    }
    return true;
}

QString readConfigString(const QString &path, const QString &key) {
    huixin::HuixinConfig config;
    if (!path.isEmpty()) {
        huixin::loadConfig(config, path.toStdString());
    }
    std::string value;
    const std::string canonical =
        huixin_cli::canonicalKey(key.toUtf8().toStdString());
    if (canonical.empty() ||
        !huixin_cli::readKeyValue(config, canonical, value)) {
        return {};
    }
    return QString::fromStdString(value);
}

enum class KnobKind { Bool, Int, Enum };

struct KeyMeta {
    const char *key;
    const char *label;
    const char *tip;
    KnobKind kind;
    int min;
    int max;
};

const std::vector<KeyMeta> &keyMetas() {
    static const std::vector<KeyMeta> metas = {
        {"PageSize", "每页候选数", "每页候选数，取值 3–9，默认 5。",
         KnobKind::Int, huixin::kPageSizeMin, huixin::kPageSizeMax},
        {"DualTrack", "双轨展示",
         "候选窗排出学习排序与原始顺序两条轨，默认开。",
         KnobKind::Bool, 0, 0},
        {"Traditional", "繁体输出", "上屏汉字按单字简转繁。",
         KnobKind::Bool, 0, 0},
        {"RetopSeconds", "重打置顶时长（秒）",
         "退格重打或撤回改选后的置顶时长，0 关闭。", KnobKind::Int,
         huixin::kRetopSecondsMin, huixin::kRetopSecondsMax},
        {"GreedyDecayMode", "贪心长效衰减模式",
         "off 立即失效；time 按时间、chars 按新上屏字数线性衰减，默认 chars。",
         KnobKind::Enum, 0, 0},
        {"GreedyDecayTime", "贪心衰减时长（秒）",
         "按时间衰减的时长，预设 1 小时 / 1 天 / 1 周。",
         KnobKind::Enum, 0, 0},
        {"GreedyDecayChars", "贪心衰减字数",
         "按字数衰减的上限，预设 1000 / 10000 字。",
         KnobKind::Enum, 0, 0},
        {"Learning", "全局学习", "按退格、重选与撤回调整候选顺序。",
         KnobKind::Bool, 0, 0},
        {"Migration", "从现用输入法迁移",
         "打开后 huixin-settings migrate --apply 才会写入学习数据。",
         KnobKind::Bool, 0, 0},
        {"EventLog", "事件日志", "把按键与选择写成 JSONL 便于回放。",
         KnobKind::Bool, 0, 0},
        {"ClearLearning", "清空学习数据", "置 true 后下次退出时清空并写回 false。",
         KnobKind::Bool, 0, 0},
        {"Shuangpin", "双拼方案", "none 为全拼，其余为双拼方案。",
         KnobKind::Enum, 0, 0},
        {"ShowFullPinyin", "显示全拼", "双拼时 preedit 同时显示还原后的全拼。",
         KnobKind::Bool, 0, 0},
        {"Punctuation", "中文标点", "中文状态下输出全角标点。",
         KnobKind::Bool, 0, 0},
        {"SmartPunctuation", "情境标点",
         "数字、英文、网址与代码行里自动用半角标点。", KnobKind::Bool, 0, 0},
        {"Assoc", "联想下一词", "上屏后按上文列出几条下一词。",
         KnobKind::Bool, 0, 0},
        {"Money", "金额大写", "兼容旧配置的金额大写开关。",
         KnobKind::Bool, 0, 0},
        {"SmartSet", "智能备用集", "组句时按 ↑ 切到另一组候选。",
         KnobKind::Bool, 0, 0},
        {"SmartSetSeconds", "备用集触发空闲（秒）", "备用集触发空闲，取值 1–10。",
         KnobKind::Int, huixin::kSmartSetSecondsMin,
         huixin::kSmartSetSecondsMax},
        {"FuzzyZhiChiShi", "模糊音 zh/z ch/c sh/s", "zh、ch、sh 与 z、c、s 互通。",
         KnobKind::Bool, 0, 0},
        {"FuzzyNL", "模糊音 n/l", "音节开头的 n 与 l 互通。",
         KnobKind::Bool, 0, 0},
        {"FuzzyNasal", "模糊音前后鼻音", "en/eng、in/ing、an/ang 互通。",
         KnobKind::Bool, 0, 0},
        {"FuzzyDelay", "模糊音延迟优选",
         "犹豫 1 秒、翻页或重复尝试后才出现模糊候选并标正确拼音；关闭则按"
         "模糊音开关立即给出。",
         KnobKind::Bool, 0, 0},
        {"TypoFix", "高频打快错纠正",
         "内置与学到的打快错纠正对作为附加候选，简拼必须一致，不抢原首条。",
         KnobKind::Bool, 0, 0},
        {"ProfCode", "专业词库（编程）", "整串拼音命中编程词条时给出候选。",
         KnobKind::Bool, 0, 0},
        {"ProfMed", "专业词库（医学）", "整串拼音命中医学词条时给出候选。",
         KnobKind::Bool, 0, 0},
        {"ProfLaw", "专业词库（法律）", "整串拼音命中法律词条时给出候选。",
         KnobKind::Bool, 0, 0},
    };
    return metas;
}

class GeneralPage : public QWidget {
public:
    explicit GeneralPage(const QString &configPath, bool liveTools,
                         QWidget *parent = nullptr)
        : QWidget(parent), configPath_(configPath), liveTools_(liveTools) {
        setObjectName(QStringLiteral("generalPage"));
        buildUi();
        loadFromDisk();
    }

    int controlCount() const { return controls_.size(); }

    bool setConfigValue(const QString &key, const QString &value) {
        return commitValue(key, value, true);
    }

    QString diskValue(const QString &key) const {
        return readConfigString(configPath_, key);
    }

    QString widgetValue(const QString &key) const {
        const std::string canonical =
            huixin_cli::canonicalKey(key.toUtf8().toStdString());
        const QString name = QString::fromStdString(canonical);
        QWidget *widget = controls_.value(name);
        if (auto *check = qobject_cast<QCheckBox *>(widget)) {
            return check->isChecked() ? QStringLiteral("true")
                                     : QStringLiteral("false");
        }
        if (auto *spin = qobject_cast<QSpinBox *>(widget)) {
            return QString::number(spin->value());
        }
        if (auto *combo = qobject_cast<QComboBox *>(widget)) {
            return combo->currentData().toString();
        }
        return {};
    }

private:
    void buildUi() {
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(18, 16, 18, 14);
        layout->setSpacing(10);

        auto *title = new QLabel(QStringLiteral("常规"), this);
        ui_theme::setRole(title, "pageTitle");
        layout->addWidget(title);

        auto *subtitle = new QLabel(
            QStringLiteral("修改即写入 huixin.conf 并请求输入法重载。"), this);
        ui_theme::setRole(subtitle, "muted");
        layout->addWidget(subtitle);

        auto *scroll = new QScrollArea(this);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        auto *formHost = new QWidget(scroll);
        auto *form = new QFormLayout(formHost);
        form->setContentsMargins(2, 6, 12, 6);
        form->setHorizontalSpacing(18);
        form->setVerticalSpacing(10);
        form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);

        for (const KeyMeta &meta : keyMetas()) {
            const QString key = QString::fromLatin1(meta.key);
            const QString label = QString::fromUtf8(meta.label);
            const QString tip = QString::fromUtf8(meta.tip);
            QWidget *control = nullptr;
            if (meta.kind == KnobKind::Bool) {
                auto *check = new QCheckBox(label, formHost);
                check->setObjectName(QStringLiteral("config_") + key);
                check->setToolTip(tip);
                connect(check, &QCheckBox::toggled, this,
                        [this, key](bool checked) {
                            commitValue(key,
                                        checked ? QStringLiteral("true")
                                                : QStringLiteral("false"),
                                        false);
                        });
                control = check;
            } else if (meta.kind == KnobKind::Int) {
                auto *spin = new QSpinBox(formHost);
                spin->setObjectName(QStringLiteral("config_") + key);
                spin->setRange(meta.min, meta.max);
                spin->setToolTip(tip);
                connect(spin,
                        QOverload<int>::of(&QSpinBox::valueChanged), this,
                        [this, key](int value) {
                            commitValue(key, QString::number(value), false);
                        });
                control = spin;
            } else {
                auto *combo = new QComboBox(formHost);
                combo->setObjectName(QStringLiteral("config_") + key);
                combo->setToolTip(tip);
                if (key == QLatin1String("GreedyDecayMode")) {
                    combo->addItem(QStringLiteral("关闭（立即失效） (off)"),
                                   QStringLiteral("off"));
                    combo->addItem(QStringLiteral("按时间衰减 (time)"),
                                   QStringLiteral("time"));
                    combo->addItem(QStringLiteral("按字数衰减 (chars)"),
                                   QStringLiteral("chars"));
                } else if (key == QLatin1String("GreedyDecayTime")) {
                    combo->addItem(QStringLiteral("1 小时 (3600)"),
                                   QStringLiteral("3600"));
                    combo->addItem(QStringLiteral("1 天 (86400)"),
                                   QStringLiteral("86400"));
                    combo->addItem(QStringLiteral("1 周 (604800)"),
                                   QStringLiteral("604800"));
                } else if (key == QLatin1String("GreedyDecayChars")) {
                    combo->addItem(QStringLiteral("1000 字"),
                                   QStringLiteral("1000"));
                    combo->addItem(QStringLiteral("10000 字"),
                                   QStringLiteral("10000"));
                } else {
                    combo->addItem(QStringLiteral("全拼 (none)"),
                                   QStringLiteral("none"));
                    combo->addItem(QStringLiteral("小鹤双拼 (flypy)"),
                                   QStringLiteral("flypy"));
                    combo->addItem(QStringLiteral("微软双拼 (ms)"),
                                   QStringLiteral("ms"));
                    combo->addItem(QStringLiteral("智能 ABC (abc)"),
                                   QStringLiteral("abc"));
                }
                connect(combo,
                        QOverload<int>::of(&QComboBox::currentIndexChanged),
                        this, [this, key, combo](int) {
                            commitValue(key, combo->currentData().toString(),
                                        false);
                        });
                control = combo;
            }
            controls_.insert(key, control);
            if (meta.kind == KnobKind::Bool) {
                form->addRow(control);
            } else {
                form->addRow(label, control);
            }
        }
        scroll->setWidget(formHost);
        layout->addWidget(scroll, 1);

        status_ = new QLabel(QStringLiteral("就绪"), this);
        status_->setObjectName(QStringLiteral("generalStatus"));
        status_->setWordWrap(true);
        ui_theme::setRole(status_, "muted");
        layout->addWidget(status_);
    }

    void setStatus(const QString &text, bool error) {
        if (!status_) {
            return;
        }
        ui_theme::setErrorState(status_, error);
        status_->setText(text);
    }

    void applyValueToWidget(const QString &key, const QString &value) {
        QWidget *widget = controls_.value(key);
        if (!widget) {
            return;
        }
        const QSignalBlocker blocker(widget);
        if (auto *check = qobject_cast<QCheckBox *>(widget)) {
            check->setChecked(value == QLatin1String("true") ||
                              value == QLatin1String("True") ||
                              value == QLatin1String("1"));
        } else if (auto *spin = qobject_cast<QSpinBox *>(widget)) {
            bool ok = false;
            const int number = value.toInt(&ok);
            if (ok) {
                spin->setValue(number);
            }
        } else if (auto *combo = qobject_cast<QComboBox *>(widget)) {
            int index = combo->findData(value);
            if (index < 0 && !value.isEmpty()) {
                combo->addItem(value, value);
                index = combo->findData(value);
            }
            if (index >= 0) {
                combo->setCurrentIndex(index);
            }
        }
    }

    void loadFromDisk() {
        huixin::HuixinConfig config;
        if (!configPath_.isEmpty()) {
            huixin::loadConfig(config, configPath_.toStdString());
        }
        for (const KeyMeta &meta : keyMetas()) {
            const QString key = QString::fromLatin1(meta.key);
            std::string value;
            if (!huixin_cli::readKeyValue(config, meta.key, value)) {
                continue;
            }
            applyValueToWidget(key, QString::fromStdString(value));
        }
    }

    void requestReload() {
        if (!liveTools_) {
            return;
        }
        const QString exe = toolExecutable(QStringLiteral("huixin-settings"));
        if (exe.isEmpty()) {
            setStatus(QStringLiteral("已保存；未找到 huixin-settings，请重启输入法"),
                      true);
            return;
        }
        QProcess process;
        process.start(exe, {QStringLiteral("reload")});
        if (!process.waitForStarted(1500) || !process.waitForFinished(3000) ||
            process.exitStatus() != QProcess::NormalExit ||
            process.exitCode() != 0) {
            if (process.state() != QProcess::NotRunning) {
                process.kill();
                process.waitForFinished(500);
            }
            setStatus(QStringLiteral("已保存；重载失败（请重启输入法）"), true);
            return;
        }
        setStatus(QStringLiteral("已保存并请求输入法重载"), false);
    }

    bool commitValue(const QString &key, const QString &value,
                     bool syncWidget) {
        const std::string canonical =
            huixin_cli::canonicalKey(key.toUtf8().toStdString());
        if (canonical.empty()) {
            setStatus(QStringLiteral("未知配置项: ") + key, true);
            return false;
        }
        const QString name = QString::fromStdString(canonical);
        huixin::HuixinConfig config;
        if (!configPath_.isEmpty()) {
            huixin::loadConfig(config, configPath_.toStdString());
        }
        QString reason;
        if (!applyConfigValue(config, name, value, reason)) {
            setStatus(reason, true);
            return false;
        }
        if (!huixin::saveConfig(config, configPath_.toStdString())) {
            setStatus(QStringLiteral("写不进配置: ") + configPath_, true);
            return false;
        }
        if (syncWidget) {
            applyValueToWidget(name, readConfigString(configPath_, name));
        }
        setStatus(QStringLiteral("已保存 ") + name + QLatin1Char('=') + value,
                  false);
        requestReload();
        return true;
    }

    QString configPath_;
    bool liveTools_ = true;
    QMap<QString, QWidget *> controls_;
    QLabel *status_ = nullptr;
};

// ---- 短语页 ----

bool isBlankChar(char ch) {
    return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
}

std::string_view trimView(std::string_view text) {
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

enum class PhraseLineKind { Skip, Bad, Entry };

PhraseLineKind parsePhraseLine(std::string_view line, std::string &code,
                               std::string &phrase) {
    const std::string_view trimmed = trimView(line);
    if (trimmed.empty() || trimmed.front() == '#') {
        return PhraseLineKind::Skip;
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
        return PhraseLineKind::Bad;
    }
    const std::string_view left = trimView(trimmed.substr(0, split));
    const std::string_view right = trimView(trimmed.substr(split + 1));
    if (left.empty() || right.empty()) {
        return PhraseLineKind::Bad;
    }
    code.assign(left);
    phrase.assign(right);
    return PhraseLineKind::Entry;
}

struct PhraseDoc {
    std::vector<std::string> lines;
    bool finalNewline = true;
    bool exists = false;
};

struct PhraseEntry {
    std::size_t lineIndex = 0;
    std::string code;
    std::string phrase;
};

bool samePhraseContent(const PhraseDoc &a, const PhraseDoc &b) {
    return a.finalNewline == b.finalNewline && a.lines == b.lines;
}

bool loadPhraseDoc(const QString &path, PhraseDoc &doc, QString &reason) {
    doc = PhraseDoc();
    if (!QFileInfo::exists(path)) {
        return true;
    }
    doc.exists = true;
    std::string content;
    if (!readFileUtf8(path, content)) {
        reason = QStringLiteral("打不开: ") + path;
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

std::vector<PhraseEntry> collectPhraseEntries(const PhraseDoc &doc) {
    std::vector<PhraseEntry> out;
    for (std::size_t i = 0; i < doc.lines.size(); ++i) {
        PhraseEntry entry;
        if (parsePhraseLine(doc.lines[i], entry.code, entry.phrase) ==
            PhraseLineKind::Entry) {
            entry.lineIndex = i;
            out.push_back(std::move(entry));
        }
    }
    return out;
}

bool validatePhraseFields(std::string_view code, std::string_view phrase,
                          QString &reason) {
    if (phrase.empty()) {
        reason = QStringLiteral("短语不能为空");
        return false;
    }
    if (code.empty()) {
        reason = QStringLiteral("编码不能为空");
        return false;
    }
    if (code.front() == '#') {
        reason = QStringLiteral("编码不能以 # 开头");
        return false;
    }
    for (const char ch : code) {
        if (isBlankChar(ch)) {
            reason = QStringLiteral("编码不能含空白");
            return false;
        }
    }
    for (const char ch : phrase) {
        if (ch == '\n' || ch == '\r') {
            reason = QStringLiteral("短语不能含换行");
            return false;
        }
    }
    return true;
}

bool validatePhraseDoc(const PhraseDoc &doc, QString &reason) {
    std::unordered_set<std::string> seen;
    for (std::size_t i = 0; i < doc.lines.size(); ++i) {
        std::string code;
        std::string phrase;
        const PhraseLineKind kind = parsePhraseLine(doc.lines[i], code, phrase);
        if (kind == PhraseLineKind::Skip) {
            continue;
        }
        if (kind == PhraseLineKind::Bad) {
            reason = QStringLiteral("第 %1 行格式不对").arg(i + 1);
            return false;
        }
        if (!validatePhraseFields(code, phrase, reason)) {
            reason = QStringLiteral("第 %1 行: %2").arg(i + 1).arg(reason);
            return false;
        }
        if (!seen.insert(code).second) {
            reason = QStringLiteral("编码重复: ") +
                     QString::fromStdString(code);
            return false;
        }
    }
    return true;
}

bool savePhraseDoc(const QString &path, const PhraseDoc &doc,
                   QString &reason) {
    if (!validatePhraseDoc(doc, reason)) {
        return false;
    }
    if (QFileInfo::exists(path)) {
        QFile::remove(path + QStringLiteral(".bak"));
        QFile::copy(path, path + QStringLiteral(".bak"));
    }
    std::string content;
    for (std::size_t i = 0; i < doc.lines.size(); ++i) {
        content += doc.lines[i];
        if (i + 1 < doc.lines.size() || doc.finalNewline) {
            content.push_back('\n');
        }
    }
    if (!writeFileUtf8(path, content)) {
        reason = QStringLiteral("写不进: ") + path;
        return false;
    }
    return true;
}

class PhrasePage : public QWidget {
public:
    explicit PhrasePage(const QString &path, QWidget *parent = nullptr)
        : QWidget(parent), path_(path) {
        setObjectName(QStringLiteral("phrasePage"));
        buildUi();
        reloadFromDisk();
    }

    int entryCount() const {
        return static_cast<int>(entries_.size());
    }

    bool addEntry(const QString &code, const QString &phrase,
                  QString *reason = nullptr) {
        std::string codeText = code.trimmed().toUtf8().toStdString();
        std::string phraseText = phrase.trimmed().toUtf8().toStdString();
        QString why;
        if (!validatePhraseFields(codeText, phraseText, why)) {
            if (reason) {
                *reason = why;
            }
            return false;
        }
        for (const PhraseEntry &entry : entries_) {
            if (entry.code == codeText) {
                if (reason) {
                    *reason = QStringLiteral("编码重复: ") + code;
                }
                return false;
            }
        }
        PhraseDoc candidate = doc_;
        candidate.lines.push_back(codeText + "\t" + phraseText);
        candidate.finalNewline = true;
        QString validateReason;
        if (!validatePhraseDoc(candidate, validateReason)) {
            if (reason) {
                *reason = validateReason;
            }
            return false;
        }
        doc_ = std::move(candidate);
        refreshTable();
        updateSaveButton();
        return true;
    }

    bool saveToDisk(QString *reason = nullptr) {
        QString why;
        if (!validatePhraseDoc(doc_, why)) {
            if (reason) {
                *reason = why;
            }
            setHint(QStringLiteral("未写入: ") + why, true);
            return false;
        }
        if (!savePhraseDoc(path_, doc_, why)) {
            if (reason) {
                *reason = why;
            }
            setHint(QStringLiteral("保存失败: ") + why, true);
            return false;
        }
        doc_.exists = true;
        saved_ = doc_;
        updateSaveButton();
        setHint(QStringLiteral("已保存 %1 条").arg(entryCount()), false);
        return true;
    }

private:
    void buildUi() {
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(18, 16, 18, 14);
        layout->setSpacing(10);

        auto *title = new QLabel(QStringLiteral("短语"), this);
        ui_theme::setRole(title, "pageTitle");
        layout->addWidget(title);

        auto *subtitle = new QLabel(
            QStringLiteral("保存到用户短语表，文件变化后输入法下一次按键自动重载。"),
            this);
        ui_theme::setRole(subtitle, "muted");
        layout->addWidget(subtitle);

        auto *form = new QHBoxLayout;
        phraseEdit_ = new QLineEdit(this);
        phraseEdit_->setObjectName(QStringLiteral("phraseText"));
        phraseEdit_->setPlaceholderText(QStringLiteral("短语内容"));
        codeEdit_ = new QLineEdit(this);
        codeEdit_->setObjectName(QStringLiteral("phraseCode"));
        codeEdit_->setPlaceholderText(QStringLiteral("编码（缩写）"));
        form->addWidget(new QLabel(QStringLiteral("短语"), this));
        form->addWidget(phraseEdit_, 2);
        form->addWidget(new QLabel(QStringLiteral("编码"), this));
        form->addWidget(codeEdit_, 1);
        layout->addLayout(form);

        auto *buttons = new QHBoxLayout;
        auto *addButton = new QPushButton(QStringLiteral("添加"), this);
        addButton->setObjectName(QStringLiteral("phraseAdd"));
        auto *delButton = new QPushButton(QStringLiteral("删除"), this);
        delButton->setObjectName(QStringLiteral("phraseDelete"));
        saveButton_ = new QPushButton(QStringLiteral("保存"), this);
        saveButton_->setObjectName(QStringLiteral("phraseSave"));
        saveButton_->setEnabled(false);
        buttons->addWidget(addButton);
        buttons->addWidget(delButton);
        buttons->addWidget(saveButton_);
        buttons->addStretch();
        layout->addLayout(buttons);

        table_ = new QTableWidget(0, 2, this);
        table_->setObjectName(QStringLiteral("phraseTable"));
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
        hint_->setObjectName(QStringLiteral("phraseHint"));
        hint_->setWordWrap(true);
        ui_theme::setRole(hint_, "muted");
        layout->addWidget(hint_);

        pathLabel_ = new QLabel(path_, this);
        pathLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
        ui_theme::setRole(pathLabel_, "muted");
        layout->addWidget(pathLabel_);

        connect(addButton, &QPushButton::clicked, this, [this] { onAdd(); });
        connect(delButton, &QPushButton::clicked, this,
                [this] { onDelete(); });
        connect(saveButton_, &QPushButton::clicked, this,
                [this] { saveToDisk(); });
        connect(table_, &QTableWidget::itemSelectionChanged, this,
                [this] { onSelectionChanged(); });
    }

    void setHint(const QString &text, bool error) {
        ui_theme::setErrorState(hint_, error);
        hint_->setText(text);
    }

    void updateSaveButton() {
        if (saveButton_) {
            saveButton_->setEnabled(!samePhraseContent(saved_, doc_));
        }
    }

    void reloadFromDisk() {
        doc_ = PhraseDoc();
        QString reason;
        if (!loadPhraseDoc(path_, doc_, reason)) {
            setHint(reason, true);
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
        entries_ = collectPhraseEntries(doc_);
        table_->setRowCount(static_cast<int>(entries_.size()));
        for (int row = 0; row < static_cast<int>(entries_.size()); ++row) {
            const PhraseEntry &entry = entries_[static_cast<std::size_t>(row)];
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
        const PhraseEntry &entry = entries_[static_cast<std::size_t>(row)];
        phraseEdit_->setText(QString::fromStdString(entry.phrase));
        codeEdit_->setText(QString::fromStdString(entry.code));
    }

    void onAdd() {
        const QString phraseText = phraseEdit_->text().trimmed();
        const QString codeText = codeEdit_->text().trimmed();
        std::string phrase = phraseText.toUtf8().toStdString();
        std::string code = codeText.toUtf8().toStdString();
        QString reason;
        if (phrase.empty()) {
            reason = QStringLiteral("短语不能为空");
        } else if (code.empty()) {
            reason = QStringLiteral("编码不能为空");
        }
        if (!reason.isEmpty() || !validatePhraseFields(code, phrase, reason)) {
            setHint(QStringLiteral("未添加: ") + reason, true);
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
                setHint(QStringLiteral("编码重复: ") + codeText, true);
                return;
            }
        }
        PhraseDoc candidate = doc_;
        if (editing) {
            const std::size_t lineIndex =
                entries_[static_cast<std::size_t>(selectedRow)].lineIndex;
            candidate.lines[lineIndex] = code + "\t" + phrase;
        } else {
            candidate.lines.push_back(code + "\t" + phrase);
            candidate.finalNewline = true;
        }
        if (!validatePhraseDoc(candidate, reason)) {
            setHint(QStringLiteral("未添加: ") + reason, true);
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

    QString path_;
    PhraseDoc doc_;
    PhraseDoc saved_;
    std::vector<PhraseEntry> entries_;
    QLineEdit *phraseEdit_ = nullptr;
    QLineEdit *codeEdit_ = nullptr;
    QTableWidget *table_ = nullptr;
    QLabel *hint_ = nullptr;
    QLabel *pathLabel_ = nullptr;
    QPushButton *saveButton_ = nullptr;
};

// ---- 自定义页：用户表情/符号/颜文字表 ----

class CustomPage : public QWidget {
public:
    enum TableKind {
        EmojiTable = 0,
        SymbolsTable = 1,
        KaomojiTable = 2,
    };

    explicit CustomPage(const QString &tableDir, bool liveTools = false,
                        QWidget *parent = nullptr)
        : QWidget(parent), tableDir_(tableDir), liveTools_(liveTools) {
        setObjectName(QStringLiteral("customPage"));
        buildUi();
        reloadFromDisk();
    }

    QPushButton *exportButton() const { return exportButton_; }

    QPushButton *importButton() const { return importButton_; }

    bool exportTo(const QString &outDir, QString *reason = nullptr) {
        QString why;
        if (outDir.trimmed().isEmpty()) {
            why = QStringLiteral("未选择导出目录");
        } else if (runCustomTool(
                       {QStringLiteral("export"), QStringLiteral("--out"),
                        outDir, QStringLiteral("--tables-dir"), tableDir_},
                       &why)) {
            setHint(QStringLiteral("已导出三张用户表到: ") +
                        displayHomePath(outDir),
                    false);
            return true;
        }
        if (reason) {
            *reason = why;
        }
        setHint(QStringLiteral("导出失败: ") + why, true);
        return false;
    }

    bool importFrom(const QString &pkgDir, const QString &prefer = QStringLiteral("new"),
                    QString *reason = nullptr) {
        if (prefer != QLatin1String("local") &&
            prefer != QLatin1String("new")) {
            if (reason) {
                *reason = QStringLiteral("冲突策略只认 local 或 new");
            }
            setHint(QStringLiteral("导入失败: 冲突策略只认 local 或 new"), true);
            return false;
        }
        if (pkgDir.trimmed().isEmpty()) {
            if (reason) {
                *reason = QStringLiteral("未选择导入包");
            }
            setHint(QStringLiteral("导入失败: 未选择导入包"), true);
            return false;
        }
        QString why;
        if (!runCustomTool(
                {QStringLiteral("import"), QStringLiteral("--prefer"), prefer,
                 QStringLiteral("--tables-dir"), tableDir_,
                 QStringLiteral("--no-reload"), pkgDir},
                &why)) {
            if (reason) {
                *reason = why;
            }
            setHint(QStringLiteral("导入失败: ") + why, true);
            return false;
        }
        reloadFromDisk();
        if (liveTools_) {
            QString reloadError;
            if (!requestSettingsReload(&reloadError)) {
                setHint(QStringLiteral("已导入用户表，但重载失败（请重启输入法）"),
                        true);
                return true;
            }
            setHint(QStringLiteral("已导入用户表并请求输入法重载"), false);
            return true;
        }
        setHint(QStringLiteral("已导入用户表"), false);
        return true;
    }

    int tableIndex() const { return tableIndex_; }

    int rowCount() const { return table_ ? table_->rowCount() : 0; }

    int lastSkippedBadLines() const { return skippedBadLines_; }

    QTableWidget *table() const { return table_; }

    QString hintText() const { return hint_ ? hint_->text() : QString(); }

    QString currentFilePath() const {
        return QDir(tableDir_).filePath(fileNameFor(tableIndex_));
    }

    bool selectTable(int index) {
        if (index < 0 || index > 2) {
            return false;
        }
        if (selector_ == nullptr) {
            return false;
        }
        if (index == tableIndex_) {
            reloadFromDisk();
            return true;
        }
        selector_->setCurrentIndex(index);
        return true;
    }

    void addRow() {
        const int row = table_->rowCount();
        table_->insertRow(row);
        for (int col = 0; col < table_->columnCount(); ++col) {
            table_->setItem(row, col, new QTableWidgetItem(QString()));
        }
        table_->setCurrentCell(row, 0);
        setHint(QStringLiteral("已新增行，填完后点保存"), false);
    }

    bool deleteSelectedRow() {
        const int row = table_->currentRow();
        if (row < 0 || row >= table_->rowCount()) {
            setHint(QStringLiteral("先选中一行再删除"), true);
            return false;
        }
        table_->removeRow(row);
        setHint(QStringLiteral("已删除，点保存写入文件"), false);
        return true;
    }

    bool saveToDisk(QString *reason = nullptr) {
        const int columns = table_->columnCount();
        QString why;
        for (int row = 0; row < table_->rowCount() && why.isEmpty(); ++row) {
            bool allEmpty = true;
            for (int col = 0; col < columns; ++col) {
                const QTableWidgetItem *item = table_->item(row, col);
                if (item != nullptr &&
                    !item->text().trimmed().isEmpty()) {
                    allEmpty = false;
                    break;
                }
            }
            if (allEmpty) {
                why = QStringLiteral("第 %1 行为空").arg(row + 1);
                break;
            }
            for (int col = 0; col < columns; ++col) {
                const QTableWidgetItem *item = table_->item(row, col);
                const QString text =
                    item != nullptr ? item->text().trimmed() : QString();
                if (text.isEmpty()) {
                    why = QStringLiteral("第 %1 行第 %2 列为空")
                              .arg(row + 1)
                              .arg(col + 1);
                    break;
                }
                if (text.contains(QLatin1Char('\t')) ||
                    text.contains(QLatin1Char('\n')) ||
                    text.contains(QLatin1Char('\r'))) {
                    why = QStringLiteral("第 %1 行第 %2 列含制表符或换行")
                              .arg(row + 1)
                              .arg(col + 1);
                    break;
                }
            }
        }
        if (!why.isEmpty()) {
            if (reason) {
                *reason = why;
            }
            setHint(QStringLiteral("未写入: ") + why, true);
            return false;
        }
        QString content;
        for (int row = 0; row < table_->rowCount(); ++row) {
            for (int col = 0; col < columns; ++col) {
                if (col > 0) {
                    content += QLatin1Char('\t');
                }
                const QTableWidgetItem *item = table_->item(row, col);
                content += item != nullptr ? item->text().trimmed()
                                           : QString();
            }
            content += QLatin1Char('\n');
        }
        const QString path = currentFilePath();
        if (!writeFileUtf8(path, content.toUtf8().toStdString())) {
            why = QStringLiteral("写不进: ") + displayHomePath(path);
            if (reason) {
                *reason = why;
            }
            setHint(QStringLiteral("保存失败: ") + why, true);
            return false;
        }
        setHint(QStringLiteral("已保存 %1 条").arg(table_->rowCount()), false);
        return true;
    }

    void reloadFromDisk() {
        if (selector_ != nullptr) {
            tableIndex_ = selector_->currentIndex();
        }
        const int columns = columnCountFor(tableIndex_);
        const QString path = currentFilePath();
        pathLabel_->setText(path);
        table_->clearContents();
        table_->setRowCount(0);
        table_->setColumnCount(columns);
        table_->setHorizontalHeaderLabels(headersFor(tableIndex_));
        if (columns == 2) {
            table_->horizontalHeader()->setSectionResizeMode(
                0, QHeaderView::ResizeToContents);
            table_->horizontalHeader()->setSectionResizeMode(
                1, QHeaderView::Stretch);
        } else {
            table_->horizontalHeader()->setSectionResizeMode(
                0, QHeaderView::ResizeToContents);
            table_->horizontalHeader()->setSectionResizeMode(
                1, QHeaderView::ResizeToContents);
            table_->horizontalHeader()->setSectionResizeMode(
                2, QHeaderView::Stretch);
        }
        skippedBadLines_ = 0;
        QFile file(path);
        if (!file.exists()) {
            setHint(QStringLiteral("文件不存在，保存时创建"), false);
            return;
        }
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            setHint(QStringLiteral("读不了: ") + displayHomePath(path), true);
            return;
        }
        const QStringList lines =
            QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'));
        int row = 0;
        for (QString line : lines) {
            line.remove(QLatin1Char('\r'));
            const QString trimmed = line.trimmed();
            if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('#'))) {
                continue;
            }
            const QStringList fields = trimmed.split(QLatin1Char('\t'));
            if (fields.size() != columns) {
                ++skippedBadLines_;
                continue;
            }
            QStringList cells;
            bool valid = true;
            for (const QString &raw : fields) {
                const QString cell = raw.trimmed();
                if (cell.isEmpty()) {
                    valid = false;
                    break;
                }
                cells << cell;
            }
            if (valid && tableIndex_ == EmojiTable) {
                bool anyAlias = false;
                for (const QString &token :
                     cells[0].split(QLatin1Char(','))) {
                    if (!token.trimmed().isEmpty()) {
                        anyAlias = true;
                        break;
                    }
                }
                valid = anyAlias;
            }
            if (!valid) {
                ++skippedBadLines_;
                continue;
            }
            table_->insertRow(row);
            for (int col = 0; col < columns; ++col) {
                table_->setItem(row, col,
                                new QTableWidgetItem(cells[col]));
            }
            ++row;
        }
        table_->clearSelection();
        table_->setCurrentCell(-1, -1);
        if (skippedBadLines_ > 0) {
            setHint(QStringLiteral("已载入 %1 条，跳过 %2 条坏行")
                        .arg(row)
                        .arg(skippedBadLines_),
                    false);
        } else {
            setHint(QStringLiteral("已载入 %1 条").arg(row), false);
        }
    }

private:
    static int columnCountFor(int index) { return index == 2 ? 2 : 3; }

    static QString fileNameFor(int index) {
        switch (index) {
        case EmojiTable:
            return QStringLiteral("emoji-user.tsv");
        case SymbolsTable:
            return QStringLiteral("symbols-user.tsv");
        default:
            return QStringLiteral("kaomoji-user.tsv");
        }
    }

    static QStringList headersFor(int index) {
        switch (index) {
        case EmojiTable:
            return {QStringLiteral("别名"), QStringLiteral("表情"),
                    QStringLiteral("说明")};
        case SymbolsTable:
            return {QStringLiteral("别名"), QStringLiteral("符号"),
                    QStringLiteral("说明")};
        default:
            return {QStringLiteral("分类"), QStringLiteral("文本")};
        }
    }

    void buildUi() {
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(18, 16, 18, 14);
        layout->setSpacing(10);

        auto *title = new QLabel(QStringLiteral("自定义"), this);
        ui_theme::setRole(title, "pageTitle");
        layout->addWidget(title);

        auto *subtitle = new QLabel(
            QStringLiteral("管理用户表情、符号、颜文字表；保存后下次打开选择器"
                           "或重启面板生效。"),
            this);
        ui_theme::setRole(subtitle, "muted");
        layout->addWidget(subtitle);

        auto *top = new QHBoxLayout;
        top->addWidget(new QLabel(QStringLiteral("表"), this));
        selector_ = new QComboBox(this);
        selector_->setObjectName(QStringLiteral("customTableSelect"));
        selector_->addItems({QStringLiteral("表情"), QStringLiteral("符号"),
                             QStringLiteral("颜文字")});
        top->addWidget(selector_);
        top->addStretch();
        layout->addLayout(top);

        auto *buttons = new QHBoxLayout;
        auto *addButton = new QPushButton(QStringLiteral("新增行"), this);
        addButton->setObjectName(QStringLiteral("customAdd"));
        auto *delButton = new QPushButton(QStringLiteral("删除选中"), this);
        delButton->setObjectName(QStringLiteral("customDelete"));
        saveButton_ = new QPushButton(QStringLiteral("保存"), this);
        saveButton_->setObjectName(QStringLiteral("customSave"));
        auto *reloadButton = new QPushButton(QStringLiteral("刷新"), this);
        reloadButton->setObjectName(QStringLiteral("customReload"));
        exportButton_ = new QPushButton(QStringLiteral("导出…"), this);
        exportButton_->setObjectName(QStringLiteral("customExport"));
        importButton_ = new QPushButton(QStringLiteral("导入…"), this);
        importButton_->setObjectName(QStringLiteral("customImport"));
        buttons->addWidget(addButton);
        buttons->addWidget(delButton);
        buttons->addWidget(saveButton_);
        buttons->addWidget(reloadButton);
        buttons->addWidget(exportButton_);
        buttons->addWidget(importButton_);
        buttons->addStretch();
        layout->addLayout(buttons);

        table_ = new QTableWidget(0, 3, this);
        table_->setObjectName(QStringLiteral("customTable"));
        table_->setSelectionBehavior(QAbstractItemView::SelectRows);
        table_->setSelectionMode(QAbstractItemView::SingleSelection);
        table_->verticalHeader()->setVisible(false);
        layout->addWidget(table_, 1);

        hint_ = new QLabel(this);
        hint_->setObjectName(QStringLiteral("customHint"));
        hint_->setWordWrap(true);
        ui_theme::setRole(hint_, "muted");
        layout->addWidget(hint_);

        pathLabel_ = new QLabel(this);
        pathLabel_->setObjectName(QStringLiteral("customPath"));
        pathLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
        ui_theme::setRole(pathLabel_, "muted");
        layout->addWidget(pathLabel_);

        connect(selector_,
                static_cast<void (QComboBox::*)(int)>(
                    &QComboBox::currentIndexChanged),
                this, [this](int index) {
                    tableIndex_ = index;
                    reloadFromDisk();
                });
        connect(addButton, &QPushButton::clicked, this,
                [this] { addRow(); });
        connect(delButton, &QPushButton::clicked, this,
                [this] { deleteSelectedRow(); });
        connect(saveButton_, &QPushButton::clicked, this,
                [this] { saveToDisk(); });
        connect(reloadButton, &QPushButton::clicked, this,
                [this] { reloadFromDisk(); });
        connect(exportButton_, &QPushButton::clicked, this, [this] {
            if (!liveTools_) {
                setHint(QStringLiteral("自检模式不弹出导出对话框"), false);
                return;
            }
            const QString dir = QFileDialog::getSaveFileName(
                this, QStringLiteral("导出用户表"),
                QStringLiteral("huixin-custom-export"), QString());
            if (dir.isEmpty()) {
                return;
            }
            exportTo(dir);
        });
        connect(importButton_, &QPushButton::clicked, this, [this] {
            if (!liveTools_) {
                setHint(QStringLiteral("自检模式不弹出导入对话框"), false);
                return;
            }
            const QString pkg = QFileDialog::getExistingDirectory(
                this, QStringLiteral("选择用户表包目录"));
            if (pkg.isEmpty()) {
                return;
            }
            importFrom(pkg, QStringLiteral("new"));
        });
    }

    bool runCustomTool(const QStringList &args, QString *reason) {
        const QString exe = toolExecutable(QStringLiteral("huixin-custom"));
        if (exe.isEmpty()) {
            if (reason) {
                *reason = QStringLiteral("未找到 huixin-custom");
            }
            return false;
        }
        QProcess process;
        process.start(exe, args);
        if (!process.waitForStarted(1500)) {
            if (reason) {
                *reason = QStringLiteral("无法启动 huixin-custom");
            }
            return false;
        }
        if (!process.waitForFinished(5000)) {
            process.kill();
            process.waitForFinished(500);
            if (reason) {
                *reason = QStringLiteral("huixin-custom 超时");
            }
            return false;
        }
        if (process.exitStatus() != QProcess::NormalExit ||
            process.exitCode() != 0) {
            QString detail =
                QString::fromUtf8(process.readAllStandardError()).trimmed();
            if (detail.isEmpty()) {
                detail =
                    QString::fromUtf8(process.readAllStandardOutput()).trimmed();
            }
            detail = detail.section(QLatin1Char('\n'), 0, 0).trimmed();
            if (detail.startsWith(QLatin1String("error="))) {
                detail = detail.mid(6);
            }
            if (detail.isEmpty()) {
                detail = QStringLiteral("退出码 %1").arg(process.exitCode());
            }
            if (reason) {
                *reason = detail;
            }
            return false;
        }
        return true;
    }

    void setHint(const QString &text, bool error) {
        ui_theme::setErrorState(hint_, error);
        hint_->setText(text);
    }

    QString tableDir_;
    bool liveTools_ = false;
    int tableIndex_ = EmojiTable;
    int skippedBadLines_ = 0;
    QComboBox *selector_ = nullptr;
    QTableWidget *table_ = nullptr;
    QLabel *hint_ = nullptr;
    QLabel *pathLabel_ = nullptr;
    QPushButton *saveButton_ = nullptr;
    QPushButton *exportButton_ = nullptr;
    QPushButton *importButton_ = nullptr;
};

// ---- 自定义皮肤生成 ----

QString colorHex(const QColor &color) {
    return color.name(QColor::HexRgb).toUpper();
}

bool renderThemePng(const QString &path, const QColor &fill,
                    const QColor &border, qreal radius, bool withBorder) {
    constexpr int kSize = 48;
    constexpr int kScale = 8;
    QImage hi(kSize * kScale, kSize * kScale,
              QImage::Format_ARGB32_Premultiplied);
    hi.fill(Qt::transparent);
    QPainter painter(&hi);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.scale(kScale, kScale);
    if (withBorder) {
        painter.setPen(QPen(border, 1.0));
        painter.setBrush(fill);
        painter.drawRoundedRect(QRectF(0.5, 0.5, kSize - 1.0, kSize - 1.0),
                                radius, radius);
    } else {
        painter.setPen(Qt::NoPen);
        painter.setBrush(fill);
        painter.drawRoundedRect(QRectF(0, 0, kSize, kSize), radius, radius);
    }
    painter.end();
    const QImage out = hi.scaled(kSize, kSize, Qt::IgnoreAspectRatio,
                                 Qt::SmoothTransformation)
                           .convertToFormat(QImage::Format_ARGB32);
    return out.save(path, "PNG");
}

QString customThemeConf(const QColor &background, const QColor &border,
                        const QColor &text, const QColor &label,
                        const QColor &highlightText,
                        const QColor &highlightBg) {
    QString conf = QStringLiteral(R"(# 会心自定义主题：由设置中心生成。
# 颜色可在设置中心「皮肤 → 自定义皮肤」里重新调。

[Metadata]
Name=Huixin Custom
Name[zh_CN]=自定义
Version=1
Author=zhuweiye
Description=Custom palette
ScaleWithDPI=True

[InputPanel]
NormalColor=@TEXT@
HighlightColor=@TEXT@
HighlightBackgroundColor=@HLBG@
HighlightCandidateColor=@HLTEXT@
CandidateLabelColor=@LABEL@
HighlightCandidateLabelColor=@HLTEXT@
LabelTextSizeFactor=90
PageButtonAlignment=Last Candidate

[InputPanel/TextMargin]
Left=10
Right=10
Top=6
Bottom=6

[InputPanel/ContentMargin]
Left=2
Right=2
Top=2
Bottom=2

[InputPanel/Background]
Image=panel.png
Color=@BG@
BorderColor=@BORDER@
BorderWidth=1

[InputPanel/Background/Margin]
Left=10
Right=10
Top=10
Bottom=10

[InputPanel/Highlight]
Image=highlight.png
Color=@HLBG@
BorderColor=@HLBG@
BorderWidth=0

[InputPanel/Highlight/Margin]
Left=10
Right=10
Top=10
Bottom=10

[InputPanel/PrevPage]
Image=prev.svg

[InputPanel/PrevPage/ClickMargin]
Left=5
Right=5
Top=4
Bottom=4

[InputPanel/NextPage]
Image=next.svg

[InputPanel/NextPage/ClickMargin]
Left=5
Right=5
Top=4
Bottom=4

[Menu]
NormalColor=@TEXT@
HighlightCandidateColor=@HLTEXT@
Spacing=6

[Menu/Background]
Color=@BG@
BorderColor=@BORDER@
BorderWidth=1

[Menu/Background/Margin]
Left=10
Right=10
Top=10
Bottom=10

[Menu/ContentMargin]
Left=6
Right=6
Top=6
Bottom=6

[Menu/CheckBox]
Image=radio.svg

[Menu/SubMenu]
Image=arrow.svg

[Menu/Highlight]
Color=@HLBG@
BorderColor=@HLBG@
BorderWidth=0

[Menu/Highlight/Margin]
Left=10
Right=10
Top=10
Bottom=10

[Menu/Separator]
Color=@BORDER@

[Menu/TextMargin]
Left=10
Right=10
Top=6
Bottom=6

[AccentColorField]
0=Input Panel Border
1=Menu Border
2=Menu Separator
3=Menu Selected Item Background
)");
    conf.replace(QStringLiteral("@BG@"), colorHex(background));
    conf.replace(QStringLiteral("@BORDER@"), colorHex(border));
    conf.replace(QStringLiteral("@TEXT@"), colorHex(text));
    conf.replace(QStringLiteral("@LABEL@"), colorHex(label));
    conf.replace(QStringLiteral("@HLTEXT@"), colorHex(highlightText));
    conf.replace(QStringLiteral("@HLBG@"), colorHex(highlightBg));
    return conf;
}

bool generateCustomTheme(const QString &dataRoot, const QColor &background,
                         const QColor &border, const QColor &text,
                         const QColor &label, const QColor &highlightText,
                         const QColor &highlightBg, QString *error = nullptr) {
    const QColor colors[] = {background, border, text,
                             label, highlightText, highlightBg};
    for (const QColor &color : colors) {
        if (!color.isValid()) {
            if (error) {
                *error = QStringLiteral("颜色无效");
            }
            return false;
        }
    }
    const QString themeDir = QDir(dataRoot).filePath(
        QStringLiteral("fcitx5/themes/huixin-custom"));
    if (!QDir().mkpath(themeDir)) {
        if (error) {
            *error = QStringLiteral("建不了目录: ") + themeDir;
        }
        return false;
    }

    const QString textHex = colorHex(text);
    const QMap<QString, QString> svgs = {
        {QStringLiteral("arrow.svg"),
         QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                        "<svg xmlns=\"http://www.w3.org/2000/svg\" "
                        "width=\"12\" height=\"12\" viewBox=\"0 0 12 12\">\n"
                        "  <path d=\"M4 2 L8.5 6 L4 10 Z\" fill=\"") +
             textHex + QStringLiteral("\"/>\n</svg>\n")},
        {QStringLiteral("next.svg"),
         QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                        "<svg xmlns=\"http://www.w3.org/2000/svg\" "
                        "width=\"16\" height=\"20\" viewBox=\"0 0 16 20\">\n"
                        "  <path d=\"M5 5 L11 10 L5 15 Z\" fill=\"") +
             textHex + QStringLiteral("\"/>\n</svg>\n")},
        {QStringLiteral("prev.svg"),
         QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                        "<svg xmlns=\"http://www.w3.org/2000/svg\" "
                        "width=\"16\" height=\"20\" viewBox=\"0 0 16 20\">\n"
                        "  <path d=\"M11 5 L5 10 L11 15 Z\" fill=\"") +
             textHex + QStringLiteral("\"/>\n</svg>\n")},
        {QStringLiteral("radio.svg"),
         QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                        "<svg xmlns=\"http://www.w3.org/2000/svg\" "
                        "width=\"16\" height=\"16\" viewBox=\"0 0 16 16\">\n"
                        "  <circle cx=\"8\" cy=\"8\" r=\"6.2\" fill=\"none\" "
                        "stroke=\"") +
             textHex + QStringLiteral("\" stroke-width=\"1.4\"/>\n"
                                      "  <circle cx=\"8\" cy=\"8\" r=\"3.2\" "
                                      "fill=\"") +
             textHex + QStringLiteral("\"/>\n</svg>\n")},
    };

    const auto fail = [&](const QString &what) {
        if (error) {
            *error = what;
        }
        return false;
    };

    if (!writeFileUtf8(themeDir + QStringLiteral("/theme.conf"),
                       customThemeConf(background, border, text, label,
                                       highlightText, highlightBg)
                           .toStdString())) {
        return fail(QStringLiteral("写不了 theme.conf"));
    }
    if (!renderThemePng(themeDir + QStringLiteral("/panel.png"), background,
                        border, 8, true)) {
        return fail(QStringLiteral("写不了 panel.png"));
    }
    if (!renderThemePng(themeDir + QStringLiteral("/highlight.png"),
                        highlightBg, highlightBg, 6, false)) {
        return fail(QStringLiteral("写不了 highlight.png"));
    }
    for (auto it = svgs.constBegin(); it != svgs.constEnd(); ++it) {
        if (!writeFileUtf8(themeDir + QLatin1Char('/') + it.key(),
                           it.value().toStdString())) {
            return fail(QStringLiteral("写不了 ") + it.key());
        }
    }
    return true;
}

// ---- 皮肤页 ----

struct ThemeSpec {
    const char *theme;
    const char *title;
    const char *background;
    const char *border;
    const char *text;
    const char *accent;
    const char *label;
    const char *hlBg;
};

const std::vector<ThemeSpec> &themeSpecs() {
    static const std::vector<ThemeSpec> specs = {
        {"huixin", "会心·纸墨", "#F4EEE2", "#D9D2C4", "#1C2430",
         "#C9492F", "#7C7568", "#EFDACC"},
        {"huixin-ink", "会心·墨", "#1C2027", "#2B3442", "#E8E3D9",
         "#E8E3D9", "#D9D2C4", "#3A2F2A"},
        {"huixin-ivory", "会心·象牙", "#FAF7F0", "#2B3442", "#2B3442",
         "#2B3442", "#2B3442", "#EDE3C8"},
        {"huixin-contrast", "会心·高对比", "#000000", "#FFFFFF", "#FFFFFF",
         "#000000", "#FFFFFF", "#FFD400"},
        {"huixin-fresh", "会心·清新", "#F7FBFF", "#D3E2F0", "#1B3A5C",
         "#1F6FD0", "#1B3A5C", "#DCEBFA"},
        {"huixin-neon", "会心·霓虹", "#0B1020", "#1E2A44", "#C9D6F2",
         "#2CF2FF", "#5F7BA8", "#0E2C3F"},
    };
    return specs;
}

class ThemeCard : public QAbstractButton {
public:
    explicit ThemeCard(const ThemeSpec &spec, QWidget *parent = nullptr)
        : QAbstractButton(parent), spec_(spec) {
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setFixedSize(158, 122);
        setToolTip(QStringLiteral("点击切换到 ") +
                   QString::fromUtf8(spec.title));
        setObjectName(QStringLiteral("themeCard_") +
                      QString::fromLatin1(spec.theme));
    }

    QString themeName() const {
        return QString::fromLatin1(spec_.theme);
    }

    QString title() const { return QString::fromUtf8(spec_.title); }

    const ThemeSpec &spec() const { return spec_; }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QRectF box = QRectF(rect()).adjusted(1, 1, -1, -1);
        const QColor background(QString::fromLatin1(spec_.background));
        const QColor border(QString::fromLatin1(spec_.border));
        const QColor text(QString::fromLatin1(spec_.text));
        const QColor accent(QString::fromLatin1(spec_.accent));

        painter.setPen(Qt::NoPen);
        painter.setBrush(background);
        painter.drawRoundedRect(box, 8, 8);

        // 三块色样：底、字、强调。
        const qreal swatchSize = 22;
        const qreal swatchY = 16;
        const QColor swatches[3] = {background.darker(115), text, accent};
        for (int i = 0; i < 3; ++i) {
            const QRectF rect(16 + i * (swatchSize + 8), swatchY, swatchSize,
                              swatchSize);
            painter.setPen(QPen(border, 1));
            painter.setBrush(swatches[i]);
            painter.drawRoundedRect(rect.adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
        }

        QFont titleFont = font();
        titleFont.setPixelSize(13);
        titleFont.setBold(true);
        painter.setFont(titleFont);
        painter.setPen(text);
        painter.drawText(QRect(14, 52, width() - 28, 22),
                         Qt::AlignLeft | Qt::AlignVCenter,
                         QString::fromUtf8(spec_.title));

        QFont smallFont = font();
        smallFont.setPixelSize(10);
        painter.setFont(smallFont);
        QColor muted = text;
        muted.setAlpha(170);
        painter.setPen(muted);
        painter.drawText(QRect(14, 78, width() - 28, 18),
                         Qt::AlignLeft | Qt::AlignVCenter,
                         QString::fromLatin1(spec_.theme));

        if (isChecked()) {
            const QColor ring =
                accent.lightness() > 225 ? text : accent;
            painter.setPen(QPen(ring, 2));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(box.adjusted(1, 1, -1, -1), 8, 8);
            painter.setPen(ring);
            QFont badgeFont = font();
            badgeFont.setPixelSize(11);
            badgeFont.setBold(true);
            painter.setFont(badgeFont);
            painter.drawText(QRect(14, 97, width() - 28, 18),
                             Qt::AlignLeft | Qt::AlignVCenter,
                             QStringLiteral("当前"));
        }
    }

private:
    ThemeSpec spec_;
};

class SkinPreview : public QWidget {
public:
    explicit SkinPreview(const std::array<QColor, 6> &colors,
                         QWidget *parent = nullptr)
        : QWidget(parent), colors_(colors) {
        setObjectName(QStringLiteral("skinPreview"));
        setFixedSize(320, 120);
    }

    void setColors(const std::array<QColor, 6> &colors) {
        colors_ = colors;
        update();
    }

    std::array<QColor, 6> colors() const { return colors_; }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        // 面板：底 [0]，2px 描边 [1]。
        const QRectF panel(5, 5, 310, 110);
        painter.setPen(QPen(colors_[1], 2));
        painter.setBrush(colors_[0]);
        painter.drawRoundedRect(panel, 10, 10);

        // 一行四格候选。
        QFont ordinalFont = font();
        ordinalFont.setPixelSize(12);
        QFont candidateFont = font();
        candidateFont.setPixelSize(15);
        static const char *const ordinals[4] = {"1", "2", "3", "4"};
        for (int i = 0; i < 4; ++i) {
            const QRectF cell(18 + i * 72, 26, 66, 68);
            if (i == 0) {
                painter.setPen(Qt::NoPen);
                painter.setBrush(colors_[5]);
                painter.drawRoundedRect(cell, 6, 6);
            }
            const QColor ordinalColor = i == 0 ? colors_[4] : colors_[3];
            const QColor wordColor = i == 0 ? colors_[4] : colors_[2];
            painter.setFont(ordinalFont);
            painter.setPen(ordinalColor);
            painter.drawText(QRectF(cell.left() + 6, cell.top() + 6, 20, 16),
                             Qt::AlignLeft | Qt::AlignVCenter,
                             QString::fromLatin1(ordinals[i]));
            painter.setFont(candidateFont);
            painter.setPen(wordColor);
            painter.drawText(
                QRectF(cell.left(), cell.top() + 26, cell.width(), 32),
                Qt::AlignHCenter | Qt::AlignVCenter,
                i == 0 ? QStringLiteral("会心")
                       : QStringLiteral("主题预览"));
        }
    }

private:
    std::array<QColor, 6> colors_;
};

struct ThemeCheckSummary {
    bool parsed = false;
    bool ok = false;
    QString theme;
    int checks = 0;
    int fail = 0;
    QStringList failedItems;
};

// 解析 `huixin-theme --json check` 的 stdout。
ThemeCheckSummary parseThemeCheckOutput(const QString &text) {
    ThemeCheckSummary summary;
    QJsonParseError error;
    const QJsonDocument doc =
        QJsonDocument::fromJson(text.toUtf8(), &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject()) {
        return summary;
    }
    const QJsonObject root = doc.object();
    const QJsonValue summaryValue = root.value(QStringLiteral("summary"));
    if (!summaryValue.isObject()) {
        return summary;
    }
    const QJsonObject summaryObject = summaryValue.toObject();
    summary.parsed = true;
    summary.fail = summaryObject.value(QStringLiteral("fail")).toInt(0);
    summary.checks = summaryObject.value(QStringLiteral("checks")).toInt(0);
    summary.ok = root.value(QStringLiteral("ok")).toBool(false) &&
                 summary.fail == 0;
    const QJsonArray themes =
        root.value(QStringLiteral("themes")).toArray();
    const bool multiTheme = themes.size() > 1;
    for (const QJsonValue &themeValue : themes) {
        if (!themeValue.isObject()) {
            continue;
        }
        const QJsonObject themeObject = themeValue.toObject();
        const QString themeName =
            themeObject.value(QStringLiteral("theme")).toString();
        if (summary.theme.isEmpty()) {
            summary.theme = themeName;
        }
        if (summary.checks == 0) {
            summary.checks =
                themeObject.value(QStringLiteral("checks")).toInt(0);
        }
        const QJsonArray items =
            themeObject.value(QStringLiteral("items")).toArray();
        for (const QJsonValue &itemValue : items) {
            if (!itemValue.isObject()) {
                continue;
            }
            const QJsonObject item = itemValue.toObject();
            if (item.value(QStringLiteral("ok")).toBool(true)) {
                continue;
            }
            const QString name =
                item.value(QStringLiteral("name")).toString();
            summary.failedItems << (multiTheme && !themeName.isEmpty()
                                        ? themeName + QLatin1Char(':') + name
                                        : name);
        }
    }
    return summary;
}

// 取 `huixin-theme --json on/off` 输出里的 reload 状态；解析不了给空。
QString parseThemeReloadStatus(const QString &text) {
    QJsonParseError error;
    const QJsonDocument doc =
        QJsonDocument::fromJson(text.trimmed().toUtf8(), &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject()) {
        return {};
    }
    const QJsonValue value =
        doc.object().value(QStringLiteral("reload"));
    return value.isString() ? value.toString() : QString();
}

class SkinPage : public QWidget {
public:
    explicit SkinPage(const QString &classicUiPath, bool liveTools,
                      QWidget *parent = nullptr)
        : QWidget(parent),
          classicUiPath_(classicUiPath),
          liveTools_(liveTools) {
        setObjectName(QStringLiteral("skinPage"));
        buildUi();
        refreshCurrent();
    }

    int cardCount() const { return static_cast<int>(cards_.size()); }

    QStringList themeNames() const {
        QStringList names;
        for (const ThemeCard *card : cards_) {
            names << card->themeName();
        }
        return names;
    }

    QString currentTheme() const { return currentTheme_; }

    SkinPreview *preview() const { return preview_; }

    void setThemeChangedHandler(std::function<void()> handler) {
        onThemeChanged_ = std::move(handler);
    }

    bool applyTheme(const QString &theme) {
        if (!liveTools_) {
            setStatus(QStringLiteral("自检模式不切换皮肤"), false);
            return false;
        }
        QString output;
        if (!runThemeTool({QStringLiteral("--json"), QStringLiteral("on"),
                           theme},
                          nullptr, &output)) {
            setStatus(QStringLiteral("切换失败: ") + theme, true);
            return false;
        }
        const QString reload = parseThemeReloadStatus(output);
        refreshCurrent();
        notifyThemeChanged();
        if (reload != QLatin1String("ok")) {
            setStatus(QStringLiteral("已切换皮肤: %1；重载失败（请重启输入法）")
                          .arg(theme),
                      true);
            return false;
        }
        setStatus(QStringLiteral("已切换皮肤: ") + theme, false);
        return true;
    }

    bool restoreTheme() {
        if (!liveTools_) {
            setStatus(QStringLiteral("自检模式不还原主题"), false);
            return false;
        }
        QString output;
        if (!runThemeTool({QStringLiteral("--json"), QStringLiteral("off")},
                          nullptr, &output)) {
            setStatus(QStringLiteral("没有可还原的原主题"), true);
            return false;
        }
        const QString reload = parseThemeReloadStatus(output);
        refreshCurrent();
        notifyThemeChanged();
        if (reload != QLatin1String("ok")) {
            setStatus(
                QStringLiteral("已还原原主题；重载失败（请重启输入法）"), true);
            return false;
        }
        setStatus(QStringLiteral("已还原原主题"), false);
        return true;
    }

    bool exportThemeTo(const QString &file) {
        lastExitCode_ = -1;
        if (!liveTools_) {
            setStatus(QStringLiteral("自检不导出主题"), true);
            return false;
        }
        const QString theme = currentTheme_.isEmpty()
                                  ? QStringLiteral("huixin")
                                  : currentTheme_;
        int exitCode = -1;
        if (!runThemeTool(
                {QStringLiteral("export"), theme, file}, &exitCode)) {
            lastExitCode_ = exitCode;
            setStatus(QStringLiteral("导出失败: ") + file, true);
            return false;
        }
        lastExitCode_ = exitCode;
        setStatus(QStringLiteral("已导出: ") + file, false);
        return true;
    }

    bool importThemeFrom(const QString &file, bool force) {
        lastExitCode_ = -1;
        if (!liveTools_) {
            setStatus(QStringLiteral("自检不导入主题"), true);
            return false;
        }
        QStringList args;
        args << QStringLiteral("import");
        if (force) {
            args << QStringLiteral("--force");
        }
        args << file;
        int exitCode = -1;
        const bool ok = runThemeTool(args, &exitCode);
        lastExitCode_ = exitCode;
        if (!ok) {
            if (exitCode == 4) {
                setStatus(QStringLiteral("导入失败: 主题已存在"), true);
            } else if (exitCode == 1) {
                setStatus(QStringLiteral("导入失败: 体检未通过"), true);
            } else if (exitCode == 2) {
                setStatus(QStringLiteral("导入失败: 包不合法"), true);
            } else {
                setStatus(QStringLiteral("导入失败: ") + file, true);
            }
            return false;
        }
        refreshCurrent();
        setStatus(QStringLiteral("已导入主题包: ") + file, false);
        return true;
    }

    bool checkCurrentTheme() {
        if (!liveTools_) {
            setStatus(QStringLiteral("自检模式不体检主题"), true);
            return false;
        }
        const QString theme = currentTheme_.isEmpty()
                                  ? QStringLiteral("huixin")
                                  : currentTheme_;
        int exitCode = -1;
        QString output;
        runThemeTool({QStringLiteral("--json"), QStringLiteral("check"),
                      theme},
                     &exitCode, &output);
        const ThemeCheckSummary summary = parseThemeCheckOutput(output);
        // 体检失败也是正常退出码 1，stdout 仍带完整 JSON。
        if ((exitCode != 0 && exitCode != 1) || !summary.parsed) {
            setStatus(QStringLiteral("体检失败: ") + theme, true);
            return false;
        }
        if (summary.ok && exitCode == 0 &&
            summary.failedItems.isEmpty()) {
            setStatus(QStringLiteral("体检通过: %1（%2 项）")
                          .arg(theme)
                          .arg(summary.checks),
                      false);
            return true;
        }
        if (!summary.failedItems.isEmpty()) {
            setStatus(QStringLiteral("体检未通过: %1 失败项 %2")
                          .arg(theme)
                          .arg(summary.failedItems.join(
                              QStringLiteral(","))),
                      true);
        } else {
            setStatus(QStringLiteral("体检未通过: ") + theme, true);
        }
        return false;
    }

    void setCustomDataRoot(const QString &root) { customDataRoot_ = root; }

    bool applyCustomTheme() {
        const QString root = customDataRoot_.isEmpty()
                                 ? xdgDir("XDG_DATA_HOME", ".local/share")
                                 : customDataRoot_;
        QString error;
        if (!generateCustomTheme(root, customColors_[0], customColors_[1],
                                 customColors_[2], customColors_[3],
                                 customColors_[4], customColors_[5], &error)) {
            setStatus(QStringLiteral("生成自定义皮肤失败: ") + error, true);
            return false;
        }
        if (!liveTools_) {
            setStatus(QStringLiteral("已生成自定义皮肤: huixin-custom"), false);
            return true;
        }
        QString output;
        if (!runThemeTool({QStringLiteral("--json"), QStringLiteral("on"),
                           QStringLiteral("huixin-custom")},
                          nullptr, &output)) {
            setStatus(QStringLiteral("应用自定义皮肤失败: huixin-custom"), true);
            return false;
        }
        const QString reload = parseThemeReloadStatus(output);
        refreshCurrent();
        notifyThemeChanged();
        if (reload != QLatin1String("ok")) {
            setStatus(
                QStringLiteral(
                    "已应用自定义皮肤: huixin-custom；重载失败（请重启输入法）"),
                true);
            return false;
        }
        setStatus(QStringLiteral("已应用自定义皮肤: huixin-custom"), false);
        return true;
    }

private:
    void buildUi() {
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(18, 16, 18, 14);
        layout->setSpacing(12);

        auto *title = new QLabel(QStringLiteral("皮肤"), this);
        ui_theme::setRole(title, "pageTitle");
        layout->addWidget(title);

        auto *subtitle = new QLabel(
            QStringLiteral("一键切换会心皮肤（写入 classicui.conf 的 Theme 与 Font）。"),
            this);
        ui_theme::setRole(subtitle, "muted");
        subtitle->setWordWrap(true);
        layout->addWidget(subtitle);

        auto *cardsRow = new QHBoxLayout;
        cardsRow->setSpacing(12);
        for (const ThemeSpec &spec : themeSpecs()) {
            auto *card = new ThemeCard(spec, this);
            const QString theme = card->themeName();
            const QString command =
                theme == QLatin1String("huixin-neon")
                    ? QStringLiteral("neon")
                    : theme;
            connect(card, &QAbstractButton::clicked, this,
                    [this, command, spec] {
                        preview_->setColors(
                            {QColor(QString::fromLatin1(spec.background)),
                             QColor(QString::fromLatin1(spec.border)),
                             QColor(QString::fromLatin1(spec.text)),
                             QColor(QString::fromLatin1(spec.label)),
                             QColor(QString::fromLatin1(spec.accent)),
                             QColor(QString::fromLatin1(spec.hlBg))});
                        applyTheme(command);
                    });
            cardsRow->addWidget(card);
            cards_.push_back(card);
        }
        cardsRow->addStretch();
        layout->addLayout(cardsRow);

        auto *customTitle = new QLabel(QStringLiteral("自定义皮肤"), this);
        ui_theme::setRole(customTitle, "sectionTitle");
        layout->addWidget(customTitle);

        auto *colorRow = new QHBoxLayout;
        colorRow->setSpacing(10);
        struct ColorEntry {
            const char *label;
            const char *initial;
        };
        static const ColorEntry entries[6] = {
            {"背景", "#F4EEE2"},     {"描边", "#D9D2C4"},
            {"文字", "#1C2430"},     {"序号", "#7C7568"},
            {"高亮文字", "#C9492F"}, {"高亮底", "#EFDACC"},
        };
        for (int i = 0; i < 6; ++i) {
            auto *column = new QVBoxLayout;
            column->setSpacing(3);
            auto *label = new QLabel(QString::fromUtf8(entries[i].label), this);
            label->setAlignment(Qt::AlignHCenter);
            ui_theme::setRole(label, "muted");
            auto *swatch = new QPushButton(this);
            swatch->setObjectName(QStringLiteral("skinCustomColor%1").arg(i));
            swatch->setFixedSize(52, 24);
            swatch->setCursor(Qt::PointingHandCursor);
            swatch->setToolTip(QStringLiteral("点击选择") +
                               QString::fromUtf8(entries[i].label) +
                               QStringLiteral("颜色"));
            customColors_[i] = QColor(QString::fromLatin1(entries[i].initial));
            customSwatches_[i] = swatch;
            updateSwatch(swatch, customColors_[i]);
            const QString colorName = QString::fromUtf8(entries[i].label);
            connect(swatch, &QPushButton::clicked, this,
                    [this, i, colorName, swatch] {
                        const QColor picked = QColorDialog::getColor(
                            customColors_[i], this,
                            QStringLiteral("选择") + colorName);
                        if (picked.isValid()) {
                            customColors_[i] = picked;
                            preview_->setColors(customColors_);
                            updateSwatch(swatch, picked);
                        }
                    });
            column->addWidget(label);
            column->addWidget(swatch);
            colorRow->addLayout(column);
        }
        colorRow->addStretch();
        layout->addLayout(colorRow);

        preview_ = new SkinPreview(customColors_, this);
        layout->addWidget(preview_);

        auto *customActions = new QHBoxLayout;
        auto *customApplyButton =
            new QPushButton(QStringLiteral("生成并应用"), this);
        customApplyButton->setObjectName(QStringLiteral("skinCustomApply"));
        connect(customApplyButton, &QPushButton::clicked, this,
                [this] { applyCustomTheme(); });
        customActions->addWidget(customApplyButton);
        customActions->addStretch();
        layout->addLayout(customActions);

        auto *actions = new QHBoxLayout;
        auto *restoreButton = new QPushButton(QStringLiteral("还原原主题"), this);
        restoreButton->setObjectName(QStringLiteral("skinRestore"));
        connect(restoreButton, &QPushButton::clicked, this,
                [this] { restoreTheme(); });
        actions->addWidget(restoreButton);
        auto *exportButton =
            new QPushButton(QStringLiteral("导出当前皮肤…"), this);
        exportButton->setObjectName(QStringLiteral("skinExport"));
        connect(exportButton, &QPushButton::clicked, this, [this] {
            if (!liveTools_) {
                exportThemeTo(QString());
                return;
            }
            const QString theme = currentTheme_.isEmpty()
                                      ? QStringLiteral("huixin")
                                      : currentTheme_;
            const QString file = QFileDialog::getSaveFileName(
                this, QStringLiteral("导出当前皮肤"),
                theme + QStringLiteral("-theme.tar.gz"),
                QStringLiteral("主题包 (*.tar.gz)"));
            if (file.isEmpty()) {
                return;
            }
            exportThemeTo(file);
        });
        actions->addWidget(exportButton);
        auto *importButton =
            new QPushButton(QStringLiteral("导入主题包…"), this);
        importButton->setObjectName(QStringLiteral("skinImport"));
        connect(importButton, &QPushButton::clicked, this, [this] {
            if (!liveTools_) {
                importThemeFrom(QString(), false);
                return;
            }
            const QString file = QFileDialog::getOpenFileName(
                this, QStringLiteral("导入主题包"), QString(),
                QStringLiteral("主题包 (*.tar.gz)"));
            if (file.isEmpty()) {
                return;
            }
            if (!importThemeFrom(file, false) && lastExitCode_ == 4) {
                const auto answer = QMessageBox::question(
                    this, QStringLiteral("导入主题包"),
                    QStringLiteral("覆盖已存在的主题？"));
                if (answer == QMessageBox::Yes) {
                    importThemeFrom(file, true);
                }
            }
        });
        actions->addWidget(importButton);
        auto *checkButton =
            new QPushButton(QStringLiteral("体检当前主题"), this);
        checkButton->setObjectName(QStringLiteral("skinCheck"));
        connect(checkButton, &QPushButton::clicked, this,
                [this] { checkCurrentTheme(); });
        actions->addWidget(checkButton);
        actions->addStretch();
        layout->addLayout(actions);

        hint_ = new QLabel(
            QStringLiteral("切换后自动热重载候选窗；失败时提示手动重启。"
                           "悬浮条每秒读取主题并跟随换肤。"),
            this);
        hint_->setObjectName(QStringLiteral("skinHint"));
        ui_theme::setRole(hint_, "muted");
        hint_->setWordWrap(true);
        layout->addWidget(hint_);
        layout->addStretch();
    }

    void updateSwatch(QPushButton *swatch, const QColor &color) {
        const QString hex = colorHex(color);
        swatch->setStyleSheet(
            QStringLiteral("QPushButton { background-color: %1; "
                           "border: 1px solid #8A8170; border-radius: 4px; "
                           "padding: 0; }")
                .arg(hex));
        swatch->setText(QString());
    }

    void setStatus(const QString &text, bool error) {
        if (!hint_) {
            return;
        }
        ui_theme::setErrorState(hint_, error);
        hint_->setText(text);
    }

    void refreshCurrent() {
        currentTheme_ = readTopLevelTheme(classicUiPath_);
        for (ThemeCard *card : cards_) {
            const QSignalBlocker blocker(card);
            card->setChecked(card->themeName() == currentTheme_);
            card->update();
        }
    }

    void notifyThemeChanged() {
        if (onThemeChanged_) {
            onThemeChanged_();
        }
    }

    bool runThemeTool(const QStringList &args, int *exitCode = nullptr,
                      QString *standardOutput = nullptr) {
        if (exitCode) {
            *exitCode = -1;
        }
        if (standardOutput) {
            standardOutput->clear();
        }
        const QString exe = toolExecutable(QStringLiteral("huixin-theme"));
        if (exe.isEmpty()) {
            return false;
        }
        QProcess process;
        process.start(exe, args);
        if (!process.waitForStarted(1500)) {
            return false;
        }
        if (!process.waitForFinished(4000)) {
            process.kill();
            process.waitForFinished(500);
            return false;
        }
        if (standardOutput) {
            *standardOutput =
                QString::fromUtf8(process.readAllStandardOutput());
        }
        const bool normalExit = process.exitStatus() == QProcess::NormalExit;
        const int code = normalExit ? process.exitCode() : -1;
        if (exitCode) {
            *exitCode = code;
        }
        return normalExit && code == 0;
    }

    QString classicUiPath_;
    bool liveTools_ = true;
    QString customDataRoot_;
    std::array<QColor, 6> customColors_;
    std::array<QPushButton *, 6> customSwatches_{};
    SkinPreview *preview_ = nullptr;
    QString currentTheme_;
    int lastExitCode_ = -1;
    std::vector<ThemeCard *> cards_;
    QLabel *hint_ = nullptr;
    std::function<void()> onThemeChanged_;
};

// ---- 词库导入页 ----

struct DictImportStats {
    bool ok = false;
    int added = 0;
    int skipped = 0;
    int bad = 0;
    QString message;
};

class DictPage : public QWidget {
public:
    explicit DictPage(const QString &dictPath, QWidget *parent = nullptr)
        : QWidget(parent), dictPath_(dictPath) {
        setObjectName(QStringLiteral("dictPage"));
        buildUi();
        refreshView();
    }

    DictImportStats importFile(const QString &file) {
        DictImportStats stats;
        if (file.isEmpty() || !QFileInfo(file).isReadable()) {
            stats.message = QStringLiteral("文件不存在或读不了: ") + file;
            setStatus(stats.message, true);
            return stats;
        }
        std::string content;
        if (!readFileUtf8(file, content)) {
            stats.message = QStringLiteral("读不了: ") + file;
            setStatus(stats.message, true);
            return stats;
        }
        if (content.rfind("\xEF\xBB\xBF", 0) == 0) {
            content.erase(0, 3);
        }

        std::vector<std::string> existingLines;
        std::string existingContent;
        if (QFileInfo::exists(dictPath_) &&
            readFileUtf8(dictPath_, existingContent)) {
            std::size_t start = 0;
            while (start <= existingContent.size()) {
                const std::size_t newline = existingContent.find('\n', start);
                if (newline == std::string::npos) {
                    if (start < existingContent.size()) {
                        std::string line =
                            existingContent.substr(start);
                        if (!line.empty() && line.back() == '\r') {
                            line.pop_back();
                        }
                        existingLines.push_back(std::move(line));
                    }
                    break;
                }
                std::string line =
                    existingContent.substr(start, newline - start);
                if (!line.empty() && line.back() == '\r') {
                    line.pop_back();
                }
                existingLines.push_back(std::move(line));
                start = newline + 1;
                if (start == existingContent.size()) {
                    break;
                }
            }
        }

        std::unordered_set<std::string> present;
        for (const std::string &line : existingLines) {
            std::string word;
            std::string pinyin;
            if (huixin::parseUserDictLine(line, word, pinyin) ==
                huixin::UserDictLine::Entry) {
                present.insert(word + "\t" + pinyin);
            }
        }

        std::vector<std::string> addedRows;
        std::size_t start = 0;
        while (start <= content.size()) {
            const std::size_t newline = content.find('\n', start);
            std::string line = newline == std::string::npos
                                   ? content.substr(start)
                                   : content.substr(start, newline - start);
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            const std::string_view trimmed = trimView(line);
            if (!trimmed.empty() && trimmed.front() != '#') {
                std::string normalizedLine(trimmed);
                if (normalizedLine.find('\t') == std::string::npos) {
                    const std::size_t space = normalizedLine.find(' ');
                    if (space != std::string::npos) {
                        normalizedLine[space] = '\t';
                    }
                }
                std::string word;
                std::string pinyin;
                if (huixin::parseUserDictLine(normalizedLine, word, pinyin) !=
                    huixin::UserDictLine::Entry) {
                    ++stats.bad;
                } else {
                    const std::string row = word + "\t" + pinyin;
                    if (!present.insert(row).second) {
                        ++stats.skipped;
                    } else {
                        addedRows.push_back(row);
                        ++stats.added;
                    }
                }
            }
            if (newline == std::string::npos) {
                break;
            }
            start = newline + 1;
        }

        if (!addedRows.empty()) {
            bool hasTrailingNewline =
                !existingContent.empty() && existingContent.back() == '\n';
            std::string out;
            for (std::size_t i = 0; i < existingLines.size(); ++i) {
                out += existingLines[i];
                if (i + 1 < existingLines.size() || hasTrailingNewline ||
                    !addedRows.empty()) {
                    out.push_back('\n');
                }
            }
            for (const std::string &row : addedRows) {
                out += row;
                out.push_back('\n');
            }
            if (!writeFileUtf8(dictPath_, out)) {
                stats.message = QStringLiteral("写不进用户词库: ") + dictPath_;
                setStatus(stats.message, true);
                return stats;
            }
        }
        refreshView();
        stats.ok = true;
        stats.message = QStringLiteral("导入完成：新增 %1 条，跳过 %2 条，坏行 %3 条")
                            .arg(stats.added)
                            .arg(stats.skipped)
                            .arg(stats.bad);
        setStatus(stats.message, stats.bad > 0);
        return stats;
    }

    int entryCount() const { return entryCount_; }

    QString dictPath() const { return dictPath_; }

private:
    void buildUi() {
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(18, 16, 18, 14);
        layout->setSpacing(10);

        auto *title = new QLabel(QStringLiteral("词库导入"), this);
        ui_theme::setRole(title, "pageTitle");
        layout->addWidget(title);

        auto *subtitle = new QLabel(
            QStringLiteral("选一个 txt 文件导入常用词，每行「词<TAB>拼音」；也支持导出文件头行。"),
            this);
        ui_theme::setRole(subtitle, "muted");
        subtitle->setWordWrap(true);
        layout->addWidget(subtitle);

        auto *buttons = new QHBoxLayout;
        auto *importButton = new QPushButton(QStringLiteral("选择 txt 导入…"), this);
        importButton->setObjectName(QStringLiteral("dictImport"));
        auto *viewButton = new QPushButton(QStringLiteral("查看当前用户词库"), this);
        viewButton->setObjectName(QStringLiteral("dictView"));
        buttons->addWidget(importButton);
        buttons->addWidget(viewButton);
        buttons->addStretch();
        layout->addLayout(buttons);

        view_ = new QPlainTextEdit(this);
        view_->setObjectName(QStringLiteral("dictViewText"));
        view_->setReadOnly(true);
        view_->setPlaceholderText(QStringLiteral("用户词库为空"));
        layout->addWidget(view_, 1);

        status_ = new QLabel(this);
        status_->setObjectName(QStringLiteral("dictStatus"));
        status_->setWordWrap(true);
        ui_theme::setRole(status_, "muted");
        layout->addWidget(status_);

        pathLabel_ = new QLabel(dictPath_, this);
        pathLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
        ui_theme::setRole(pathLabel_, "muted");
        layout->addWidget(pathLabel_);

        connect(importButton, &QPushButton::clicked, this, [this] {
            const QString file = QFileDialog::getOpenFileName(
                this, QStringLiteral("选择常用词 txt"), QString(),
                QStringLiteral("文本文件 (*.txt);;所有文件 (*)"));
            if (!file.isEmpty()) {
                importFile(file);
            }
        });
        connect(viewButton, &QPushButton::clicked, this, [this] {
            refreshView();
            setStatus(QStringLiteral("当前用户词库共 %1 条").arg(entryCount_),
                      false);
        });
    }

    void setStatus(const QString &text, bool error) {
        if (!status_) {
            return;
        }
        ui_theme::setErrorState(status_, error);
        status_->setText(text);
    }

    void refreshView() {
        entryCount_ = 0;
        int bad = 0;
        QStringList rows;
        std::string content;
        if (QFileInfo::exists(dictPath_) && readFileUtf8(dictPath_, content)) {
            std::size_t start = 0;
            while (start <= content.size()) {
                const std::size_t newline = content.find('\n', start);
                std::string line =
                    newline == std::string::npos
                        ? content.substr(start)
                        : content.substr(start, newline - start);
                if (!line.empty() && line.back() == '\r') {
                    line.pop_back();
                }
                std::string word;
                std::string pinyin;
                const huixin::UserDictLine kind =
                    huixin::parseUserDictLine(line, word, pinyin);
                if (kind == huixin::UserDictLine::Entry) {
                    ++entryCount_;
                    rows << (QString::fromStdString(word) + QLatin1Char('\t') +
                             QString::fromStdString(pinyin));
                } else if (kind == huixin::UserDictLine::Bad) {
                    ++bad;
                }
                if (newline == std::string::npos) {
                    break;
                }
                start = newline + 1;
            }
        }
        if (view_) {
            view_->setPlainText(rows.join(QLatin1Char('\n')));
        }
        if (status_ && status_->text().isEmpty()) {
            setStatus(QStringLiteral("当前用户词库共 %1 条，坏行 %2 条")
                          .arg(entryCount_)
                          .arg(bad),
                      false);
        }
    }

    QString dictPath_;
    QPlainTextEdit *view_ = nullptr;
    QLabel *status_ = nullptr;
    QLabel *pathLabel_ = nullptr;
    int entryCount_ = 0;
};

class LearningPage : public QWidget {
public:
    explicit LearningPage(const QString &configPath, const QString &learningDir,
                          bool liveTools, QWidget *parent = nullptr)
        : QWidget(parent),
          configPath_(configPath),
          learningDir_(learningDir.isEmpty() ? defaultLearningDir()
                                             : learningDir),
          liveTools_(liveTools) {
        setObjectName(QStringLiteral("learnPage"));
        buildUi();
        reloadData();
    }

    void reloadData();

    int weightRowCount() const { return static_cast<int>(aggregates_.size()); }
    int globalEntryCount() const;
    int appEntryCount() const { return static_cast<int>(appRows_.size()); }
    int contextEntryCount() const { return static_cast<int>(ngramRows_.size()); }
    int totalBackspaceCount() const;
    QStringList topApps() const;
    double globalWeightOf(const QString &pattern, const QString &target) const;
    double appWeightOf(const QString &app, const QString &pattern,
                       const QString &target) const;
    QString globalLineOf(const QString &pattern, const QString &target) const;
    QStringList abbrevSummary() const;

    bool setGlobalWeight(const QString &pattern, const QString &target,
                         double value);
    bool setAppWeight(const QString &app, const QString &pattern,
                      const QString &target, double value);
    bool removeWord(const QString &pattern, const QString &target);
    bool removeGlobalWeight(const QString &pattern, const QString &target);
    bool resetGlobalLearning();
    bool scaleAppWeights(const QString &app, double factor);
    bool clearAppWeights(const QString &app);
    int abbrevCount() const;
    bool addAbbrev(const QString &key, const QString &word, double weight,
                   QString *reason = nullptr);
    bool removeAbbrev(const QString &key, const QString &word);
    bool clearAbbrevs();
    bool applyDeleteOnce(const QString &pattern, const QString &target);
    bool zeroWord(const QString &pattern, const QString &target);
    bool setContextWeight(double value);
    double contextWeight() const;
    QString learningDir() const { return learningDir_; }
    int decayEntryCount() const {
        return static_cast<int>(decayRows_.size());
    }
    bool decayEngineAvailable() const { return decayEngineAvailable_; }
    QString decayNoticeText() const {
        return decayNotice_ != nullptr ? decayNotice_->text() : QString();
    }
    int visibleRowCount() const;
    QString resultCountText() const;
    QString detailText() const;
    QString toastText() const { return toastText_; }
    QStringList decaySummary() const;
    bool batchAdjustSelected(double delta);
    bool resetWordToDefault(const QString &pattern, const QString &target);
    bool renameAbbrevKey(const QString &oldKey, const QString &word,
                         const QString &newKey, QString *reason = nullptr);
    bool clearDecayEntry(const QString &word,
                         const QString &pattern = QString());
    bool resetDecayFactor(const QString &word,
                          const QString &pattern = QString());

    void applyThemePalette(const huixin::theme::Palette &palette) {
        if (chart_) {
            chart_->setThemePalette(palette);
        }
    }

private:
    QString weightsPath() const {
        return learningDir_ + QStringLiteral("/weights.tsv");
    }
    QString appPath() const {
        return learningDir_ + QStringLiteral("/app-weights.tsv");
    }
    QString undoPath() const {
        return learningDir_ + QStringLiteral("/undo.tsv");
    }
    QString ngramPath() const {
        return learningDir_ + QStringLiteral("/ngram.tsv");
    }

    void buildUi();
    QWidget *buildOverviewPage();
    QWidget *buildWeightsPage();
    QWidget *buildAppsPage();
    QWidget *buildGlobalPage();
    QWidget *buildGreedyPage();
    QWidget *buildBackspacePage();
    QWidget *buildAbbrevPage();
    QFrame *makeCard(const QString &title, QLabel *&valueLabel,
                     QWidget *parent);

    void setStatus(const QString &text, bool error);
    void showToast(const QString &text);
    bool confirmAction(const QString &title, const QString &text);
    void maybeReload(const QString &savedText);
    void updateOverview();
    void refillAppFilter();
    void refreshWeightTable();
    void updateDetailPanel();
    void rebuildAppCards();
    void refreshGreedyFromDisk();
    void updateGreedyLabel(double value);
    bool commitContextWeightFromSpin();
    void refreshBackspace();
    void refreshAbbrevTable();
    QString selectedWeightKey(QString &appOut) const;
    QList<QPair<QString, QString>> selectedWeightKeys() const;
    void editWeightCell(int row, int column);
    void handleWeightItemChanged(QTableWidgetItem *item);
    void showWeightContextMenu(const QPoint &pos);
    void promptEditAbbrevKey();
    void resetSelectedToDefault();
    double contextWeightFromDisk() const;
    huixin::GreedyDecayType decayModeFromDisk() const;
    int decayTimeFromDisk() const;
    int decayCharsFromDisk() const;
    double decayFactorOf(const DecayRow &row) const;
    QString decayRemainingText(const DecayRow &row) const;
    const DecayRow *findDecayRow(const std::string &pattern,
                                 const std::string &word) const;
    void refreshDecayFromEngine();
    bool sendDecayCommand(const QString &command, QString *reason);

    QString configPath_;
    QString learningDir_;
    bool liveTools_ = true;
    std::vector<GlobalWeightRow> globalRows_;
    std::vector<AppWeightRow> appRows_;
    std::vector<NgramRow> ngramRows_;
    std::vector<DecayRow> decayRows_;
    bool decayEngineAvailable_ = false;
    std::vector<AbbrevEntry> abbrevEntries_;
    std::map<std::string, WordAggregate> aggregates_;
    std::vector<std::tuple<std::string, std::string, int>> backspaceRows_;

    QTabWidget *tabs_ = nullptr;
    QLabel *status_ = nullptr;
    QLabel *decayNotice_ = nullptr;

    // 总览
    QLabel *totalLabel_ = nullptr;
    QLabel *contextLabel_ = nullptr;
    QLabel *appLabel_ = nullptr;
    QLabel *globalLabel_ = nullptr;
    QLabel *backspaceLabel_ = nullptr;
    QLabel *topAppsLabel_ = nullptr;

    // 权重表
    QLineEdit *searchEdit_ = nullptr;
    QComboBox *appFilter_ = nullptr;
    QComboBox *sortCombo_ = nullptr;
    QCheckBox *scopeGlobal_ = nullptr;
    QCheckBox *scopeApp_ = nullptr;
    QCheckBox *scopeContext_ = nullptr;
    QCheckBox *scopeAbbrev_ = nullptr;
    QCheckBox *scopeDecay_ = nullptr;
    QLabel *resultCountLabel_ = nullptr;
    QLabel *detailLabel_ = nullptr;
    QLabel *toast_ = nullptr;
    QTimer *toastTimer_ = nullptr;
    QTableWidget *weightTable_ = nullptr;
    bool firstWeightFill_ = true;
    bool fillingTable_ = false;
    QString toastText_;

    // 应用
    QWidget *appsHost_ = nullptr;
    QVBoxLayout *appsLayout_ = nullptr;

    // 贪心强度
    QSlider *greedySlider_ = nullptr;
    QDoubleSpinBox *greedySpin_ = nullptr;
    QLabel *greedyValue_ = nullptr;
    bool greedySyncing_ = false;

    // 退格频次
    CorrectionBarChart *chart_ = nullptr;
    QPushButton *deleteOnceButton_ = nullptr;
    QPushButton *zeroWordButton_ = nullptr;
    int selectedBackspace_ = -1;

    // 简拼
    QLineEdit *abbrevKeyEdit_ = nullptr;
    QLineEdit *abbrevWordEdit_ = nullptr;
    QDoubleSpinBox *abbrevWeightSpin_ = nullptr;
    QTableWidget *abbrevTable_ = nullptr;
};

inline void LearningPage::buildUi() {
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(18, 16, 18, 14);
    layout->setSpacing(10);

    auto *title = new QLabel(QStringLiteral("学习"), this);
    ui_theme::setRole(title, "pageTitle");
    layout->addWidget(title);

    auto *subtitle = new QLabel(
        QStringLiteral("可视化学习权重、应用桶、贪心强度、退格频次与简拼表；"
                       "修改直接写回 learning 目录现有文件。"),
        this);
    ui_theme::setRole(subtitle, "muted");
    subtitle->setWordWrap(true);
    layout->addWidget(subtitle);

    tabs_ = new QTabWidget(this);
    tabs_->setObjectName(QStringLiteral("learnTabs"));
    tabs_->addTab(buildOverviewPage(), QStringLiteral("总览"));
    tabs_->addTab(buildWeightsPage(), QStringLiteral("权重表"));
    tabs_->addTab(buildAppsPage(), QStringLiteral("应用"));
    tabs_->addTab(buildGlobalPage(), QStringLiteral("全局"));
    tabs_->addTab(buildGreedyPage(), QStringLiteral("贪心强度"));
    tabs_->addTab(buildBackspacePage(), QStringLiteral("退格频次"));
    tabs_->addTab(buildAbbrevPage(), QStringLiteral("简拼"));
    layout->addWidget(tabs_, 1);

    status_ = new QLabel(QStringLiteral("数据目录：") + learningDir_, this);
    status_->setObjectName(QStringLiteral("learnStatus"));
    status_->setWordWrap(true);
    ui_theme::setRole(status_, "muted");
    auto *bottom = new QHBoxLayout;
    bottom->addWidget(status_, 1);
    toast_ = new QLabel(QStringLiteral("已保存"), this);
    toast_->setObjectName(QStringLiteral("learnToast"));
    toast_->setVisible(false);
    bottom->addWidget(toast_);
    layout->addLayout(bottom);
    toastTimer_ = new QTimer(this);
    toastTimer_->setSingleShot(true);
    connect(toastTimer_, &QTimer::timeout, this, [this] {
        if (toast_ != nullptr) {
            toast_->setVisible(false);
        }
    });
}

inline QFrame *LearningPage::makeCard(const QString &title,
                                      QLabel *&valueLabel, QWidget *parent) {
    auto *card = new QFrame(parent);
    card->setObjectName(QStringLiteral("learnCard"));
    card->setFrameShape(QFrame::NoFrame);
    auto *box = new QVBoxLayout(card);
    box->setContentsMargins(14, 10, 14, 10);
    box->setSpacing(4);
    auto *caption = new QLabel(title, card);
    ui_theme::setRole(caption, "mutedSmall");
    box->addWidget(caption);
    valueLabel = new QLabel(QStringLiteral("—"), card);
    ui_theme::setRole(valueLabel, "metric");
    box->addWidget(valueLabel);
    return card;
}

inline QWidget *LearningPage::buildOverviewPage() {
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(14, 14, 14, 14);
    layout->setSpacing(12);

    auto *grid = new QGridLayout;
    grid->setSpacing(12);
    grid->addWidget(makeCard(QStringLiteral("学习总条数"), totalLabel_, page),
                    0, 0);
    grid->addWidget(makeCard(QStringLiteral("上下文层（ngram 搭配）"),
                             contextLabel_, page),
                    0, 1);
    grid->addWidget(makeCard(QStringLiteral("应用层"), appLabel_, page), 0, 2);
    grid->addWidget(makeCard(QStringLiteral("全局层"), globalLabel_, page), 1,
                    0);
    grid->addWidget(makeCard(QStringLiteral("总退格 / 纠正次数"),
                             backspaceLabel_, page),
                    1, 1);
    layout->addLayout(grid);

    auto *appsCard = new QFrame(page);
    appsCard->setObjectName(QStringLiteral("learnCard"));
    appsCard->setFrameShape(QFrame::NoFrame);
    auto *appsBox = new QVBoxLayout(appsCard);
    appsBox->setContentsMargins(14, 10, 14, 10);
    auto *caption = new QLabel(QStringLiteral("常用应用 Top5"), appsCard);
    ui_theme::setRole(caption, "mutedSmall");
    appsBox->addWidget(caption);
    topAppsLabel_ = new QLabel(QStringLiteral("—"), appsCard);
    topAppsLabel_->setWordWrap(true);
    appsBox->addWidget(topAppsLabel_);
    layout->addWidget(appsCard);

    auto *note = new QLabel(
        QStringLiteral("口径：上下文层取 learning/ngram.tsv 数据行数；应用层取 "
                       "app-weights.tsv 行数；全局层取 weights.tsv 正向行数；"
                       "退格/纠正次数 = retype/retract 行的 nEff + 抑制行数。"),
        page);
    note->setWordWrap(true);
    ui_theme::setRole(note, "muted");
    layout->addWidget(note);

    auto *buttons = new QHBoxLayout;
    auto *refresh = new QPushButton(QStringLiteral("刷新"), page);
    refresh->setObjectName(QStringLiteral("learnRefresh"));
    buttons->addWidget(refresh);
    buttons->addStretch();
    layout->addLayout(buttons);
    connect(refresh, &QPushButton::clicked, this, [this] {
        reloadData();
        setStatus(QStringLiteral("已刷新学习数据"), false);
    });
    layout->addStretch();
    return page;
}

inline QWidget *LearningPage::buildWeightsPage() {
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(14, 12, 14, 12);
    layout->setSpacing(8);

    auto *filters = new QHBoxLayout;
    searchEdit_ = new QLineEdit(page);
    searchEdit_->setObjectName(QStringLiteral("learnSearch"));
    searchEdit_->setPlaceholderText(
        QStringLiteral("搜索词、拼音/简拼、keys（即时过滤）"));
    auto *clearSearch = new QPushButton(QStringLiteral("清除"), page);
    clearSearch->setObjectName(QStringLiteral("learnSearchClear"));
    filters->addWidget(new QLabel(QStringLiteral("搜索"), page));
    filters->addWidget(searchEdit_, 3);
    filters->addWidget(clearSearch);
    layout->addLayout(filters);

    auto *query = new QHBoxLayout;
    query->addWidget(new QLabel(QStringLiteral("作用域"), page));
    auto makeScope = [this, page, query](const QString &text,
                                         const QString &name,
                                         QCheckBox *&box) {
        box = new QCheckBox(text, page);
        box->setObjectName(name);
        box->setChecked(true);
        query->addWidget(box);
    };
    makeScope(QStringLiteral("全局"), QStringLiteral("learnScopeGlobal"),
              scopeGlobal_);
    makeScope(QStringLiteral("应用"), QStringLiteral("learnScopeApp"),
              scopeApp_);
    makeScope(QStringLiteral("上下文(贪心)"),
              QStringLiteral("learnScopeContext"), scopeContext_);
    makeScope(QStringLiteral("简拼"), QStringLiteral("learnScopeAbbrev"),
              scopeAbbrev_);
    makeScope(QStringLiteral("贪心衰减中"),
              QStringLiteral("learnScopeDecay"), scopeDecay_);
    query->addSpacing(8);
    query->addWidget(new QLabel(QStringLiteral("应用筛选"), page));
    appFilter_ = new QComboBox(page);
    appFilter_->setObjectName(QStringLiteral("learnAppFilter"));
    query->addWidget(appFilter_);
    query->addWidget(new QLabel(QStringLiteral("排序"), page));
    sortCombo_ = new QComboBox(page);
    sortCombo_->setObjectName(QStringLiteral("learnSort"));
    sortCombo_->addItem(QStringLiteral("按权重降序"),
                        QStringLiteral("weight"));
    sortCombo_->addItem(QStringLiteral("按次数"), QStringLiteral("count"));
    sortCombo_->addItem(QStringLiteral("按最近时间"),
                        QStringLiteral("recent"));
    query->addWidget(sortCombo_);
    resultCountLabel_ = new QLabel(QStringLiteral("匹配 0 条 / 共 0 条"), page);
    resultCountLabel_->setObjectName(QStringLiteral("learnResultCount"));
    ui_theme::setRole(resultCountLabel_, "muted");
    query->addWidget(resultCountLabel_);
    query->addStretch();
    layout->addLayout(query);

    auto *actions = new QHBoxLayout;
    auto makeButton = [page, actions](const QString &text, const QString &name) {
        auto *button = new QPushButton(text, page);
        button->setObjectName(name);
        actions->addWidget(button);
        return button;
    };
    auto *batchPlus = makeButton(QStringLiteral("批量 +0.1"),
                                 QStringLiteral("learnBatchPlus"));
    auto *batchMinus = makeButton(QStringLiteral("批量 −0.1"),
                                  QStringLiteral("learnBatchMinus"));
    auto *batchZero = makeButton(QStringLiteral("批量置零…"),
                                 QStringLiteral("learnBatchZero"));
    auto *batchDelete = makeButton(QStringLiteral("批量删除…"),
                                   QStringLiteral("learnBatchDelete"));
    auto *editAbbrev = makeButton(QStringLiteral("编辑简拼键…"),
                                  QStringLiteral("learnEditAbbrevKey"));
    auto *resetDefault = makeButton(QStringLiteral("重置为默认"),
                                    QStringLiteral("learnResetDefault"));
    auto *deleteButton = makeButton(QStringLiteral("删除选中词条"),
                                    QStringLiteral("learnDeleteWord"));
    auto *deleteGlobal = makeButton(QStringLiteral("仅删全局权重"),
                                    QStringLiteral("learnDeleteGlobalInline"));
    auto *decayClear = makeButton(QStringLiteral("立即清除衰减条目"),
                                  QStringLiteral("learnDecayClear"));
    auto *decayReset = makeButton(QStringLiteral("衰减 factor 重置为 1"),
                                  QStringLiteral("learnDecayReset"));
    actions->addStretch();
    layout->addLayout(actions);

    auto *hint = new QLabel(
        QStringLiteral("双击 app / global 权重格行内改数值，回车提交并读回校验；"
                       "双击词行查看详情；右键有单行菜单。批量操作针对选中行。"
                       "贪心衰减条目只在当前输入法会话内存里，设置中心实时查询；"
                       "关掉或重启输入法会话后清空。"),
        page);
    hint->setWordWrap(true);
    ui_theme::setRole(hint, "muted");
    layout->addWidget(hint);
    decayNotice_ = new QLabel(page);
    decayNotice_->setObjectName(QStringLiteral("learnDecayNotice"));
    decayNotice_->setWordWrap(true);
    ui_theme::setErrorState(decayNotice_, true);
    decayNotice_->setVisible(false);
    layout->addWidget(decayNotice_);

    weightTable_ = new QTableWidget(0, 10, page);
    weightTable_->setObjectName(QStringLiteral("learnTable"));
    weightTable_->setHorizontalHeaderLabels(
        {QStringLiteral("词"), QStringLiteral("拼音/简拼"),
         QStringLiteral("context 权重/原权重"), QStringLiteral("app 权重"),
         QStringLiteral("global 权重"), QStringLiteral("次数 n"),
         QStringLiteral("最近时间"), QStringLiteral("作用域"),
         QStringLiteral("衰减 factor"), QStringLiteral("剩余")});
    weightTable_->horizontalHeader()->setSectionResizeMode(
        0, QHeaderView::Stretch);
    for (int col = 1; col < 9; ++col) {
        weightTable_->horizontalHeader()->setSectionResizeMode(
            col, QHeaderView::ResizeToContents);
    }
    weightTable_->horizontalHeader()->setStretchLastSection(true);
    weightTable_->verticalHeader()->setVisible(false);
    weightTable_->setAlternatingRowColors(true);
    weightTable_->setSelectionBehavior(QAbstractItemView::SelectRows);
    weightTable_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    weightTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    weightTable_->setSortingEnabled(false);
    weightTable_->setContextMenuPolicy(Qt::CustomContextMenu);
    layout->addWidget(weightTable_, 1);

    detailLabel_ = new QLabel(QStringLiteral("选中一行查看详情"), page);
    detailLabel_->setObjectName(QStringLiteral("learnDetail"));
    detailLabel_->setWordWrap(true);
    detailLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    ui_theme::setRole(detailLabel_, "muted");
    layout->addWidget(detailLabel_);

    connect(searchEdit_, &QLineEdit::textChanged, this,
            [this](const QString &) { refreshWeightTable(); });
    connect(clearSearch, &QPushButton::clicked, this,
            [this] { searchEdit_->clear(); });
    for (QCheckBox *scope : {scopeGlobal_, scopeApp_, scopeContext_,
                             scopeAbbrev_, scopeDecay_}) {
        connect(scope, &QCheckBox::toggled, this, [this](bool) {
            refreshDecayFromEngine();
            refreshWeightTable();
        });
    }
    connect(appFilter_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) {
                refreshDecayFromEngine();
                refreshWeightTable();
            });
    connect(sortCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) { refreshWeightTable(); });
    connect(weightTable_, &QTableWidget::itemChanged, this,
            [this](QTableWidgetItem *item) { handleWeightItemChanged(item); });
    connect(weightTable_, &QTableWidget::cellDoubleClicked, this,
            [this](int row, int column) {
                if (column == 3 || column == 4) {
                    editWeightCell(row, column);
                } else {
                    weightTable_->setCurrentCell(row, 0);
                    updateDetailPanel();
                }
            });
    connect(weightTable_, &QTableWidget::currentCellChanged, this,
            [this](int, int, int, int) { updateDetailPanel(); });
    connect(weightTable_, &QTableWidget::customContextMenuRequested, this,
            [this](const QPoint &pos) { showWeightContextMenu(pos); });
    connect(batchPlus, &QPushButton::clicked, this, [this] {
        if (batchAdjustSelected(0.1)) {
            maybeReload(QStringLiteral("已批量增加权重 0.1"));
        } else {
            setStatus(QStringLiteral("没有可调整的选中行"), true);
        }
    });
    connect(batchMinus, &QPushButton::clicked, this, [this] {
        if (batchAdjustSelected(-0.1)) {
            maybeReload(QStringLiteral("已批量减少权重 0.1"));
        } else {
            setStatus(QStringLiteral("没有可调整的选中行"), true);
        }
    });
    connect(batchZero, &QPushButton::clicked, this, [this] {
        const auto keys = selectedWeightKeys();
        if (keys.isEmpty()) {
            setStatus(QStringLiteral("先选中至少一行再置零"), true);
            return;
        }
        if (!confirmAction(
                QStringLiteral("批量置零"),
                QStringLiteral("把选中的 %1 个词条权重置零并写抑制？")
                    .arg(keys.size()))) {
            return;
        }
        int changed = 0;
        for (const auto &[pattern, target] : keys) {
            if (zeroWord(pattern, target)) {
                ++changed;
            }
        }
        if (changed > 0) {
            maybeReload(QStringLiteral("已批量置零 %1 条").arg(changed));
        } else {
            setStatus(QStringLiteral("没有可置零的选中行"), true);
        }
    });
    connect(batchDelete, &QPushButton::clicked, this, [this] {
        const auto keys = selectedWeightKeys();
        if (keys.isEmpty()) {
            setStatus(QStringLiteral("先选中至少一行再删除"), true);
            return;
        }
        if (!confirmAction(
                QStringLiteral("批量删除"),
                QStringLiteral("删除选中的 %1 个词条在全局层与应用层的全部权重？")
                    .arg(keys.size()))) {
            return;
        }
        int changed = 0;
        for (const auto &[pattern, target] : keys) {
            if (removeWord(pattern, target)) {
                ++changed;
            }
        }
        if (changed > 0) {
            maybeReload(QStringLiteral("已批量删除 %1 条").arg(changed));
        } else {
            setStatus(QStringLiteral("没有可删除的选中行"), true);
        }
    });
    connect(editAbbrev, &QPushButton::clicked, this,
            [this] { promptEditAbbrevKey(); });
    connect(resetDefault, &QPushButton::clicked, this,
            [this] { resetSelectedToDefault(); });
    connect(deleteButton, &QPushButton::clicked, this, [this] {
        QString app;
        const QString key = selectedWeightKey(app);
        if (key.isEmpty()) {
            setStatus(QStringLiteral("先选中一行再删除"), true);
            return;
        }
        const int tab = key.indexOf(QLatin1Char('\t'));
        const QString pattern = key.left(tab);
        const QString target = key.mid(tab + 1);
        if (!confirmAction(
                QStringLiteral("删除词条"),
                QStringLiteral("删除「%1 (%2)」在全局层与应用层的全部权重？")
                    .arg(target, pattern))) {
            return;
        }
        if (removeWord(pattern, target)) {
            maybeReload(QStringLiteral("已删除词条：") + target);
        } else {
            setStatus(QStringLiteral("删除失败，未找到可删行"), true);
        }
    });
    connect(deleteGlobal, &QPushButton::clicked, this, [this] {
        QString app;
        const QString key = selectedWeightKey(app);
        if (key.isEmpty()) {
            setStatus(QStringLiteral("先选中一行再删除"), true);
            return;
        }
        const int tab = key.indexOf(QLatin1Char('\t'));
        const QString pattern = key.left(tab);
        const QString target = key.mid(tab + 1);
        if (!confirmAction(
                QStringLiteral("删除全局权重"),
                QStringLiteral("只删除「%1 (%2)」的全局层权重？应用层保留。")
                    .arg(target, pattern))) {
            return;
        }
        if (removeGlobalWeight(pattern, target)) {
            maybeReload(QStringLiteral("已删除全局权重：") + target);
        } else {
            setStatus(QStringLiteral("没有可删除的全局权重"), true);
        }
    });
    connect(decayClear, &QPushButton::clicked, this, [this] {
        QString app;
        const QString key = selectedWeightKey(app);
        if (key.isEmpty()) {
            setStatus(QStringLiteral("先在「贪心衰减中」选中一条"), true);
            return;
        }
        const int tab = key.indexOf(QLatin1Char('\t'));
        const QString pattern = key.left(tab);
        const QString target = key.mid(tab + 1);
        const DecayRow *row = findDecayRow(pattern.toStdString(),
                                           target.toStdString());
        if (row == nullptr) {
            setStatus(QStringLiteral("选中行当前不在贪心衰减中"), true);
            return;
        }
        const QString word = QString::fromStdString(row->word);
        if (clearDecayEntry(word, pattern)) {
            setStatus(QStringLiteral("已立即清除衰减条目：") + word, false);
            showToast(QStringLiteral("已清除"));
        } else {
            setStatus(QStringLiteral("清除衰减条目失败"), true);
        }
    });
    connect(decayReset, &QPushButton::clicked, this, [this] {
        QString app;
        const QString key = selectedWeightKey(app);
        if (key.isEmpty()) {
            setStatus(QStringLiteral("先在「贪心衰减中」选中一条"), true);
            return;
        }
        const int tab = key.indexOf(QLatin1Char('\t'));
        const QString pattern = key.left(tab);
        const QString target = key.mid(tab + 1);
        const DecayRow *row = findDecayRow(pattern.toStdString(),
                                           target.toStdString());
        if (row == nullptr) {
            setStatus(QStringLiteral("选中行当前不在贪心衰减中"), true);
            return;
        }
        const QString word = QString::fromStdString(row->word);
        if (resetDecayFactor(word, pattern)) {
            setStatus(QStringLiteral("已把衰减 factor 重置为 1：") + word,
                      false);
            showToast(QStringLiteral("已重置"));
        } else {
            setStatus(QStringLiteral("重置衰减 factor 失败"), true);
        }
    });
    return page;
}
inline QWidget *LearningPage::buildAppsPage() {
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(14, 12, 14, 12);
    layout->setSpacing(8);

    auto *note = new QLabel(
        QStringLiteral("按 inputContext->program() 分桶；整体权重系数是乘数，"
                       "确认后乘到该应用全部词条并写回 app-weights.tsv。"),
        page);
    note->setWordWrap(true);
    ui_theme::setRole(note, "muted");
    layout->addWidget(note);

    auto *scroll = new QScrollArea(page);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    appsHost_ = new QWidget(scroll);
    appsLayout_ = new QVBoxLayout(appsHost_);
    appsLayout_->setContentsMargins(2, 2, 8, 2);
    appsLayout_->setSpacing(10);
    scroll->setWidget(appsHost_);
    layout->addWidget(scroll, 1);
    return page;
}

inline QWidget *LearningPage::buildGlobalPage() {
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(14, 12, 14, 12);
    layout->setSpacing(10);

    auto *note = new QLabel(
        QStringLiteral("初始化全局学习会清空 weights.tsv（全局正向与抑制）、"
                       "undo.tsv（撤销栈）与 ngram.tsv（上下文层）；"
                       "保留 app-weights.tsv 应用层。此操作不可撤销。"),
        page);
    note->setWordWrap(true);
    ui_theme::setRole(note, "muted");
    layout->addWidget(note);

    auto *resetRow = new QHBoxLayout;
    auto *resetButton =
        new QPushButton(QStringLiteral("初始化全局学习…"), page);
    resetButton->setObjectName(QStringLiteral("learnResetGlobal"));
    resetButton->setProperty("danger", true);
    resetRow->addWidget(resetButton);
    resetRow->addStretch();
    layout->addLayout(resetRow);
    connect(resetButton, &QPushButton::clicked, this, [this] {
        if (!confirmAction(
                QStringLiteral("初始化全局学习"),
                QStringLiteral("确定清空全局层与上下文层？应用层会保留。"))) {
            return;
        }
        if (!confirmAction(
                QStringLiteral("再次确认"),
                QStringLiteral("将删除 learning/weights.tsv、undo.tsv 与 "
                               "ngram.tsv，且不可撤销。真的要继续？"))) {
            return;
        }
        if (resetGlobalLearning()) {
            maybeReload(QStringLiteral("已初始化全局学习（保留应用层）"));
        } else {
            setStatus(QStringLiteral("初始化全局学习失败"), true);
        }
    });

    auto *deleteBox = new QFrame(page);
    deleteBox->setObjectName(QStringLiteral("learnCard"));
    deleteBox->setFrameShape(QFrame::NoFrame);
    auto *deleteLayout = new QVBoxLayout(deleteBox);
    deleteLayout->setContentsMargins(14, 12, 14, 12);
    deleteLayout->setSpacing(6);
    auto *deleteTitle =
        new QLabel(QStringLiteral("删除指定词条的全局权重"), deleteBox);
    ui_theme::setRole(deleteTitle, "sectionTitle");
    deleteLayout->addWidget(deleteTitle);
    auto *form = new QHBoxLayout;
    auto *patternEdit = new QLineEdit(deleteBox);
    patternEdit->setObjectName(QStringLiteral("learnGlobalDeletePattern"));
    patternEdit->setPlaceholderText(QStringLiteral("拼音/简拼，如 anli"));
    auto *targetEdit = new QLineEdit(deleteBox);
    targetEdit->setObjectName(QStringLiteral("learnGlobalDeleteTarget"));
    targetEdit->setPlaceholderText(QStringLiteral("词，如 按理"));
    auto *deleteButton =
        new QPushButton(QStringLiteral("删除该词全局权重"), deleteBox);
    deleteButton->setObjectName(QStringLiteral("learnDeleteGlobal"));
    form->addWidget(patternEdit, 1);
    form->addWidget(targetEdit, 1);
    form->addWidget(deleteButton);
    deleteLayout->addLayout(form);
    layout->addWidget(deleteBox);

    connect(deleteButton, &QPushButton::clicked, this,
            [this, patternEdit, targetEdit] {
                const QString pattern = patternEdit->text().trimmed();
                const QString target = targetEdit->text().trimmed();
                if (pattern.isEmpty() || target.isEmpty()) {
                    setStatus(QStringLiteral("拼音与词都要填"), true);
                    return;
                }
                if (!confirmAction(
                        QStringLiteral("删除全局权重"),
                        QStringLiteral("删除「%1 (%2)」的全局正向与抑制权重？")
                            .arg(target, pattern))) {
                    return;
                }
                if (removeGlobalWeight(pattern, target)) {
                    maybeReload(QStringLiteral("已删除全局权重：") + target);
                    patternEdit->clear();
                    targetEdit->clear();
                } else {
                    setStatus(QStringLiteral("没有找到该词的全局权重"), true);
                }
            });
    layout->addStretch();
    return page;
}

inline QWidget *LearningPage::buildGreedyPage() {
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(14, 14, 14, 14);
    layout->setSpacing(10);

    auto *title = new QLabel(
        QStringLiteral("贪心强度（上下文权重 ContextWeight）"), page);
    ui_theme::setRole(title, "subTitle");
    layout->addWidget(title);
    auto *note = new QLabel(
        QStringLiteral("写入 huixin.conf 的 ContextWeight，默认 1.70，"
                       "范围 0–5；插件按键时读取并作用到会话排序器。"),
        page);
    note->setWordWrap(true);
    ui_theme::setRole(note, "muted");
    layout->addWidget(note);

    greedyValue_ = new QLabel(QStringLiteral("当前值：1.70"), page);
    ui_theme::setRole(greedyValue_, "accentMetric");
    layout->addWidget(greedyValue_);

    greedySlider_ = new QSlider(Qt::Horizontal, page);
    greedySlider_->setObjectName(QStringLiteral("learnGreedySlider"));
    greedySlider_->setRange(0, 500);
    greedySlider_->setSingleStep(5);
    layout->addWidget(greedySlider_);

    auto *row = new QHBoxLayout;
    greedySpin_ = new QDoubleSpinBox(page);
    greedySpin_->setObjectName(QStringLiteral("learnGreedySpin"));
    greedySpin_->setRange(huixin::kContextWeightMin,
                          huixin::kContextWeightMax);
    greedySpin_->setDecimals(2);
    greedySpin_->setSingleStep(0.05);
    greedySpin_->setKeyboardTracking(false);
    auto *defaultButton =
        new QPushButton(QStringLiteral("恢复默认（1.70）"), page);
    defaultButton->setObjectName(QStringLiteral("learnGreedyDefault"));
    row->addWidget(new QLabel(QStringLiteral("数值"), page));
    row->addWidget(greedySpin_);
    row->addWidget(defaultButton);
    row->addStretch();
    layout->addLayout(row);
    layout->addStretch();

    connect(greedySlider_, &QSlider::valueChanged, this, [this](int value) {
        if (greedySyncing_) {
            return;
        }
        greedySyncing_ = true;
        const double real = static_cast<double>(value) / 100.0;
        greedySpin_->setValue(real);
        greedySyncing_ = false;
        updateGreedyLabel(real);
    });
    connect(greedySlider_, &QSlider::sliderReleased, this, [this] {
        commitContextWeightFromSpin();
    });
    connect(greedySpin_,
            QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
            [this](double value) {
                if (greedySyncing_) {
                    return;
                }
                greedySyncing_ = true;
                greedySlider_->setValue(
                    static_cast<int>(std::lround(value * 100.0)));
                greedySyncing_ = false;
                updateGreedyLabel(value);
                commitContextWeightFromSpin();
            });
    connect(defaultButton, &QPushButton::clicked, this, [this] {
        greedySyncing_ = true;
        greedySpin_->setValue(huixin::kContextWeightDefault);
        greedySlider_->setValue(
            static_cast<int>(std::lround(huixin::kContextWeightDefault * 100.0)));
        greedySyncing_ = false;
        updateGreedyLabel(huixin::kContextWeightDefault);
        commitContextWeightFromSpin();
    });
    return page;
}

inline QWidget *LearningPage::buildBackspacePage() {
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(14, 12, 14, 12);
    layout->setSpacing(8);

    auto *note = new QLabel(
        QStringLiteral("按退格/纠正次数 Top 20（retype/retract 的 nEff + 抑制条数）；"
                       "点一条后可 Delete 一次（按层降权）或置零。"),
        page);
    note->setWordWrap(true);
    ui_theme::setRole(note, "muted");
    layout->addWidget(note);

    auto *scroll = new QScrollArea(page);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    chart_ = new CorrectionBarChart(scroll);
    scroll->setWidget(chart_);
    layout->addWidget(scroll, 1);

    auto *buttons = new QHBoxLayout;
    deleteOnceButton_ =
        new QPushButton(QStringLiteral("Delete 一次（降权）"), page);
    deleteOnceButton_->setObjectName(QStringLiteral("learnBackspaceDelete"));
    deleteOnceButton_->setEnabled(false);
    zeroWordButton_ = new QPushButton(QStringLiteral("置零…"), page);
    zeroWordButton_->setObjectName(QStringLiteral("learnBackspaceZero"));
    zeroWordButton_->setEnabled(false);
    buttons->addWidget(deleteOnceButton_);
    buttons->addWidget(zeroWordButton_);
    buttons->addStretch();
    layout->addLayout(buttons);

    chart_->onSelect = [this](int index) {
        if (index < 0 || index >= static_cast<int>(backspaceRows_.size())) {
            selectedBackspace_ = -1;
        } else {
            selectedBackspace_ = index;
        }
        const bool has = selectedBackspace_ >= 0;
        deleteOnceButton_->setEnabled(has);
        zeroWordButton_->setEnabled(has);
        if (has) {
            const auto &row = backspaceRows_[static_cast<std::size_t>(index)];
            setStatus(QStringLiteral("已选中：%1 (%2)，退格/纠正 %3 次")
                          .arg(QString::fromStdString(std::get<1>(row)),
                               QString::fromStdString(std::get<0>(row)))
                          .arg(std::get<2>(row)),
                      false);
        }
    };
    connect(deleteOnceButton_, &QPushButton::clicked, this, [this] {
        if (selectedBackspace_ < 0 ||
            selectedBackspace_ >= static_cast<int>(backspaceRows_.size())) {
            return;
        }
        const auto &row =
            backspaceRows_[static_cast<std::size_t>(selectedBackspace_)];
        if (applyDeleteOnce(QString::fromStdString(std::get<0>(row)),
                        QString::fromStdString(std::get<1>(row)))) {
            maybeReload(QStringLiteral("已对该词 Delete 一次（应用扣 0.01，"
                                       "全局扣 0.0005，写抑制 0.30）"));
        } else {
            setStatus(QStringLiteral("Delete 失败：没有可调权重"), true);
        }
    });
    connect(zeroWordButton_, &QPushButton::clicked, this, [this] {
        if (selectedBackspace_ < 0 ||
            selectedBackspace_ >= static_cast<int>(backspaceRows_.size())) {
            return;
        }
        const auto &row =
            backspaceRows_[static_cast<std::size_t>(selectedBackspace_)];
        const QString word = QString::fromStdString(std::get<1>(row));
        if (!confirmAction(
                QStringLiteral("置零该词权重"),
                QStringLiteral("删除「%1」的应用/全局正向权重并写抑制 0.30？")
                    .arg(word))) {
            return;
        }
        if (zeroWord(QString::fromStdString(std::get<0>(row)),
                 QString::fromStdString(std::get<1>(row)))) {
            maybeReload(QStringLiteral("已置零：") + word);
        } else {
            setStatus(QStringLiteral("置零失败：没有找到该词权重"), true);
        }
    });
    return page;
}

inline QWidget *LearningPage::buildAbbrevPage() {
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(14, 12, 14, 12);
    layout->setSpacing(8);

    auto *note = new QLabel(
        QStringLiteral("简拼学习表由 learning/weights.tsv 按 loadLearnedAbbrev "
                       "规则派生；添加/删除写回 weights.tsv 原格式。"),
        page);
    note->setWordWrap(true);
    ui_theme::setRole(note, "muted");
    layout->addWidget(note);

    auto *form = new QHBoxLayout;
    abbrevKeyEdit_ = new QLineEdit(page);
    abbrevKeyEdit_->setObjectName(QStringLiteral("learnAbbrevKey"));
    abbrevKeyEdit_->setPlaceholderText(QStringLiteral("键，2–6 字母"));
    abbrevWordEdit_ = new QLineEdit(page);
    abbrevWordEdit_->setObjectName(QStringLiteral("learnAbbrevWord"));
    abbrevWordEdit_->setPlaceholderText(QStringLiteral("词形，2–4 字"));
    abbrevWeightSpin_ = new QDoubleSpinBox(page);
    abbrevWeightSpin_->setObjectName(QStringLiteral("learnAbbrevWeight"));
    abbrevWeightSpin_->setRange(0.0001, 1.0);
    abbrevWeightSpin_->setDecimals(4);
    abbrevWeightSpin_->setSingleStep(0.01);
    abbrevWeightSpin_->setValue(0.3000);
    auto *addButton = new QPushButton(QStringLiteral("添加"), page);
    addButton->setObjectName(QStringLiteral("learnAbbrevAdd"));
    auto *deleteButton = new QPushButton(QStringLiteral("删除选中"), page);
    deleteButton->setObjectName(QStringLiteral("learnAbbrevDelete"));
    auto *clearButton = new QPushButton(QStringLiteral("清空整表…"), page);
    clearButton->setObjectName(QStringLiteral("learnAbbrevClear"));
    form->addWidget(new QLabel(QStringLiteral("键"), page));
    form->addWidget(abbrevKeyEdit_, 1);
    form->addWidget(new QLabel(QStringLiteral("词"), page));
    form->addWidget(abbrevWordEdit_, 1);
    form->addWidget(new QLabel(QStringLiteral("权重"), page));
    form->addWidget(abbrevWeightSpin_);
    form->addWidget(addButton);
    form->addWidget(deleteButton);
    form->addWidget(clearButton);
    layout->addLayout(form);

    abbrevTable_ = new QTableWidget(0, 4, page);
    abbrevTable_->setObjectName(QStringLiteral("learnAbbrevTable"));
    abbrevTable_->setHorizontalHeaderLabels(
        {QStringLiteral("键"), QStringLiteral("词形"),
         QStringLiteral("权重"), QStringLiteral("来源")});
    abbrevTable_->horizontalHeader()->setSectionResizeMode(
        0, QHeaderView::ResizeToContents);
    abbrevTable_->horizontalHeader()->setSectionResizeMode(
        1, QHeaderView::Stretch);
    abbrevTable_->horizontalHeader()->setSectionResizeMode(
        2, QHeaderView::ResizeToContents);
    abbrevTable_->horizontalHeader()->setSectionResizeMode(
        3, QHeaderView::ResizeToContents);
    abbrevTable_->verticalHeader()->setVisible(false);
    abbrevTable_->setAlternatingRowColors(true);
    abbrevTable_->setSelectionBehavior(QAbstractItemView::SelectRows);
    abbrevTable_->setSelectionMode(QAbstractItemView::SingleSelection);
    abbrevTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    layout->addWidget(abbrevTable_, 1);

    connect(addButton, &QPushButton::clicked, this, [this] {
        const QString key = abbrevKeyEdit_->text().trimmed();
        const QString word = abbrevWordEdit_->text().trimmed();
        QString reason;
        if (addAbbrev(key, word, abbrevWeightSpin_->value(), &reason)) {
            maybeReload(QStringLiteral("已添加简拼：%1 → %2").arg(key, word));
            abbrevKeyEdit_->clear();
            abbrevWordEdit_->clear();
        } else {
            setStatus(reason, true);
        }
    });
    connect(deleteButton, &QPushButton::clicked, this, [this] {
        const int row = abbrevTable_->currentRow();
        if (row < 0) {
            setStatus(QStringLiteral("先选中一行再删除"), true);
            return;
        }
        QTableWidgetItem *keyItem = abbrevTable_->item(row, 0);
        QTableWidgetItem *wordItem = abbrevTable_->item(row, 1);
        if (keyItem == nullptr || wordItem == nullptr) {
            return;
        }
        const QString key = keyItem->text();
        const QString word = wordItem->text();
        if (!confirmAction(
                QStringLiteral("删除简拼条目"),
                QStringLiteral("删除「%1 → %2」对应的权重行？").arg(key, word))) {
            return;
        }
        if (removeAbbrev(key, word)) {
            maybeReload(QStringLiteral("已删除简拼：%1 → %2").arg(key, word));
        } else {
            setStatus(QStringLiteral("没有找到该简拼条目"), true);
        }
    });
    connect(clearButton, &QPushButton::clicked, this, [this] {
        if (!confirmAction(
                QStringLiteral("清空简拼表"),
                QStringLiteral("清空简拼学习表对应的全部全局权重行？"
                               "应用层不动，此操作不可撤销。"))) {
            return;
        }
        if (clearAbbrevs()) {
            maybeReload(QStringLiteral("已清空简拼学习表"));
        } else {
            setStatus(QStringLiteral("简拼表本来就是空的"), false);
        }
    });
    return page;
}
inline void LearningPage::setStatus(const QString &text, bool error) {
    if (!status_) {
        return;
    }
    ui_theme::setErrorState(status_, error);
    status_->setText(text);
}

inline bool LearningPage::confirmAction(const QString &title,
                                        const QString &text) {
    return QMessageBox::question(this, title, text,
                                 QMessageBox::Yes | QMessageBox::No,
                                 QMessageBox::No) == QMessageBox::Yes;
}

inline void LearningPage::showToast(const QString &text) {
    toastText_ = text;
    if (toast_ == nullptr) {
        return;
    }
    toast_->setText(text);
    toast_->setVisible(true);
    if (toastTimer_ != nullptr) {
        toastTimer_->start(1800);
    }
}

inline void LearningPage::maybeReload(const QString &savedText) {
    showToast(QStringLiteral("已保存"));
    if (!liveTools_) {
        setStatus(savedText, false);
        return;
    }
    QString error;
    if (!requestSettingsReload(&error)) {
        setStatus(savedText + QStringLiteral("；重载失败，请重启输入法"),
                  true);
        return;
    }
    setStatus(savedText + QStringLiteral("，已请求重载"), false);
}

inline void LearningPage::reloadData() {
    LearningFile weights;
    LearningFile app;
    LearningFile ngram;
    const bool weightsOk = weights.load(weightsPath());
    const bool appOk = app.load(appPath());
    const bool ngramOk = ngram.load(ngramPath());
    globalRows_ = weightsOk ? parseGlobalRows(weights)
                            : std::vector<GlobalWeightRow>{};
    appRows_ = appOk ? parseAppRows(app) : std::vector<AppWeightRow>{};
    ngramRows_ = ngramOk ? parseNgramRows(ngram)
                         : std::vector<NgramRow>{};
    decayRows_.clear();
    refreshDecayFromEngine();
    aggregates_ = buildAggregates(globalRows_, appRows_, ngramRows_);
    abbrevEntries_ = deriveAbbrevEntries(globalRows_);
    updateOverview();
    refillAppFilter();
    refreshWeightTable();
    rebuildAppCards();
    refreshGreedyFromDisk();
    refreshBackspace();
    refreshAbbrevTable();
}

inline int LearningPage::globalEntryCount() const {
    int count = 0;
    for (const auto &row : globalRows_) {
        if (!row.suppress) {
            ++count;
        }
    }
    return count;
}

inline int LearningPage::totalBackspaceCount() const {
    const auto counts = correctionCounts(globalRows_);
    long long total = 0;
    for (const auto &[key, value] : counts) {
        (void)key;
        total += value;
    }
    return static_cast<int>(total);
}

inline QStringList LearningPage::topApps() const {
    std::map<std::string, int> counts;
    for (const auto &row : appRows_) {
        ++counts[row.app];
    }
    std::vector<std::pair<std::string, int>> ranked;
    for (const auto &[app, count] : counts) {
        ranked.emplace_back(app, count);
    }
    std::sort(ranked.begin(), ranked.end(),
              [](const auto &a, const auto &b) {
                  if (a.second != b.second) {
                      return a.second > b.second;
                  }
                  return a.first < b.first;
              });
    QStringList out;
    const std::size_t limit = std::min<std::size_t>(ranked.size(), 5);
    for (std::size_t i = 0; i < limit; ++i) {
        out << QStringLiteral("%1（%2 条，退格 %3）")
                   .arg(QString::fromStdString(ranked[i].first))
                   .arg(ranked[i].second)
                   .arg([this, &ranked, i] {
                       int total = 0;
                       for (const auto &row : appRows_) {
                           if (row.app == ranked[i].first &&
                               (row.source == "retype" ||
                                row.source == "retract")) {
                               total += static_cast<int>(row.nEff);
                           }
                       }
                       return total;
                   }());
    }
    return out;
}

inline void LearningPage::updateOverview() {
    if (totalLabel_) {
        const int total = contextEntryCount() + appEntryCount() +
                          globalEntryCount();
        totalLabel_->setText(QString::number(total));
    }
    if (contextLabel_) {
        contextLabel_->setText(QString::number(contextEntryCount()));
    }
    if (appLabel_) {
        appLabel_->setText(QString::number(appEntryCount()));
    }
    if (globalLabel_) {
        globalLabel_->setText(QString::number(globalEntryCount()));
    }
    if (backspaceLabel_) {
        backspaceLabel_->setText(QString::number(totalBackspaceCount()));
    }
    if (topAppsLabel_) {
        const QStringList apps = topApps();
        topAppsLabel_->setText(apps.isEmpty()
                                   ? QStringLiteral("暂无应用层数据")
                                   : apps.join(QStringLiteral("\n")));
    }
}

inline void LearningPage::refillAppFilter() {
    if (appFilter_ == nullptr) {
        return;
    }
    const QString current = appFilter_->currentData().toString();
    QSignalBlocker blocker(appFilter_);
    appFilter_->clear();
    appFilter_->addItem(QStringLiteral("全部应用"), QString());
    std::set<std::string> names;
    for (const auto &row : appRows_) {
        names.insert(row.app);
    }
    for (const auto &name : names) {
        const QString app = QString::fromStdString(name);
        appFilter_->addItem(app, app);
    }
    const int index = appFilter_->findData(current);
    appFilter_->setCurrentIndex(index >= 0 ? index : 0);
}

inline void LearningPage::refreshWeightTable() {
    if (weightTable_ == nullptr) {
        return;
    }
    const QString search =
        searchEdit_ ? searchEdit_->text().trimmed().toLower() : QString();
    QString searchNorm = search;
    searchNorm.remove(QLatin1Char('\''));
    searchNorm.remove(QLatin1Char(' '));
    const QString appFilter =
        appFilter_ ? appFilter_->currentData().toString() : QString();
    const bool wantGlobal = scopeGlobal_ && scopeGlobal_->isChecked();
    const bool wantApp = scopeApp_ && scopeApp_->isChecked();
    const bool wantContext = scopeContext_ && scopeContext_->isChecked();
    const bool wantAbbrev = scopeAbbrev_ && scopeAbbrev_->isChecked();
    const bool wantDecay = scopeDecay_ && scopeDecay_->isChecked();
    const bool onlyDecay =
        wantDecay && !wantGlobal && !wantApp && !wantContext && !wantAbbrev;

    std::map<std::string, std::set<std::string>> abbrevKeysByWord;
    for (const AbbrevEntry &entry : abbrevEntries_) {
        abbrevKeysByWord[entry.word].insert(entry.key);
    }

    struct VisibleRow {
        const WordAggregate *agg = nullptr;
        const DecayRow *decay = nullptr;
        std::string pattern;
        std::string target;
    };
    std::vector<VisibleRow> rows;
    std::set<const DecayRow *> consumedDecay;

    const auto rowMatchesSearch = [&](const std::string &pattern,
                                      const std::string &target) {
        if (search.isEmpty()) {
            return true;
        }
        const QString targetQ = QString::fromStdString(target).toLower();
        const QString patternQ = QString::fromStdString(pattern).toLower();
        const QString patternNorm = QString::fromStdString(
                                        stripSeparatorsUi(pattern))
                                        .toLower();
        if (targetQ.contains(search) || patternQ.contains(search) ||
            patternNorm.contains(searchNorm)) {
            return true;
        }
        const auto keyIter = abbrevKeysByWord.find(target);
        if (keyIter == abbrevKeysByWord.end()) {
            return false;
        }
        for (const std::string &key : keyIter->second) {
            if (QString::fromStdString(key).toLower().contains(search)) {
                return true;
            }
        }
        return false;
    };

    std::vector<VisibleRow> allRows;
    for (const auto &[key, agg] : aggregates_) {
        (void)key;
        const DecayRow *decay =
            findDecayRow(agg.pattern, agg.target);
        if (decay != nullptr) {
            consumedDecay.insert(decay);
        }
        const bool hasGlobal = agg.globalW >= 0.0;
        const bool hasApp = !agg.appW.empty();
        const bool hasContext = agg.contextW >= 0.0;
        const auto abbrevIter = abbrevKeysByWord.find(agg.target);
        const bool hasAbbrev =
            abbrevIter != abbrevKeysByWord.end() &&
            !abbrevIter->second.empty();
        const bool hasDecay = decay != nullptr;
        const bool scopeOk =
            (wantGlobal && hasGlobal) || (wantApp && hasApp) ||
            (wantContext && hasContext) || (wantAbbrev && hasAbbrev) ||
            (wantDecay && hasDecay);
        if (!scopeOk) {
            continue;
        }
        if (!appFilter.isEmpty() &&
            agg.appW.find(appFilter.toStdString()) == agg.appW.end()) {
            continue;
        }
        allRows.push_back(VisibleRow{&agg, decay, agg.pattern, agg.target});
    }
    if (wantDecay && appFilter.isEmpty()) {
        for (const DecayRow &row : decayRows_) {
            if (consumedDecay.find(&row) != consumedDecay.end()) {
                continue;
            }
            allRows.push_back(
                VisibleRow{nullptr, &row, row.pattern, row.word});
        }
    }

    const int totalCount = static_cast<int>(allRows.size());
    for (const VisibleRow &row : allRows) {
        if (rowMatchesSearch(row.pattern, row.target)) {
            rows.push_back(row);
        }
    }
    const int matchedCount = static_cast<int>(rows.size());

    const QString sortMode =
        sortCombo_ ? sortCombo_->currentData().toString()
                   : QStringLiteral("weight");
    const auto weightOfRow = [&](const VisibleRow &row) {
        double best = -1.0;
        if (row.agg != nullptr) {
            best = std::max(best, row.agg->globalW);
            best = std::max(best, row.agg->contextW);
            for (const auto &[appName, value] : row.agg->appW) {
                (void)appName;
                best = std::max(best, value);
            }
        }
        if (row.decay != nullptr) {
            best = std::max(best,
                            row.decay->weight * decayFactorOf(*row.decay));
        }
        return best;
    };
    std::sort(rows.begin(), rows.end(),
              [&](const VisibleRow &a, const VisibleRow &b) {
                  if (sortMode == QLatin1String("count")) {
                      const long long ac =
                          a.agg != nullptr ? std::max(0LL, a.agg->picks) : 0;
                      const long long bc =
                          b.agg != nullptr ? std::max(0LL, b.agg->picks) : 0;
                      if (ac != bc) {
                          return ac > bc;
                      }
                  } else if (sortMode == QLatin1String("recent")) {
                      const std::string al = a.agg ? a.agg->last : std::string();
                      const std::string bl = b.agg ? b.agg->last : std::string();
                      if (al != bl) {
                          return al > bl;
                      }
                  } else {
                      const double aw = weightOfRow(a);
                      const double bw = weightOfRow(b);
                      if (std::fabs(aw - bw) > 1e-12) {
                          return aw > bw;
                      }
                  }
                  if (a.target != b.target) {
                      return a.target < b.target;
                  }
                  return a.pattern < b.pattern;
              });

    fillingTable_ = true;
    weightTable_->setRowCount(0);
    weightTable_->setRowCount(static_cast<int>(rows.size()));
    for (int row = 0; row < static_cast<int>(rows.size()); ++row) {
        const VisibleRow &view = rows[static_cast<std::size_t>(row)];
        const WordAggregate *agg = view.agg;
        const DecayRow *decay = view.decay;
        const QString pattern = QString::fromStdString(view.pattern);
        const QString target = QString::fromStdString(view.target);
        auto *wordItem = new QTableWidgetItem(target);
        wordItem->setData(Qt::UserRole,
                          pattern + QLatin1Char('\t') + target);
        weightTable_->setItem(row, 0, wordItem);
        weightTable_->setItem(row, 1, new QTableWidgetItem(pattern));
        if (decay != nullptr &&
            (onlyDecay || agg == nullptr || agg->contextW < 0.0)) {
            auto *item = new NumericItem(
                QString::number(decay->weight, 'f', 4), decay->weight);
            item->setToolTip(QStringLiteral("衰减原权重"));
            weightTable_->setItem(row, 2, item);
        } else if (agg != nullptr && agg->contextW >= 0.0) {
            weightTable_->setItem(
                row, 2,
                new NumericItem(QString::number(agg->contextW, 'f', 4),
                                agg->contextW));
        } else {
            weightTable_->setItem(row, 2,
                                  new NumericItem(QStringLiteral("—"), -1.0));
        }
        double appWeight = -1.0;
        QString appTip;
        QString appName;
        if (agg != nullptr) {
            if (!appFilter.isEmpty()) {
                const auto iter = agg->appW.find(appFilter.toStdString());
                if (iter != agg->appW.end()) {
                    appWeight = iter->second;
                    appName = appFilter;
                    appTip = appFilter + QStringLiteral(": ") +
                             QString::number(appWeight, 'f', 4);
                }
            } else {
                for (const auto &[app, value] : agg->appW) {
                    if (value > appWeight) {
                        appWeight = value;
                        appName = QString::fromStdString(app);
                    }
                    appTip +=
                        (appTip.isEmpty() ? QString() : QStringLiteral("  ")) +
                        QString::fromStdString(app) + QStringLiteral(": ") +
                        QString::number(value, 'f', 4);
                }
            }
        }
        if (appWeight >= 0.0) {
            auto *item = new NumericItem(QString::number(appWeight, 'f', 4),
                                         appWeight);
            item->setToolTip(appTip);
            item->setData(Qt::UserRole, appName);
            item->setFlags(item->flags() | Qt::ItemIsEditable);
            weightTable_->setItem(row, 3, item);
        } else {
            weightTable_->setItem(row, 3,
                                  new NumericItem(QStringLiteral("—"), -1.0));
        }
        if (agg != nullptr && agg->globalW >= 0.0) {
            auto *item = new NumericItem(
                QString::number(agg->globalW, 'f', 4), agg->globalW);
            item->setToolTip(QString::fromStdString(agg->globalSource));
            item->setFlags(item->flags() | Qt::ItemIsEditable);
            weightTable_->setItem(row, 4, item);
        } else {
            weightTable_->setItem(row, 4,
                                  new NumericItem(QStringLiteral("—"), -1.0));
        }
        weightTable_->setItem(
            row, 5,
            new NumericItem(agg != nullptr && agg->picks >= 0
                                ? QString::number(agg->picks)
                                : QStringLiteral("—"),
                            agg != nullptr && agg->picks >= 0
                                ? static_cast<double>(agg->picks)
                                : -1.0));
        weightTable_->setItem(
            row, 6,
            new QTableWidgetItem(agg != nullptr
                                     ? QString::fromStdString(agg->last)
                                     : QString()));

        QStringList scopes;
        if (agg != nullptr && agg->globalW >= 0.0) {
            scopes << QStringLiteral("全局");
        }
        if (agg != nullptr && !agg->appW.empty()) {
            scopes << QStringLiteral("应用");
        }
        if (agg != nullptr && agg->contextW >= 0.0) {
            scopes << QStringLiteral("上下文");
        }
        const auto abbrevIter = abbrevKeysByWord.find(view.target);
        if (abbrevIter != abbrevKeysByWord.end() &&
            !abbrevIter->second.empty()) {
            scopes << QStringLiteral("简拼");
        }
        if (decay != nullptr) {
            scopes << QStringLiteral("衰减中");
        }
        weightTable_->setItem(
            row, 7,
            new QTableWidgetItem(scopes.join(QStringLiteral(" / "))));
        if (decay != nullptr) {
            const double factor = decayFactorOf(*decay);
            auto *item = new NumericItem(QString::number(factor, 'f', 4),
                                         factor);
            item->setToolTip(
                QStringLiteral("原权重 %1，factor %2")
                    .arg(QString::number(decay->weight, 'f', 4),
                         QString::number(factor, 'f', 4)));
            weightTable_->setItem(row, 8, item);
            weightTable_->setItem(row, 9,
                                  new QTableWidgetItem(
                                      decayRemainingText(*decay)));
        } else {
            weightTable_->setItem(
                row, 8, new NumericItem(QStringLiteral("—"), -1.0));
            weightTable_->setItem(row, 9, new QTableWidgetItem(QString()));
        }
    }
    fillingTable_ = false;
    if (resultCountLabel_ != nullptr) {
        resultCountLabel_->setText(
            matchedCount == 0
                ? QStringLiteral("没有匹配")
                : QStringLiteral("匹配 %1 条 / 共 %2 条")
                      .arg(matchedCount)
                      .arg(totalCount));
    }
    updateDetailPanel();
}

inline QString LearningPage::selectedWeightKey(QString &appOut) const {
    appOut.clear();
    if (weightTable_ == nullptr) {
        return {};
    }
    QTableWidgetItem *item = weightTable_->item(weightTable_->currentRow(), 0);
    if (item == nullptr) {
        return {};
    }
    if (appFilter_ != nullptr) {
        appOut = appFilter_->currentData().toString();
    }
    return item->data(Qt::UserRole).toString();
}

inline QList<QPair<QString, QString>>
LearningPage::selectedWeightKeys() const {
    QList<QPair<QString, QString>> keys;
    if (weightTable_ == nullptr) {
        return keys;
    }
    std::set<int> rowSet;
    if (weightTable_->selectionModel() != nullptr) {
        const auto selected = weightTable_->selectionModel()->selectedRows(0);
        for (const QModelIndex &index : selected) {
            rowSet.insert(index.row());
        }
    }
    if (rowSet.empty() && weightTable_->currentRow() >= 0) {
        rowSet.insert(weightTable_->currentRow());
    }
    for (const int row : rowSet) {
        QTableWidgetItem *item = weightTable_->item(row, 0);
        if (item == nullptr) {
            continue;
        }
        const QString key = item->data(Qt::UserRole).toString();
        const int tab = key.indexOf(QLatin1Char('\t'));
        if (tab < 0) {
            continue;
        }
        keys.append(qMakePair(key.left(tab), key.mid(tab + 1)));
    }
    return keys;
}

inline void LearningPage::editWeightCell(int row, int column) {
    if (column != 3 && column != 4) {
        return;
    }
    if (weightTable_ == nullptr) {
        return;
    }
    QTableWidgetItem *item = weightTable_->item(row, column);
    if (item == nullptr ||
        !(item->flags() & Qt::ItemIsEditable)) {
        setStatus(QStringLiteral("该行没有可编辑的权重"), true);
        return;
    }
    weightTable_->setCurrentCell(row, column);
    weightTable_->editItem(item);
}

inline void LearningPage::handleWeightItemChanged(QTableWidgetItem *item) {
    if (fillingTable_ || item == nullptr || weightTable_ == nullptr) {
        return;
    }
    const int row = item->row();
    const int column = item->column();
    if (column != 3 && column != 4) {
        return;
    }
    QTableWidgetItem *keyItem = weightTable_->item(row, 0);
    if (keyItem == nullptr) {
        return;
    }
    const QString key = keyItem->data(Qt::UserRole).toString();
    const int tab = key.indexOf(QLatin1Char('\t'));
    if (tab < 0) {
        return;
    }
    const QString pattern = key.left(tab);
    const QString target = key.mid(tab + 1);
    const QString text = item->text().trimmed();
    double value = 0.0;
    if (!parseDoubleStrict(text.toUtf8().toStdString(), value) ||
        !(value > 0.0) || value > 1.0) {
        setStatus(QStringLiteral("权重必须在 0.0001–1 之间"), true);
        fillingTable_ = true;
        const auto iter = aggregates_.find(pattern.toUtf8().toStdString() +
                                           "\t" +
                                           target.toUtf8().toStdString());
        if (iter != aggregates_.end()) {
            double oldValue = -1.0;
            if (column == 4) {
                oldValue = iter->second.globalW;
            } else if (item->data(Qt::UserRole).isValid()) {
                const std::string app =
                    item->data(Qt::UserRole).toString().toUtf8().toStdString();
                const auto found = iter->second.appW.find(app);
                if (found != iter->second.appW.end()) {
                    oldValue = found->second;
                }
            }
            if (oldValue >= 0.0) {
                item->setText(QString::number(oldValue, 'f', 4));
            }
        }
        fillingTable_ = false;
        return;
    }
    const QString appName =
        column == 3 ? item->data(Qt::UserRole).toString() : QString();
    QTimer::singleShot(
        0, this,
        [this, pattern, target, column, appName, value] {
            bool ok = false;
            if (column == 4) {
                ok = setGlobalWeight(pattern, target, value);
            } else {
                ok = setAppWeight(appName, pattern, target, value);
            }
            if (!ok) {
                setStatus(QStringLiteral("写回权重失败"), true);
                reloadData();
                return;
            }
            const double readback =
                column == 4 ? globalWeightOf(pattern, target)
                            : appWeightOf(appName, pattern, target);
            if (std::fabs(readback - value) > 1e-4) {
                setStatus(
                    QStringLiteral("权重读回校验失败：期望 %1，实际 %2")
                        .arg(QString::number(value, 'f', 4),
                             QString::number(readback, 'f', 4)),
                    true);
                return;
            }
            maybeReload(QStringLiteral("已保存权重 %1（读回 %2）")
                            .arg(QString::number(value, 'f', 4),
                                 QString::number(readback, 'f', 4)));
        });
}
inline int LearningPage::visibleRowCount() const {
    return weightTable_ != nullptr ? weightTable_->rowCount() : 0;
}

inline QString LearningPage::resultCountText() const {
    return resultCountLabel_ != nullptr ? resultCountLabel_->text() : QString();
}

inline QString LearningPage::detailText() const {
    return detailLabel_ != nullptr ? detailLabel_->text() : QString();
}

inline huixin::GreedyDecayType LearningPage::decayModeFromDisk() const {
    if (configPath_.isEmpty()) {
        return huixin::kCoreDefaults.GreedyDecayMode.value();
    }
    huixin::HuixinConfig config;
    huixin::loadConfig(config, configPath_.toStdString());
    return config.GreedyDecayMode.value();
}

inline int LearningPage::decayTimeFromDisk() const {
    if (configPath_.isEmpty()) {
        return huixin::kGreedyDecayTimeDefault;
    }
    huixin::HuixinConfig config;
    huixin::loadConfig(config, configPath_.toStdString());
    return config.GreedyDecayTime.value();
}

inline int LearningPage::decayCharsFromDisk() const {
    if (configPath_.isEmpty()) {
        return huixin::kGreedyDecayCharsDefault;
    }
    huixin::HuixinConfig config;
    huixin::loadConfig(config, configPath_.toStdString());
    return config.GreedyDecayChars.value();
}

inline double LearningPage::decayFactorOf(const DecayRow &row) const {
    return std::clamp(row.factor, 0.0, 1.0);
}

inline QString LearningPage::decayRemainingText(const DecayRow &row) const {
    const huixin::GreedyDecayType mode = decayModeFromDisk();
    if (mode == huixin::GreedyDecayType::time) {
        const double remaining =
            std::max(0.0, static_cast<double>(decayTimeFromDisk()) -
                              row.elapsedSeconds);
        return QStringLiteral("剩余 %1 秒")
            .arg(static_cast<long long>(std::llround(remaining)));
    }
    if (mode == huixin::GreedyDecayType::chars) {
        const long long remaining =
            std::max(0LL, static_cast<long long>(decayCharsFromDisk()) -
                              row.chars);
        return QStringLiteral("剩余 %1 字").arg(remaining);
    }
    return QStringLiteral("—");
}

inline const DecayRow *LearningPage::findDecayRow(
    const std::string &pattern, const std::string &word) const {
    (void)pattern;
    for (const DecayRow &row : decayRows_) {
        if (row.word == word) {
            return &row;
        }
    }
    return nullptr;
}

inline QStringList LearningPage::decaySummary() const {
    QStringList out;
    for (const DecayRow &row : decayRows_) {
        out << QStringLiteral("%1\t%2\t%3\t%4\t%5")
                   .arg(QString::fromStdString(row.word),
                        QString::fromStdString(row.pattern),
                        QString::number(row.weight, 'f', 4),
                        QString::number(decayFactorOf(row), 'f', 4),
                        decayRemainingText(row));
    }
    return out;
}

inline void LearningPage::updateDetailPanel() {
    if (detailLabel_ == nullptr) {
        return;
    }
    if (fillingTable_ || weightTable_ == nullptr ||
        weightTable_->currentRow() < 0) {
        if (!fillingTable_) {
            detailLabel_->setText(QStringLiteral("选中一行查看详情"));
        }
        return;
    }
    const int row = weightTable_->currentRow();
    QTableWidgetItem *keyItem = weightTable_->item(row, 0);
    if (keyItem == nullptr) {
        detailLabel_->setText(QStringLiteral("选中一行查看详情"));
        return;
    }
    const QString key = keyItem->data(Qt::UserRole).toString();
    const int tab = key.indexOf(QLatin1Char('\t'));
    if (tab < 0) {
        return;
    }
    const std::string pattern = key.left(tab).toUtf8().toStdString();
    const std::string target = key.mid(tab + 1).toUtf8().toStdString();
    const auto aggIter = aggregates_.find(pattern + "\t" + target);
    const WordAggregate *agg =
        aggIter != aggregates_.end() ? &aggIter->second : nullptr;
    const DecayRow *decay = findDecayRow(pattern, target);

    QStringList lines;
    lines << QStringLiteral("词：%1（%2）")
                 .arg(QString::fromStdString(target),
                      QString::fromStdString(pattern));
    QStringList layers;
    if (agg != nullptr && agg->globalW >= 0.0) {
        layers << QStringLiteral("全局");
    }
    if (agg != nullptr && !agg->appW.empty()) {
        layers << QStringLiteral("应用");
    }
    if (agg != nullptr && agg->contextW >= 0.0) {
        layers << QStringLiteral("上下文");
    }
    if (decay != nullptr) {
        layers << QStringLiteral("贪心衰减中");
    }
    lines << QStringLiteral("作用域：%1")
                 .arg(layers.isEmpty() ? QStringLiteral("—")
                                       : layers.join(QStringLiteral(" / ")));
    if (agg != nullptr) {
        lines << QStringLiteral("context 权重：%1")
                     .arg(agg->contextW >= 0.0
                              ? QString::number(agg->contextW, 'f', 4)
                              : QStringLiteral("—"));
        QStringList appParts;
        for (const auto &[app, value] : agg->appW) {
            appParts << QStringLiteral("%1=%2")
                            .arg(QString::fromStdString(app),
                                 QString::number(value, 'f', 4));
        }
        lines << QStringLiteral("app 权重（来源 app）：%1")
                     .arg(appParts.isEmpty() ? QStringLiteral("—")
                                             : appParts.join(QStringLiteral("，")));
        long long nEff = -1;
        long long sessions = -1;
        for (const GlobalWeightRow &entry : globalRows_) {
            if (!entry.suppress && entry.pattern == pattern &&
                entry.target == target) {
                nEff = std::max(nEff, entry.nEff);
                sessions = std::max(sessions, entry.sessions);
            }
        }
        lines << QStringLiteral(
                     "global 权重：%1（来源 %2，n=%3，sessions=%4，"
                     "picks=%5，最近 %6）")
                     .arg(agg->globalW >= 0.0
                              ? QString::number(agg->globalW, 'f', 4)
                              : QStringLiteral("—"),
                          agg->globalSource.empty()
                              ? QStringLiteral("—")
                              : QString::fromStdString(agg->globalSource))
                     .arg(nEff >= 0 ? QString::number(nEff)
                                    : QStringLiteral("—"),
                          sessions >= 0 ? QString::number(sessions)
                                        : QStringLiteral("—"),
                          agg->picks >= 0 ? QString::number(agg->picks)
                                          : QStringLiteral("—"),
                          agg->last.empty()
                              ? QStringLiteral("—")
                              : QString::fromStdString(agg->last));
        QStringList abbrevKeys;
        for (const AbbrevEntry &entry : abbrevEntries_) {
            if (entry.word == target) {
                abbrevKeys << QString::fromStdString(entry.key);
            }
        }
        lines << QStringLiteral("简拼键：%1")
                     .arg(abbrevKeys.isEmpty()
                              ? QStringLiteral("—")
                              : abbrevKeys.join(QStringLiteral("，")));
    }
    if (decay != nullptr) {
        lines << QStringLiteral("衰减：原权重 %1，factor %2，%3，%4，"
                                "elapsed=%5s，chars=%6")
                     .arg(QString::number(decay->weight, 'f', 4),
                          QString::number(decayFactorOf(*decay), 'f', 4),
                          decayRemainingText(*decay),
                          decay->pinned ? QStringLiteral("pinned")
                                        : QStringLiteral("未置顶"))
                     .arg(decay->elapsedSeconds, 0, 'f', 1)
                     .arg(decay->chars);
    }
    detailLabel_->setText(lines.join(QStringLiteral("\n")));
}

inline void LearningPage::refreshDecayFromEngine() {
    const QString path = decaySocketPathUi();
    std::string response;
    QString reason;
    const bool connected =
        !path.isEmpty() &&
        unixSocketExchange(path, "decay list", &response, &reason);
    if (!connected) {
        decayRows_.clear();
        decayEngineAvailable_ = false;
        if (decayNotice_ != nullptr) {
            decayNotice_->setText(
                QStringLiteral("输入法未运行，读不到会话衰减条目"));
            decayNotice_->setVisible(true);
        }
        return;
    }
    std::vector<DecayRow> rows;
    if (!parseDecayListReply(response, &rows, &reason)) {
        decayRows_.clear();
        decayEngineAvailable_ = false;
        if (decayNotice_ != nullptr) {
            decayNotice_->setText(
                QStringLiteral("读不到会话衰减条目：") + reason);
            decayNotice_->setVisible(true);
        }
        return;
    }
    decayRows_ = std::move(rows);
    decayEngineAvailable_ = true;
    if (decayNotice_ != nullptr) {
        decayNotice_->clear();
        decayNotice_->setVisible(false);
    }
}

inline bool LearningPage::sendDecayCommand(const QString &command,
                                           QString *reason) {
    const QString path = decaySocketPathUi();
    std::string response;
    QString localReason;
    if (path.isEmpty() ||
        !unixSocketExchange(path, command.toUtf8().toStdString(), &response,
                            &localReason)) {
        if (reason) {
            *reason = localReason;
        }
        refreshDecayFromEngine();
        return false;
    }
    if (!parseDecayCommandReply(response, &localReason)) {
        if (reason) {
            *reason = localReason;
        }
        return false;
    }
    return true;
}

inline bool LearningPage::batchAdjustSelected(double delta) {
    const auto keys = selectedWeightKeys();
    if (keys.isEmpty()) {
        return false;
    }
    struct Op {
        QString pattern;
        QString target;
        bool app = false;
        QString appName;
        double newValue = 0.0;
    };
    std::vector<Op> ops;
    for (const auto &[patternQ, targetQ] : keys) {
        const std::string pattern = patternQ.toUtf8().toStdString();
        const std::string target = targetQ.toUtf8().toStdString();
        const auto aggIter = aggregates_.find(pattern + "\t" + target);
        if (aggIter == aggregates_.end()) {
            continue;
        }
        const WordAggregate &agg = aggIter->second;
        const QString selectedApp =
            appFilter_ ? appFilter_->currentData().toString() : QString();
        if (!selectedApp.isEmpty() &&
            agg.appW.find(selectedApp.toUtf8().toStdString()) !=
                agg.appW.end()) {
            const double oldW =
                agg.appW.at(selectedApp.toUtf8().toStdString());
            const double next = std::clamp(oldW + delta, 0.0001, 1.0);
            ops.push_back(Op{patternQ, targetQ, true, selectedApp, next});
            continue;
        }
        if (agg.globalW >= 0.0) {
            const double next =
                std::clamp(agg.globalW + delta, 0.0001, 1.0);
            ops.push_back(Op{patternQ, targetQ, false, QString(), next});
            continue;
        }
        if (!agg.appW.empty()) {
            std::string bestApp;
            double bestW = -1.0;
            for (const auto &[app, value] : agg.appW) {
                if (value > bestW) {
                    bestW = value;
                    bestApp = app;
                }
            }
            const double next = std::clamp(bestW + delta, 0.0001, 1.0);
            ops.push_back(Op{patternQ, targetQ, true,
                             QString::fromStdString(bestApp), next});
        }
    }
    if (ops.empty()) {
        return false;
    }
    bool changed = false;
    for (const Op &op : ops) {
        const bool ok = op.app
                            ? setAppWeight(op.appName, op.pattern, op.target,
                                           op.newValue)
                            : setGlobalWeight(op.pattern, op.target,
                                              op.newValue);
        if (!ok) {
            continue;
        }
        const double readback =
            op.app ? appWeightOf(op.appName, op.pattern, op.target)
                   : globalWeightOf(op.pattern, op.target);
        if (std::fabs(readback - op.newValue) <= 1e-4) {
            changed = true;
        }
    }
    return changed;
}

inline bool LearningPage::resetWordToDefault(const QString &pattern,
                                             const QString &target) {
    const auto initialWeight = [](const std::string &source, bool app) {
        const bool strong = source == "retype" || source == "retract" ||
                            source == "assemble" || source == "split";
        if (strong) {
            return 0.3000;
        }
        return app ? 0.0200 : 0.0040;
    };
    const std::string norm =
        stripSeparatorsUi(pattern.toUtf8().toStdString());
    const std::string wantTarget = target.toUtf8().toStdString();
    bool changed = false;
    {
        LearningFile doc;
        if (!doc.load(weightsPath())) {
            return false;
        }
        const auto rows = parseGlobalRows(doc);
        std::set<int> erase;
        for (const auto &row : rows) {
            if (row.pattern != norm || row.target != wantTarget ||
                row.line < 0 ||
                row.line >= static_cast<int>(doc.lines.size())) {
                continue;
            }
            if (row.suppress) {
                erase.insert(row.line);
                continue;
            }
            auto fields = splitTabFields(cleanFieldLine(doc.lines[row.line]));
            if (fields.size() < 3) {
                continue;
            }
            fields[2] = formatWeight(initialWeight(row.source, false));
            doc.lines[row.line] = joinTabFields(fields);
            changed = true;
        }
        if (!erase.empty()) {
            std::vector<std::string> kept;
            kept.reserve(doc.lines.size() - erase.size());
            for (std::size_t i = 0; i < doc.lines.size(); ++i) {
                if (erase.find(static_cast<int>(i)) == erase.end()) {
                    kept.push_back(doc.lines[i]);
                }
            }
            doc.lines = std::move(kept);
            changed = true;
        }
        if (changed && !doc.save(weightsPath())) {
            return false;
        }
    }
    {
        LearningFile doc;
        if (!doc.load(appPath())) {
            return false;
        }
        const auto rows = parseAppRows(doc);
        bool appChanged = false;
        for (const auto &row : rows) {
            if (row.pattern != norm || row.target != wantTarget ||
                row.line < 0 ||
                row.line >= static_cast<int>(doc.lines.size())) {
                continue;
            }
            auto fields = splitTabFields(cleanFieldLine(doc.lines[row.line]));
            if (fields.size() < 4) {
                continue;
            }
            fields[3] = formatWeight(initialWeight(row.source, true));
            doc.lines[row.line] = joinTabFields(fields);
            appChanged = true;
        }
        if (appChanged && !doc.save(appPath())) {
            return false;
        }
        changed = changed || appChanged;
    }
    if (changed) {
        reloadData();
    }
    return changed;
}

inline bool LearningPage::renameAbbrevKey(const QString &oldKey,
                                          const QString &word,
                                          const QString &newKey,
                                          QString *reason) {
    const std::string newKeyText =
        newKey.trimmed().toUtf8().toStdString();
    if (newKeyText.size() < 2 || newKeyText.size() > 6) {
        if (reason) {
            *reason = QStringLiteral("新简拼键必须是 2–6 个小写字母");
        }
        return false;
    }
    for (const char ch : newKeyText) {
        if (ch < 'a' || ch > 'z') {
            if (reason) {
                *reason = QStringLiteral("新简拼键只能包含小写字母 a–z");
            }
            return false;
        }
    }
    const std::string wordText = word.trimmed().toUtf8().toStdString();
    const auto units = utf8UnitsOf(wordText);
    if (units.size() < 2 || units.size() > 4) {
        if (reason) {
            *reason = QStringLiteral("词形必须是 2–4 个字");
        }
        return false;
    }
    const std::string oldKeyText =
        oldKey.trimmed().toUtf8().toStdString();
    if (oldKeyText == newKeyText) {
        return true;
    }
    LearningFile doc;
    if (!doc.load(weightsPath())) {
        if (reason) {
            *reason = QStringLiteral("打不开 weights.tsv");
        }
        return false;
    }
    const auto rows = parseGlobalRows(doc);
    double weight = -1.0;
    for (const AbbrevEntry &entry : abbrevEntries_) {
        if (entry.word == wordText &&
            (oldKeyText.empty() || entry.key == oldKeyText)) {
            weight = entry.weight;
            break;
        }
    }
    if (weight <= 0.0) {
        for (const auto &row : rows) {
            if (!row.suppress && row.target == wordText) {
                weight = std::max(weight, row.w);
            }
        }
    }
    if (weight <= 0.0) {
        weight = 0.3000;
    }
    std::vector<int> oldLines;
    std::vector<int> newLines;
    for (const auto &row : rows) {
        if (row.suppress || row.target != wordText) {
            continue;
        }
        if (!oldKeyText.empty() && row.pattern == oldKeyText) {
            oldLines.push_back(row.line);
        }
        if (row.pattern == newKeyText) {
            newLines.push_back(row.line);
        }
    }
    std::set<int> erase;
    if (!oldLines.empty()) {
        if (!newLines.empty()) {
            for (const int line : oldLines) {
                erase.insert(line);
            }
        } else {
            auto fields =
                splitTabFields(cleanFieldLine(doc.lines[oldLines.front()]));
            if (fields.size() < 3) {
                if (reason) {
                    *reason = QStringLiteral("旧简拼行格式不对");
                }
                return false;
            }
            fields[0] = newKeyText;
            doc.lines[oldLines.front()] = joinTabFields(fields);
            for (std::size_t i = 1; i < oldLines.size(); ++i) {
                erase.insert(oldLines[i]);
            }
        }
    } else if (newLines.empty()) {
        const std::string now = huixin::platform::formatLocalIso(
            std::chrono::system_clock::now());
        doc.lines.push_back(newKeyText + "\t" + wordText + "\t" +
                            formatWeight(weight) + "\t1\t1\t" + now +
                            "\t" + now + "\tmanual\t1");
        doc.finalNewline = true;
    }
    if (!erase.empty()) {
        std::vector<std::string> kept;
        kept.reserve(doc.lines.size() - erase.size());
        for (std::size_t i = 0; i < doc.lines.size(); ++i) {
            if (erase.find(static_cast<int>(i)) == erase.end()) {
                kept.push_back(doc.lines[i]);
            }
        }
        doc.lines = std::move(kept);
    }
    if (!doc.save(weightsPath())) {
        if (reason) {
            *reason = QStringLiteral("写不进 weights.tsv");
        }
        return false;
    }
    reloadData();
    return true;
}

inline bool LearningPage::clearDecayEntry(const QString &word,
                                          const QString &pattern) {
    (void)pattern;
    if (word.isEmpty()) {
        return false;
    }
    QString reason;
    if (!sendDecayCommand(QStringLiteral("decay clear ") + word, &reason)) {
        setStatus(QStringLiteral("清除衰减条目失败：") + reason, true);
        return false;
    }
    refreshDecayFromEngine();
    if (!decayEngineAvailable_) {
        setStatus(QStringLiteral("清除后读回衰减条目失败"), true);
        return false;
    }
    if (findDecayRow(std::string(), word.toUtf8().toStdString()) !=
        nullptr) {
        setStatus(QStringLiteral("清除后条目仍在"), true);
        return false;
    }
    refreshWeightTable();
    return true;
}

inline bool LearningPage::resetDecayFactor(const QString &word,
                                           const QString &pattern) {
    (void)pattern;
    if (word.isEmpty()) {
        return false;
    }
    QString reason;
    if (!sendDecayCommand(QStringLiteral("decay reset ") + word, &reason)) {
        setStatus(QStringLiteral("重置衰减 factor 失败：") + reason, true);
        return false;
    }
    refreshDecayFromEngine();
    if (!decayEngineAvailable_) {
        setStatus(QStringLiteral("重置后读回衰减条目失败"), true);
        return false;
    }
    const DecayRow *row =
        findDecayRow(std::string(), word.toUtf8().toStdString());
    if (row == nullptr || std::fabs(decayFactorOf(*row) - 1.0) > 1e-6) {
        setStatus(QStringLiteral("重置后 factor 未回到 1"), true);
        return false;
    }
    refreshWeightTable();
    return true;
}

inline void LearningPage::promptEditAbbrevKey() {
    QString app;
    const QString key = selectedWeightKey(app);
    if (key.isEmpty()) {
        setStatus(QStringLiteral("先选中一行再编辑简拼键"), true);
        return;
    }
    const int tab = key.indexOf(QLatin1Char('\t'));
    const QString pattern = key.left(tab);
    const QString target = key.mid(tab + 1);
    QString oldKey = pattern;
    const std::string wordText = target.toUtf8().toStdString();
    for (const AbbrevEntry &entry : abbrevEntries_) {
        if (entry.word != wordText) {
            continue;
        }
        if (entry.key == pattern.toUtf8().toStdString()) {
            oldKey = QString::fromStdString(entry.key);
            break;
        }
        if (oldKey == pattern) {
            oldKey = QString::fromStdString(entry.key);
        }
    }
    bool ok = false;
    const QString newKey = QInputDialog::getText(
        this, QStringLiteral("编辑简拼键"),
        QStringLiteral("词「%1」的简拼键（当前 %2）：").arg(target, oldKey),
        QLineEdit::Normal, oldKey, &ok)
                               .trimmed();
    if (!ok) {
        return;
    }
    QString reason;
    if (renameAbbrevKey(oldKey, target, newKey, &reason)) {
        maybeReload(QStringLiteral("已把简拼键改为 %1（同步简拼表）")
                        .arg(newKey));
    } else {
        setStatus(reason.isEmpty()
                      ? QStringLiteral("编辑简拼键失败")
                      : reason,
                  true);
    }
}

inline void LearningPage::resetSelectedToDefault() {
    const auto keys = selectedWeightKeys();
    if (keys.isEmpty()) {
        setStatus(QStringLiteral("先选中一行再重置为默认"), true);
        return;
    }
    int changed = 0;
    for (const auto &[pattern, target] : keys) {
        if (resetWordToDefault(pattern, target)) {
            ++changed;
        }
    }
    if (changed > 0) {
        maybeReload(QStringLiteral("已把 %1 条权重重置为初始值")
                        .arg(changed));
    } else {
        setStatus(QStringLiteral("没有可重置的选中行"), true);
    }
}

inline void LearningPage::showWeightContextMenu(const QPoint &pos) {
    if (weightTable_ == nullptr) {
        return;
    }
    const int row = weightTable_->rowAt(pos.y());
    if (row < 0) {
        return;
    }
    weightTable_->setCurrentCell(row, 0);
    updateDetailPanel();
    QString app;
    const QString key = selectedWeightKey(app);
    if (key.isEmpty()) {
        return;
    }
    const int tab = key.indexOf(QLatin1Char('\t'));
    const QString pattern = key.left(tab);
    const QString target = key.mid(tab + 1);
    const std::string patternText = pattern.toUtf8().toStdString();
    const std::string targetText = target.toUtf8().toStdString();
    const DecayRow *decay = findDecayRow(patternText, targetText);
    QMenu menu(this);
    QAction *editWeightAction =
        menu.addAction(QStringLiteral("行内编辑权重"));
    connect(editWeightAction, &QAction::triggered, this, [this, row] {
        QTableWidgetItem *appItem = weightTable_->item(row, 3);
        if (appItem != nullptr &&
            (appItem->flags() & Qt::ItemIsEditable)) {
            editWeightCell(row, 3);
            return;
        }
        QTableWidgetItem *globalItem = weightTable_->item(row, 4);
        if (globalItem != nullptr &&
            (globalItem->flags() & Qt::ItemIsEditable)) {
            editWeightCell(row, 4);
        } else {
            setStatus(QStringLiteral("该行没有可编辑的权重"), true);
        }
    });
    QAction *editAbbrevAction =
        menu.addAction(QStringLiteral("编辑简拼键…"));
    connect(editAbbrevAction, &QAction::triggered, this,
            [this] { promptEditAbbrevKey(); });
    QAction *resetAction = menu.addAction(QStringLiteral("重置为默认"));
    connect(resetAction, &QAction::triggered, this,
            [this] { resetSelectedToDefault(); });
    QAction *detailAction = menu.addAction(QStringLiteral("查看详情"));
    connect(detailAction, &QAction::triggered, this,
            [this] { updateDetailPanel(); });
    if (decay != nullptr) {
        QAction *clearAction =
            menu.addAction(QStringLiteral("立即清除该衰减条目"));
        connect(clearAction, &QAction::triggered, this,
                [this, pattern, target] {
                    if (clearDecayEntry(target, pattern)) {
                        maybeReload(QStringLiteral("已立即清除衰减条目：") +
                                    target);
                    } else {
                        setStatus(QStringLiteral("清除衰减条目失败"), true);
                    }
                });
        QAction *factorAction =
            menu.addAction(QStringLiteral("衰减 factor 重置为 1"));
        connect(factorAction, &QAction::triggered, this,
                [this, pattern, target] {
                    if (resetDecayFactor(target, pattern)) {
                        maybeReload(
                            QStringLiteral("已把衰减 factor 重置为 1：") +
                            target);
                    } else {
                        setStatus(QStringLiteral("重置衰减 factor 失败"),
                                  true);
                    }
                });
    }
    menu.addSeparator();
    QAction *deleteAction = menu.addAction(QStringLiteral("删除该行权重"));
    connect(deleteAction, &QAction::triggered, this,
            [this, pattern, target] {
                if (!confirmAction(
                        QStringLiteral("删除词条"),
                        QStringLiteral("删除「%1 (%2)」在全局层与应用层的"
                                       "全部权重？")
                            .arg(target, pattern))) {
                    return;
                }
                if (removeWord(pattern, target)) {
                    maybeReload(QStringLiteral("已删除词条：") + target);
                } else {
                    setStatus(QStringLiteral("删除失败，未找到可删行"), true);
                }
            });
    QAction *deleteGlobalAction =
        menu.addAction(QStringLiteral("仅删全局权重"));
    connect(deleteGlobalAction, &QAction::triggered, this,
            [this, pattern, target] {
                if (!confirmAction(
                        QStringLiteral("删除全局权重"),
                        QStringLiteral("只删除「%1 (%2)」的全局层权重？"
                                       "应用层保留。")
                            .arg(target, pattern))) {
                    return;
                }
                if (removeGlobalWeight(pattern, target)) {
                    maybeReload(QStringLiteral("已删除全局权重：") + target);
                } else {
                    setStatus(QStringLiteral("没有可删除的全局权重"), true);
                }
            });
    menu.exec(weightTable_->viewport()->mapToGlobal(pos));
}

inline void LearningPage::rebuildAppCards() {
    if (appsLayout_ == nullptr) {
        return;
    }
    while (QLayoutItem *item = appsLayout_->takeAt(0)) {
        if (QWidget *widget = item->widget()) {
            widget->deleteLater();
        }
        delete item;
    }
    std::map<std::string, std::vector<const AppWeightRow *>> groups;
    for (const auto &row : appRows_) {
        groups[row.app].push_back(&row);
    }
    if (groups.empty()) {
        auto *empty = new QLabel(
            QStringLiteral("还没有应用层学习数据（app-weights.tsv 为空）。"),
            appsHost_);
        ui_theme::setRole(empty, "muted");
        appsLayout_->addWidget(empty);
        appsLayout_->addStretch();
        return;
    }
    for (const auto &[appName, rows] : groups) {
        const QString app = QString::fromStdString(appName);
        int corrections = 0;
        double maxW = 0.0;
        for (const AppWeightRow *row : rows) {
            if (row->source == "retype" || row->source == "retract") {
                corrections += static_cast<int>(row->nEff);
            }
            maxW = std::max(maxW, row->w);
        }
        auto *card = new QFrame(appsHost_);
        card->setObjectName(QStringLiteral("learnCard"));
        card->setFrameShape(QFrame::NoFrame);
        auto *box = new QVBoxLayout(card);
        box->setContentsMargins(14, 10, 14, 10);
        box->setSpacing(6);
        auto *head = new QHBoxLayout;
        auto *name = new QLabel(app, card);
        ui_theme::setRole(name, "sectionTitle");
        head->addWidget(name);
        auto *stats = new QLabel(
            QStringLiteral("词条 %1 · 累计退格 %2 · 最高权重 %3")
                .arg(rows.size())
                .arg(corrections)
                .arg(QString::number(maxW, 'f', 4)),
            card);
        ui_theme::setRole(stats, "muted");
        head->addWidget(stats);
        head->addStretch();
        box->addLayout(head);

        auto *controls = new QHBoxLayout;
        auto *factorSpin = new QDoubleSpinBox(card);
        factorSpin->setRange(0.10, 2.00);
        factorSpin->setDecimals(2);
        factorSpin->setSingleStep(0.05);
        factorSpin->setValue(1.00);
        factorSpin->setToolTip(
            QStringLiteral("整体权重系数：乘到该应用全部词条权重"));
        auto *applyButton = new QPushButton(QStringLiteral("应用系数"), card);
        auto *clearButton = new QPushButton(QStringLiteral("初始化该应用"), card);
        auto *deleteButton = new QPushButton(QStringLiteral("删除该应用桶"), card);
        deleteButton->setProperty("danger", true);
        controls->addWidget(new QLabel(QStringLiteral("整体权重系数"), card));
        controls->addWidget(factorSpin);
        controls->addWidget(applyButton);
        controls->addWidget(clearButton);
        controls->addWidget(deleteButton);
        controls->addStretch();
        box->addLayout(controls);

        connect(applyButton, &QPushButton::clicked, this,
                [this, app, factorSpin, rows] {
                    const double factor = factorSpin->value();
                    if (!confirmAction(
                            QStringLiteral("调整应用权重系数"),
                            QStringLiteral("将应用「%1」的 %2 条权重乘以 %3 "
                                           "并写回 app-weights.tsv？")
                                .arg(app)
                                .arg(rows.size())
                                .arg(QString::number(factor, 'f', 2)))) {
                        return;
                    }
                    if (scaleAppWeights(app, factor)) {
                        maybeReload(QStringLiteral("已把应用 %1 的权重乘以 %2")
                                        .arg(app, QString::number(factor, 'f', 2)));
                    } else {
                        setStatus(QStringLiteral("调整应用权重系数失败"), true);
                    }
                });
        connect(clearButton, &QPushButton::clicked, this, [this, app, rows] {
            if (!confirmAction(
                    QStringLiteral("初始化该应用"),
                    QStringLiteral("清空应用「%1」的 %2 条权重？全局层保留。")
                        .arg(app)
                        .arg(rows.size()))) {
                return;
            }
            if (clearAppWeights(app)) {
                maybeReload(QStringLiteral("已清空应用 %1 的权重").arg(app));
            } else {
                setStatus(QStringLiteral("初始化该应用失败"), true);
            }
        });
        connect(deleteButton, &QPushButton::clicked, this, [this, app, rows] {
            if (!confirmAction(
                    QStringLiteral("删除该应用桶"),
                    QStringLiteral("删除应用「%1」的 %2 条记录并从应用列表移除？")
                        .arg(app)
                        .arg(rows.size()))) {
                return;
            }
            if (clearAppWeights(app)) {
                maybeReload(QStringLiteral("已删除应用桶 %1").arg(app));
            } else {
                setStatus(QStringLiteral("删除该应用桶失败"), true);
            }
        });
        appsLayout_->addWidget(card);
    }
    appsLayout_->addStretch();
}

inline double LearningPage::contextWeightFromDisk() const {
    if (configPath_.isEmpty()) {
        return huixin::kContextWeightDefault;
    }
    huixin::HuixinConfig config;
    huixin::loadConfig(config, configPath_.toStdString());
    return config.ContextWeight.value();
}

inline void LearningPage::refreshGreedyFromDisk() {
    const double value = contextWeightFromDisk();
    if (greedySpin_ == nullptr || greedySlider_ == nullptr) {
        return;
    }
    greedySyncing_ = true;
    greedySpin_->setValue(value);
    greedySlider_->setValue(
        static_cast<int>(std::lround(value * 100.0)));
    greedySyncing_ = false;
    updateGreedyLabel(value);
}

inline void LearningPage::updateGreedyLabel(double value) {
    if (greedyValue_ != nullptr) {
        greedyValue_->setText(
            QStringLiteral("当前值：%1").arg(QString::number(value, 'f', 2)));
    }
}

inline double LearningPage::contextWeight() const {
    return contextWeightFromDisk();
}

inline bool LearningPage::setContextWeight(double value) {
    if (configPath_.isEmpty()) {
        return false;
    }
    const double clamped = std::clamp(value, huixin::kContextWeightMin,
                                      huixin::kContextWeightMax);
    huixin::HuixinConfig config;
    huixin::loadConfig(config, configPath_.toStdString());
    config.ContextWeight.setValue(clamped);
    if (!huixin::saveConfig(config, configPath_.toStdString())) {
        return false;
    }
    if (greedySpin_ != nullptr && greedySlider_ != nullptr) {
        greedySyncing_ = true;
        greedySpin_->setValue(clamped);
        greedySlider_->setValue(
            static_cast<int>(std::lround(clamped * 100.0)));
        greedySyncing_ = false;
    }
    updateGreedyLabel(clamped);
    return true;
}

inline bool LearningPage::commitContextWeightFromSpin() {
    if (greedySpin_ == nullptr) {
        return false;
    }
    const double value = greedySpin_->value();
    if (!setContextWeight(value)) {
        setStatus(QStringLiteral("写入 ContextWeight 失败"), true);
        return false;
    }
    maybeReload(QStringLiteral("已保存 ContextWeight=%1")
                    .arg(QString::number(value, 'f', 2)));
    return true;
}

inline void LearningPage::refreshBackspace() {
    if (chart_ == nullptr) {
        return;
    }
    const auto counts = correctionCounts(globalRows_);
    backspaceRows_.clear();
    for (const auto &[key, count] : counts) {
        const int tab = key.find('\t');
        if (tab < 0) {
            continue;
        }
        backspaceRows_.emplace_back(key.substr(0, tab), key.substr(tab + 1),
                                    static_cast<int>(count));
    }
    std::sort(backspaceRows_.begin(), backspaceRows_.end(),
              [](const auto &a, const auto &b) {
                  if (std::get<2>(a) != std::get<2>(b)) {
                      return std::get<2>(a) > std::get<2>(b);
                  }
                  const std::string aw = std::get<1>(a);
                  const std::string bw = std::get<1>(b);
                  if (aw != bw) {
                      return aw < bw;
                  }
                  return std::get<0>(a) < std::get<0>(b);
              });
    if (backspaceRows_.size() > 20) {
        backspaceRows_.resize(20);
    }
    std::vector<std::pair<QString, int>> rows;
    rows.reserve(backspaceRows_.size());
    for (const auto &row : backspaceRows_) {
        rows.emplace_back(QString::fromStdString(std::get<1>(row)),
                          std::get<2>(row));
    }
    selectedBackspace_ = -1;
    if (deleteOnceButton_ != nullptr) {
        deleteOnceButton_->setEnabled(false);
    }
    if (zeroWordButton_ != nullptr) {
        zeroWordButton_->setEnabled(false);
    }
    chart_->setRows(rows);
}

inline void LearningPage::refreshAbbrevTable() {
    if (abbrevTable_ == nullptr) {
        return;
    }
    abbrevTable_->setRowCount(
        static_cast<int>(abbrevEntries_.size()));
    for (int row = 0; row < static_cast<int>(abbrevEntries_.size()); ++row) {
        const AbbrevEntry &entry =
            abbrevEntries_[static_cast<std::size_t>(row)];
        abbrevTable_->setItem(
            row, 0, new QTableWidgetItem(QString::fromStdString(entry.key)));
        abbrevTable_->setItem(
            row, 1, new QTableWidgetItem(QString::fromStdString(entry.word)));
        abbrevTable_->setItem(
            row, 2,
            new NumericItem(QString::number(entry.weight, 'f', 4),
                            entry.weight));
        abbrevTable_->setItem(
            row, 3,
            new QTableWidgetItem(QString::fromStdString(entry.source)));
    }
}

inline int LearningPage::abbrevCount() const {
    return static_cast<int>(abbrevEntries_.size());
}

inline QStringList LearningPage::abbrevSummary() const {
    QStringList out;
    for (const AbbrevEntry &entry : abbrevEntries_) {
        out << QStringLiteral("%1\t%2\t%3\t%4")
                   .arg(QString::fromStdString(entry.key),
                        QString::fromStdString(entry.word),
                        QString::number(entry.weight, 'f', 4),
                        QString::fromStdString(entry.source));
    }
    return out;
}

inline double LearningPage::globalWeightOf(const QString &pattern,
                                           const QString &target) const {
    const auto iter = aggregates_.find(pattern.toUtf8().toStdString() +
                                       "\t" +
                                       target.toUtf8().toStdString());
    return iter == aggregates_.end() ? -1.0 : iter->second.globalW;
}

inline double LearningPage::appWeightOf(const QString &app,
                                        const QString &pattern,
                                        const QString &target) const {
    const auto iter = aggregates_.find(pattern.toUtf8().toStdString() +
                                       "\t" +
                                       target.toUtf8().toStdString());
    if (iter == aggregates_.end()) {
        return -1.0;
    }
    const auto found = iter->second.appW.find(app.toUtf8().toStdString());
    return found == iter->second.appW.end() ? -1.0 : found->second;
}

inline QString LearningPage::globalLineOf(const QString &pattern,
                                          const QString &target) const {
    LearningFile doc;
    if (!doc.load(weightsPath())) {
        return {};
    }
    const auto rows = parseGlobalRows(doc);
    for (const auto &row : rows) {
        if (!row.suppress &&
            row.pattern == stripSeparatorsUi(pattern.toUtf8().toStdString()) &&
            row.target == target.toUtf8().toStdString()) {
            return QString::fromStdString(cleanFieldLine(doc.lines[row.line]));
        }
    }
    return {};
}
inline bool LearningPage::setGlobalWeight(const QString &pattern,
                                          const QString &target,
                                          double value) {
    if (!(value > 0.0) || value > 1.0) {
        return false;
    }
    LearningFile doc;
    if (!doc.load(weightsPath())) {
        return false;
    }
    const auto rows = parseGlobalRows(doc);
    const std::string norm = stripSeparatorsUi(pattern.toUtf8().toStdString());
    const std::string wantTarget = target.toUtf8().toStdString();
    bool changed = false;
    for (const auto &row : rows) {
        if (row.suppress || row.pattern != norm ||
            row.target != wantTarget || row.line < 0 ||
            row.line >= static_cast<int>(doc.lines.size())) {
            continue;
        }
        auto fields = splitTabFields(cleanFieldLine(doc.lines[row.line]));
        if (fields.size() < 3) {
            continue;
        }
        fields[2] = formatWeight(value);
        doc.lines[row.line] = joinTabFields(fields);
        changed = true;
        break;
    }
    if (!changed || !doc.save(weightsPath())) {
        return false;
    }
    reloadData();
    return true;
}

inline bool LearningPage::setAppWeight(const QString &app,
                                       const QString &pattern,
                                       const QString &target, double value) {
    if (!(value > 0.0) || value > 1.0) {
        return false;
    }
    LearningFile doc;
    if (!doc.load(appPath())) {
        return false;
    }
    const auto rows = parseAppRows(doc);
    const std::string wantApp = app.toUtf8().toStdString();
    const std::string norm = stripSeparatorsUi(pattern.toUtf8().toStdString());
    const std::string wantTarget = target.toUtf8().toStdString();
    bool changed = false;
    for (const auto &row : rows) {
        if (row.app != wantApp || row.pattern != norm ||
            row.target != wantTarget || row.line < 0 ||
            row.line >= static_cast<int>(doc.lines.size())) {
            continue;
        }
        auto fields = splitTabFields(cleanFieldLine(doc.lines[row.line]));
        if (fields.size() < 4) {
            continue;
        }
        fields[3] = formatWeight(value);
        doc.lines[row.line] = joinTabFields(fields);
        changed = true;
        break;
    }
    if (!changed || !doc.save(appPath())) {
        return false;
    }
    reloadData();
    return true;
}

inline bool LearningPage::removeWord(const QString &pattern,
                                     const QString &target) {
    const std::string norm = stripSeparatorsUi(pattern.toUtf8().toStdString());
    const std::string wantTarget = target.toUtf8().toStdString();
    bool changed = false;
    {
        LearningFile doc;
        if (!doc.load(weightsPath())) {
            return false;
        }
        const auto rows = parseGlobalRows(doc);
        std::set<int> erase;
        for (const auto &row : rows) {
            if (row.pattern == norm && row.target == wantTarget) {
                erase.insert(row.line);
            }
        }
        if (!erase.empty()) {
            std::vector<std::string> kept;
            kept.reserve(doc.lines.size() - erase.size());
            for (std::size_t i = 0; i < doc.lines.size(); ++i) {
                if (erase.find(static_cast<int>(i)) == erase.end()) {
                    kept.push_back(doc.lines[i]);
                }
            }
            doc.lines = std::move(kept);
            if (!doc.save(weightsPath())) {
                return false;
            }
            changed = true;
        }
    }
    {
        LearningFile doc;
        if (!doc.load(appPath())) {
            return false;
        }
        const auto rows = parseAppRows(doc);
        std::set<int> erase;
        for (const auto &row : rows) {
            if (row.pattern == norm && row.target == wantTarget) {
                erase.insert(row.line);
            }
        }
        if (!erase.empty()) {
            std::vector<std::string> kept;
            kept.reserve(doc.lines.size() - erase.size());
            for (std::size_t i = 0; i < doc.lines.size(); ++i) {
                if (erase.find(static_cast<int>(i)) == erase.end()) {
                    kept.push_back(doc.lines[i]);
                }
            }
            doc.lines = std::move(kept);
            if (!doc.save(appPath())) {
                return false;
            }
            changed = true;
        }
    }
    if (changed) {
        reloadData();
    }
    return changed;
}

inline bool LearningPage::removeGlobalWeight(const QString &pattern,
                                             const QString &target) {
    const std::string norm = stripSeparatorsUi(pattern.toUtf8().toStdString());
    const std::string wantTarget = target.toUtf8().toStdString();
    LearningFile doc;
    if (!doc.load(weightsPath())) {
        return false;
    }
    const auto rows = parseGlobalRows(doc);
    std::set<int> erase;
    for (const auto &row : rows) {
        if (row.pattern == norm && row.target == wantTarget) {
            erase.insert(row.line);
        }
    }
    if (erase.empty()) {
        return false;
    }
    std::vector<std::string> kept;
    kept.reserve(doc.lines.size() - erase.size());
    for (std::size_t i = 0; i < doc.lines.size(); ++i) {
        if (erase.find(static_cast<int>(i)) == erase.end()) {
            kept.push_back(doc.lines[i]);
        }
    }
    doc.lines = std::move(kept);
    if (!doc.save(weightsPath())) {
        return false;
    }
    reloadData();
    return true;
}

inline bool LearningPage::resetGlobalLearning() {
    bool ok = true;
    for (const QString &path :
         {weightsPath(), weightsPath() + QStringLiteral(".bak"),
          weightsPath() + QStringLiteral(".tmp"), undoPath(),
          undoPath() + QStringLiteral(".tmp"), ngramPath()}) {
        if (QFileInfo::exists(path) && !QFile::remove(path)) {
            ok = false;
        }
    }
    reloadData();
    return ok;
}

inline bool LearningPage::scaleAppWeights(const QString &app, double factor) {
    if (!(factor > 0.0)) {
        return false;
    }
    LearningFile doc;
    if (!doc.load(appPath())) {
        return false;
    }
    const auto rows = parseAppRows(doc);
    const std::string wantApp = app.toUtf8().toStdString();
    bool changed = false;
    for (const auto &row : rows) {
        if (row.app != wantApp || row.line < 0 ||
            row.line >= static_cast<int>(doc.lines.size())) {
            continue;
        }
        auto fields = splitTabFields(cleanFieldLine(doc.lines[row.line]));
        if (fields.size() < 4) {
            continue;
        }
        const double scaled =
            std::clamp(row.w * factor, 0.0001, 1.0);
        fields[3] = formatWeight(scaled);
        doc.lines[row.line] = joinTabFields(fields);
        changed = true;
    }
    if (!changed || !doc.save(appPath())) {
        return false;
    }
    reloadData();
    return true;
}

inline bool LearningPage::clearAppWeights(const QString &app) {
    LearningFile doc;
    if (!doc.load(appPath())) {
        return false;
    }
    const auto rows = parseAppRows(doc);
    const std::string wantApp = app.toUtf8().toStdString();
    std::set<int> erase;
    for (const auto &row : rows) {
        if (row.app == wantApp) {
            erase.insert(row.line);
        }
    }
    if (erase.empty()) {
        return false;
    }
    std::vector<std::string> kept;
    kept.reserve(doc.lines.size() - erase.size());
    for (std::size_t i = 0; i < doc.lines.size(); ++i) {
        if (erase.find(static_cast<int>(i)) == erase.end()) {
            kept.push_back(doc.lines[i]);
        }
    }
    doc.lines = std::move(kept);
    if (!doc.save(appPath())) {
        return false;
    }
    reloadData();
    return true;
}

inline bool LearningPage::addAbbrev(const QString &key, const QString &word,
                                    double weight, QString *reason) {
    const std::string keyText = key.trimmed().toUtf8().toStdString();
    const std::string wordText = word.trimmed().toUtf8().toStdString();
    if (keyText.size() < 2 || keyText.size() > 6) {
        if (reason) {
            *reason = QStringLiteral("键必须是 2–6 个小写字母");
        }
        return false;
    }
    for (const char ch : keyText) {
        if (ch < 'a' || ch > 'z') {
            if (reason) {
                *reason = QStringLiteral("键只能包含小写字母 a–z");
            }
            return false;
        }
    }
    const auto units = utf8UnitsOf(wordText);
    if (units.size() < 2 || units.size() > 4) {
        if (reason) {
            *reason = QStringLiteral("词形必须是 2–4 个字");
        }
        return false;
    }
    bool hasHanzi = false;
    for (const std::string &unit : units) {
        if (unit.size() >= 3) {
            hasHanzi = true;
        }
        if (unit.find('\t') != std::string::npos ||
            unit.find('\n') != std::string::npos) {
            if (reason) {
                *reason = QStringLiteral("词形不能含制表符或换行");
            }
            return false;
        }
    }
    if (!hasHanzi) {
        if (reason) {
            *reason = QStringLiteral("词形需要包含汉字");
        }
        return false;
    }
    if (!(weight > 0.0) || weight > 1.0) {
        if (reason) {
            *reason = QStringLiteral("权重必须在 0–1 之间");
        }
        return false;
    }
    LearningFile doc;
    if (!doc.load(weightsPath())) {
        if (reason) {
            *reason = QStringLiteral("打不开 weights.tsv");
        }
        return false;
    }
    const auto rows = parseGlobalRows(doc);
    bool updated = false;
    for (const auto &row : rows) {
        if (row.suppress || row.pattern != keyText ||
            row.target != wordText || row.line < 0 ||
            row.line >= static_cast<int>(doc.lines.size())) {
            continue;
        }
        auto fields = splitTabFields(cleanFieldLine(doc.lines[row.line]));
        if (fields.size() < 8) {
            continue;
        }
        fields[2] = formatWeight(weight);
        if (fields.size() > 7) {
            fields[7] = "manual";
        }
        doc.lines[row.line] = joinTabFields(fields);
        updated = true;
        break;
    }
    if (!updated) {
        const std::string now =
            huixin::platform::formatLocalIso(std::chrono::system_clock::now());
        std::string line = keyText + "\t" + wordText + "\t" +
                           formatWeight(weight) + "\t1\t1\t" + now + "\t" +
                           now + "\tmanual\t1";
        doc.lines.push_back(std::move(line));
        doc.finalNewline = true;
    }
    if (!doc.save(weightsPath())) {
        if (reason) {
            *reason = QStringLiteral("写不进 weights.tsv");
        }
        return false;
    }
    reloadData();
    return true;
}

inline bool LearningPage::removeAbbrev(const QString &key,
                                       const QString &word) {
    LearningFile doc;
    if (!doc.load(weightsPath())) {
        return false;
    }
    const auto rows = parseGlobalRows(doc);
    const auto entries = deriveAbbrevEntries(rows);
    const std::string wantKey = key.toUtf8().toStdString();
    const std::string wantWord = word.toUtf8().toStdString();
    std::set<int> erase;
    for (const AbbrevEntry &entry : entries) {
        if (entry.key == wantKey && entry.word == wantWord) {
            erase = entry.lines;
            break;
        }
    }
    if (erase.empty()) {
        return false;
    }
    std::vector<std::string> kept;
    kept.reserve(doc.lines.size() - erase.size());
    for (std::size_t i = 0; i < doc.lines.size(); ++i) {
        if (erase.find(static_cast<int>(i)) == erase.end()) {
            kept.push_back(doc.lines[i]);
        }
    }
    doc.lines = std::move(kept);
    if (!doc.save(weightsPath())) {
        return false;
    }
    reloadData();
    return true;
}

inline bool LearningPage::clearAbbrevs() {
    LearningFile doc;
    if (!doc.load(weightsPath())) {
        return false;
    }
    const auto rows = parseGlobalRows(doc);
    const auto entries = deriveAbbrevEntries(rows);
    std::set<int> erase;
    for (const AbbrevEntry &entry : entries) {
        erase.insert(entry.lines.begin(), entry.lines.end());
    }
    if (erase.empty()) {
        return false;
    }
    std::vector<std::string> kept;
    kept.reserve(doc.lines.size() - erase.size());
    for (std::size_t i = 0; i < doc.lines.size(); ++i) {
        if (erase.find(static_cast<int>(i)) == erase.end()) {
            kept.push_back(doc.lines[i]);
        }
    }
    doc.lines = std::move(kept);
    if (!doc.save(weightsPath())) {
        return false;
    }
    reloadData();
    return true;
}

inline bool LearningPage::applyDeleteOnce(const QString &pattern,
                                          const QString &target) {
    const std::string norm = stripSeparatorsUi(pattern.toUtf8().toStdString());
    const std::string wantTarget = target.toUtf8().toStdString();
    bool changed = false;
    {
        LearningFile doc;
        if (!doc.load(weightsPath())) {
            return false;
        }
        const auto rows = parseGlobalRows(doc);
        bool haveSuppress = false;
        for (const auto &row : rows) {
            if (row.pattern != norm || row.target != wantTarget ||
                row.line < 0 ||
                row.line >= static_cast<int>(doc.lines.size())) {
                continue;
            }
            auto fields = splitTabFields(cleanFieldLine(doc.lines[row.line]));
            if (fields.size() < 8) {
                continue;
            }
            if (row.suppress) {
                fields[2] = formatWeight(0.3000);
                haveSuppress = true;
            } else {
                fields[2] = formatWeight(std::max(0.0005, row.w - 0.0005));
            }
            doc.lines[row.line] = joinTabFields(fields);
            changed = true;
        }
        if (!haveSuppress) {
            const std::string now = huixin::platform::formatLocalIso(
                std::chrono::system_clock::now());
            doc.lines.push_back(norm + "\t" + wantTarget + "\t" +
                                formatWeight(0.3000) + "\t0\t0\t" + now +
                                "\t" + now + "\tsuppress\t0");
            doc.finalNewline = true;
            changed = true;
        }
        if (changed && !doc.save(weightsPath())) {
            return false;
        }
    }
    bool appChanged = false;
    {
        LearningFile doc;
        if (!doc.load(appPath())) {
            return false;
        }
        const auto rows = parseAppRows(doc);
        for (const auto &row : rows) {
            if (row.pattern != norm || row.target != wantTarget ||
                row.line < 0 ||
                row.line >= static_cast<int>(doc.lines.size())) {
                continue;
            }
            auto fields = splitTabFields(cleanFieldLine(doc.lines[row.line]));
            if (fields.size() < 10) {
                continue;
            }
            fields[3] = formatWeight(std::max(0.001, row.w - 0.01));
            doc.lines[row.line] = joinTabFields(fields);
            appChanged = true;
        }
        if (appChanged && !doc.save(appPath())) {
            return false;
        }
    }
    reloadData();
    return changed || appChanged;
}

inline bool LearningPage::zeroWord(const QString &pattern,
                                   const QString &target) {
    const std::string norm = stripSeparatorsUi(pattern.toUtf8().toStdString());
    const std::string wantTarget = target.toUtf8().toStdString();
    bool changed = false;
    {
        LearningFile doc;
        if (!doc.load(weightsPath())) {
            return false;
        }
        const auto rows = parseGlobalRows(doc);
        std::set<int> erase;
        bool haveSuppress = false;
        for (const auto &row : rows) {
            if (row.pattern != norm || row.target != wantTarget) {
                continue;
            }
            if (row.suppress) {
                haveSuppress = true;
                auto fields =
                    splitTabFields(cleanFieldLine(doc.lines[row.line]));
                if (fields.size() >= 3) {
                    fields[2] = formatWeight(0.3000);
                    doc.lines[row.line] = joinTabFields(fields);
                    changed = true;
                }
            } else {
                erase.insert(row.line);
            }
        }
        if (!erase.empty()) {
            std::vector<std::string> kept;
            kept.reserve(doc.lines.size() - erase.size());
            for (std::size_t i = 0; i < doc.lines.size(); ++i) {
                if (erase.find(static_cast<int>(i)) == erase.end()) {
                    kept.push_back(doc.lines[i]);
                }
            }
            doc.lines = std::move(kept);
            changed = true;
        }
        if (!haveSuppress) {
            const std::string now = huixin::platform::formatLocalIso(
                std::chrono::system_clock::now());
            doc.lines.push_back(norm + "\t" + wantTarget + "\t" +
                                formatWeight(0.3000) + "\t0\t0\t" + now +
                                "\t" + now + "\tsuppress\t0");
            doc.finalNewline = true;
            changed = true;
        }
        if (changed && !doc.save(weightsPath())) {
            return false;
        }
    }
    bool appChanged = false;
    {
        LearningFile doc;
        if (!doc.load(appPath())) {
            return false;
        }
        const auto rows = parseAppRows(doc);
        std::set<int> erase;
        for (const auto &row : rows) {
            if (row.pattern == norm && row.target == wantTarget) {
                erase.insert(row.line);
            }
        }
        if (!erase.empty()) {
            std::vector<std::string> kept;
            kept.reserve(doc.lines.size() - erase.size());
            for (std::size_t i = 0; i < doc.lines.size(); ++i) {
                if (erase.find(static_cast<int>(i)) == erase.end()) {
                    kept.push_back(doc.lines[i]);
                }
            }
            doc.lines = std::move(kept);
            if (!doc.save(appPath())) {
                return false;
            }
            appChanged = true;
        }
    }
    reloadData();
    return changed || appChanged;
}

// ---- 关于页 ----

class AboutPage : public QWidget {
public:
    explicit AboutPage(QWidget *parent = nullptr) : QWidget(parent) {
        setObjectName(QStringLiteral("aboutPage"));
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(18, 16, 18, 14);
        layout->setSpacing(12);

        auto *title = new QLabel(QStringLiteral("关于"), this);
        ui_theme::setRole(title, "pageTitle");
        layout->addWidget(title);

        auto *name = new QLabel(QStringLiteral("会心输入法"), this);
        ui_theme::setRole(name, "accentMetric");
        layout->addWidget(name);

        versionLabel_ = new QLabel(
            QStringLiteral("版本：") + QString::fromLatin1(HUIXIN_VERSION), this);
        versionLabel_->setObjectName(QStringLiteral("aboutVersion"));
        versionLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
        layout->addWidget(versionLabel_);

        auto *description = new QLabel(
            QStringLiteral("会从你的退格、重选和撤回里学习的拼音输入法。"), this);
        ui_theme::setRole(description, "muted");
        description->setWordWrap(true);
        layout->addWidget(description);

        auto *repoButton = new QPushButton(
            QStringLiteral("打开项目主页：") +
                QString::fromLatin1(kRepositoryUrl),
            this);
        repoButton->setObjectName(QStringLiteral("aboutRepo"));
        connect(repoButton, &QPushButton::clicked, this, [] {
            QDesktopServices::openUrl(
                QUrl(QString::fromLatin1(kRepositoryUrl)));
        });
        layout->addWidget(repoButton);
        layout->addStretch();
    }

    QString versionText() const { return versionLabel_->text(); }

    QString repositoryUrl() const {
        return QString::fromLatin1(kRepositoryUrl);
    }

private:
    QLabel *versionLabel_ = nullptr;
};

// ---- 修复页 ----

class RepairPage : public QWidget {
public:
    explicit RepairPage(const huixin::repair::Environment &env,
                        QWidget *parent = nullptr)
        : QWidget(parent), env_(env) {
        setObjectName(QStringLiteral("repairPage"));
        buildUi();
    }

    QPushButton *checkButton() const { return checkButton_; }
    QPushButton *fixButton() const { return fixButton_; }
    QLabel *summaryLabel() const { return summary_; }
    QString summaryText() const {
        return summary_ != nullptr ? summary_->text() : QString();
    }
    QString outputText() const {
        return output_ != nullptr ? output_->toPlainText() : QString();
    }

    void runCheck() {
        const huixin::doctor::Diagnosis diagnosis =
            huixin::doctor::diagnose(dataRoot(), configRoot());
        output_->setPlainText(formatDiagnosis(diagnosis));
        summary_->setText(QStringLiteral("检查结果：ok=%1 warn=%2 fail=%3")
                              .arg(diagnosis.ok)
                              .arg(diagnosis.warn)
                              .arg(diagnosis.fail));
    }

    void runFix() {
        if (busy_) {
            return;
        }
        setBusy(true);
        summary_->setText(QStringLiteral("正在修复…"));
        QApplication::processEvents();

        const huixin::doctor::Diagnosis before =
            huixin::doctor::diagnose(dataRoot(), configRoot());
        std::vector<std::pair<std::string, std::string>> advicePairs;
        for (const auto &row : before.advice) {
            if (row.status != huixin::doctor::Status::Ok) {
                advicePairs.emplace_back(row.item, row.value);
            }
        }
        const std::vector<huixin::repair::ManualHint> hints =
            huixin::repair::dependencyHints(advicePairs);
        const huixin::repair::Report report =
            huixin::repair::runFix(env_, hints);
        const huixin::doctor::Diagnosis after =
            huixin::doctor::diagnose(dataRoot(), configRoot());

        std::ostringstream repairStream;
        huixin::repair::writeText(report, repairStream);
        QString text = QString::fromStdString(repairStream.str());
        text += QStringLiteral("\n修复后重新检查：\n");
        text += formatDiagnosis(after);
        output_->setPlainText(text);
        summary_->setText(
            QStringLiteral("已修复 %1 项 / 仍需手动处理项 %2 项")
                .arg(report.fixedCount())
                .arg(report.manualCount()));
        setBusy(false);
    }

private:
    void buildUi() {
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(18, 16, 18, 14);
        layout->setSpacing(10);

        auto *title = new QLabel(QStringLiteral("修复"), this);
        ui_theme::setRole(title, "pageTitle");
        layout->addWidget(title);

        auto *subtitle = new QLabel(
            QStringLiteral("检查悬浮栏、fcitx5 插件、输入法状态与残留目录，"
                           "一键修复后自动复查。"),
            this);
        ui_theme::setRole(subtitle, "muted");
        subtitle->setWordWrap(true);
        layout->addWidget(subtitle);

        auto *actions = new QHBoxLayout;
        actions->setSpacing(10);
        checkButton_ = new QPushButton(QStringLiteral("检查"), this);
        checkButton_->setObjectName(QStringLiteral("repairCheckButton"));
        connect(checkButton_, &QPushButton::clicked, this,
                [this] { runCheck(); });
        actions->addWidget(checkButton_);

        fixButton_ = new QPushButton(QStringLiteral("一键修复"), this);
        fixButton_->setObjectName(QStringLiteral("repairFixButton"));
        fixButton_->setStyleSheet(
            QStringLiteral("font-weight: bold; padding: 9px 18px;"));
        fixButton_->setMinimumHeight(40);
        connect(fixButton_, &QPushButton::clicked, this, [this] { runFix(); });
        actions->addWidget(fixButton_);
        actions->addStretch();
        layout->addLayout(actions);

        summary_ = new QLabel(QStringLiteral("先检查，再一键修复。"), this);
        summary_->setObjectName(QStringLiteral("repairSummary"));
        layout->addWidget(summary_);

        output_ = new QPlainTextEdit(this);
        output_->setObjectName(QStringLiteral("repairOutput"));
        output_->setReadOnly(true);
        output_->setPlaceholderText(
            QStringLiteral("检查与修复结果会显示在这里。"));
        layout->addWidget(output_, 1);
    }

    void setBusy(bool busy) {
        busy_ = busy;
        checkButton_->setEnabled(!busy);
        fixButton_->setEnabled(!busy);
    }

    std::string dataRoot() const {
        if (!env_.dataRoot.empty()) {
            return env_.dataRoot;
        }
        if (env_.dataBase.empty()) {
            return {};
        }
        return env_.dataBase + "/huixin";
    }

    std::string configRoot() const {
        return env_.configBase.empty() ? std::string()
                                       : env_.configBase + "/huixin";
    }

    QString formatDiagnosis(const huixin::doctor::Diagnosis &diagnosis) const {
        QStringList lines;
        lines << QStringLiteral("检查结果：ok=%1 warn=%2 fail=%3")
                     .arg(diagnosis.ok)
                     .arg(diagnosis.warn)
                     .arg(diagnosis.fail);
        bool anyKey = false;
        for (const auto &row : diagnosis.rows) {
            if (row.status == huixin::doctor::Status::Ok) {
                continue;
            }
            anyKey = true;
            lines << QStringLiteral("[%1] %2/%3：%4")
                         .arg(QString::fromLatin1(
                             huixin::doctor::statusName(row.status)),
                              QString::fromStdString(row.section),
                              QString::fromStdString(row.item),
                              QString::fromStdString(row.value));
        }
        for (const auto &row : diagnosis.advice) {
            if (row.status == huixin::doctor::Status::Ok) {
                continue;
            }
            lines << QStringLiteral("建议 %1：%2")
                         .arg(QString::fromStdString(row.item),
                              QString::fromStdString(row.value));
        }
        if (!anyKey) {
            lines << QStringLiteral("所有检查项正常。");
        }
        return lines.join(QLatin1Char('\n'));
    }

    huixin::repair::Environment env_;
    QPushButton *checkButton_ = nullptr;
    QPushButton *fixButton_ = nullptr;
    QLabel *summary_ = nullptr;
    QPlainTextEdit *output_ = nullptr;
    bool busy_ = false;
};

// ---- 主窗口 ----

struct WindowOptions {
    QString configPath;
    QString learningDir;
    QString phrasesPath;
    QString userDictPath;
    QString classicUiPath;
    QString userTableDir;
    bool liveTools = true;
    bool hasRepairEnv = false;
    huixin::repair::Environment repairEnv;
    int startPage = 0;
};

/// 页面名映射到左侧列表行号；不认识返回 -1。
int pageIndexForName(const QString &name) {
    const QString key = name.trimmed().toLower();
    if (key == QLatin1String("general") || key == QStringLiteral("常规") ||
        key == QLatin1String("0")) {
        return 0;
    }
    if (key == QLatin1String("learn") || key == QStringLiteral("学习") ||
        key == QLatin1String("1")) {
        return 1;
    }
    if (key == QLatin1String("phrase") || key == QLatin1String("phrases") ||
        key == QStringLiteral("短语") || key == QLatin1String("2")) {
        return 2;
    }
    if (key == QLatin1String("skin") || key == QLatin1String("theme") ||
        key == QStringLiteral("皮肤") || key == QLatin1String("3")) {
        return 3;
    }
    if (key == QLatin1String("dict") || key == QLatin1String("library") ||
        key == QStringLiteral("词库导入") || key == QStringLiteral("词库") ||
        key == QLatin1String("4")) {
        return 4;
    }
    if (key == QLatin1String("about") || key == QStringLiteral("关于") ||
        key == QLatin1String("5")) {
        return 5;
    }
    if (key == QLatin1String("custom") || key == QStringLiteral("自定义") ||
        key == QLatin1String("6")) {
        return 6;
    }
    if (key == QLatin1String("repair") || key == QStringLiteral("修复") ||
        key == QLatin1String("7")) {
        return 7;
    }
    return -1;
}

class SettingsWindow : public QWidget {
public:
    explicit SettingsWindow(const WindowOptions &options,
                            QWidget *parent = nullptr)
        : QWidget(parent) {
        setObjectName(QStringLiteral("settingsWindow"));
        setWindowTitle(QStringLiteral("会心设置中心"));
        WindowOptions opts = options;
        if (opts.configPath.isEmpty()) {
            opts.configPath = defaultConfigFile();
        }
        if (opts.learningDir.isEmpty()) {
            opts.learningDir = defaultLearningDir();
        }
        if (opts.phrasesPath.isEmpty()) {
            opts.phrasesPath = defaultPhrasesFile();
        }
        if (opts.userDictPath.isEmpty()) {
            opts.userDictPath = defaultUserDictFile();
        }
        if (opts.classicUiPath.isEmpty()) {
            opts.classicUiPath = defaultClassicUiFile();
        }
        if (opts.userTableDir.isEmpty()) {
            opts.userTableDir = defaultUserTableDir();
        }
        classicUiPath_ = opts.classicUiPath;
        currentTheme_ = readTopLevelTheme(classicUiPath_);
        palette_ = huixin::theme::paletteForTheme(currentTheme_);
        buildUi(opts);
        setupThemeWatcher();
    }

    /// 按 classicui.conf 当前 Theme= 换整套配色；变化返回 true。
    bool applyConfiguredTheme() {
        const QString theme = readTopLevelTheme(classicUiPath_);
        if (theme == currentTheme_) {
            return false;
        }
        currentTheme_ = theme;
        palette_ = huixin::theme::paletteForTheme(theme);
        setStyleSheet(ui_theme::windowStyleSheet(palette_));
        if (learnPage_) {
            learnPage_->applyThemePalette(palette_);
        }
        return true;
    }

    QString currentTheme() const { return currentTheme_; }
    const huixin::theme::Palette &themePalette() const { return palette_; }

    /// 已有实例收到 raise 请求时调用；也供自检断言 raiseRequested。
    void raiseToFront() {
        raiseRequested = true;
        huixin::bringWindowToFront(this);
    }

    int pageCount() const { return stack_->count(); }

    QWidget *pageAt(int index) const { return stack_->widget(index); }

    bool raiseRequested = false;

    QListWidget *tabs() const { return tabs_; }

    GeneralPage *generalPage() const { return generalPage_; }
    LearningPage *learnPage() const { return learnPage_; }
    PhrasePage *phrasePage() const { return phrasePage_; }
    SkinPage *skinPage() const { return skinPage_; }
    DictPage *dictPage() const { return dictPage_; }
    AboutPage *aboutPage() const { return aboutPage_; }
    CustomPage *customPage() const { return customPage_; }
    RepairPage *repairPage() const { return repairPage_; }

private:
    void buildUi(const WindowOptions &opts) {
        setStyleSheet(ui_theme::windowStyleSheet(palette_));

        auto *root = new QHBoxLayout(this);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(0);

        auto *side = new QVBoxLayout;
        side->setContentsMargins(14, 16, 10, 16);
        side->setSpacing(10);
        auto *brand = new QLabel(QStringLiteral("会心设置中心"), this);
        ui_theme::setRole(brand, "brandTitle");
        side->addWidget(brand);

        tabs_ = new QListWidget(this);
        tabs_->setObjectName(QStringLiteral("settingsTabs"));
        tabs_->setFixedWidth(132);
        tabs_->setFrameShape(QFrame::NoFrame);
        const QStringList names = {
            QStringLiteral("常规"),     QStringLiteral("学习"),
            QStringLiteral("短语"),     QStringLiteral("皮肤"),
            QStringLiteral("词库导入"), QStringLiteral("关于"),
            QStringLiteral("自定义"),   QStringLiteral("修复")};
        tabs_->addItems(names);
        side->addWidget(tabs_, 1);
        root->addLayout(side);

        stack_ = new QStackedWidget(this);
        stack_->setObjectName(QStringLiteral("settingsStack"));
        generalPage_ = new GeneralPage(opts.configPath, opts.liveTools, this);
        learnPage_ = new LearningPage(opts.configPath, opts.learningDir,
                                      opts.liveTools, this);
        phrasePage_ = new PhrasePage(opts.phrasesPath, this);
        skinPage_ = new SkinPage(opts.classicUiPath, opts.liveTools, this);
        skinPage_->setThemeChangedHandler([this] { applyConfiguredTheme(); });
        dictPage_ = new DictPage(opts.userDictPath, this);
        aboutPage_ = new AboutPage(this);
        customPage_ = new CustomPage(opts.userTableDir, opts.liveTools, this);
        huixin::repair::Environment repairEnv =
            opts.hasRepairEnv ? opts.repairEnv
                              : huixin::repair::defaultEnvironment();
        if (!opts.hasRepairEnv) {
            repairEnv.launchDetached = [](const std::vector<std::string> &argv) {
                if (argv.empty()) {
                    return false;
                }
                QStringList args;
                for (std::size_t i = 1; i < argv.size(); ++i) {
                    args << QString::fromStdString(argv[i]);
                }
                return QProcess::startDetached(
                    QString::fromStdString(argv[0]), args);
            };
        }
        repairPage_ = new RepairPage(repairEnv, this);
        stack_->addWidget(generalPage_);
        stack_->addWidget(learnPage_);
        stack_->addWidget(phrasePage_);
        stack_->addWidget(skinPage_);
        stack_->addWidget(dictPage_);
        stack_->addWidget(aboutPage_);
        stack_->addWidget(customPage_);
        stack_->addWidget(repairPage_);
        root->addWidget(stack_, 1);

        connect(tabs_, &QListWidget::currentRowChanged, stack_,
                &QStackedWidget::setCurrentIndex);
        connect(tabs_, &QListWidget::currentRowChanged, this, [this](int row) {
            if (row == 1 && learnPage_ != nullptr) {
                learnPage_->reloadData();
            }
        });
        const int startPage =
            (opts.startPage >= 0 && opts.startPage < tabs_->count())
                ? opts.startPage
                : 0;
        tabs_->setCurrentRow(startPage);
        learnPage_->applyThemePalette(palette_);
    }

    void watchThemeFile() {
        if (!themeWatcher_) {
            return;
        }
        if (QFileInfo::exists(classicUiPath_) &&
            !themeWatcher_->files().contains(classicUiPath_)) {
            themeWatcher_->addPath(classicUiPath_);
        }
        const QString dir = QFileInfo(classicUiPath_).absolutePath();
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

    QString classicUiPath_;
    QString currentTheme_;
    huixin::theme::Palette palette_;
    QFileSystemWatcher *themeWatcher_ = nullptr;
    QTimer *themeTimer_ = nullptr;
    QListWidget *tabs_ = nullptr;
    QStackedWidget *stack_ = nullptr;
    GeneralPage *generalPage_ = nullptr;
    LearningPage *learnPage_ = nullptr;
    PhrasePage *phrasePage_ = nullptr;
    SkinPage *skinPage_ = nullptr;
    DictPage *dictPage_ = nullptr;
    AboutPage *aboutPage_ = nullptr;
    CustomPage *customPage_ = nullptr;
    RepairPage *repairPage_ = nullptr;
};

// ---- 自检 ----

struct Harness {
    int total = 0;
    int pass = 0;
    int fail = 0;

    void check(const char *name, bool ok, const QString &detail = {}) {
        ++total;
        if (ok) {
            ++pass;
            std::cout << "PASS\t" << name;
        } else {
            ++fail;
            std::cout << "FAIL\t" << name;
        }
        if (!detail.isEmpty()) {
            std::cout << '\t' << detail.toStdString();
        }
        std::cout << '\n';
    }
};

/// 自检用假插件 socket：回两条 decay list 记录，并记录收到的命令。
struct FakeDecayServer {
    pid_t pid = -1;

    int start(const QString &socketPath, const QString &logPath) {
        const QByteArray socketBytes = socketPath.toLocal8Bit();
        const QByteArray logBytes = logPath.toLocal8Bit();
        if (socketBytes.isEmpty() ||
            static_cast<std::size_t>(socketBytes.size()) >=
                sizeof(sockaddr_un::sun_path)) {
            return -1;
        }
        QDir().mkpath(QFileInfo(socketPath).absolutePath());
        ::unlink(socketBytes.constData());
        const int listener =
            ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (listener < 0) {
            return -1;
        }
        sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        std::memcpy(addr.sun_path, socketBytes.constData(),
                    static_cast<std::size_t>(socketBytes.size()) + 1);
        if (::bind(listener, reinterpret_cast<sockaddr *>(&addr),
                   sizeof(addr)) != 0 ||
            ::listen(listener, 8) != 0) {
            ::close(listener);
            return -1;
        }
        ::chmod(socketBytes.constData(), 0600);
        pid = ::fork();
        if (pid < 0) {
            ::close(listener);
            return -1;
        }
        if (pid == 0) {
            const int logFd =
                ::open(logBytes.constData(),
                       O_WRONLY | O_CREAT | O_APPEND, 0600);
            struct Entry {
                std::string word;
                std::string pattern;
                double weight;
                double factor;
                double effective;
                int pinned;
                double elapsed;
                long long chars;
            };
            std::vector<Entry> entries = {
                {"按理", "anli", 0.8, 0.5, 0.4, 1, 1800.0, 0},
                {"因果", "yg", 0.6, 0.75, 0.45, 0, 900.0, 100},
            };
            for (;;) {
                pollfd waiter{listener, POLLIN, 0};
                const int ready = ::poll(&waiter, 1, 100);
                if (ready < 0) {
                    if (errno == EINTR) {
                        continue;
                    }
                    break;
                }
                if (ready == 0) {
                    continue;
                }
                const int client = ::accept(listener, nullptr, nullptr);
                if (client < 0) {
                    continue;
                }
                timeval timeout{};
                timeout.tv_sec = 0;
                timeout.tv_usec = 100 * 1000;
                ::setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &timeout,
                             sizeof(timeout));
                std::string line;
                char buf[256];
                while (line.size() < 1024) {
                    const ssize_t n = ::recv(client, buf, sizeof(buf), 0);
                    if (n <= 0) {
                        break;
                    }
                    line.append(buf, static_cast<std::size_t>(n));
                    if (line.find('\n') != std::string::npos) {
                        break;
                    }
                }
                while (!line.empty() &&
                       (line.back() == '\n' || line.back() == '\r' ||
                        line.back() == ' ' || line.back() == '\t')) {
                    line.pop_back();
                }
                if (logFd >= 0 && !line.empty()) {
                    const std::string logged = line + "\n";
                    const ssize_t ignored =
                        ::write(logFd, logged.data(), logged.size());
                    (void)ignored;
                }
                std::string reply;
                if (line == "decay list") {
                    for (const Entry &entry : entries) {
                        char tail[192];
                        std::snprintf(
                            tail, sizeof(tail),
                            "\t%.4f\t%.4f\t%.4f\t%d\t%.0f\t%lld\n",
                            entry.weight, entry.factor, entry.effective,
                            entry.pinned, entry.elapsed, entry.chars);
                        reply += entry.word + "\t" + entry.pattern + tail;
                    }
                    reply += "end\n";
                } else if (line.rfind("decay clear ", 0) == 0) {
                    const std::string word = line.substr(12);
                    bool erased = false;
                    for (auto iter = entries.begin();
                         iter != entries.end(); ++iter) {
                        if (iter->word == word) {
                            entries.erase(iter);
                            erased = true;
                            break;
                        }
                    }
                    reply = erased ? "ok\n" : "err not-found\n";
                } else if (line.rfind("decay reset ", 0) == 0) {
                    const std::string word = line.substr(12);
                    bool found = false;
                    for (Entry &entry : entries) {
                        if (entry.word == word) {
                            entry.factor = 1.0;
                            entry.effective = entry.weight;
                            entry.elapsed = 0.0;
                            entry.chars = 0;
                            found = true;
                            break;
                        }
                    }
                    reply = found ? "ok\n" : "err not-found\n";
                } else if (line.rfind("decay", 0) == 0) {
                    reply = "err usage\n";
                }
                if (!reply.empty()) {
                    std::size_t offset = 0;
                    while (offset < reply.size()) {
                        const ssize_t n =
                            ::send(client, reply.data() + offset,
                                   reply.size() - offset, MSG_NOSIGNAL);
                        if (n < 0) {
                            if (errno == EINTR) {
                                continue;
                            }
                            break;
                        }
                        if (n == 0) {
                            break;
                        }
                        offset += static_cast<std::size_t>(n);
                    }
                }
                ::close(client);
            }
            if (logFd >= 0) {
                ::close(logFd);
            }
            ::close(listener);
            ::_exit(0);
        }
        ::close(listener);
        return 0;
    }

    void stop() {
        if (pid > 0) {
            ::kill(pid, SIGTERM);
            int status = 0;
            ::waitpid(pid, &status, 0);
            pid = -1;
        }
    }

    ~FakeDecayServer() { stop(); }
};

int runSelftest() {
    const QByteArray oldPlatform = qgetenv("QT_QPA_PLATFORM");
    qputenv("QT_QPA_PLATFORM", "offscreen");
    int result = kExitFail;
    {
        static int argc = 1;
        static char arg0[] = "huixin-settings-ui";
        static char *argv[] = {arg0, nullptr};
        QApplication app(argc, argv);
        app.setApplicationName(QStringLiteral("huixin-settings-ui"));

        Harness harness;
        QTemporaryDir dir;
        if (!dir.isValid()) {
            harness.check("temp-dir", false, QStringLiteral("建不了临时目录"));
            std::cout << "total=" << harness.total << " pass=" << harness.pass
                      << " fail=" << harness.fail << '\n';
            return kExitFail;
        }
        const QString cacheHome = dir.filePath(QStringLiteral("cache"));
        QDir().mkpath(cacheHome + QStringLiteral("/huixin"));
        const QByteArray oldCache = qgetenv("XDG_CACHE_HOME");
        const bool hadCache = qEnvironmentVariableIsSet("XDG_CACHE_HOME");
        qputenv("XDG_CACHE_HOME", cacheHome.toUtf8());
        WindowOptions options;
        options.configPath = dir.filePath(QStringLiteral("huixin.conf"));
        options.learningDir = dir.filePath(QStringLiteral("learning"));
        options.phrasesPath = dir.filePath(QStringLiteral("phrases.txt"));
        options.userDictPath = dir.filePath(QStringLiteral("userdict.txt"));
        options.classicUiPath = dir.filePath(QStringLiteral("classicui.conf"));
        options.userTableDir = dir.filePath(QStringLiteral("huixin-tables"));
        options.liveTools = false;

        writeFileUtf8(options.phrasesPath, "demo\t示例\n");
        writeFileUtf8(options.classicUiPath,
                      "Theme=huixin\nFont=Sans 10\n");
        writeFileUtf8(options.configPath,
                      "ContextWeight=1.70\n"
                      "GreedyDecayMode=time\n"
                      "GreedyDecayTime=3600\n"
                      "GreedyDecayChars=1000\n");
        QDir().mkpath(options.learningDir);
        writeFileUtf8(options.learningDir + QStringLiteral("/weights.tsv"),
                      "# huixin-weights v1\n"
                      "anli\t按理\t0.4000\t3\t3\t2026-12-01T09:00:00\t"
                      "2026-12-10T09:00:00\tretype\t3\n"
                      "ni\t你\t0.3000\t2\t2\t2026-12-01T09:00:00\t"
                      "2026-12-09T09:00:00\tselect\t2\n"
                      "zg\t中国\t0.5000\t4\t4\t2026-12-01T09:00:00\t"
                      "2026-12-10T09:00:00\tselect\t4\n"
                      "zg\t中国\t0.3000\t0\t0\t2026-12-11T09:00:00\t"
                      "2026-12-11T09:00:00\tsuppress\t0\n");
        writeFileUtf8(options.learningDir +
                          QStringLiteral("/app-weights.tsv"),
                      "# huixin-app-weights v1\n"
                      "editor\tanli\t按理\t0.5000\t4\t3\t"
                      "2026-12-01T09:00:00\t2026-12-10T09:00:00\tselect\t4\n"
                      "browser\tzg\t中国\t0.7000\t5\t4\t"
                      "2026-12-01T09:00:00\t2026-12-10T09:00:00\tselect\t5\n");
        writeFileUtf8(options.learningDir + QStringLiteral("/undo.tsv"),
                      "H\t1\t0\tzg\t中国\n"
                      "P\tzg\t中国\t0.6000\t5\t3\t2026-12-01T09:00:00\t"
                      "2026-12-09T09:00:00\tselect\t5\n");
        writeFileUtf8(options.learningDir + QStringLiteral("/ngram.tsv"),
                      "# 前文\t后词\t次数\n我们\t中国\t3\n");

        // 修复页自检注入假环境：不拉起真面板、不重启真输入法、不碰真实目录。
        const QString repairBase = dir.filePath(QStringLiteral("repair"));
        const QString repairConfig = repairBase + QStringLiteral("/config");
        const QString repairCache = repairBase + QStringLiteral("/cache");
        const QString repairData = repairBase + QStringLiteral("/data");
        const QString repairProc = repairBase + QStringLiteral("/proc");
        const QString repairLib = repairBase + QStringLiteral("/libhuixin.so");
        QDir().mkpath(repairConfig + QStringLiteral("/huixin"));
        QDir().mkpath(repairCache + QStringLiteral("/huixin"));
        QDir().mkpath(repairProc);
        writeFileUtf8(repairLib, "lib");
        struct stat repairLibStat {};
        ::stat(repairLib.toLocal8Bit().constData(), &repairLibStat);
        const std::string repairInode =
            std::to_string(static_cast<unsigned long long>(
                repairLibStat.st_ino));
        writeFileUtf8(repairConfig + QStringLiteral("/huixin/panel.conf"),
                      "[General]\nvisible=false\npos/x=12\n");
        writeFileUtf8(repairCache + QStringLiteral("/huixin/panel.lock"),
                      "99999\nhost\n");
        writeFileUtf8(repairCache + QStringLiteral("/huixin/panel.sock"), "");
        writeFileUtf8(repairCache + QStringLiteral("/huixin/panel-pick.sock"),
                      "");

        bool fakePanelRunning = false;
        bool fakeFcitxRunning = false;
        bool fakePluginLoaded = false;
        bool fakeActive = false;
        std::string fakeCurrentIm = "keyboard-us";
        huixin::repair::Environment fakeRepairEnv;
        fakeRepairEnv.home = repairBase.toStdString();
        fakeRepairEnv.configBase = repairConfig.toStdString();
        fakeRepairEnv.cacheBase = repairCache.toStdString();
        fakeRepairEnv.dataBase = repairData.toStdString();
        fakeRepairEnv.dataRoot = (repairData + QStringLiteral("/huixin"))
                                     .toStdString();
        fakeRepairEnv.procRoot = repairProc.toStdString();
        fakeRepairEnv.libPath = repairLib.toStdString();
        fakeRepairEnv.panelBin = "huixin-panel";
        fakeRepairEnv.fcitx5Bin = "fcitx5";
        fakeRepairEnv.fcitx5RemoteBin = "fcitx5-remote";
        fakeRepairEnv.systemdRunBin = "systemd-run";
        fakeRepairEnv.pollAttempts = 2;
        fakeRepairEnv.pollIntervalMs = 0;
        fakeRepairEnv.exitPollAttempts = 2;
        fakeRepairEnv.exitPollIntervalMs = 0;
        fakeRepairEnv.sleepMs = [](int) {};
        fakeRepairEnv.socketHasPeer = [](const std::string &) {
            return false;
        };
        fakeRepairEnv.launchDetached = [&](const std::vector<std::string> &) {
            fakePanelRunning = true;
            return true;
        };
        fakeRepairEnv.run = [&,
                             repairInode](const std::vector<std::string> &args)
            -> huixin::repair::CommandResult {
            huixin::repair::CommandResult result;
            result.started = true;
            result.exitCode = 0;
            const std::string cmd = args.empty() ? std::string() : args[0];
            const QString procPid =
                repairProc + QStringLiteral("/200");
            if (cmd == "huixin-panel") {
                if (args.size() > 1 && args[1] == "--status") {
                    result.out = fakePanelRunning ? "running=1\n"
                                                  : "running=0\n";
                }
            } else if (cmd == "systemd-run") {
                fakePanelRunning = true;
            } else if (cmd == "fcitx5" && args.size() > 1 &&
                       args[1] == "-d") {
                writeFileUtf8(procPid + QStringLiteral("/comm"), "fcitx5\n");
                writeFileUtf8(procPid + QStringLiteral("/maps"), "");
                fakeFcitxRunning = true;
                fakePluginLoaded = false;
                fakeActive = false;
            } else if (cmd == "fcitx5-remote") {
                if (args.size() == 1) {
                    if (!fakeFcitxRunning) {
                        result.exitCode = 1;
                    } else {
                        result.out = fakeActive ? "2\n" : "1\n";
                    }
                } else if (args[1] == "-n") {
                    if (!fakeFcitxRunning) {
                        result.exitCode = 1;
                    } else {
                        result.out = fakeCurrentIm + "\n";
                    }
                } else if (args[1] == "-s" && args.size() > 2) {
                    if (!fakeFcitxRunning) {
                        result.exitCode = 1;
                    } else {
                        fakeCurrentIm = args[2];
                        if (args[2] == "huixin" && !fakePluginLoaded) {
                            writeFileUtf8(
                                procPid + QStringLiteral("/maps"),
                                "00400000-00401000 r-xp 00000000 08:01 " +
                                    repairInode +
                                    " /usr/lib/x86_64-linux-gnu/fcitx5/"
                                    "libhuixin.so\n");
                            fakePluginLoaded = true;
                        }
                    }
                } else if (args[1] == "-o") {
                    if (!fakeFcitxRunning) {
                        result.exitCode = 1;
                    } else {
                        fakeActive = true;
                    }
                } else if (args[1] == "-e") {
                    if (fakeFcitxRunning) {
                        QDir(procPid).removeRecursively();
                        fakeFcitxRunning = false;
                        fakePluginLoaded = false;
                        fakeActive = false;
                    }
                }
            } else {
                result.exitCode = 127;
            }
            return result;
        };
        options.hasRepairEnv = true;
        options.repairEnv = fakeRepairEnv;

        SettingsWindow window(options);
        harness.check("pages",
                      window.pageCount() == 8 && window.tabs()->count() == 8 &&
                          window.generalPage() && window.learnPage() &&
                          window.phrasePage() && window.skinPage() &&
                          window.dictPage() && window.aboutPage() &&
                          window.customPage() && window.repairPage(),
                      QStringLiteral("count=%1").arg(window.pageCount()));

        bool switchOk = true;
        for (int i = 0; i < window.pageCount(); ++i) {
            window.tabs()->setCurrentRow(i);
            if (!window.pageAt(i) ||
                window.pageAt(i)->objectName().isEmpty()) {
                switchOk = false;
            }
        }
        harness.check("page-switch", switchOk,
                      QStringLiteral("rows=%1").arg(window.tabs()->count()));

        GeneralPage *general = window.generalPage();
        const bool generalDefaults =
            general->widgetValue(QStringLiteral("DualTrack")) ==
                QLatin1String("true") &&
            general->widgetValue(QStringLiteral("Shuangpin")) ==
                QLatin1String("none");
        harness.check("general-defaults", generalDefaults,
                      QStringLiteral("DualTrack=%1 Shuangpin=%2")
                          .arg(general->widgetValue(
                                   QStringLiteral("DualTrack")),
                               general->widgetValue(
                                   QStringLiteral("Shuangpin"))));
        const bool controlsOk = general->controlCount() >= 22;
        const bool writePageSize = general->setConfigValue(
            QStringLiteral("PageSize"), QStringLiteral("8"));
        const bool writeLearning = general->setConfigValue(
            QStringLiteral("Learning"), QStringLiteral("true"));
        const bool writeShuangpin = general->setConfigValue(
            QStringLiteral("Shuangpin"), QStringLiteral("flypy"));
        const bool writeDecay = general->setConfigValue(
                                    QStringLiteral("GreedyDecayMode"),
                                    QStringLiteral("time")) &&
                                general->setConfigValue(
                                    QStringLiteral("GreedyDecayTime"),
                                    QStringLiteral("86400")) &&
                                general->setConfigValue(
                                    QStringLiteral("GreedyDecayChars"),
                                    QStringLiteral("10000"));
        std::string confText;
        readFileUtf8(options.configPath, confText);
        QStringList fileLines;
        for (const QString &line :
             QString::fromStdString(confText).split(QLatin1Char('\n'))) {
            if (line.startsWith(QStringLiteral("PageSize=")) ||
                line.startsWith(QStringLiteral("Learning="))) {
                fileLines << line;
            }
        }
        const bool diskOk =
            general->diskValue(QStringLiteral("PageSize")) ==
                QLatin1String("8") &&
            general->diskValue(QStringLiteral("Learning")) ==
                QLatin1String("true") &&
            general->diskValue(QStringLiteral("Shuangpin")) ==
                QLatin1String("flypy") &&
            general->diskValue(QStringLiteral("GreedyDecayMode")) ==
                QLatin1String("time") &&
            general->diskValue(QStringLiteral("GreedyDecayTime")) ==
                QLatin1String("86400") &&
            general->diskValue(QStringLiteral("GreedyDecayChars")) ==
                QLatin1String("10000") &&
            general->widgetValue(QStringLiteral("PageSize")) ==
                QLatin1String("8") &&
            general->widgetValue(QStringLiteral("GreedyDecayMode")) ==
                QLatin1String("time") &&
            confText.find("PageSize=8\n") != std::string::npos &&
            confText.find("Learning=True\n") != std::string::npos &&
            confText.find("GreedyDecayMode=time\n") != std::string::npos &&
            confText.find("GreedyDecayTime=86400\n") != std::string::npos &&
            confText.find("GreedyDecayChars=10000\n") != std::string::npos;
        if (fileLines.size() >= 2) {
            for (const QString &line : fileLines) {
                std::cout << "config-line: " << line.toStdString() << '\n';
            }
        }
        harness.check("config-write",
                      controlsOk && writePageSize && writeLearning &&
                          writeShuangpin && writeDecay &&
                          fileLines.size() >= 2,
                      fileLines.join(QStringLiteral(" | ")));
        harness.check("config-readback", diskOk,
                      QStringLiteral("PageSize=") +
                          general->diskValue(QStringLiteral("PageSize")) +
                          QStringLiteral(" Learning=") +
                          general->diskValue(QStringLiteral("Learning")));
        const bool greedyOk =
            writeDecay &&
            general->diskValue(QStringLiteral("GreedyDecayMode")) ==
                QLatin1String("time") &&
            general->diskValue(QStringLiteral("GreedyDecayTime")) ==
                QLatin1String("86400") &&
            general->diskValue(QStringLiteral("GreedyDecayChars")) ==
                QLatin1String("10000") &&
            general->widgetValue(QStringLiteral("GreedyDecayMode")) ==
                QLatin1String("time") &&
            confText.find("GreedyDecayMode=time\n") != std::string::npos;
        std::cout << "greedy-decay-config: mode="
                  << general
                         ->diskValue(QStringLiteral("GreedyDecayMode"))
                         .toStdString()
                  << " time="
                  << general->diskValue(QStringLiteral("GreedyDecayTime"))
                         .toStdString()
                  << " chars="
                  << general->diskValue(QStringLiteral("GreedyDecayChars"))
                         .toStdString()
                  << '\n';
        harness.check("config-greedy-decay", greedyOk,
                      QStringLiteral("mode=%1 time=%2 chars=%3")
                          .arg(general->diskValue(
                              QStringLiteral("GreedyDecayMode")),
                              general->diskValue(
                                  QStringLiteral("GreedyDecayTime")),
                              general->diskValue(
                                  QStringLiteral("GreedyDecayChars"))));

        bool phraseOk = window.phrasePage()->entryCount() == 1;
        QString phraseReason;
        phraseOk = phraseOk &&
                   window.phrasePage()->addEntry(QStringLiteral("mail"),
                                                 QStringLiteral("me@example.com"),
                                                 &phraseReason) &&
                   window.phrasePage()->saveToDisk(&phraseReason);
        std::string phraseText;
        readFileUtf8(options.phrasesPath, phraseText);
        phraseOk = phraseOk &&
                   phraseText == "demo\t示例\nmail\tme@example.com\n";
        QString phraseSummary = QString::fromStdString(phraseText).trimmed();
        phraseSummary.replace(QLatin1Char('\n'),
                              QStringLiteral(" | "));
        harness.check("phrase-edit", phraseOk, phraseSummary);

        SkinPage *skin = window.skinPage();
        const QStringList skins = skin->themeNames();
        const bool skinOk =
            skin->cardCount() == 6 &&
            skins.contains(QStringLiteral("huixin")) &&
            skins.contains(QStringLiteral("huixin-ink")) &&
            skins.contains(QStringLiteral("huixin-ivory")) &&
            skins.contains(QStringLiteral("huixin-contrast")) &&
            skins.contains(QStringLiteral("huixin-fresh")) &&
            skins.contains(QStringLiteral("huixin-neon")) &&
            skin->currentTheme() == QLatin1String("huixin");
        harness.check("skin-cards", skinOk,
                      skins.join(QStringLiteral(",")));

        {
            const QStringList paletteThemes = {
                QStringLiteral("huixin"), QStringLiteral("huixin-ink"),
                QStringLiteral("huixin-ivory"),
                QStringLiteral("huixin-contrast"),
                QStringLiteral("huixin-fresh"),
                QStringLiteral("huixin-neon")};
            bool paletteOk = true;
            int paletteCount = 0;
            QString paletteReason;
            for (const QString &theme : paletteThemes) {
                const huixin::theme::Palette p =
                    huixin::theme::paletteForTheme(theme);
                const QString confPath = huixin::theme::themeConfPath(theme);
                const QColor confBg =
                    huixin::theme::confColor(
                        confPath,
                        QStringLiteral("InputPanel/Background"),
                        QStringLiteral("Color"));
                const QString qss = ui_theme::windowStyleSheet(p);
                const bool ok =
                    !p.isFallback && !confPath.isEmpty() &&
                    confBg.isValid() && confBg == p.bg &&
                    qss.contains(huixin::theme::colorCss(p.bg)) &&
                    qss.contains(huixin::theme::colorCss(p.fg)) &&
                    qss.contains(huixin::theme::colorCss(p.accent)) &&
                    qss.contains(huixin::theme::colorCss(p.hlBg));
                if (!ok && paletteReason.isEmpty()) {
                    paletteReason = theme;
                }
                paletteOk = paletteOk && ok;
                if (ok) {
                    ++paletteCount;
                }
            }
            const QString huixinQss = ui_theme::windowStyleSheet(
                huixin::theme::paletteForTheme(QStringLiteral("huixin")));
            const QString neonQss = ui_theme::windowStyleSheet(
                huixin::theme::paletteForTheme(QStringLiteral("huixin-neon")));
            paletteOk = paletteOk &&
                        huixinQss.contains(QStringLiteral("#F4EEE2")) &&
                        huixinQss.contains(QStringLiteral("#1C2430")) &&
                        neonQss.contains(QStringLiteral("#0B1020")) &&
                        neonQss.contains(QStringLiteral("#2CF2FF"));

            // 换肤后窗口不重启也立刻换整套 QSS。
            const bool initialOk =
                window.styleSheet().contains(QStringLiteral("#F4EEE2")) &&
                window.styleSheet().contains(QStringLiteral("#1C2430"));
            writeFileUtf8(options.classicUiPath,
                          "Theme=huixin-neon\nFont=Sans 10\n");
            const bool switched = window.applyConfiguredTheme();
            const bool neonOk =
                switched &&
                window.styleSheet().contains(QStringLiteral("#0B1020")) &&
                window.styleSheet().contains(QStringLiteral("#2CF2FF")) &&
                window.currentTheme() == QLatin1String("huixin-neon");
            writeFileUtf8(options.classicUiPath,
                          "Theme=huixin\nFont=Sans 10\n");
            const bool restored = window.applyConfiguredTheme();
            const bool backOk =
                restored &&
                window.styleSheet().contains(QStringLiteral("#F4EEE2")) &&
                window.currentTheme() == QLatin1String("huixin");

            // 自定义主题读 XDG_DATA_HOME 下 theme.conf；缺键回退。
            QTemporaryDir customData;
            const QByteArray oldData = qgetenv("XDG_DATA_HOME");
            const bool hadData = qEnvironmentVariableIsSet("XDG_DATA_HOME");
            const QString customThemeDir =
                customData.filePath(
                    QStringLiteral("fcitx5/themes/custom-b319"));
            QDir().mkpath(customThemeDir);
            writeFileUtf8(
                customThemeDir + QStringLiteral("/theme.conf"),
                "[InputPanel]\n"
                "NormalColor=#123456\n"
                "CandidateLabelColor=#445566\n"
                "HighlightCandidateColor=#AA3300\n"
                "[InputPanel/Background]\n"
                "Color=#F0F1F2\n"
                "BorderColor=#CCCCCC\n"
                "[InputPanel/Highlight]\n"
                "Color=#E0E0E0\n");
            const QString partialDir =
                customData.filePath(
                    QStringLiteral("fcitx5/themes/custom-partial"));
            QDir().mkpath(partialDir);
            writeFileUtf8(partialDir + QStringLiteral("/theme.conf"),
                          "[InputPanel]\nNormalColor=#202020\n"
                          "[InputPanel/Background]\nColor=#FAFAFA\n");
            qputenv("XDG_DATA_HOME", customData.path().toUtf8());
            const huixin::theme::Palette custom =
                huixin::theme::paletteForTheme(
                    QStringLiteral("custom-b319"));
            const huixin::theme::Palette partial =
                huixin::theme::paletteForTheme(
                    QStringLiteral("custom-partial"));
            if (hadData) {
                qputenv("XDG_DATA_HOME", oldData);
            } else {
                qunsetenv("XDG_DATA_HOME");
            }
            const bool customOk =
                !custom.isFallback && custom.light &&
                custom.bg == QColor(QStringLiteral("#F0F1F2")) &&
                custom.fg == QColor(QStringLiteral("#123456")) &&
                custom.fgDim == QColor(QStringLiteral("#445566")) &&
                custom.accent == QColor(QStringLiteral("#AA3300")) &&
                custom.hlBg == QColor(QStringLiteral("#E0E0E0")) &&
                custom.border == QColor(QStringLiteral("#CCCCCC")) &&
                !partial.isFallback &&
                partial.border == partial.fg &&
                partial.fgDim == partial.fg && partial.hlBg.isValid() &&
                partial.accent.isValid();
            paletteOk = paletteOk && customOk && initialOk && neonOk &&
                        backOk;
            const QString detail =
                QStringLiteral("themes=%1/6 qss_huixin=%2 qss_neon=%3 "
                               "live=%4 custom=%5%6")
                    .arg(paletteCount)
                    .arg(huixinQss.contains(QStringLiteral("#F4EEE2")) &&
                                 huixinQss.contains(QStringLiteral("#1C2430"))
                             ? QStringLiteral("ok")
                             : QStringLiteral("bad"))
                    .arg(neonQss.contains(QStringLiteral("#0B1020")) &&
                                 neonQss.contains(QStringLiteral("#2CF2FF"))
                             ? QStringLiteral("ok")
                             : QStringLiteral("bad"))
                    .arg(initialOk && neonOk && backOk ? QStringLiteral("ok")
                                                       : QStringLiteral("bad"))
                    .arg(customOk ? QStringLiteral("ok")
                                  : QStringLiteral("bad"))
                    .arg(paletteReason.isEmpty()
                             ? QString()
                             : QStringLiteral(" fail=") + paletteReason);
            harness.check("palette", paletteOk, detail);
        }

        SkinPreview *preview = skin->preview();
        QWidget *previewWidget =
            skin->findChild<QWidget *>(QStringLiteral("skinPreview"));
        const std::array<QColor, 6> huixinColors = {
            QColor(QStringLiteral("#F4EEE2")),
            QColor(QStringLiteral("#D9D2C4")),
            QColor(QStringLiteral("#1C2430")),
            QColor(QStringLiteral("#7C7568")),
            QColor(QStringLiteral("#C9492F")),
            QColor(QStringLiteral("#EFDACC"))};
        const std::array<QColor, 6> customColors = {
            QColor(QStringLiteral("#102030")),
            QColor(QStringLiteral("#405060")),
            QColor(QStringLiteral("#F0F0F0")),
            QColor(QStringLiteral("#80A0C0")),
            QColor(QStringLiteral("#FF8800")),
            QColor(QStringLiteral("#334455"))};
        const std::array<QColor, 6> neonColors = {
            QColor(QStringLiteral("#0B1020")),
            QColor(QStringLiteral("#1E2A44")),
            QColor(QStringLiteral("#C9D6F2")),
            QColor(QStringLiteral("#5F7BA8")),
            QColor(QStringLiteral("#2CF2FF")),
            QColor(QStringLiteral("#0E2C3F"))};
        const auto countPixels = [](const QImage &img, const QColor &want) {
            int count = 0;
            for (int y = 0; y < img.height(); ++y) {
                for (int x = 0; x < img.width(); ++x) {
                    if (img.pixelColor(x, y) == want) {
                        ++count;
                    }
                }
            }
            return count;
        };
        const bool hasCjkFont =
            previewWidget != nullptr &&
            QFontMetrics(previewWidget->font()).inFont(QChar(0x4F1A));
        const auto pixelsOk = [&](const QImage &img,
                                  const std::array<QColor, 6> &want) {
            if (img.isNull()) {
                return false;
            }
            const bool fills =
                countPixels(img, want[0]) > 0 &&
                countPixels(img, want[1]) > 0 &&
                countPixels(img, want[5]) > 0;
            const bool glyphs =
                countPixels(img, want[3]) > 0 &&
                countPixels(img, want[4]) > 0 &&
                (!hasCjkFont || countPixels(img, want[2]) > 0);
            return fills && glyphs;
        };
        const bool previewPresent =
            preview != nullptr && preview == previewWidget &&
            previewWidget->size() == QSize(320, 120);
        const bool huixinColorsOk =
            preview != nullptr && preview->colors() == huixinColors;
        const QImage huixinImg =
            preview != nullptr ? preview->grab().toImage() : QImage();
        const bool huixinPixelsOk = pixelsOk(huixinImg, huixinColors);
        if (preview != nullptr) {
            preview->setColors(customColors);
        }
        const bool customColorsOk =
            preview != nullptr && preview->colors() == customColors;
        const QImage customImg =
            preview != nullptr ? preview->grab().toImage() : QImage();
        const bool customPixelsOk = pixelsOk(customImg, customColors);
        QAbstractButton *neonCard = skin->findChild<QAbstractButton *>(
            QStringLiteral("themeCard_huixin-neon"));
        if (neonCard != nullptr) {
            neonCard->click();
        }
        const bool neonColorsOk =
            preview != nullptr && preview->colors() == neonColors;
        const QImage neonImg =
            preview != nullptr ? preview->grab().toImage() : QImage();
        const bool neonPixelsOk = pixelsOk(neonImg, neonColors);
        const bool previewOk =
            previewPresent && huixinColorsOk && huixinPixelsOk &&
            customColorsOk && customPixelsOk && neonColorsOk &&
            neonPixelsOk;
        harness.check(
            "skin-preview", previewOk,
            QStringLiteral("huixin=%1 custom=%2 neon=%3 size=%4 font=%5")
                .arg(huixinColorsOk && huixinPixelsOk
                         ? QStringLiteral("ok")
                         : QStringLiteral("bad"))
                .arg(customColorsOk && customPixelsOk
                         ? QStringLiteral("ok")
                         : QStringLiteral("bad"))
                .arg(neonColorsOk && neonPixelsOk
                         ? QStringLiteral("ok")
                         : QStringLiteral("bad"))
                .arg(previewWidget != nullptr
                         ? QStringLiteral("%1x%2")
                               .arg(previewWidget->width())
                               .arg(previewWidget->height())
                         : QStringLiteral("none"))
                .arg(hasCjkFont ? QStringLiteral("cjk")
                                : QStringLiteral("no-cjk")));

        const bool checkButton =
            skin->findChild<QPushButton *>(QStringLiteral("skinCheck")) !=
            nullptr;
        const bool checkSelfMode = !skin->checkCurrentTheme();
        QLabel *checkHint =
            skin->findChild<QLabel *>(QStringLiteral("skinHint"));
        const bool checkHintOk =
            checkHint != nullptr &&
            checkHint->text().contains(QStringLiteral("自检"));
        const ThemeCheckSummary goodCheck = parseThemeCheckOutput(
            QStringLiteral(
                "{\"ok\":true,\"themes\":[{\"theme\":\"huixin\","
                "\"dir\":\"/tmp/themes/huixin\",\"checks\":4,\"fail\":0,"
                "\"items\":[{\"name\":\"theme.conf\",\"ok\":true},"
                "{\"name\":\"panel.png\",\"ok\":true},"
                "{\"name\":\"highlight.png\",\"ok\":true},"
                "{\"name\":\"svg\",\"ok\":true}]}],"
                "\"summary\":{\"themes\":1,\"checks\":5,\"fail\":0}}"));
        const bool goodCheckOk =
            goodCheck.parsed && goodCheck.ok &&
            goodCheck.failedItems.isEmpty();
        const ThemeCheckSummary badCheck = parseThemeCheckOutput(
            QStringLiteral(
                "{\"ok\":false,\"themes\":[{\"theme\":\"huixin\","
                "\"dir\":\"/tmp/themes/huixin\",\"checks\":4,\"fail\":1,"
                "\"items\":[{\"name\":\"theme.conf\",\"ok\":true},"
                "{\"name\":\"panel.png\",\"ok\":false},"
                "{\"name\":\"highlight.png\",\"ok\":true},"
                "{\"name\":\"svg\",\"ok\":true}]}],"
                "\"summary\":{\"themes\":1,\"checks\":5,\"fail\":1}}"));
        const bool badCheckOk =
            badCheck.parsed && !badCheck.ok &&
            badCheck.failedItems.contains(QStringLiteral("panel.png"));
        const ThemeCheckSummary emptyCheck =
            parseThemeCheckOutput(QString());
        const ThemeCheckSummary junkCheck =
            parseThemeCheckOutput(QStringLiteral("not json {{{"));
        const bool badTextOk =
            !emptyCheck.ok && !emptyCheck.parsed &&
            !junkCheck.ok && !junkCheck.parsed;
        const bool checkOk =
            checkButton && checkSelfMode && checkHintOk && goodCheckOk &&
            badCheckOk && badTextOk;
        harness.check(
            "skin-check", checkOk,
            QStringLiteral("button=%1 self=%2 hint=%3 good=%4 bad=%5 text=%6")
                .arg(checkButton ? QStringLiteral("ok")
                                 : QStringLiteral("bad"))
                .arg(checkSelfMode ? QStringLiteral("ok")
                                   : QStringLiteral("bad"))
                .arg(checkHintOk ? QStringLiteral("ok")
                                 : QStringLiteral("bad"))
                .arg(goodCheckOk ? QStringLiteral("ok")
                                 : QStringLiteral("bad"))
                .arg(badCheckOk
                         ? badCheck.failedItems.join(QLatin1Char(','))
                         : QStringLiteral("bad"))
                .arg(badTextOk ? QStringLiteral("ok")
                               : QStringLiteral("bad")));

        const QString customRoot = dir.filePath(QStringLiteral("custom-data"));
        const QString customDir =
            customRoot + QStringLiteral("/fcitx5/themes/huixin-custom");
        QDir().mkpath(customDir);
        writeFileUtf8(customDir + QStringLiteral("/keep.txt"), "keep\n");
        const QColor cBg(QStringLiteral("#102030"));
        const QColor cBorder(QStringLiteral("#405060"));
        const QColor cText(QStringLiteral("#F0F0F0"));
        const QColor cLabel(QStringLiteral("#80A0C0"));
        const QColor cHlText(QStringLiteral("#FF8800"));
        const QColor cHlBg(QStringLiteral("#334455"));
        QString customError;
        const bool customGenerated = generateCustomTheme(
            customRoot, cBg, cBorder, cText, cLabel, cHlText, cHlBg,
            &customError);
        const QStringList themeFiles = {
            QStringLiteral("theme.conf"), QStringLiteral("panel.png"),
            QStringLiteral("highlight.png"), QStringLiteral("arrow.svg"),
            QStringLiteral("next.svg"), QStringLiteral("prev.svg"),
            QStringLiteral("radio.svg")};
        QStringList customMissing;
        for (const QString &name : themeFiles) {
            const QFileInfo info(customDir + QLatin1Char('/') + name);
            if (!info.exists() || info.size() <= 0) {
                customMissing << name;
            }
        }
        std::string customConfRaw;
        readFileUtf8(customDir + QStringLiteral("/theme.conf"), customConfRaw);
        const QString customConf = QString::fromStdString(customConfRaw);
        QStringList customAbsent;
        for (const QColor &color :
             {cBg, cBorder, cText, cLabel, cHlText, cHlBg}) {
            if (!customConf.contains(colorHex(color))) {
                customAbsent << colorHex(color);
            }
        }
        const QImage panelImg(customDir + QStringLiteral("/panel.png"));
        const QImage highlightImg(customDir + QStringLiteral("/highlight.png"));
        const auto cornersClear = [](const QImage &img) {
            return img.pixelColor(0, 0).alpha() == 0 &&
                   img.pixelColor(47, 0).alpha() == 0 &&
                   img.pixelColor(0, 47).alpha() == 0 &&
                   img.pixelColor(47, 47).alpha() == 0;
        };
        const bool customPngOk =
            panelImg.size() == QSize(48, 48) &&
            panelImg.pixelColor(24, 24) == cBg && cornersClear(panelImg) &&
            highlightImg.size() == QSize(48, 48) &&
            highlightImg.pixelColor(24, 24) == cHlBg &&
            cornersClear(highlightImg);
        QStringList customSvgMissing;
        for (const QString &name :
             {QStringLiteral("arrow.svg"), QStringLiteral("next.svg"),
              QStringLiteral("prev.svg"), QStringLiteral("radio.svg")}) {
            std::string svgRaw;
            readFileUtf8(customDir + QLatin1Char('/') + name, svgRaw);
            if (!QString::fromStdString(svgRaw).contains(colorHex(cText))) {
                customSvgMissing << name;
            }
        }
        const bool customKeepOk =
            QFileInfo::exists(customDir + QStringLiteral("/keep.txt"));
        // liveTools=false：只生成，不调外部脚本。
        const QString uiCustomRoot =
            dir.filePath(QStringLiteral("custom-ui-data"));
        skin->setCustomDataRoot(uiCustomRoot);
        const bool uiCustomApplied = skin->applyCustomTheme();
        const bool uiCustomFiles =
            QFileInfo::exists(uiCustomRoot +
                              QStringLiteral("/fcitx5/themes/huixin-custom/"
                                             "theme.conf")) &&
            QFileInfo::exists(uiCustomRoot +
                              QStringLiteral("/fcitx5/themes/huixin-custom/"
                                             "panel.png"));
        const bool uiCustomButton =
            skin->findChild<QPushButton *>(QStringLiteral(
                "skinCustomApply")) != nullptr;
        const bool customOk =
            customGenerated && customMissing.isEmpty() &&
            customAbsent.isEmpty() && customPngOk &&
            customSvgMissing.isEmpty() && customKeepOk && uiCustomApplied &&
            uiCustomFiles && uiCustomButton;
        harness.check(
            "skin-custom", customOk,
            QStringLiteral("files=%1 colors=%2 png=%3 svgs=%4 ui=%5")
                .arg(7 - customMissing.size())
                .arg(customAbsent.isEmpty() ? QStringLiteral("ok")
                                            : customAbsent.join(QLatin1Char(',')))
                .arg(customPngOk ? QStringLiteral("ok") : QStringLiteral("bad"))
                .arg(customSvgMissing.isEmpty()
                         ? QStringLiteral("ok")
                         : customSvgMissing.join(QLatin1Char(',')))
                .arg(uiCustomApplied && uiCustomFiles && uiCustomButton
                         ? QStringLiteral("ok")
                         : QStringLiteral("bad")));

        const QString selfPkg = dir.filePath(QStringLiteral("self.tar.gz"));
        const bool shareButtons =
            skin->findChild<QPushButton *>(QStringLiteral("skinExport")) !=
                nullptr &&
            skin->findChild<QPushButton *>(QStringLiteral("skinImport")) !=
                nullptr;
        QLabel *skinHint =
            skin->findChild<QLabel *>(QStringLiteral("skinHint"));
        const bool shareExport =
            !skin->exportThemeTo(selfPkg) && !QFileInfo::exists(selfPkg);
        const bool shareImport = !skin->importThemeFrom(selfPkg, false);
        const bool shareOk =
            shareButtons && skinHint != nullptr && shareExport && shareImport &&
            skinHint->text().contains(QStringLiteral("自检"));
        harness.check(
            "skin-share", shareOk,
            QStringLiteral("buttons=%1 file=%2 hint=%3")
                .arg(shareButtons ? QStringLiteral("ok")
                                  : QStringLiteral("bad"))
                .arg(QFileInfo::exists(selfPkg) ? QStringLiteral("exists")
                                                : QStringLiteral("absent"))
                .arg(skinHint ? skinHint->text()
                              : QStringLiteral("(none)")));

        const QString shareRoot = dir.filePath(QStringLiteral("share-root"));
        const QString shareData = dir.filePath(QStringLiteral("share-data"));
        const QString sourceTheme =
            QFileInfo::exists(QCoreApplication::applicationDirPath() +
                              QStringLiteral(
                                  "/../data/themes/huixin/theme.conf"))
                ? QCoreApplication::applicationDirPath() +
                      QStringLiteral("/../data/themes/huixin")
                : QCoreApplication::applicationDirPath() +
                      QStringLiteral("/../share/fcitx5/themes/huixin");
        QDir().mkpath(shareRoot + QStringLiteral("/huixin"));
        QDir().mkpath(shareData);
        bool copyOk = true;
        const QDir sourceDir(sourceTheme);
        const QStringList sourceFiles = sourceDir.entryList(QDir::Files);
        for (const QString &name : sourceFiles) {
            if (!QFile::copy(sourceDir.filePath(name),
                             shareRoot + QStringLiteral("/huixin/") + name)) {
                copyOk = false;
            }
        }
        const QByteArray oldThemeRoot = qgetenv("HUIXIN_THEME_ROOT");
        const QByteArray oldDataHome = qgetenv("XDG_DATA_HOME");
        qputenv("HUIXIN_THEME_ROOT", shareRoot.toLocal8Bit());
        qputenv("XDG_DATA_HOME", shareData.toLocal8Bit());
        SkinPage live(options.classicUiPath, true);
        const QString livePkg = dir.filePath(QStringLiteral("pkg.tar.gz"));
        const bool liveExport =
            live.exportThemeTo(livePkg) && QFileInfo(livePkg).size() > 0;
        const QString liveConf =
            shareData + QStringLiteral("/fcitx5/themes/huixin/theme.conf");
        const bool liveImport =
            live.importThemeFrom(livePkg, false) &&
            QFileInfo::exists(liveConf);
        const bool liveExists = !live.importThemeFrom(livePkg, false);
        const bool liveForce = live.importThemeFrom(livePkg, true);
        if (oldThemeRoot.isEmpty()) {
            qunsetenv("HUIXIN_THEME_ROOT");
        } else {
            qputenv("HUIXIN_THEME_ROOT", oldThemeRoot);
        }
        if (oldDataHome.isEmpty()) {
            qunsetenv("XDG_DATA_HOME");
        } else {
            qputenv("XDG_DATA_HOME", oldDataHome);
        }
        const bool liveOk = copyOk && sourceFiles.size() >= 7 && liveExport &&
                            liveImport && liveExists && liveForce;
        harness.check(
            "skin-share-live", liveOk,
            QStringLiteral("copy=%1 files=%2 export=%3 import=%4 exists=%5 "
                           "force=%6 bytes=%7")
                .arg(copyOk ? QStringLiteral("ok") : QStringLiteral("bad"))
                .arg(sourceFiles.size())
                .arg(liveExport ? QStringLiteral("ok")
                                : QStringLiteral("bad"))
                .arg(liveImport ? QStringLiteral("ok")
                                : QStringLiteral("bad"))
                .arg(liveExists ? QStringLiteral("ok")
                                : QStringLiteral("bad"))
                .arg(liveForce ? QStringLiteral("ok") : QStringLiteral("bad"))
                .arg(QFileInfo(livePkg).size()));

        // 真实调用 huixin-theme：临时配置/数据根里选皮肤，
        // 断言 classicui.conf 的 Theme 变、重载调用发给 fcitx5 的 classicui 附加组件。
        const QString switchRoot =
            dir.filePath(QStringLiteral("skin-switch"));
        const QString switchConfig =
            switchRoot + QStringLiteral("/config");
        const QString switchData =
            switchRoot + QStringLiteral("/data");
        const QString switchBin =
            switchRoot + QStringLiteral("/bin");
        const QString switchConfPath =
            switchConfig + QStringLiteral("/fcitx5/conf/classicui.conf");
        const QString switchLog =
            switchRoot + QStringLiteral("/busctl.log");
        QDir().mkpath(switchConfig + QStringLiteral("/fcitx5/conf"));
        QDir().mkpath(switchData);
        QDir().mkpath(switchBin);
        writeFileUtf8(switchConfPath, "Theme=huixin\nFont=Sans 10\n");
        const QString fakeBusctl = switchBin + QStringLiteral("/busctl");
        const auto writeFakeBusctl = [&](int exitCode) {
            writeFileUtf8(
                fakeBusctl,
                "#!/bin/sh\n"
                "printf '%s\\n' \"$*\" >> '" +
                    switchLog.toStdString() + "'\n"
                "exit " +
                    std::to_string(exitCode) + "\n");
            QFile::setPermissions(
                fakeBusctl,
                QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner |
                    QFile::ReadGroup | QFile::ExeGroup |
                    QFile::ReadOther | QFile::ExeOther);
        };
        writeFakeBusctl(0);

        const QByteArray oldThemeRootSwitch =
            qgetenv("HUIXIN_THEME_ROOT");
        const QByteArray oldConfigHome = qgetenv("XDG_CONFIG_HOME");
        const QByteArray oldDataHomeSwitch = qgetenv("XDG_DATA_HOME");
        const QByteArray oldPath = qgetenv("PATH");
        const QString themeRootDir =
            QFileInfo(sourceTheme).absolutePath();
        qputenv("HUIXIN_THEME_ROOT", themeRootDir.toLocal8Bit());
        qputenv("XDG_CONFIG_HOME", switchConfig.toLocal8Bit());
        qputenv("XDG_DATA_HOME", switchData.toLocal8Bit());
        qputenv("PATH",
                (switchBin + QLatin1Char(':') +
                 QString::fromLocal8Bit(oldPath))
                    .toLocal8Bit());

        SkinPage switchSkin(switchConfPath, true);
        switchSkin.setCustomDataRoot(switchData);
        QLabel *switchHint =
            switchSkin.findChild<QLabel *>(QStringLiteral("skinHint"));
        const bool switchedFresh =
            switchSkin.applyTheme(QStringLiteral("huixin-fresh"));
        const bool freshConf =
            readTopLevelTheme(switchConfPath) ==
            QLatin1String("huixin-fresh");
        std::string switchLogText;
        readFileUtf8(switchLog, switchLogText);
        const bool reloadSent =
            QString::fromStdString(switchLogText)
                .contains(QStringLiteral(
                    "--user call org.fcitx.Fcitx5 /controller "
                    "org.fcitx.Fcitx.Controller1 "
                    "ReloadAddonConfig s classicui"));
        const bool switchStatus =
            switchHint != nullptr &&
            switchHint->text().contains(
                QStringLiteral("已切换皮肤: huixin-fresh"));

        writeFakeBusctl(1);
        const bool failedReload =
            !switchSkin.applyTheme(QStringLiteral("huixin-neon"));
        const bool neonConf =
            readTopLevelTheme(switchConfPath) ==
            QLatin1String("huixin-neon");
        const bool failHint =
            switchHint != nullptr &&
            switchHint->text().contains(QStringLiteral("重载失败"));

        writeFakeBusctl(0);
        writeFileUtf8(switchLog, "");
        const bool customApplied = switchSkin.applyCustomTheme();
        const bool customConfWritten =
            QFileInfo::exists(
                switchData +
                QStringLiteral("/fcitx5/themes/huixin-custom/theme.conf")) &&
            readTopLevelTheme(switchConfPath) ==
                QLatin1String("huixin-custom");
        std::string customLogText;
        readFileUtf8(switchLog, customLogText);
        const bool customReloadSent =
            QString::fromStdString(customLogText)
                .contains(QStringLiteral("ReloadAddonConfig s classicui"));
        const bool customStatus =
            switchHint != nullptr &&
            switchHint->text().contains(
                QStringLiteral("已应用自定义皮肤: huixin-custom"));

        const auto restoreEnv = [](const char *name,
                                   const QByteArray &old) {
            if (old.isEmpty()) {
                qunsetenv(name);
            } else {
                qputenv(name, old);
            }
        };
        restoreEnv("HUIXIN_THEME_ROOT", oldThemeRootSwitch);
        restoreEnv("XDG_CONFIG_HOME", oldConfigHome);
        restoreEnv("XDG_DATA_HOME", oldDataHomeSwitch);
        restoreEnv("PATH", oldPath);
        const bool switchReloadOk =
            switchedFresh && freshConf && reloadSent && switchStatus &&
            failedReload && neonConf && failHint && customApplied &&
            customConfWritten && customReloadSent && customStatus;
        harness.check(
            "skin-switch-reload", switchReloadOk,
            QStringLiteral("fresh=%1 conf=%2 reload=%3 fail=%4 custom=%5")
                .arg(switchedFresh && freshConf ? QStringLiteral("ok")
                                                : QStringLiteral("bad"))
                .arg(freshConf ? QStringLiteral("huixin-fresh")
                               : QStringLiteral("bad"))
                .arg(reloadSent ? QStringLiteral("ok")
                                : QStringLiteral("bad"))
                .arg(failedReload && neonConf && failHint
                         ? QStringLiteral("ok")
                         : QStringLiteral("bad"))
                .arg(customApplied && customConfWritten && customReloadSent &&
                             customStatus
                         ? QStringLiteral("ok")
                         : QStringLiteral("bad")));

        const QString importFile = dir.filePath(QStringLiteral("words.txt"));
        writeFileUtf8(importFile,
                      "# huixin-userdict v1\n"
                      "你好\tni hao\n"
                      "世界\tshijie\n"
                      "坏行没有拼音\n");
        DictPage *dict = window.dictPage();
        const DictImportStats first = dict->importFile(importFile);
        const DictImportStats second = dict->importFile(importFile);
        harness.check("dict-import",
                      first.ok && first.added == 2 && first.skipped == 0 &&
                          first.bad == 1 && second.ok && second.added == 0 &&
                          second.skipped == 2 && second.bad == 1 &&
                          dict->entryCount() == 2,
                      QStringLiteral("added=%1 skipped=%2 bad=%3 entries=%4")
                          .arg(first.added)
                          .arg(first.skipped)
                          .arg(first.bad)
                          .arg(dict->entryCount()));

        const bool aboutOk =
            window.aboutPage()->versionText().contains(
                QString::fromLatin1(HUIXIN_VERSION)) &&
            window.aboutPage()->repositoryUrl() ==
                QString::fromLatin1(kRepositoryUrl);
        harness.check("about", aboutOk,
                      window.aboutPage()->versionText());

        LearningPage *learn = window.learnPage();
        const QString weightsPath =
            options.learningDir + QStringLiteral("/weights.tsv");
        const QString appWeightsPath =
            options.learningDir + QStringLiteral("/app-weights.tsv");
        QTableWidget *weightTable =
            learn->findChild<QTableWidget *>(QStringLiteral("learnTable"));
        QLineEdit *learnSearch =
            learn->findChild<QLineEdit *>(QStringLiteral("learnSearch"));
        QPushButton *learnSearchClear =
            learn->findChild<QPushButton *>(
                QStringLiteral("learnSearchClear"));
        const auto pumpEvents = [] {
            for (int i = 0; i < 3; ++i) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
            }
        };
        const auto findWeightRow = [&](const QString &word) {
            if (weightTable == nullptr) {
                return -1;
            }
            for (int row = 0; row < weightTable->rowCount(); ++row) {
                QTableWidgetItem *item = weightTable->item(row, 0);
                if (item != nullptr && item->text() == word) {
                    return row;
                }
            }
            return -1;
        };
        const int overviewRows = learn->weightRowCount();
        const int overviewContext = learn->contextEntryCount();
        const int overviewApp = learn->appEntryCount();
        const int overviewGlobal = learn->globalEntryCount();
        const int overviewBackspace = learn->totalBackspaceCount();
        harness.check(
            "learn-page",
            overviewRows > 0 && overviewContext == 1 && overviewApp == 2 &&
                overviewGlobal == 3 && overviewBackspace == 4 &&
                learn->abbrevCount() > 0,
            QStringLiteral("rows=%1 context=%2 app=%3 global=%4 backspace=%5 "
                           "abbrev=%6")
                .arg(overviewRows)
                .arg(overviewContext)
                .arg(overviewApp)
                .arg(overviewGlobal)
                .arg(overviewBackspace)
                .arg(learn->abbrevCount()));
        std::cout << "learn-overview: rows=" << overviewRows
                  << " context=" << overviewContext
                  << " app=" << overviewApp
                  << " global=" << overviewGlobal
                  << " backspace=" << overviewBackspace << '\n';

        bool searchFilterOk = false;
        QString searchDetail;
        if (weightTable != nullptr && learnSearch != nullptr &&
            learnSearchClear != nullptr) {
            const int allRows = weightTable->rowCount();
            learnSearch->setText(QStringLiteral("AN"));
            const int filteredRows = weightTable->rowCount();
            const int rowAnli = findWeightRow(QStringLiteral("按理"));
            const QString countText = learn->resultCountText();
            const bool caseInsensitive =
                filteredRows < allRows && rowAnli >= 0 &&
                countText.contains(QStringLiteral("匹配"));
            learnSearchClear->click();
            const int restoredRows = weightTable->rowCount();
            learnSearch->setText(QStringLiteral("al"));
            const bool abbrevMatch = findWeightRow(QStringLiteral("按理")) >= 0;
            learnSearchClear->click();
            learnSearch->setText(QStringLiteral("anli"));
            const bool pinyinMatch = findWeightRow(QStringLiteral("按理")) >= 0;
            learnSearchClear->click();
            learnSearch->setText(QStringLiteral("zzzz-no-such"));
            const bool noMatch = weightTable->rowCount() == 0 &&
                                 learn->resultCountText().contains(
                                     QStringLiteral("没有匹配"));
            learnSearchClear->click();
            searchFilterOk = caseInsensitive && restoredRows == allRows &&
                             abbrevMatch && pinyinMatch && noMatch &&
                             weightTable->rowCount() == allRows;
            searchDetail = QStringLiteral("all=%1 filtered=%2 restored=%3 "
                                          "count=%4")
                               .arg(allRows)
                               .arg(filteredRows)
                               .arg(restoredRows)
                               .arg(countText);
        }
        std::cout << "search-filter: " << searchDetail.toStdString() << '\n';
        harness.check("learn-search-filter", searchFilterOk, searchDetail);


        const QString weightBefore =
            learn->globalLineOf(QStringLiteral("anli"), QStringLiteral("按理"));
        std::cout << "weight-before: " << weightBefore.toStdString() << '\n';
        const bool weightWritten = learn->setGlobalWeight(
            QStringLiteral("anli"), QStringLiteral("按理"), 0.6125);
        const QString weightAfter =
            learn->globalLineOf(QStringLiteral("anli"), QStringLiteral("按理"));
        std::cout << "weight-after: " << weightAfter.toStdString() << '\n';
        std::string weightsText;
        readFileUtf8(weightsPath, weightsText);
        const double weightReadback =
            learn->globalWeightOf(QStringLiteral("anli"), QStringLiteral("按理"));
        harness.check(
            "learn-weight-edit",
            weightWritten &&
                weightBefore.contains(QStringLiteral("\t0.4000\t")) &&
                weightAfter.contains(QStringLiteral("\t0.6125\t")) &&
                std::fabs(weightReadback - 0.6125) < 1e-4 &&
                weightsText.find("anli\t按理\t0.6125\t") !=
                    std::string::npos,
            QStringLiteral("readback=%1").arg(weightReadback, 0, 'f', 4));

        const QString inlineBefore =
            learn->globalLineOf(QStringLiteral("zg"), QStringLiteral("中国"));
        std::cout << "inline-weight-before: " << inlineBefore.toStdString()
                  << '\n';
        bool inlineEditOk = false;
        if (weightTable != nullptr) {
            const int rowZg = findWeightRow(QStringLiteral("中国"));
            if (rowZg >= 0) {
                QTableWidgetItem *cell = weightTable->item(rowZg, 4);
                if (cell != nullptr) {
                    inlineEditOk =
                        (cell->flags() & Qt::ItemIsEditable) != 0;
                    cell->setText(QStringLiteral("0.6500"));
                    pumpEvents();
                }
            }
        }
        const QString inlineAfter =
            learn->globalLineOf(QStringLiteral("zg"), QStringLiteral("中国"));
        std::cout << "inline-weight-after: " << inlineAfter.toStdString()
                  << '\n';
        const double inlineReadback = learn->globalWeightOf(
            QStringLiteral("zg"), QStringLiteral("中国"));
        std::string weightsAfterInline;
        readFileUtf8(weightsPath, weightsAfterInline);
        const bool inlineOk =
            inlineEditOk &&
            inlineBefore.contains(QStringLiteral("\t0.5000\t")) &&
            inlineAfter.contains(QStringLiteral("\t0.6500\t")) &&
            std::fabs(inlineReadback - 0.6500) < 1e-4 &&
            weightsAfterInline.find("zg\t中国\t0.6500\t") !=
                std::string::npos &&
            learn->toastText() == QStringLiteral("已保存");
        harness.check(
            "learn-inline-weight", inlineOk,
            QStringLiteral("before=%1 after=%2 readback=%3 toast=%4")
                .arg(inlineBefore, inlineAfter,
                     QString::number(inlineReadback, 'f', 4),
                     learn->toastText()));

        const bool appScaled =
            learn->scaleAppWeights(QStringLiteral("editor"), 0.5);
        const double appReadback = learn->appWeightOf(
            QStringLiteral("editor"), QStringLiteral("anli"),
            QStringLiteral("按理"));
        std::string appText;
        readFileUtf8(appWeightsPath, appText);
        harness.check(
            "learn-app-scale",
            appScaled && std::fabs(appReadback - 0.25) < 1e-4 &&
                appText.find("editor\tanli\t按理\t0.2500\t") !=
                    std::string::npos,
            QStringLiteral("editor_app_weight=%1").arg(appReadback, 0, 'f', 4));

        const double beforeAnli = learn->globalWeightOf(
            QStringLiteral("anli"), QStringLiteral("按理"));
        const double beforeZg = learn->globalWeightOf(
            QStringLiteral("zg"), QStringLiteral("中国"));
        bool batchSelected = false;
        if (weightTable != nullptr &&
            weightTable->selectionModel() != nullptr) {
            weightTable->selectionModel()->clearSelection();
            const int rowAnli = findWeightRow(QStringLiteral("按理"));
            const int rowZg = findWeightRow(QStringLiteral("中国"));
            if (rowAnli >= 0 && rowZg >= 0) {
                for (const int row : {rowAnli, rowZg}) {
                    weightTable->selectionModel()->select(
                        weightTable->model()->index(row, 0),
                        QItemSelectionModel::Select |
                            QItemSelectionModel::Rows);
                }
                batchSelected = true;
            }
        }
        const bool batchAdjusted =
            batchSelected && learn->batchAdjustSelected(0.1);
        const double afterAnli = learn->globalWeightOf(
            QStringLiteral("anli"), QStringLiteral("按理"));
        const double afterZg = learn->globalWeightOf(
            QStringLiteral("zg"), QStringLiteral("中国"));
        std::string weightsAfterBatch;
        readFileUtf8(weightsPath, weightsAfterBatch);
        std::cout << "batch-adjust: anli=" << beforeAnli << "->" << afterAnli
                  << " zg=" << beforeZg << "->" << afterZg << '\n';
        std::cout << "batch-line-anli: "
                  << learn->globalLineOf(QStringLiteral("anli"),
                                         QStringLiteral("按理"))
                         .toStdString()
                  << '\n';
        std::cout << "batch-line-zg: "
                  << learn->globalLineOf(QStringLiteral("zg"),
                                         QStringLiteral("中国"))
                         .toStdString()
                  << '\n';
        harness.check(
            "learn-batch-adjust",
            batchAdjusted && beforeAnli >= 0.0 && beforeZg >= 0.0 &&
                std::fabs((afterAnli - beforeAnli) - 0.1) < 1e-4 &&
                std::fabs((afterZg - beforeZg) - 0.1) < 1e-4 &&
                weightsAfterBatch.find("anli\t按理\t0.7125\t") !=
                    std::string::npos &&
                weightsAfterBatch.find("zg\t中国\t0.7500\t") !=
                    std::string::npos,
            QStringLiteral("anli=%1->%2 zg=%3->%4")
                .arg(QString::number(beforeAnli, 'f', 4),
                     QString::number(afterAnli, 'f', 4),
                     QString::number(beforeZg, 'f', 4),
                     QString::number(afterZg, 'f', 4)));

        const int rowsBeforeDelete = learn->weightRowCount();
        const int linesBeforeDelete = static_cast<int>(
            std::count(weightsText.begin(), weightsText.end(), '\n'));
        const bool deleted = learn->removeWord(QStringLiteral("ni"),
                                               QStringLiteral("你"));
        const int rowsAfterDelete = learn->weightRowCount();
        std::string weightsAfterDelete;
        readFileUtf8(weightsPath, weightsAfterDelete);
        const int linesAfterDelete = static_cast<int>(
            std::count(weightsAfterDelete.begin(), weightsAfterDelete.end(),
                       '\n'));
        std::cout << "delete-rows: before=" << rowsBeforeDelete
                  << " after=" << rowsAfterDelete << '\n';
        std::cout << "delete-lines: before=" << linesBeforeDelete
                  << " after=" << linesAfterDelete << '\n';
        harness.check(
            "learn-weight-delete",
            deleted && rowsAfterDelete == rowsBeforeDelete - 1 &&
                linesAfterDelete == linesBeforeDelete - 1 &&
                learn->globalWeightOf(QStringLiteral("ni"),
                                      QStringLiteral("你")) < 0.0,
            QStringLiteral("rows=%1->%2 lines=%3->%4")
                .arg(rowsBeforeDelete)
                .arg(rowsAfterDelete)
                .arg(linesBeforeDelete)
                .arg(linesAfterDelete));

        std::string confBefore;
        readFileUtf8(options.configPath, confBefore);
        QString contextBefore;
        for (const QString &line :
             QString::fromStdString(confBefore).split(QLatin1Char('\n'))) {
            if (line.startsWith(QStringLiteral("ContextWeight="))) {
                contextBefore = line;
            }
        }
        if (contextBefore.isEmpty()) {
            contextBefore = QStringLiteral("ContextWeight=(缺省 1.70)");
        }
        std::cout << "config-before: " << contextBefore.toStdString() << '\n';
        const bool contextWritten = learn->setContextWeight(2.35);
        std::string confAfter;
        readFileUtf8(options.configPath, confAfter);
        QString contextAfter;
        for (const QString &line :
             QString::fromStdString(confAfter).split(QLatin1Char('\n'))) {
            if (line.startsWith(QStringLiteral("ContextWeight="))) {
                contextAfter = line;
            }
        }
        std::cout << "config-after: " << contextAfter.toStdString() << '\n';
        huixin::HuixinConfig loadedConfig;
        const bool loadedConfigOk =
            huixin::loadConfig(loadedConfig, options.configPath.toStdString());
        huixin::SessionRanker ranker;
        ranker.setContextWeight(loadedConfig.ContextWeight.value());
        const double rankerContext = ranker.contextWeight();
        std::cout << "context_weight=" << QString::number(rankerContext, 'f', 4)
                         .toStdString()
                  << '\n';
        harness.check(
            "learn-greedy",
            contextWritten && loadedConfigOk &&
                contextAfter == QLatin1String("ContextWeight=2.35") &&
                std::fabs(loadedConfig.ContextWeight.value() - 2.35) < 1e-6 &&
                std::fabs(rankerContext - 2.35) < 1e-6 &&
                std::fabs(huixin::SessionRanker::kContextWeight - 1.70) < 1e-6,
            QStringLiteral("%1 -> %2 context_weight=%3")
                .arg(contextBefore, contextAfter,
                     QString::number(rankerContext, 'f', 4)));

        const int abbrevBefore = learn->abbrevCount();
        QString abbrevReason;
        const bool abbrevAdded = learn->addAbbrev(
            QStringLiteral("test"), QStringLiteral("测试"), 0.4200,
            &abbrevReason);
        std::string weightsAfterAbbrev;
        readFileUtf8(weightsPath, weightsAfterAbbrev);
        QString abbrevLine;
        for (const QString &line :
             QString::fromStdString(weightsAfterAbbrev)
                 .split(QLatin1Char('\n'))) {
            if (line.startsWith(QStringLiteral("test\t测试\t"))) {
                abbrevLine = line;
                break;
            }
        }
        std::cout << "abbrev-add-line: " << abbrevLine.toStdString() << '\n';
        const int abbrevAfterAdd = learn->abbrevCount();
        const bool abbrevRemoved = learn->removeAbbrev(
            QStringLiteral("test"), QStringLiteral("测试"));
        std::string weightsAfterAbbrevDelete;
        readFileUtf8(weightsPath, weightsAfterAbbrevDelete);
        int testRowCount = 0;
        for (const QString &line :
             QString::fromStdString(weightsAfterAbbrevDelete)
                 .split(QLatin1Char('\n'))) {
            if (line.startsWith(QStringLiteral("test\t测试\t"))) {
                ++testRowCount;
            }
        }
        std::cout << "abbrev-delete-grep: " << testRowCount << '\n';
        std::cout << "abbrev-counts: before=" << abbrevBefore
                  << " after_add=" << abbrevAfterAdd
                  << " after_delete=" << learn->abbrevCount() << '\n';
        harness.check(
            "learn-abbrev-edit",
            abbrevAdded && !abbrevLine.isEmpty() &&
                abbrevAfterAdd == abbrevBefore + 1 &&
                abbrevRemoved && testRowCount == 0 &&
                learn->abbrevCount() == abbrevBefore,
            QStringLiteral("before=%1 after_add=%2 line=%3 after_delete=%4")
                .arg(abbrevBefore)
                .arg(abbrevAfterAdd)
                .arg(abbrevLine, QString::number(testRowCount)));

        bool decayFilterOk = false;
        bool decayClearOk = false;
        bool decayResetOk = false;
        bool decayOfflineOk = false;
        int decayRemainingAfterClear = -1;
        QString decayDetail;
        QString decayOfflineDetail;
        QCheckBox *scopeGlobal =
            learn->findChild<QCheckBox *>(QStringLiteral("learnScopeGlobal"));
        QCheckBox *scopeApp =
            learn->findChild<QCheckBox *>(QStringLiteral("learnScopeApp"));
        QCheckBox *scopeContext =
            learn->findChild<QCheckBox *>(
                QStringLiteral("learnScopeContext"));
        QCheckBox *scopeAbbrev =
            learn->findChild<QCheckBox *>(QStringLiteral("learnScopeAbbrev"));
        QCheckBox *scopeDecay =
            learn->findChild<QCheckBox *>(QStringLiteral("learnScopeDecay"));
        QPushButton *decayClearButton =
            learn->findChild<QPushButton *>(QStringLiteral("learnDecayClear"));
        QPushButton *decayResetButton =
            learn->findChild<QPushButton *>(QStringLiteral("learnDecayReset"));
        QPushButton *learnRefresh =
            learn->findChild<QPushButton *>(QStringLiteral("learnRefresh"));
        QLabel *decayNotice =
            learn->findChild<QLabel *>(QStringLiteral("learnDecayNotice"));
        const QString decayPath =
            options.learningDir + QStringLiteral("/decay.tsv");
        const QString decaySocketPath =
            cacheHome + QStringLiteral("/huixin/panel-pick.sock");
        const QString decayLogPath =
            dir.filePath(QStringLiteral("decay-server.log"));
        const auto readDecayLog = [&]() {
            std::string text;
            readFileUtf8(decayLogPath, text);
            return QString::fromStdString(text);
        };
        const bool offlineBefore =
            decayNotice != nullptr &&
            decayNotice->text() ==
                QStringLiteral("输入法未运行，读不到会话衰减条目") &&
            learn->decayEntryCount() == 0 &&
            !learn->decayEngineAvailable() && !QFileInfo::exists(decayPath);
        FakeDecayServer decayServer;
        const bool serverStarted =
            decayServer.start(decaySocketPath, decayLogPath) == 0;
        if (learnRefresh != nullptr) {
            learnRefresh->click();
            pumpEvents();
        }
        const bool refreshQueried =
            serverStarted && learn->decayEngineAvailable() &&
            readDecayLog().contains(QStringLiteral("decay list\n"));
        if (weightTable != nullptr && scopeGlobal != nullptr &&
            scopeApp != nullptr && scopeContext != nullptr &&
            scopeAbbrev != nullptr && scopeDecay != nullptr &&
            decayClearButton != nullptr && decayResetButton != nullptr) {
            scopeGlobal->setChecked(false);
            scopeApp->setChecked(false);
            scopeContext->setChecked(false);
            scopeAbbrev->setChecked(false);
            scopeDecay->setChecked(true);
            pumpEvents();
            const int shownRows = weightTable->rowCount();
            const int rowAnli = findWeightRow(QStringLiteral("按理"));
            const int rowYinguo = findWeightRow(QStringLiteral("因果"));
            QString factorText;
            QString remainingText;
            if (rowAnli >= 0) {
                QTableWidgetItem *factorItem =
                    weightTable->item(rowAnli, 8);
                QTableWidgetItem *remainItem =
                    weightTable->item(rowAnli, 9);
                if (factorItem != nullptr) {
                    factorText = factorItem->text();
                }
                if (remainItem != nullptr) {
                    remainingText = remainItem->text();
                }
            }
            const QString decayCountText = learn->resultCountText();
            decayFilterOk =
                shownRows == learn->decayEntryCount() && shownRows == 2 &&
                rowAnli >= 0 && rowYinguo >= 0 &&
                factorText == QLatin1String("0.5000") &&
                remainingText.contains(QStringLiteral("秒")) &&
                decayCountText.contains(QStringLiteral("匹配"));
            decayDetail = QStringLiteral("rows=%1 anli_factor=%2 remain=%3")
                              .arg(shownRows)
                              .arg(factorText, remainingText);

            if (rowAnli >= 0) {
                weightTable->clearSelection();
                weightTable->selectRow(rowAnli);
                decayResetButton->click();
                pumpEvents();
                const QStringList summary = learn->decaySummary();
                bool resetFound = false;
                QString resetLine;
                for (const QString &line : summary) {
                    if (line.startsWith(QStringLiteral("按理\t")) &&
                        line.contains(QStringLiteral("\t1.0000\t"))) {
                        resetFound = true;
                        resetLine = line;
                    }
                }
                const bool resetSent = readDecayLog().contains(
                    QStringLiteral("decay reset 按理\n"));
                decayResetOk =
                    resetFound && resetSent && learn->decayEngineAvailable() &&
                    !QFileInfo::exists(decayPath);
                std::cout << "decay-reset-line: "
                          << resetLine.toStdString() << '\n';
            }
            const int rowYinguoNow = findWeightRow(QStringLiteral("因果"));
            if (rowYinguoNow >= 0) {
                weightTable->clearSelection();
                weightTable->selectRow(rowYinguoNow);
                decayClearButton->click();
                pumpEvents();
                const bool clearSent = readDecayLog().contains(
                    QStringLiteral("decay clear 因果\n"));
                decayRemainingAfterClear = learn->decayEntryCount();
                decayClearOk =
                    clearSent && decayRemainingAfterClear == 1 &&
                    findWeightRow(QStringLiteral("因果")) < 0 &&
                    !QFileInfo::exists(decayPath);
                std::cout << "decay-clear: entries="
                          << decayRemainingAfterClear << " log_has_clear="
                          << (clearSent ? 1 : 0) << " decay_tsv="
                          << (QFileInfo::exists(decayPath) ? 1 : 0) << '\n';
            }
            for (QCheckBox *scope : {scopeGlobal, scopeApp, scopeContext,
                                     scopeAbbrev, scopeDecay}) {
                scope->setChecked(true);
            }
            pumpEvents();
        }
        decayServer.stop();
        QFile::remove(decaySocketPath);
        if (learnRefresh != nullptr) {
            learnRefresh->click();
            pumpEvents();
        }
        const bool offlineAfter =
            decayNotice != nullptr &&
            decayNotice->text() ==
                QStringLiteral("输入法未运行，读不到会话衰减条目") &&
            learn->decayEntryCount() == 0 &&
            !learn->decayEngineAvailable() && !QFileInfo::exists(decayPath);
        decayOfflineOk = serverStarted && refreshQueried && offlineBefore &&
                         offlineAfter;
        decayOfflineDetail =
            QStringLiteral("before=%1 after=%2 server=%3 refresh_list=%4 "
                           "decay_tsv=%5")
                .arg(offlineBefore ? 1 : 0)
                .arg(offlineAfter ? 1 : 0)
                .arg(serverStarted ? 1 : 0)
                .arg(refreshQueried ? 1 : 0)
                .arg(QFileInfo::exists(decayPath) ? 1 : 0);
        std::cout << "decay-offline: " << decayOfflineDetail.toStdString()
                  << '\n';
        std::cout << "decay-filter: " << decayDetail.toStdString() << '\n';
        harness.check("learn-decay-filter", decayFilterOk, decayDetail);
        harness.check(
            "learn-decay-reset",
            decayResetOk,
            QStringLiteral("factor=1 reset_sent=%1")
                .arg(decayResetOk ? 1 : 0));
        harness.check(
            "learn-decay-clear",
            decayClearOk,
            QStringLiteral("remaining=%1").arg(decayRemainingAfterClear));
        harness.check("learn-decay-offline", decayOfflineOk,
                      decayOfflineDetail);

        QString abbrevKeyReason;
        const bool abbrevKeyEdited = learn->renameAbbrevKey(
            QStringLiteral("zg"), QStringLiteral("中国"),
            QStringLiteral("zgx"), &abbrevKeyReason);
        const QStringList summaryAfterKey = learn->abbrevSummary();
        bool hasNewKey = false;
        bool hasOldKey = false;
        for (const QString &line : summaryAfterKey) {
            if (line.startsWith(QStringLiteral("zgx\t中国\t"))) {
                hasNewKey = true;
            }
            if (line.startsWith(QStringLiteral("zg\t中国\t"))) {
                hasOldKey = true;
            }
        }
        std::cout << "abbrev-key-edit: new=" << (hasNewKey ? 1 : 0)
                  << " old=" << (hasOldKey ? 1 : 0) << '\n';
        harness.check(
            "learn-abbrev-key-edit",
            abbrevKeyEdited && hasNewKey && !hasOldKey,
            QStringLiteral("new=%1 old=%2 reason=%3")
                .arg(hasNewKey ? 1 : 0)
                .arg(hasOldKey ? 1 : 0)
                .arg(abbrevKeyReason));

        const QString resetBeforeLine = learn->globalLineOf(
            QStringLiteral("anli"), QStringLiteral("按理"));
        const bool resetDefault =
            learn->resetWordToDefault(QStringLiteral("anli"),
                                      QStringLiteral("按理"));
        const QString resetAfterLine = learn->globalLineOf(
            QStringLiteral("anli"), QStringLiteral("按理"));
        const double resetGlobal = learn->globalWeightOf(
            QStringLiteral("anli"), QStringLiteral("按理"));
        const double resetApp = learn->appWeightOf(
            QStringLiteral("editor"), QStringLiteral("anli"),
            QStringLiteral("按理"));
        std::cout << "reset-default-before: "
                  << resetBeforeLine.toStdString() << '\n';
        std::cout << "reset-default-after: "
                  << resetAfterLine.toStdString() << '\n';
        harness.check(
            "learn-reset-default",
            resetDefault && std::fabs(resetGlobal - 0.3000) < 1e-4 &&
                std::fabs(resetApp - 0.0200) < 1e-4 &&
                resetAfterLine.contains(QStringLiteral("\t0.3000\t")),
            QStringLiteral("global=%1 app=%2")
                .arg(QString::number(resetGlobal, 'f', 4),
                     QString::number(resetApp, 'f', 4)));

        const bool abbrevCleared = learn->clearAbbrevs();
        std::cout << "abbrev-clear: count=" << learn->abbrevCount() << '\n';
        harness.check("learn-abbrev-clear",
                      abbrevCleared && learn->abbrevCount() == 0,
                      QStringLiteral("count=%1").arg(learn->abbrevCount()));

        // 单实例：第二实例只发 raise 请求，不建第二个窗口。
        {
            const QString socketPath =
                dir.filePath(QStringLiteral("settings-instance.sock"));
            const QString lockPath =
                dir.filePath(QStringLiteral("settings-instance.lock"));
            bool secondWindowCreated = false;
            int raiseCalls = 0;
            {
                huixin::SingleInstanceGuard primary(socketPath, lockPath);
                QString instanceError;
                const auto firstResult = primary.acquire(&instanceError);
                primary.setRaiseHandler([&window, &raiseCalls] {
                    ++raiseCalls;
                    window.raiseToFront();
                });
                huixin::SingleInstanceGuard second(socketPath, lockPath);
                const auto secondResult = second.acquire(&instanceError);
                if (secondResult ==
                    huixin::SingleInstanceGuard::AcquireResult::Primary) {
                    // 只有主实例路径才会建窗；这里记下来供断言。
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
                const bool secondExits =
                    firstResult ==
                        huixin::SingleInstanceGuard::AcquireResult::Primary &&
                    secondResult ==
                        huixin::SingleInstanceGuard::AcquireResult::Existing &&
                    !secondWindowCreated && !second.isPrimary();
                harness.check(
                    "single-instance-second-exits", secondExits,
                    QStringLiteral("first=%1 second=%2 created=%3")
                        .arg(static_cast<int>(firstResult))
                        .arg(static_cast<int>(secondResult))
                        .arg(secondWindowCreated ? 1 : 0));
                const bool raised =
                    notified && raiseCalls >= 1 && window.raiseRequested;
                harness.check(
                    "single-instance-raise-requested", raised,
                    QStringLiteral("notified=%1 raiseRequested=%2 calls=%3")
                        .arg(notified ? 1 : 0)
                        .arg(window.raiseRequested ? 1 : 0)
                        .arg(raiseCalls));
            }
            const bool socketGone = !QFileInfo::exists(socketPath);
            const bool lockGone = !QFileInfo::exists(lockPath);
            huixin::SingleInstanceGuard again(socketPath, lockPath);
            QString instanceError;
            const bool reacquired =
                again.acquire(&instanceError) ==
                huixin::SingleInstanceGuard::AcquireResult::Primary;
            harness.check(
                "single-instance-cleanup",
                socketGone && lockGone && reacquired,
                QStringLiteral("socket_gone=%1 lock_gone=%2 reacquire=%3")
                    .arg(socketGone ? 1 : 0)
                    .arg(lockGone ? 1 : 0)
                    .arg(reacquired ? 1 : 0));
        }

        // 自定义页：三张用户表读写、校验与建目录。
        {
            const QString customDir =
                dir.filePath(QStringLiteral("custom-user-tables"));
            writeFileUtf8(customDir + QStringLiteral("/emoji-user.tsv"),
                          "# 表情用户表\n"
                          "\n"
                          "wx\t😊\t微笑\n"
                          "bad-line-no-tabs\n"
                          "xy\t😄\t大笑\n");
            writeFileUtf8(customDir + QStringLiteral("/symbols-user.tsv"),
                          "# 符号用户表\n"
                          "\n"
                          "s1\t， 。 ？\t标点\n"
                          "broken\tonly-two\n"
                          "s2\t＋ ×\t数学\n");
            writeFileUtf8(customDir + QStringLiteral("/kaomoji-user.tsv"),
                          "# 颜文字用户表\n"
                          "\n"
                          "开心\t(＾▽＾)\n"
                          "badline\n"
                          "生气\t(╯°□°）╯\n");
            CustomPage custom(customDir);
            const bool emojiLoad =
                custom.tableIndex() == CustomPage::EmojiTable &&
                custom.rowCount() == 2 && custom.lastSkippedBadLines() == 1 &&
                custom.table()->columnCount() == 3 &&
                custom.currentFilePath().endsWith(
                    QStringLiteral("/emoji-user.tsv"));
            const bool symbolsSelected = custom.selectTable(1);
            const bool symbolsLoad =
                symbolsSelected &&
                custom.tableIndex() == CustomPage::SymbolsTable &&
                custom.rowCount() == 2 && custom.lastSkippedBadLines() == 1 &&
                custom.table()->columnCount() == 3 &&
                custom.currentFilePath().endsWith(
                    QStringLiteral("/symbols-user.tsv"));
            const bool kaomojiSelected = custom.selectTable(2);
            const bool kaomojiLoad =
                kaomojiSelected &&
                custom.tableIndex() == CustomPage::KaomojiTable &&
                custom.rowCount() == 2 && custom.lastSkippedBadLines() == 1 &&
                custom.table()->columnCount() == 2 &&
                custom.currentFilePath().endsWith(
                    QStringLiteral("/kaomoji-user.tsv"));
            harness.check(
                "custom-load", emojiLoad && symbolsLoad && kaomojiLoad,
                QStringLiteral("emoji=2/1 symbols=2/1 kaomoji=2/1"));

            custom.selectTable(0);
            std::string emojiBefore;
            readFileUtf8(customDir + QStringLiteral("/emoji-user.tsv"),
                         emojiBefore);
            custom.addRow();
            const int newRow = custom.rowCount() - 1;
            custom.table()->item(newRow, 0)->setText(QStringLiteral("xz"));
            custom.table()->item(newRow, 1)->setText(QStringLiteral("😎"));
            custom.table()->item(newRow, 2)->setText(QStringLiteral("酷"));
            custom.table()->item(1, 0)->setText(QStringLiteral("xy,xx"));
            custom.table()->item(1, 1)->setText(QStringLiteral("😆"));
            custom.table()->item(1, 2)->setText(QStringLiteral("更大笑"));
            custom.table()->setCurrentCell(0, 0);
            custom.table()->selectRow(0);
            const bool deleted = custom.deleteSelectedRow();
            std::string emojiMid;
            readFileUtf8(customDir + QStringLiteral("/emoji-user.tsv"),
                         emojiMid);
            const bool untouchedBeforeSave = emojiMid == emojiBefore;
            QString saveReason;
            const bool saved = custom.saveToDisk(&saveReason);
            std::string emojiAfter;
            readFileUtf8(customDir + QStringLiteral("/emoji-user.tsv"),
                         emojiAfter);
            const std::string emojiExpected =
                "xy,xx\t😆\t更大笑\nxz\t😎\t酷\n";
            custom.reloadFromDisk();
            const bool reloadOk =
                custom.rowCount() == 2 &&
                custom.table()->item(0, 0)->text() ==
                    QStringLiteral("xy,xx") &&
                custom.table()->item(1, 2)->text() == QStringLiteral("酷");
            harness.check(
                "custom-edit-save",
                emojiBefore.find("wx\t😊\t微笑\n") != std::string::npos &&
                    deleted && untouchedBeforeSave && saved &&
                    emojiAfter == emojiExpected && reloadOk,
                QStringLiteral("rows=%1 bytes=%2 unsaved=%3 reason=%4")
                    .arg(custom.rowCount())
                    .arg(emojiAfter.size())
                    .arg(untouchedBeforeSave ? QStringLiteral("yes")
                                             : QStringLiteral("no"))
                    .arg(saveReason));

            custom.selectTable(1);
            std::string symbolsBefore;
            readFileUtf8(customDir + QStringLiteral("/symbols-user.tsv"),
                         symbolsBefore);
            custom.table()->item(0, 2)->setText(QString());
            QString descReason;
            const bool descBlocked = !custom.saveToDisk(&descReason);
            std::string symbolsAfterDesc;
            readFileUtf8(customDir + QStringLiteral("/symbols-user.tsv"),
                         symbolsAfterDesc);
            const bool descHint =
                custom.hintText().contains(QStringLiteral("未写入"));
            custom.table()->item(0, 2)->setText(QStringLiteral("标点"));
            custom.addRow();
            QString emptyReason;
            const bool emptyBlocked = !custom.saveToDisk(&emptyReason);
            std::string symbolsAfterEmpty;
            readFileUtf8(customDir + QStringLiteral("/symbols-user.tsv"),
                         symbolsAfterEmpty);
            const bool blankHint =
                custom.hintText().contains(QStringLiteral("未写入"));
            harness.check(
                "custom-validate",
                descBlocked && descHint &&
                    symbolsAfterDesc == symbolsBefore && emptyBlocked &&
                    blankHint && symbolsAfterEmpty == symbolsBefore &&
                    !descReason.isEmpty() && !emptyReason.isEmpty(),
                QStringLiteral("desc=%1 empty=%2 unchanged=%3")
                    .arg(descBlocked ? QStringLiteral("blocked")
                                     : QStringLiteral("bad"),
                         emptyBlocked ? QStringLiteral("blocked")
                                      : QStringLiteral("bad"),
                         symbolsAfterEmpty == symbolsBefore
                             ? QStringLiteral("yes")
                             : QStringLiteral("no")));

            const QString missingDir =
                customDir + QStringLiteral("/nested/new");
            CustomPage missingPage(missingDir);
            const bool missingEmpty =
                !QFileInfo::exists(missingDir) && missingPage.rowCount() == 0;
            missingPage.addRow();
            missingPage.table()->item(0, 0)->setText(QStringLiteral("nn"));
            missingPage.table()->item(0, 1)->setText(QStringLiteral("🌟"));
            missingPage.table()->item(0, 2)->setText(QStringLiteral("新"));
            QString missingReason;
            const bool created = missingPage.saveToDisk(&missingReason);
            const bool dirExists = QFileInfo(missingDir).isDir();
            std::string missingText;
            readFileUtf8(missingDir + QStringLiteral("/emoji-user.tsv"),
                         missingText);
            missingPage.reloadFromDisk();
            const bool readBack =
                missingPage.rowCount() == 1 &&
                missingPage.table()->item(0, 0)->text() ==
                    QStringLiteral("nn") &&
                missingPage.table()->item(0, 2)->text() ==
                    QStringLiteral("新");
            harness.check(
                "custom-create-dir",
                missingEmpty && created && dirExists && readBack &&
                    missingText == "nn\t🌟\t新\n",
                QStringLiteral("empty=%1 created=%2 dir=%3 readback=%4")
                    .arg(missingEmpty ? 1 : 0)
                    .arg(created ? 1 : 0)
                    .arg(dirExists ? 1 : 0)
                    .arg(readBack ? 1 : 0));
        }

        // 自定义页：导出→清空→导入往返一致，sha256 不匹配时拒绝并给出明确提示。
        {
            const QString shareDir =
                dir.filePath(QStringLiteral("custom-share-tables"));
            const QString pkgDir =
                dir.filePath(QStringLiteral("custom-share-package"));
            const QString emojiText =
                QStringLiteral("# 表情用户表\nwx\t😊\t微笑\nxy\t😄\t大笑\n");
            const QString symbolsText = QStringLiteral("s1\t， 。 ？\t标点\n");
            const QString kaomojiText =
                QStringLiteral("开心\t(＾▽＾)\n生气\t(╯°□°）╯\n");
            const bool wrote =
                writeFileUtf8(shareDir + QStringLiteral("/emoji-user.tsv"),
                              emojiText.toStdString()) &&
                writeFileUtf8(shareDir + QStringLiteral("/symbols-user.tsv"),
                              symbolsText.toStdString()) &&
                writeFileUtf8(shareDir + QStringLiteral("/kaomoji-user.tsv"),
                              kaomojiText.toStdString());
            CustomPage sharePage(shareDir, false);
            QString exportReason;
            const bool exported = sharePage.exportTo(pkgDir, &exportReason);
            std::string manifestText;
            readFileUtf8(pkgDir + QStringLiteral("/manifest.tsv"),
                         manifestText);
            const bool pkgOk = exported &&
                manifestText.find("# huixin-custom-manifest v1") == 0 &&
                manifestText.find("emoji-user.tsv\t2\t") !=
                    std::string::npos &&
                manifestText.find("symbols-user.tsv\t1\t") !=
                    std::string::npos &&
                manifestText.find("kaomoji-user.tsv\t2\t") !=
                    std::string::npos;
            QDir(shareDir).removeRecursively();
            sharePage.reloadFromDisk();
            const bool cleared =
                !QFileInfo::exists(shareDir +
                                   QStringLiteral("/emoji-user.tsv")) &&
                sharePage.rowCount() == 0;
            QString importReason;
            const bool imported =
                sharePage.importFrom(pkgDir, QStringLiteral("new"),
                                     &importReason);
            const bool importHint =
                sharePage.hintText().contains(QStringLiteral("已导入"));
            sharePage.selectTable(0);
            const int emojiRows = sharePage.rowCount();
            sharePage.selectTable(1);
            const int symbolRows = sharePage.rowCount();
            sharePage.selectTable(2);
            const int kaomojiRows = sharePage.rowCount();
            std::string emojiBack;
            std::string symbolsBack;
            std::string kaomojiBack;
            readFileUtf8(shareDir + QStringLiteral("/emoji-user.tsv"),
                         emojiBack);
            readFileUtf8(shareDir + QStringLiteral("/symbols-user.tsv"),
                         symbolsBack);
            readFileUtf8(shareDir + QStringLiteral("/kaomoji-user.tsv"),
                         kaomojiBack);
            const bool roundtrip =
                emojiBack == emojiText.toStdString() &&
                symbolsBack == symbolsText.toStdString() &&
                kaomojiBack == kaomojiText.toStdString() &&
                emojiRows == 2 && symbolRows == 1 && kaomojiRows == 2 &&
                importHint;
            const QString tamperedPath =
                pkgDir + QStringLiteral("/emoji-user.tsv");
            std::string tampered = emojiText.toStdString();
            tampered += "evil\t😈\t篡改\n";
            writeFileUtf8(tamperedPath, tampered);
            QString rejectReason;
            const bool rejected =
                !sharePage.importFrom(pkgDir, QStringLiteral("new"),
                                      &rejectReason);
            std::string emojiStill;
            readFileUtf8(shareDir + QStringLiteral("/emoji-user.tsv"),
                         emojiStill);
            const bool rejectOk =
                rejected && rejectReason.contains(QStringLiteral("sha256")) &&
                sharePage.hintText().contains(QStringLiteral("导入失败")) &&
                emojiStill == emojiText.toStdString();
            const bool buttonsOk =
                window.customPage() != nullptr &&
                window.customPage()->exportButton() != nullptr &&
                window.customPage()->importButton() != nullptr &&
                window.customPage()->exportButton()->objectName() ==
                    QStringLiteral("customExport") &&
                window.customPage()->importButton()->objectName() ==
                    QStringLiteral("customImport");
            harness.check(
                "custom-export-import",
                wrote && pkgOk && cleared && imported && roundtrip && rejectOk &&
                    buttonsOk,
                QStringLiteral("rows=%1/%2/%3 same=%4 reject=%5 reason=%6")
                    .arg(emojiRows)
                    .arg(symbolRows)
                    .arg(kaomojiRows)
                    .arg(roundtrip ? QStringLiteral("1")
                                   : QStringLiteral("0"))
                    .arg(rejectOk ? QStringLiteral("1")
                                  : QStringLiteral("0"))
                    .arg(exportReason + QStringLiteral("|") + importReason +
                         QStringLiteral("|") + rejectReason));
        }

        const bool customIndexOk =
            pageIndexForName(QStringLiteral("custom")) == 6 &&
            pageIndexForName(QStringLiteral("自定义")) == 6 &&
            pageIndexForName(QStringLiteral("6")) == 6 &&
            pageIndexForName(QStringLiteral("about")) == 5 &&
            window.tabs()->item(6)->text() == QStringLiteral("自定义") &&
            window.pageAt(6) == window.customPage();
        harness.check(
            "custom-page-index", customIndexOk,
            QStringLiteral("custom=%1 about=%2 tab=%3")
                .arg(pageIndexForName(QStringLiteral("custom")))
                .arg(pageIndexForName(QStringLiteral("about")))
                .arg(window.tabs()->item(6)->text()));

        const bool repairIndexOk =
            pageIndexForName(QStringLiteral("repair")) == 7 &&
            pageIndexForName(QStringLiteral("修复")) == 7 &&
            pageIndexForName(QStringLiteral("7")) == 7 &&
            window.tabs()->item(7)->text() == QStringLiteral("修复") &&
            window.pageAt(7) == window.repairPage();
        harness.check(
            "repair-page-index", repairIndexOk,
            QStringLiteral("repair=%1 tab=%2")
                .arg(pageIndexForName(QStringLiteral("repair")))
                .arg(window.tabs()->item(7)->text()));

        RepairPage *repair = window.repairPage();
        const bool repairUiOk =
            repair != nullptr && repair->checkButton() != nullptr &&
            repair->fixButton() != nullptr &&
            repair->summaryLabel() != nullptr &&
            repair->fixButton()->isEnabled() &&
            repair->outputText().isEmpty();
        if (repair != nullptr) {
            repair->checkButton()->click();
        }
        const QString checkText =
            repair != nullptr ? repair->outputText() : QString();
        const bool repairCheckOk =
            checkText.contains(QStringLiteral("检查结果")) &&
            checkText.contains(QStringLiteral("ok=")) &&
            checkText.contains(QStringLiteral("warn=")) &&
            checkText.contains(QStringLiteral("fail="));
        if (repair != nullptr) {
            repair->fixButton()->click();
        }
        const QString fixSummary =
            repair != nullptr ? repair->summaryText() : QString();
        const QString fixOutput =
            repair != nullptr ? repair->outputText() : QString();
        bool repairFilesOk =
            !QFileInfo::exists(repairCache +
                               QStringLiteral("/huixin/panel.lock")) &&
            !QFileInfo::exists(repairCache +
                               QStringLiteral("/huixin/panel.sock")) &&
            !QFileInfo::exists(repairCache +
                               QStringLiteral("/huixin/panel-pick.sock")) &&
            QDir(repairData + QStringLiteral("/huixin/learning")).exists() &&
            QDir(repairConfig + QStringLiteral("/fcitx5/conf")).exists();
        std::string repairConfText;
        readFileUtf8(repairConfig + QStringLiteral("/huixin/panel.conf"),
                     repairConfText);
        repairFilesOk =
            repairFilesOk &&
            repairConfText.find("visible=true") != std::string::npos &&
            repairConfText.find("pos/x=12") != std::string::npos;
        const bool repairEnvOk =
            fakePanelRunning && fakeFcitxRunning && fakePluginLoaded &&
            fakeActive && fakeCurrentIm == "huixin";
        harness.check(
            "repair-page",
            repairUiOk && repairCheckOk &&
                fixSummary.contains(QStringLiteral("已修复")) &&
                fixSummary.contains(QStringLiteral("仍需手动处理项")) &&
                fixOutput.contains(QStringLiteral("修复后重新检查")) &&
                repairFilesOk && repairEnvOk &&
                repair != nullptr && repair->fixButton()->isEnabled() &&
                repair->checkButton()->isEnabled(),
            fixSummary + QStringLiteral(" | ") +
                QString::fromStdString(std::to_string(
                    repairFilesOk ? 1 : 0)) +
                QStringLiteral(" | ") +
                QString::fromStdString(std::to_string(repairEnvOk ? 1 : 0)));

        harness.check("offscreen",
                      QGuiApplication::platformName() ==
                          QLatin1String("offscreen"),
                      QGuiApplication::platformName());

        std::cout << "total=" << harness.total << " pass=" << harness.pass
                  << " fail=" << harness.fail << '\n';
        result = harness.fail == 0 ? kExitOk : kExitFail;
        if (hadCache) {
            qputenv("XDG_CACHE_HOME", oldCache);
        } else {
            qunsetenv("XDG_CACHE_HOME");
        }
    }
    if (oldPlatform.isEmpty()) {
        qunsetenv("QT_QPA_PLATFORM");
    } else {
        qputenv("QT_QPA_PLATFORM", oldPlatform);
    }
    return result;
}

} // namespace

int main(int argc, char **argv) {
    bool hasVersion = false;
    bool hasJson = false;
    bool hasSelftest = false;
    bool hasHelp = false;
    QString pageName;
    bool pageOk = true;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--version") {
            hasVersion = true;
        } else if (arg == "--json") {
            hasJson = true;
        } else if (arg == "--selftest") {
            hasSelftest = true;
        } else if (arg == "--help" || arg == "-h") {
            hasHelp = true;
        } else if (arg == "--page") {
            if (i + 1 >= argc) {
                pageOk = false;
            } else {
                pageName = QString::fromLocal8Bit(argv[++i]);
            }
        } else if (arg.rfind("--page=", 0) == 0) {
            pageName = QString::fromLocal8Bit(arg.substr(7).c_str());
        }
    }
    int startPage = 0;
    if (!pageName.isEmpty()) {
        startPage = pageIndexForName(pageName);
        if (startPage < 0) {
            pageOk = false;
        }
    }
    if (!pageOk) {
        std::cerr << "未知页面: " << pageName.toStdString() << '\n';
        usage(std::cerr);
        return kExitUsage;
    }
    if (hasVersion) {
        if (hasJson) {
            std::cout << "{\"version\":\"" << HUIXIN_VERSION << "\"}\n";
        } else {
            std::cout << "huixin-settings-ui " << HUIXIN_VERSION << '\n';
        }
        return kExitOk;
    }
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--selftest" || arg == "--help" || arg == "-h") {
            continue;
        }
        if (arg == "--page") {
            ++i;
            continue;
        }
        if (arg.rfind("--page=", 0) == 0) {
            continue;
        }
        std::cerr << "未知参数: " << arg << '\n';
        usage(std::cerr);
        return kExitUsage;
    }
    if (hasHelp) {
        usage(std::cout);
        return kExitOk;
    }
    if (hasSelftest) {
        return runSelftest();
    }

    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("huixin-settings-ui"));
    app.setApplicationDisplayName(QStringLiteral("会心设置中心"));
    huixin::SingleInstanceGuard instance(
        QStringLiteral("huixin-settings-ui"));
    QString instanceError;
    const auto acquired = instance.acquire(&instanceError);
    if (acquired == huixin::SingleInstanceGuard::AcquireResult::Existing) {
        if (!instance.notifyExisting(&instanceError) &&
            !instanceError.isEmpty()) {
            std::cerr << "huixin-settings-ui: "
                      << instanceError.toStdString() << '\n';
        }
        return kExitOk;
    }
    if (acquired == huixin::SingleInstanceGuard::AcquireResult::Error) {
        std::cerr << "huixin-settings-ui: 无法建立单实例通道: "
                  << instanceError.toStdString() << '\n';
        return kExitFail;
    }
    WindowOptions windowOptions;
    windowOptions.startPage = startPage;
    SettingsWindow window(windowOptions);
    instance.setRaiseHandler([&window] { window.raiseToFront(); });
    window.setMinimumSize(760, 520);
    window.resize(900, 640);
    window.show();
    return app.exec();
}
