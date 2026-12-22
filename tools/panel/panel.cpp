#include "panel.h"

#include "../theme_palette.h"

#include <QAction>
#include <QAbstractButton>
#include <QApplication>
#include <QCheckBox>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QCursor>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QGuiApplication>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QFontMetrics>
#include <QIcon>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QLabel>
#include <QLineEdit>
#include <QLockFile>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPen>
#include <QPixmap>
#include <QProcess>
#include <QPushButton>
#include <QScreen>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <cstring>
#include <functional>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include <fcntl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace huixin {
namespace panel {

namespace {

constexpr char kService[] = "org.fcitx.Fcitx5";
constexpr char kControllerPath[] = "/controller";
// fcitx5 5.1.22 实际接口名是 org.fcitx.Fcitx.Controller1（fcitx5-remote 里的字符串）。
constexpr char kControllerInterface[] = "org.fcitx.Fcitx.Controller1";

/// 按钮做不到的动作在条上停留这么久，够看清一行的快捷键。
constexpr int kToastMs = 2400;

/// 无色剪影：由 huixin-mono-small.svg 光栅化的透明底黑图，运行时按主题填色。
constexpr char kMonoLogoHiResource[] = ":/huixin/icons/huixin-mono-96.png";
constexpr char kMonoLogoResource[] = ":/huixin/icons/huixin-mono-24.png";
constexpr char kLogoStyleAuto[] = "auto";

QImage monoLogoSource() {
    for (const char *resource : {kMonoLogoHiResource, kMonoLogoResource}) {
        QImage image(QString::fromLatin1(resource));
        if (!image.isNull()) {
            return image;
        }
    }
    return {};
}

/// 用透明剪影渲染主题色 logo；像素尺寸随 24 逻辑像素 × DPR。
QImage logoTintedImage(const QColor &tint, qreal dpr) {
    const QImage source = monoLogoSource();
    if (source.isNull() || !tint.isValid()) {
        return {};
    }
    const qreal scale = dpr > 0.0 ? dpr : 1.0;
    const int pixels = std::max(kLogoPixels, qRound(kLogoPixels * scale));
    QImage canvas(pixels, pixels, QImage::Format_ARGB32_Premultiplied);
    canvas.fill(Qt::transparent);
    QPainter painter(&canvas);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.drawImage(QRect(0, 0, pixels, pixels), source);
    painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
    painter.fillRect(canvas.rect(), tint);
    painter.end();
    return canvas;
}

QPixmap logoTintedPixmap(const QColor &tint, qreal dpr) {
    const QImage image = logoTintedImage(tint, dpr);
    if (image.isNull()) {
        return {};
    }
    QPixmap pixmap = QPixmap::fromImage(image);
    pixmap.setDevicePixelRatio(dpr > 0.0 ? dpr : 1.0);
    return pixmap;
}

QColor logoColorForTheme(const QString &theme) {
    return theme::logoColor(theme::paletteForTheme(theme));
}

QString homeDir() {
    const QByteArray home = qgetenv("HOME");
    if (!home.isEmpty()) {
        return QString::fromLocal8Bit(home);
    }
    return QDir::homePath();
}

/// 与 XDG 规则一致；缺省时退回 HOME 下的点目录。
QString xdgDir(const char *variable, const char *fallback) {
    const QByteArray value = qgetenv(variable);
    if (!value.isEmpty() && QDir::isAbsolutePath(QString::fromLocal8Bit(value))) {
        return QString::fromLocal8Bit(value);
    }
    return homeDir() + QLatin1Char('/') + QLatin1String(fallback);
}

QString configBaseDir() { return xdgDir("XDG_CONFIG_HOME", ".config"); }

QString classicUiConfigPath() {
    return configBaseDir() + QStringLiteral("/fcitx5/conf/classicui.conf");
}

QString cacheBaseDir() { return xdgDir("XDG_CACHE_HOME", ".cache"); }

QString dataBaseDir() { return xdgDir("XDG_DATA_HOME", ".local/share"); }

/// 数据文件查找顺序：安装目录、可执行文件旁的 ../share/huixin、
/// XDG 数据目录、APPDATA 兜底、源码目录、当前目录 data/。
QString findDataFile(const QString &name) {
    QStringList candidates;
#ifdef HUIXIN_DATA_DIR
    candidates << QStringLiteral(HUIXIN_DATA_DIR) + QLatin1Char('/') + name;
#endif
    candidates << QStringLiteral("/usr/share/huixin/") + name;
    const QString appDir = QCoreApplication::applicationDirPath();
    candidates << QDir::cleanPath(appDir + QStringLiteral("/../share/huixin/") +
                                  name);
#ifdef HUIXIN_SOURCE_DIR
    candidates << QStringLiteral(HUIXIN_SOURCE_DIR) + QStringLiteral("/data/") +
                      name;
#endif
    candidates << dataBaseDir() + QStringLiteral("/huixin/") + name;
    const QByteArray appData = qgetenv("APPDATA");
    if (!appData.isEmpty()) {
        candidates << QString::fromLocal8Bit(appData) +
                          QStringLiteral("/huixin/") + name;
    }
    candidates << QStringLiteral("data/") + name;
    for (const QString &path : candidates) {
        if (QFileInfo(path).isReadable()) {
            return path;
        }
    }
    return {};
}

QStringList readTsvLines(const QString &path) {
    QStringList lines;
    QFile file(path);
    if (path.isEmpty() || !file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return lines;
    }
    QString content = QString::fromUtf8(file.readAll());
    content.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    content.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    for (const QString &line : content.split(QLatin1Char('\n'))) {
        const QString trimmed = line.trimmed();
        if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('#'))) {
            continue;
        }
        lines << line;
    }
    return lines;
}

/// 表情表：别名<TAB>表情<TAB>名字。选择器只需要表情一列。
QStringList loadEmojiItems(const QString &path) {
    QStringList items;
    for (const QString &line : readTsvLines(path)) {
        const QStringList fields = line.split(QLatin1Char('\t'));
        if (fields.size() < 3) {
            continue;
        }
        const QString face = fields.at(1).trimmed();
        if (!face.isEmpty()) {
            items << face;
        }
    }
    return items;
}

/// 符号表：别名<TAB>空格分隔的符号<TAB>说明。展开成单个符号。
QStringList loadSymbolItems(const QString &path) {
    QStringList items;
    for (const QString &line : readTsvLines(path)) {
        const QStringList fields = line.split(QLatin1Char('\t'));
        if (fields.size() < 2) {
            continue;
        }
        const QStringList tokens =
            fields.at(1).split(QLatin1Char(' '), Qt::SkipEmptyParts);
        for (const QString &token : tokens) {
            const QString symbol = token.trimmed();
            if (!symbol.isEmpty()) {
                items << symbol;
            }
        }
    }
    return items;
}

/// 颜文字表：分类<TAB>文本。只取文本一列。
QStringList loadKaomojiItems(const QString &path) {
    QStringList items;
    for (const QString &line : readTsvLines(path)) {
        const QStringList fields = line.split(QLatin1Char('\t'));
        if (fields.size() < 2) {
            continue;
        }
        const QString text = fields.at(1).trimmed();
        if (!text.isEmpty()) {
            items << text;
        }
    }
    return items;
}

/// 用户表：`<configDir()>/huixin/<name>`，与核心的 configDir() 同口径。
QString userConfigFile(const QString &name) {
    return configBaseDir() + QStringLiteral("/huixin/") + name;
}

/// 先用户后系统，结果按文本去重保首条。
/// 用户文件缺失或没有有效条目时原样返回系统列表，与未接用户表前逐项相同。
QStringList mergeUniqueItems(const QStringList &user, const QStringList &system) {
    if (user.isEmpty()) {
        return system;
    }
    QStringList out;
    QSet<QString> seen;
    const auto append = [&out, &seen](const QStringList &items) {
        for (const QString &item : items) {
            if (item.isEmpty() || seen.contains(item)) {
                continue;
            }
            seen.insert(item);
            out << item;
        }
    };
    append(user);
    append(system);
    return out;
}

enum class UserTableKind { Emoji, Symbols, Kaomoji };

/// 与加载口径一致：判断这一行会不会产生指定显示文本。
bool userTableLineMatches(const QByteArray &rawLine, UserTableKind kind,
                          const QString &text) {
    QString line = QString::fromUtf8(rawLine);
    if (line.endsWith(QLatin1Char('\r'))) {
        line.chop(1);
    }
    const QString trimmed = line.trimmed();
    if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('#'))) {
        return false;
    }
    const QStringList fields = line.split(QLatin1Char('\t'));
    if (kind == UserTableKind::Emoji) {
        return fields.size() >= 3 && fields.at(1).trimmed() == text;
    }
    if (kind == UserTableKind::Kaomoji) {
        return fields.size() >= 2 && fields.at(1).trimmed() == text;
    }
    if (fields.size() < 2) {
        return false;
    }
    const QStringList tokens =
        fields.at(1).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    for (const QString &token : tokens) {
        if (token.trimmed() == text) {
            return true;
        }
    }
    return false;
}

/// 只删用户表里产生该显示文本的行，其余行原样写回。
bool removeUserTableItem(const QString &path, UserTableKind kind,
                         const QString &text) {
    if (path.isEmpty()) {
        return false;
    }
    QFile file(path);
    if (!file.exists() || !file.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QByteArray content = file.readAll();
    file.close();
    if (content.isEmpty()) {
        return false;
    }
    QList<QByteArray> lines = content.split('\n');
    if (content.endsWith('\n')) {
        lines.removeLast();
    }
    QList<QByteArray> kept;
    int removed = 0;
    for (const QByteArray &line : lines) {
        if (userTableLineMatches(line, kind, text)) {
            ++removed;
            continue;
        }
        kept << line;
    }
    if (removed == 0) {
        return false;
    }
    QByteArray out;
    for (const QByteArray &line : kept) {
        out += line;
        out += '\n';
    }
    QSaveFile save(path);
    if (!save.open(QIODevice::WriteOnly)) {
        return false;
    }
    if (save.write(out) != out.size()) {
        save.cancelWriting();
        return false;
    }
    return save.commit();
}

/// 校验三列并拼出用户表一行；不合法返回空串。
QString userTableEntryLine(UserTableKind kind, const QString &col1,
                           const QString &col2, const QString &col3) {
    for (const QString &col : {col1, col2, col3}) {
        if (col.contains(QLatin1Char('\t')) ||
            col.contains(QLatin1Char('\n')) ||
            col.contains(QLatin1Char('\r'))) {
            return {};
        }
    }
    const QString first = col1.trimmed();
    const QString second = col2.trimmed();
    const QString third = col3.trimmed();
    if (kind == UserTableKind::Emoji) {
        if (first.isEmpty() || second.isEmpty() || third.isEmpty()) {
            return {};
        }
        return first + QLatin1Char('\t') + second + QLatin1Char('\t') + third;
    }
    if (kind == UserTableKind::Kaomoji) {
        if (first.isEmpty() || second.isEmpty()) {
            return {};
        }
        return first + QLatin1Char('\t') + second;
    }
    if (first.isEmpty() || second.isEmpty() || third.isEmpty()) {
        return {};
    }
    bool hasToken = false;
    for (const QString &token :
         second.split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
        if (!token.trimmed().isEmpty()) {
            hasToken = true;
            break;
        }
    }
    if (!hasToken) {
        return {};
    }
    return first + QLatin1Char('\t') + second + QLatin1Char('\t') + third;
}

/// 追加一行到用户表：原字节原样保留，重复显示文本不写，写失败不动原文件。
bool appendUserTableItem(const QString &path, UserTableKind kind,
                         const QString &col1, const QString &col2,
                         const QString &col3) {
    if (path.isEmpty()) {
        return false;
    }
    const QString entry = userTableEntryLine(kind, col1, col2, col3);
    if (entry.isEmpty()) {
        return false;
    }
    const QString second = col2.trimmed();
    QStringList displayTexts;
    if (kind == UserTableKind::Symbols) {
        for (const QString &token :
             second.split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
            const QString trimmed = token.trimmed();
            if (!trimmed.isEmpty() && !displayTexts.contains(trimmed)) {
                displayTexts << trimmed;
            }
        }
    } else {
        displayTexts << second;
    }
    QByteArray content;
    QFile file(path);
    if (file.exists()) {
        if (!file.open(QIODevice::ReadOnly)) {
            return false;
        }
        content = file.readAll();
        file.close();
        for (const QByteArray &rawLine : content.split('\n')) {
            for (const QString &text : displayTexts) {
                if (userTableLineMatches(rawLine, kind, text)) {
                    return false;
                }
            }
        }
    }
    const QString parent = QFileInfo(path).absolutePath();
    if (!parent.isEmpty() && !QDir().mkpath(parent)) {
        return false;
    }
    QByteArray out = content;
    if (!out.isEmpty() && !out.endsWith('\n')) {
        out += '\n';
    }
    out += entry.toUtf8();
    out += '\n';
    QSaveFile save(path);
    if (!save.open(QIODevice::WriteOnly)) {
        return false;
    }
    if (save.write(out) != out.size()) {
        save.cancelWriting();
        return false;
    }
    return save.commit();
}

SkinPalette skinPaletteFromThemePalette(const theme::Palette &source) {
    SkinPalette p;
    p.background = source.bg;
    p.border = source.border;
    p.text = source.fg;
    p.dimText = source.fgDim;
    p.accent = source.accent;
    p.highlightBackground = source.hlBg;
    p.highlightText = source.hlText;
    if (source.light) {
        p.buttonBackground = theme::withAlpha(source.fg, 12);
        p.buttonHover = source.hover;
        p.buttonPressed = theme::withAlpha(source.fg, 46);
        p.toastBackground = source.fg;
        p.toastForeground = source.bg;
        p.toastBorder = source.accent;
    } else {
        p.buttonBackground = QColor(255, 255, 255, 18);
        p.buttonHover = source.hover;
        p.buttonPressed =
            theme::withAlpha(source.fg, std::min(255, source.hover.alpha() * 2));
        p.toastBackground = theme::withAlpha(source.bg, 240);
        p.toastForeground = source.fg;
        p.toastBorder = source.accent;
    }
    p.lightBackground = source.light;
    p.isFallback = source.isFallback;
    return p;
}

QString colorCss(const QColor &color) { return theme::colorCss(color); }

QString buttonStyle(const SkinPalette &palette, bool highlight = false) {
    const QColor foreground = highlight ? palette.accent : palette.text;
    const QColor background =
        highlight ? theme::withAlpha(palette.accent, 42)
                  : palette.buttonBackground;
    const QColor hover =
        highlight ? theme::withAlpha(palette.accent, 76) : palette.buttonHover;
    const QColor pressed = highlight
                               ? theme::withAlpha(palette.accent, 110)
                               : palette.buttonPressed;
    return QStringLiteral(
               "QToolButton {"
               "  color: %1;"
               "  background: %2;"
               "  border: none;"
               "  border-radius: 7px;"
               "  font-size: 15px;"
               "%5"
               "  padding: 0px;"
               "}"
               "QToolButton:hover { background: %3; }"
               "QToolButton:pressed { background: %4; }")
        .arg(colorCss(foreground))
        .arg(colorCss(background))
        .arg(colorCss(hover))
        .arg(colorCss(pressed))
        .arg(highlight ? QStringLiteral("  font-weight: bold;\n")
                       : QString());
}

QString fullwidthLabel(bool full) {
    return full ? QStringLiteral("☀") : QStringLiteral("☾");
}

bool toggleFullwidth(bool current) { return !current; }

QString fullwidthTooltip(bool full) {
    return full ? QStringLiteral("全半切换（当前：全角）")
                : QStringLiteral("全半切换（当前：半角）");
}

// ---- 全拼 / 双拼切换（悬浮栏 logo 右侧文字按钮） ----
QString huixinConfigPath() {
    const QByteArray xdg = qgetenv("XDG_CONFIG_HOME");
    const QString base =
        (!xdg.isEmpty() && QDir::isAbsolutePath(QString::fromLocal8Bit(xdg)))
            ? QString::fromLocal8Bit(xdg)
            : QDir::homePath() + QStringLiteral("/.config");
    return base + QStringLiteral("/fcitx5/conf/huixin.conf");
}

bool validShuangpinScheme(const QString &scheme) {
    return scheme == QLatin1String("none") ||
           scheme == QLatin1String("flypy") ||
           scheme == QLatin1String("ms") ||
           scheme == QLatin1String("abc");
}

bool shuangpinEnabled(const QString &scheme) {
    return validShuangpinScheme(scheme) && scheme != QLatin1String("none");
}

QString readShuangpinScheme(const QString &configPath) {
    QFile file(configPath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return QStringLiteral("none");
    }
    while (!file.atEnd()) {
        const QString line = QString::fromUtf8(file.readLine()).trimmed();
        if (!line.startsWith(QLatin1String("Shuangpin="))) {
            continue;
        }
        const QString value = line.mid(10).trimmed();
        return validShuangpinScheme(value) ? value : QStringLiteral("none");
    }
    return QStringLiteral("none");
}

bool writeShuangpinScheme(const QString &configPath, const QString &scheme) {
    if (!validShuangpinScheme(scheme)) {
        return false;
    }
    QFile in(configPath);
    QStringList lines;
    if (in.open(QIODevice::ReadOnly | QIODevice::Text)) {
        while (!in.atEnd()) {
            lines << QString::fromUtf8(in.readLine());
        }
        in.close();
    }
    bool replaced = false;
    for (QString &line : lines) {
        const QString trimmed = line.trimmed();
        if (trimmed.startsWith(QLatin1String("Shuangpin="))) {
            line = QStringLiteral("Shuangpin=") + scheme + QLatin1Char('\n');
            replaced = true;
            break;
        }
    }
    if (!replaced) {
        if (!lines.isEmpty() && !lines.last().endsWith(QLatin1Char('\n'))) {
            lines.last() += QLatin1Char('\n');
        }
        lines << QStringLiteral("Shuangpin=") + scheme + QLatin1Char('\n');
    }
    QDir().mkpath(QFileInfo(configPath).absolutePath());
    QSaveFile out(configPath);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Text)) {
        return false;
    }
    for (const QString &line : lines) {
        out.write(line.toUtf8());
    }
    return out.commit();
}

QString pinyinModeLabel(bool enabled) {
    return enabled ? QStringLiteral("双") : QStringLiteral("全");
}

QString pinyinModeName(const QString &scheme) {
    if (scheme == QLatin1String("flypy")) {
        return QStringLiteral("小鹤双拼");
    }
    if (scheme == QLatin1String("ms")) {
        return QStringLiteral("微软双拼");
    }
    if (scheme == QLatin1String("abc")) {
        return QStringLiteral("智能 ABC 双拼");
    }
    return QStringLiteral("全拼");
}

QString pinyinModeTooltip(bool enabled, const QString &scheme) {
    if (enabled) {
        return QStringLiteral("全/双拼切换（当前：") + pinyinModeName(scheme) +
               QStringLiteral("）");
    }
    return QStringLiteral("全/双拼切换（当前：全拼，点击切双拼）");
}

QString toggledShuangpinScheme(const QString &current, const QString &last) {
    if (shuangpinEnabled(current)) {
        return QStringLiteral("none");
    }
    if (last == QLatin1String("flypy") || last == QLatin1String("ms") ||
        last == QLatin1String("abc")) {
        return last;
    }
    return QStringLiteral("flypy");
}

// ---- 工具栏 Show.* 配置 ----

struct ShowConfigField {
    const char *key;
    bool ToolbarShowConfig::*member;
};

const std::vector<ShowConfigField> &showConfigFields() {
    static const std::vector<ShowConfigField> fields = {
        {"zh_en", &ToolbarShowConfig::zhEn},
        {"punct", &ToolbarShowConfig::punct},
        {"emoji", &ToolbarShowConfig::emoji},
        {"symbols", &ToolbarShowConfig::symbols},
        {"fullwidth", &ToolbarShowConfig::fullwidth},
        {"keyboard", &ToolbarShowConfig::keyboard},
        {"skin", &ToolbarShowConfig::skin},
        {"settings", &ToolbarShowConfig::settings},
        {"hide", &ToolbarShowConfig::hide},
        {"logo", &ToolbarShowConfig::logo},
    };
    return fields;
}

bool parseConfigBool(const QString &text, bool fallback) {
    const QString value = text.trimmed().toLower();
    if (value == QLatin1String("true") || value == QLatin1String("1") ||
        value == QLatin1String("yes") || value == QLatin1String("on")) {
        return true;
    }
    if (value == QLatin1String("false") || value == QLatin1String("0") ||
        value == QLatin1String("no") || value == QLatin1String("off")) {
        return false;
    }
    return fallback;
}

QString showConfigFileKey(const char *key) {
    return QStringLiteral("Show.") + QLatin1String(key);
}

void storeShowConfig(QSettings &settings, const ToolbarShowConfig &config) {
    for (const ShowConfigField &field : showConfigFields()) {
        settings.setValue(showConfigFileKey(field.key),
                          config.*(field.member));
    }
}

ToolbarShowConfig loadShowConfigFromSettings(QSettings &settings) {
    ToolbarShowConfig config;
    for (const ShowConfigField &field : showConfigFields()) {
        const QString key = showConfigFileKey(field.key);
        if (settings.contains(key)) {
            config.*(field.member) =
                parseConfigBool(settings.value(key).toString(), true);
        }
    }
    return config;
}

// ---- 中英切换 ----

bool isChineseInputMethod(const QString &im) {
    return im == QLatin1String("huixin");
}

QString zhEnLabel(bool chinese) {
    return chinese ? QStringLiteral("中") : QStringLiteral("英");
}

QString zhEnLabelForIm(const QString &im) {
    return zhEnLabel(im.isEmpty() || isChineseInputMethod(im));
}

QString zhEnToggleTarget(bool chinese) {
    return chinese ? QStringLiteral("keyboard-us") : QStringLiteral("huixin");
}

QString zhEnToggleTarget(const QString &im) {
    return zhEnToggleTarget(isChineseInputMethod(im));
}

QString zhEnTooltip(bool chinese) {
    return chinese ? QStringLiteral("中英切换（当前：中文，点击切英文）")
                   : QStringLiteral("中英切换（当前：英文，点击切中文）");
}

// ---- 中英标点切换 ----

QString punctuationLabel(bool chinese) {
    return chinese ? QStringLiteral("；。") : QStringLiteral(";.");
}

QString punctuationTooltip(bool chinese) {
    return chinese ? QStringLiteral("中英标点切换（当前：中文；。，点击切半角）")
                   : QStringLiteral("中英标点切换（当前：半角 ;.，点击切中文）");
}

bool readPunctuationEnabled(const QString &configPath) {
    QFile file(configPath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return true;
    }
    bool found = false;
    bool value = true;
    while (!file.atEnd()) {
        const QString line = QString::fromUtf8(file.readLine()).trimmed();
        if (line.startsWith(QLatin1String("#")) ||
            !line.startsWith(QLatin1String("Punctuation="))) {
            continue;
        }
        const QString raw = line.mid(12).trimmed();
        value = parseConfigBool(raw, true);
        found = true;
    }
    return found ? value : true;
}

bool writePunctuationEnabled(const QString &configPath, bool enabled) {
    QFile in(configPath);
    QStringList lines;
    if (in.open(QIODevice::ReadOnly | QIODevice::Text)) {
        while (!in.atEnd()) {
            lines << QString::fromUtf8(in.readLine());
        }
        in.close();
    }
    const QString lineText = QStringLiteral("Punctuation=") +
                             (enabled ? QStringLiteral("true")
                                      : QStringLiteral("false"));
    bool replaced = false;
    for (QString &line : lines) {
        const QString trimmed = line.trimmed();
        if (trimmed.startsWith(QLatin1String("Punctuation="))) {
            line = lineText + QLatin1Char('\n');
            replaced = true;
            break;
        }
    }
    if (!replaced) {
        if (!lines.isEmpty() && !lines.last().endsWith(QLatin1Char('\n'))) {
            lines.last() += QLatin1Char('\n');
        }
        lines << lineText + QLatin1Char('\n');
    }
    QDir().mkpath(QFileInfo(configPath).absolutePath());
    QSaveFile out(configPath);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Text)) {
        return false;
    }
    for (const QString &line : lines) {
        out.write(line.toUtf8());
    }
    return out.commit();
}

QString checkBoxStyle(const SkinPalette &palette) {
    return QStringLiteral(
               "QCheckBox {"
               "  color: %1;"
               "  font-size: 13px;"
               "  spacing: 6px;"
               "  padding: 3px 4px;"
               "  border-radius: 5px;"
               "}"
               "QCheckBox:hover { background: %2; }"
               "QCheckBox::indicator {"
               "  width: 14px;"
               "  height: 14px;"
               "  border: 1px solid %3;"
               "  border-radius: 3px;"
               "  background: %4;"
               "}"
               "QCheckBox::indicator:checked {"
               "  background: %5;"
               "  border: 1px solid %5;"
               "}")
        .arg(colorCss(palette.text))
        .arg(colorCss(palette.buttonHover))
        .arg(colorCss(palette.border))
        .arg(colorCss(palette.buttonBackground))
        .arg(colorCss(palette.accent));
}

QString popupButtonStyle(const SkinPalette &palette) {
    return QStringLiteral(
               "QPushButton {"
               "  color: %1;"
               "  background: %2;"
               "  border: 1px solid %3;"
               "  border-radius: 6px;"
               "  padding: 5px 10px;"
               "  font-size: 12px;"
               "}"
               "QPushButton:hover { background: %4; }")
        .arg(colorCss(palette.text))
        .arg(colorCss(palette.buttonBackground))
        .arg(colorCss(palette.border))
        .arg(colorCss(palette.buttonHover));
}

QString buttonTooltip(const QString &action) {
    if (action == QLatin1String("huixin-settings")) {
        return QStringLiteral("设置");
    }
    if (action == QLatin1String("huixin-symbols")) {
        return QStringLiteral("符号");
    }
    if (action == QLatin1String("huixin-emoji")) {
        return QStringLiteral("表情");
    }
    if (action == QLatin1String("huixin-fullwidth")) {
        return fullwidthTooltip(false);
    }
    if (action == QLatin1String("huixin-zh-en")) {
        return zhEnTooltip(true);
    }
    if (action == QLatin1String("huixin-punct")) {
        return punctuationTooltip(true);
    }
    if (action == QLatin1String("huixin-skin")) {
        return QStringLiteral("皮肤");
    }
    if (action == QLatin1String("huixin-vkeyboard")) {
        return QStringLiteral("键盘");
    }
    if (action == QLatin1String("huixin-hide")) {
        return QStringLiteral("隐藏");
    }
    return {};
}

QString toastStyle(const SkinPalette &palette) {
    return QStringLiteral(
               "QLabel {"
               "  color: %1;"
               "  background: %2;"
               "  border: 1px solid %3;"
               "  border-radius: 14px;"
               "  font-size: 12px;"
               "}")
        .arg(colorCss(palette.toastForeground))
        .arg(colorCss(palette.toastBackground))
        .arg(colorCss(palette.toastBorder));
}

struct SkinMenuEntry {
    const char *theme;
    const char *label;
};

const std::vector<SkinMenuEntry> &skinMenuEntries() {
    static const std::vector<SkinMenuEntry> entries = {
        {"huixin", "会心·纸墨"},
        {"huixin-ink", "会心·墨"},
        {"huixin-ivory", "会心·象牙"},
        {"huixin-contrast", "会心·高对比"},
        {"huixin-fresh", "会心·清新"},
        {"huixin-neon", "会心·霓虹"},
    };
    return entries;
}

QString toolExecutable(const QString &name) {
    const QString local =
        QCoreApplication::applicationDirPath() + QLatin1Char('/') + name;
    if (QFileInfo(local).isExecutable()) {
        return local;
    }
    return QStandardPaths::findExecutable(name);
}

QString contextMenuStyle(const SkinPalette &palette) {
    return QStringLiteral(
               "QMenu {"
               "  background: %1;"
               "  color: %2;"
               "  border: 1px solid %3;"
               "  padding: 4px;"
               "}"
               "QMenu::item {"
               "  padding: 6px 18px;"
               "  border-radius: 4px;"
               "}"
               "QMenu::item:selected { background: %4; color: %5; }"
               "QMenu::separator { height: 1px; background: %3; margin: 4px 6px; }")
        .arg(colorCss(palette.background))
        .arg(colorCss(palette.text))
        .arg(colorCss(palette.border))
        .arg(colorCss(palette.buttonHover))
        .arg(colorCss(palette.accent));
}

QMenu *buildPanelContextMenu(
    QWidget *parent, const SkinPalette &palette,
    const std::function<void()> &hide,
    const std::function<void()> &close,
    const std::function<void()> &settings,
    const std::function<void()> &about,
    const std::function<void()> &github,
    const std::function<void()> &toolbar) {
    auto *menu = new QMenu(parent);
    menu->setAttribute(Qt::WA_ShowWithoutActivating, true);
    menu->setAttribute(Qt::WA_X11DoNotAcceptFocus, true);
    menu->setStyleSheet(contextMenuStyle(palette));
    QAction *hideAction =
        menu->addAction(QStringLiteral("隐藏（稍后自动显示）"));
    QObject::connect(hideAction, &QAction::triggered, menu,
                     [hide] {
                         if (hide) {
                             hide();
                         }
                     });
    QAction *closeAction =
        menu->addAction(QStringLiteral("关闭面板（退出进程）"));
    QObject::connect(closeAction, &QAction::triggered, menu,
                     [close] {
                         if (close) {
                             close();
                         }
                     });
    menu->addSeparator();
    QAction *toolbarAction = menu->addAction(QStringLiteral("工具栏按钮…"));
    QObject::connect(toolbarAction, &QAction::triggered, menu,
                     [toolbar] {
                         if (toolbar) {
                             toolbar();
                         }
                     });
    QAction *settingsAction = menu->addAction(QStringLiteral("设置…"));
    QObject::connect(settingsAction, &QAction::triggered, menu,
                     [settings] {
                         if (settings) {
                             settings();
                         }
                     });
    QAction *githubAction = menu->addAction(QStringLiteral("打开 GitHub"));
    QObject::connect(githubAction, &QAction::triggered, menu,
                     [github] {
                         if (github) {
                             github();
                         }
                     });
    QAction *aboutAction = menu->addAction(QStringLiteral("关于"));
    QObject::connect(aboutAction, &QAction::triggered, menu,
                     [about] {
                         if (about) {
                             about();
                         }
                     });
    return menu;
}

/// Qt 版的非阻塞 accept：listener 放进事件循环，不轮询。
bool makeUnixListener(const QString &path, int &fd) {
    const QByteArray raw = path.toLocal8Bit();
    if (raw.size() >= static_cast<int>(sizeof(sockaddr_un::sun_path))) {
        return false;
    }
    fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        return false;
    }
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::memcpy(addr.sun_path, raw.constData(),
                static_cast<std::size_t>(raw.size()) + 1);
    ::unlink(raw.constData());
    if (::bind(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0 ||
        ::listen(fd, 8) != 0) {
        ::close(fd);
        fd = -1;
        return false;
    }
    // 只让同用户发命令。
    ::chmod(raw.constData(), 0600);
    const int flags = ::fcntl(fd, F_GETFL, 0);
    if (flags >= 0) {
        ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    }
    return true;
}

} // namespace


namespace {

constexpr int kAltRadius = 8;
constexpr int kAltGap = 8;
constexpr int kAltPadX = 12;
constexpr int kAltPadY = 8;
constexpr int kAltHeaderHeight = 18;
constexpr int kAltHeaderGap = 4;
constexpr int kAltRowHeight = 32;
constexpr int kAltBottomMargin = 24;
constexpr int kAltMaxWidth = 520;

/// 浮层默认纸墨配色；挂到面板后由 setSkin 换成当前主题。
const SkinPalette &defaultOverlaySkin() {
    static const SkinPalette skin =
        skinPaletteForTheme(QStringLiteral("huixin"));
    return skin;
}

} // namespace

/// 浮层基类：无边框小窗，纸墨配色圆角 8px，不抢输入框焦点。
class OverlayWindow : public QWidget {
public:
    explicit OverlayWindow(QWidget *parent = nullptr)
        : QWidget(parent), skin_(defaultOverlaySkin()) {
        setWindowFlags(Qt::FramelessWindowHint | Qt::Tool |
                       Qt::WindowStaysOnTopHint |
                       Qt::WindowDoesNotAcceptFocus);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setAttribute(Qt::WA_X11DoNotAcceptFocus, true);
        setAttribute(Qt::WA_TranslucentBackground);
        setFocusPolicy(Qt::NoFocus);
        setMouseTracking(true);
        setCursor(Qt::ArrowCursor);
    }

    void setSkin(const SkinPalette &palette) {
        skin_ = palette;
        update();
    }
    const SkinPalette &skin() const { return skin_; }

    /// 贴到锚点窗口上方；上方放不下就放下方，并夹在当前屏可用区域内。
    void placeNear(const QRect &anchor) {
        QScreen *screen = QGuiApplication::screenAt(anchor.center());
        if (!screen) {
            screen = QGuiApplication::primaryScreen();
        }
        const QRect available =
            screen ? screen->availableGeometry() : QRect(0, 0, 1280, 720);
        int x = anchor.center().x() - width() / 2;
        int y = anchor.top() - kAltGap - height();
        if (y < available.y()) {
            y = anchor.bottom() + kAltGap;
        }
        const int maxX =
            available.x() + std::max(0, available.width() - width());
        const int maxY =
            available.y() + std::max(0, available.height() - height());
        x = qBound(available.x(), x, maxX);
        y = qBound(available.y(), y, maxY);
        move(x, y);
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        paintFrame(painter);
    }

    void paintFrame(QPainter &painter) const {
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QRectF box(rect());
        painter.setPen(Qt::NoPen);
        painter.setBrush(skin_.background);
        painter.drawRoundedRect(box, kAltRadius, kAltRadius);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(skin_.border, 1));
        painter.drawRoundedRect(box.adjusted(0.5, 0.5, -0.5, -0.5),
                                kAltRadius, kAltRadius);
    }

    SkinPalette skin_;
};

/// 备用集浮层：无边框小窗，贴输入光标上方。只由 alt 消息驱动显隐。
class AltOverlay : public OverlayWindow {
public:
    explicit AltOverlay(QWidget *parent = nullptr) : OverlayWindow(parent) {
        setWindowTitle(QStringLiteral("会心备用集"));
    }

    void setPickHandler(std::function<void(int)> handler) {
        pickHandler_ = std::move(handler);
    }

    int itemCount() const { return static_cast<int>(items_.size()); }

    QRect rowRect(int row) const {
        if (row < 0 || row >= static_cast<int>(items_.size())) {
            return {};
        }
        return QRect(4, rowsTop() + row * kAltRowHeight, width() - 8,
                     kAltRowHeight - 4);
    }

    /// 点落的第 k 项（1 起）；空白或越界返回 0。
    int itemAt(const QPoint &pos) const {
        const QRect hit(4, rowsTop(), width() - 8,
                        static_cast<int>(items_.size()) * kAltRowHeight);
        if (!hit.contains(pos)) {
            return 0;
        }
        const int row = (pos.y() - rowsTop()) / kAltRowHeight;
        if (row < 0 || row >= static_cast<int>(items_.size())) {
            return 0;
        }
        return items_[static_cast<std::size_t>(row)].index;
    }

    /// 解析一条 alt 消息并同步窗口。false 表示消息格式不对。
    bool applyMessage(const QString &payload) {
        QJsonParseError error{};
        const QJsonDocument document =
            QJsonDocument::fromJson(payload.toUtf8(), &error);
        if (error.error != QJsonParseError::NoError ||
            !document.isObject()) {
            return false;
        }
        const QJsonObject root = document.object();
        const bool visible = root.value(QStringLiteral("visible")).toBool(false);
        if (!visible) {
            hideOverlay();
            return true;
        }
        std::vector<AltItem> items;
        const QJsonArray array = root.value(QStringLiteral("items")).toArray();
        for (const QJsonValue &value : array) {
            if (!value.isObject()) {
                continue;
            }
            const QJsonObject object = value.toObject();
            const QString text = object.value(QStringLiteral("text")).toString();
            if (text.isEmpty()) {
                continue;
            }
            AltItem item;
            item.index = object.value(QStringLiteral("i"))
                             .toInt(static_cast<int>(items.size()) + 1);
            if (item.index <= 0) {
                item.index = static_cast<int>(items.size()) + 1;
            }
            item.text = text;
            item.label = object.value(QStringLiteral("label")).toString();
            if (item.label.isEmpty()) {
                item.label = QString::number(item.index);
            }
            items.push_back(std::move(item));
        }
        if (items.empty()) {
            hideOverlay();
            return true;
        }
        keys_ = root.value(QStringLiteral("keys")).toString();
        preedit_ = root.value(QStringLiteral("preedit")).toString();
        header_ = preedit_.isEmpty() ? keys_ : preedit_;
        items_ = std::move(items);
        const QJsonObject caret =
            root.value(QStringLiteral("caret")).toObject();
        caret_ = QRect(caret.value(QStringLiteral("x")).toInt(0),
                       caret.value(QStringLiteral("y")).toInt(0),
                       caret.value(QStringLiteral("w")).toInt(0),
                       caret.value(QStringLiteral("h")).toInt(0));
        hasCaret_ = caret_.width() > 0 && caret_.height() > 0;
        if (highlight_ < 0 || highlight_ >= itemCount()) {
            highlight_ = 0;
        }
        updateGeometryForContent();
        if (!isVisible()) {
            show();
            raise();
        }
        update();
        return true;
    }

    void hideOverlay() {
        items_.clear();
        keys_.clear();
        preedit_.clear();
        header_.clear();
        hasCaret_ = false;
        caret_ = QRect();
        if (isVisible()) {
            hide();
        }
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        paintFrame(painter);

        if (!header_.isEmpty()) {
            QFont headerFont = font();
            headerFont.setPixelSize(11);
            painter.setFont(headerFont);
            painter.setPen(skin_.text);
            const QFontMetrics metrics(headerFont);
            const QRect headerRect(kAltPadX, kAltPadY,
                                   width() - kAltPadX * 2, kAltHeaderHeight);
            painter.drawText(
                headerRect, Qt::AlignVCenter | Qt::AlignLeft,
                metrics.elidedText(header_, Qt::ElideRight,
                                   headerRect.width()));
        }

        QFont rowFont = font();
        rowFont.setPixelSize(14);
        painter.setFont(rowFont);
        const QFontMetrics metrics(rowFont);
        for (int i = 0; i < itemCount(); ++i) {
            const QRect row = rowRect(i);
            const bool selected = i == (highlight_ >= 0 ? highlight_ : 0);
            if (selected) {
                painter.setPen(Qt::NoPen);
                painter.setBrush(skin_.highlightBackground);
                painter.drawRoundedRect(row, 6, 6);
            }
            const AltItem &item = items_[static_cast<std::size_t>(i)];
            const QRect labelRect(row.left() + 8, row.top(), 34, row.height());
            painter.setPen(skin_.accent);
            painter.drawText(labelRect,
                             Qt::AlignVCenter | Qt::AlignLeft,
                             metrics.elidedText(item.label, Qt::ElideRight,
                                                labelRect.width()));
            const QRect textRect(row.left() + 46, row.top(),
                                 row.width() - 54, row.height());
            painter.setPen(selected ? skin_.accent : skin_.text);
            painter.drawText(
                textRect, Qt::AlignVCenter | Qt::AlignLeft,
                metrics.elidedText(item.text, Qt::ElideRight,
                                   textRect.width()));
        }
    }

    void mouseMoveEvent(QMouseEvent *event) override {
        int row = -1;
        const QRect hit(4, rowsTop(), width() - 8,
                        itemCount() * kAltRowHeight);
        if (hit.contains(event->pos())) {
            row = (event->pos().y() - rowsTop()) / kAltRowHeight;
            if (row < 0 || row >= itemCount()) {
                row = -1;
            }
        }
        if (row != highlight_) {
            highlight_ = row >= 0 ? row : 0;
            update();
        }
        QWidget::mouseMoveEvent(event);
    }

    void mousePressEvent(QMouseEvent *event) override {
        if (event->button() == Qt::LeftButton) {
            const int picked = itemAt(event->pos());
            if (picked > 0) {
                if (pickHandler_) {
                    pickHandler_(picked);
                }
                event->accept();
                return;
            }
        }
        QWidget::mousePressEvent(event);
    }

private:
    struct AltItem {
        int index = 0;
        QString text;
        QString label;
    };

    int rowsTop() const {
        return kAltPadY +
               (header_.isEmpty() ? 0 : kAltHeaderHeight + kAltHeaderGap);
    }

    void updateGeometryForContent() {
        QFont rowFont = font();
        rowFont.setPixelSize(14);
        const QFontMetrics metrics(rowFont);
        int width = 176;
        if (!header_.isEmpty()) {
            width = std::max(width, metrics.horizontalAdvance(header_) +
                                       kAltPadX * 2);
        }
        for (const AltItem &item : items_) {
            width = std::max(
                width, 46 + metrics.horizontalAdvance(item.text) +
                           kAltPadX * 2);
        }
        width = std::min(width, kAltMaxWidth);
        const int height =
            kAltPadY * 2 +
            (header_.isEmpty() ? 0 : kAltHeaderHeight + kAltHeaderGap) +
            itemCount() * kAltRowHeight;
        if (size() != QSize(width, height)) {
            setFixedSize(width, height);
        }
        placeOverlay();
    }

    void placeOverlay() {
        QScreen *screen = nullptr;
        if (hasCaret_ && QGuiApplication::primaryScreen()) {
            screen = QGuiApplication::screenAt(caret_.center());
        }
        if (!screen) {
            screen = QGuiApplication::primaryScreen();
        }
        const QRect available =
            screen ? screen->availableGeometry() : QRect(0, 0, 1280, 720);
        int x = 0;
        int y = 0;
        if (hasCaret_) {
            // 放在光标上方，离光标 8px；越界再夹回当前屏。
            x = caret_.left();
            y = caret_.top() - kAltGap - height();
            const int maxX =
                available.x() + std::max(0, available.width() - width());
            const int maxY =
                available.y() + std::max(0, available.height() - height());
            x = qBound(available.x(), x, maxX);
            y = qBound(available.y(), y, maxY);
        } else {
            // 拿不到光标坐标：贴屏幕底部居中。
            x = available.x() +
                (available.width() - width()) / 2;
            y = available.y() + available.height() - height() -
                kAltBottomMargin;
            if (y < available.y()) {
                y = available.y();
            }
        }
        move(x, y);
    }

    QString keys_;
    QString preedit_;
    QString header_;
    std::vector<AltItem> items_;
    QRect caret_;
    bool hasCaret_ = false;
    int highlight_ = 0;
    std::function<void(int)> pickHandler_;
};

/// 表情/颜文字/符号选择器：网格分页，表情页顶部分「表情 / 颜文字」两个 Tab。
class PickerOverlay : public OverlayWindow {
public:
    enum class Kind { Emoji, Symbols };

    explicit PickerOverlay(QWidget *parent = nullptr) : OverlayWindow(parent) {
        setWindowTitle(QStringLiteral("会心选择器"));
        reloadUserItems();
        rebuildGeometry();
    }

    /// 当前页条目是否来自用户表；用户表与系统表同文本时归用户条目。
    bool itemFromUser(int indexOnPage) const {
        const QString text = itemText(indexOnPage);
        if (text.isEmpty()) {
            return false;
        }
        if (kind_ == Kind::Symbols) {
            return symbolUserSet_.contains(text);
        }
        if (currentTab_ == 1) {
            return kaomojiUserSet_.contains(text);
        }
        return emojiUserSet_.contains(text);
    }

    /// 只改对应用户表文件；成功后重读三张用户表并重排当前页。
    bool removeUserItem(int indexOnPage) {
        const QString text = itemText(indexOnPage);
        if (text.isEmpty() || !itemFromUser(indexOnPage)) {
            return false;
        }
        QString fileName;
        UserTableKind tableKind = UserTableKind::Emoji;
        if (kind_ == Kind::Symbols) {
            fileName = QStringLiteral("symbols-user.tsv");
            tableKind = UserTableKind::Symbols;
        } else if (currentTab_ == 1) {
            fileName = QStringLiteral("kaomoji-user.tsv");
            tableKind = UserTableKind::Kaomoji;
        } else {
            fileName = QStringLiteral("emoji-user.tsv");
        }
        if (!removeUserTableItem(userConfigFile(fileName), tableKind, text)) {
            return false;
        }
        reloadUserItems();
        pages_[slot()] = qBound(0, pages_[slot()], pageCount() - 1);
        hoverIndex_ = -1;
        update();
        return true;
    }

    /// 按当前上下文追加到对应用户表；成功后重读并跳到新条目所在页。
    bool addUserItem(const QString &col1, const QString &col2,
                     const QString &col3) {
        QString fileName;
        UserTableKind tableKind = UserTableKind::Emoji;
        if (kind_ == Kind::Symbols) {
            fileName = QStringLiteral("symbols-user.tsv");
            tableKind = UserTableKind::Symbols;
        } else if (currentTab_ == 1) {
            fileName = QStringLiteral("kaomoji-user.tsv");
            tableKind = UserTableKind::Kaomoji;
        } else {
            fileName = QStringLiteral("emoji-user.tsv");
        }
        if (!appendUserTableItem(userConfigFile(fileName), tableKind, col1, col2,
                                 col3)) {
            return false;
        }
        QString displayText = col2.trimmed();
        if (tableKind == UserTableKind::Symbols) {
            displayText.clear();
            for (const QString &token :
                 col2.trimmed().split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
                const QString trimmed = token.trimmed();
                if (!trimmed.isEmpty()) {
                    displayText = trimmed;
                    break;
                }
            }
        }
        reloadUserItems();
        const int index = currentItems().indexOf(displayText);
        if (index >= 0) {
            pages_[slot()] = qBound(0, index / pageSize(), pageCount() - 1);
        } else {
            pages_[slot()] = qBound(0, pages_[slot()], pageCount() - 1);
        }
        hoverIndex_ = -1;
        update();
        return true;
    }

    bool openSettingsCustomPage() {
        const QString exe = toolExecutable(QStringLiteral("huixin-settings-ui"));
        if (exe.isEmpty()) {
            return false;
        }
        return QProcess::startDetached(
            exe, {QStringLiteral("--page"), QStringLiteral("custom")});
    }

    /// 右键菜单构造；右键路径与自检共用。
    QMenu *buildItemMenu(int indexOnPage, QWidget *parent = nullptr) {
        auto *menu = new QMenu(parent ? parent : this);
        menu->setAttribute(Qt::WA_ShowWithoutActivating, true);
        menu->setAttribute(Qt::WA_X11DoNotAcceptFocus, true);
        menu->setStyleSheet(contextMenuStyle(skin_));
        QAction *removeAction =
            menu->addAction(QStringLiteral("删除自定义条目"));
        removeAction->setEnabled(itemFromUser(indexOnPage));
        QObject::connect(removeAction, &QAction::triggered, menu,
                         [this, indexOnPage] { removeUserItem(indexOnPage); });
        QAction *settingsAction =
            menu->addAction(QStringLiteral("在设置中心管理…"));
        QObject::connect(settingsAction, &QAction::triggered, menu,
                         [this] { openSettingsCustomPage(); });
        return menu;
    }

    /// 空白格右键菜单；与自检共用。
    QMenu *buildEmptyCellMenu(QWidget *parent = nullptr) {
        auto *menu = new QMenu(parent ? parent : this);
        menu->setAttribute(Qt::WA_ShowWithoutActivating, true);
        menu->setAttribute(Qt::WA_X11DoNotAcceptFocus, true);
        menu->setStyleSheet(contextMenuStyle(skin_));
        QAction *addAction =
            menu->addAction(QStringLiteral("添加自定义条目…"));
        QObject::connect(addAction, &QAction::triggered, menu, [this] {
            QDialog *dialog = buildAddDialog(this);
            dialog->show();
            dialog->raise();
            dialog->activateWindow();
        });
        QAction *settingsAction =
            menu->addAction(QStringLiteral("在设置中心管理…"));
        QObject::connect(settingsAction, &QAction::triggered, menu,
                         [this] { openSettingsCustomPage(); });
        return menu;
    }

    /// 按当前上下文生成新增表单；不 exec，保存失败不关闭。
    QDialog *buildAddDialog(QWidget *parent = nullptr) {
        auto *dialog = new QDialog(parent);
        dialog->setAttribute(Qt::WA_DeleteOnClose, true);
        dialog->setWindowTitle(QStringLiteral("添加自定义条目"));
        QStringList labels;
        if (kind_ == Kind::Symbols) {
            labels << QStringLiteral("别名") << QStringLiteral("符号")
                   << QStringLiteral("说明");
        } else if (currentTab_ == 1) {
            labels << QStringLiteral("分类") << QStringLiteral("文本");
        } else {
            labels << QStringLiteral("别名") << QStringLiteral("表情")
                   << QStringLiteral("说明");
        }
        auto *layout = new QVBoxLayout(dialog);
        QList<QLineEdit *> edits;
        for (const QString &label : labels) {
            auto *row = new QHBoxLayout();
            auto *name = new QLabel(label, dialog);
            auto *edit = new QLineEdit(dialog);
            edit->setFocusPolicy(Qt::StrongFocus);
            row->addWidget(name);
            row->addWidget(edit, 1);
            layout->addLayout(row);
            edits << edit;
        }
        auto *error = new QLabel(dialog);
        error->setWordWrap(true);
        error->setTextInteractionFlags(Qt::NoTextInteraction);
        layout->addWidget(error);
        auto *buttons = new QHBoxLayout();
        buttons->addStretch(1);
        auto *cancelButton = new QPushButton(QStringLiteral("取消"), dialog);
        auto *saveButton = new QPushButton(QStringLiteral("保存"), dialog);
        buttons->addWidget(cancelButton);
        buttons->addWidget(saveButton);
        layout->addLayout(buttons);
        QObject::connect(cancelButton, &QPushButton::clicked, dialog,
                         [dialog] { dialog->reject(); });
        QObject::connect(saveButton, &QPushButton::clicked, dialog,
                         [this, dialog, edits, error] {
                             const QString col1 = edits.value(0)->text();
                             const QString col2 = edits.value(1)->text();
                             const QString col3 =
                                 edits.size() > 2 ? edits.at(2)->text()
                                                  : QString();
                             if (!addUserItem(col1, col2, col3)) {
                                 error->setText(QStringLiteral(
                                     "保存失败：必填项不能为空、不能含制表符或"
                                     "换行、不能重复，且需要写权限。"));
                                 return;
                             }
                             dialog->accept();
                         });
        if (!edits.isEmpty()) {
            dialog->setFocusProxy(edits.first());
            edits.first()->setFocus();
        }
        return dialog;
    }

    void setKind(Kind kind) {
        kind_ = kind;
        rebuildGeometry();
        update();
    }

    Kind kind() const { return kind_; }

    void setCommitHandler(std::function<void(const QString &)> handler) {
        commitHandler_ = std::move(handler);
    }

    int emojiCount() const { return emojiItems_.size(); }
    int kaomojiCount() const { return kaomojiItems_.size(); }
    int symbolCount() const { return symbolItems_.size(); }

    /// 表情页签：0 表情，1 颜文字。
    int currentTab() const { return currentTab_; }
    void setCurrentTab(int tab) {
        if (tab < 0 || tab > 1 || kind_ != Kind::Emoji) {
            return;
        }
        currentTab_ = tab;
        hoverIndex_ = -1;
        rebuildGeometry();
        update();
    }

    int pageSize() const { return spec().cols * spec().rows; }
    int currentPage() const { return pages_[slot()]; }
    int pageCount() const {
        const int count = currentItems().size();
        const int size = pageSize();
        return std::max(1, (count + size - 1) / size);
    }
    int pageItemCount() const {
        const int count = currentItems().size();
        const int start = currentPage() * pageSize();
        return std::max(0, std::min(pageSize(), count - start));
    }
    void setPage(int page) {
        pages_[slot()] = qBound(0, page, pageCount() - 1);
        hoverIndex_ = -1;
        update();
    }
    void nextPage() { setPage(currentPage() + 1); }
    void prevPage() { setPage(currentPage() - 1); }

    QString itemText(int indexOnPage) const {
        const QStringList &items = currentItems();
        const int index = currentPage() * pageSize() + indexOnPage;
        if (index < 0 || index >= items.size()) {
            return {};
        }
        return items.at(index);
    }

    QRect tabRect(int tab) const {
        if (kind_ != Kind::Emoji || tab < 0 || tab > 1) {
            return {};
        }
        return QRect(kPickerPadX + tab * (kPickerTabWidth + kPickerGap),
                     kPickerPadTop, kPickerTabWidth, kPickerTabHeight);
    }
    QRect cellRect(int indexOnPage) const {
        const GridSpec spec = this->spec();
        const int cols = spec.cols;
        const int col = indexOnPage % cols;
        const int row = indexOnPage / cols;
        return QRect(kPickerPadX + col * (spec.cellW + kPickerGap),
                     gridTop() + row * (spec.cellH + kPickerGap),
                     spec.cellW, spec.cellH);
    }
    QRect prevRect() const {
        return QRect(kPickerPadX, footerTop(), kPickerNavWidth,
                     kPickerFooterHeight);
    }
    QRect nextRect() const {
        return QRect(width() - kPickerPadX - kPickerNavWidth, footerTop(),
                     kPickerNavWidth, kPickerFooterHeight);
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        paintFrame(painter);
        painter.setRenderHint(QPainter::TextAntialiasing, true);

        if (kind_ == Kind::Emoji) {
            QFont tabFont = font();
            tabFont.setPixelSize(12);
            painter.setFont(tabFont);
            const QStringList labels = {QStringLiteral("表情"),
                                        QStringLiteral("颜文字")};
            for (int tab = 0; tab < 2; ++tab) {
                const QRect rect = tabRect(tab);
                const bool active = tab == currentTab_;
                painter.setPen(Qt::NoPen);
                painter.setBrush(active ? skin_.highlightBackground
                                        : skin_.buttonBackground);
                painter.drawRoundedRect(rect, 6, 6);
                painter.setPen(active ? skin_.accent : skin_.text);
                painter.drawText(rect, Qt::AlignCenter, labels.at(tab));
            }
        }

        const GridSpec spec = this->spec();
        QFont cellFont = font();
        if (spec.cellW < 60) {
            cellFont.setPixelSize(kind_ == Kind::Symbols ? 16 : 20);
        } else {
            cellFont.setPixelSize(11);
        }
        painter.setFont(cellFont);
        const QFontMetrics metrics(cellFont);
        const int count = pageItemCount();
        for (int i = 0; i < count; ++i) {
            const QRect rect = cellRect(i);
            if (i == hoverIndex_) {
                painter.setPen(Qt::NoPen);
                painter.setBrush(skin_.highlightBackground);
                painter.drawRoundedRect(rect, 6, 6);
            }
            painter.setPen(skin_.text);
            const QString text = itemText(i);
            if (spec.cellW < 60) {
                painter.drawText(rect, Qt::AlignCenter, text);
            } else {
                painter.drawText(
                    rect.adjusted(4, 0, -4, 0), Qt::AlignCenter,
                    metrics.elidedText(text, Qt::ElideRight, rect.width() - 8));
            }
        }

        QFont footerFont = font();
        footerFont.setPixelSize(11);
        painter.setFont(footerFont);
        const QRect prev = prevRect();
        const QRect next = nextRect();
        painter.setPen(currentPage() > 0 ? skin_.accent : skin_.dimText);
        painter.drawText(prev, Qt::AlignCenter, QStringLiteral("上一页"));
        painter.setPen(currentPage() + 1 < pageCount() ? skin_.accent
                                                       : skin_.dimText);
        painter.drawText(next, Qt::AlignCenter, QStringLiteral("下一页"));
        painter.setPen(skin_.text);
        painter.drawText(QRect(prev.right() + 1, footerTop(),
                               next.left() - prev.right() - 2,
                               kPickerFooterHeight),
                         Qt::AlignCenter,
                         QStringLiteral("第 %1 / %2 页")
                             .arg(currentPage() + 1)
                             .arg(pageCount()));
    }

    void mouseMoveEvent(QMouseEvent *event) override {
        const int hit = itemAt(event->pos());
        if (hit != hoverIndex_) {
            hoverIndex_ = hit;
            update();
        }
        QWidget::mouseMoveEvent(event);
    }

    void mousePressEvent(QMouseEvent *event) override {
        if (event->button() == Qt::RightButton) {
            const int index = itemAt(event->pos());
            if (index >= 0) {
                QMenu *menu = buildItemMenu(index, this);
                menu->setAttribute(Qt::WA_DeleteOnClose, true);
                menu->popup(event->globalPos());
                event->accept();
                return;
            }
            QMenu *menu = buildEmptyCellMenu(this);
            menu->setAttribute(Qt::WA_DeleteOnClose, true);
            menu->popup(event->globalPos());
            event->accept();
            return;
        }
        if (event->button() != Qt::LeftButton) {
            QWidget::mousePressEvent(event);
            return;
        }
        const QPoint pos = event->pos();
        if (kind_ == Kind::Emoji) {
            for (int tab = 0; tab < 2; ++tab) {
                if (tabRect(tab).contains(pos)) {
                    setCurrentTab(tab);
                    event->accept();
                    return;
                }
            }
        }
        if (prevRect().contains(pos)) {
            prevPage();
            event->accept();
            return;
        }
        if (nextRect().contains(pos)) {
            nextPage();
            event->accept();
            return;
        }
        const int index = itemAt(pos);
        if (index >= 0) {
            const QString text = itemText(index);
            if (!text.isEmpty() && commitHandler_) {
                commitHandler_(text);
            }
            event->accept();
            return;
        }
        QWidget::mousePressEvent(event);
    }

private:
    struct GridSpec {
        int cols;
        int rows;
        int cellW;
        int cellH;
    };

    static constexpr int kPickerPadX = 12;
    static constexpr int kPickerPadTop = 10;
    static constexpr int kPickerGap = 6;
    static constexpr int kPickerTabWidth = 72;
    static constexpr int kPickerTabHeight = 24;
    static constexpr int kPickerFooterHeight = 28;
    static constexpr int kPickerNavWidth = 58;

    GridSpec spec() const {
        if (kind_ == Kind::Emoji && currentTab_ == 1) {
            return {5, 5, 104, 34};
        }
        return {6, 5, 46, 40};
    }

    int slot() const {
        if (kind_ == Kind::Symbols) {
            return 2;
        }
        return currentTab_ == 1 ? 1 : 0;
    }

    const QStringList &currentItems() const {
        if (kind_ == Kind::Symbols) {
            return symbolItems_;
        }
        return currentTab_ == 1 ? kaomojiItems_ : emojiItems_;
    }

    void reloadUserItems() {
        const QStringList userEmoji = loadEmojiItems(
            userConfigFile(QStringLiteral("emoji-user.tsv")));
        const QStringList userKaomoji = loadKaomojiItems(
            userConfigFile(QStringLiteral("kaomoji-user.tsv")));
        const QStringList userSymbols = loadSymbolItems(
            userConfigFile(QStringLiteral("symbols-user.tsv")));
        emojiUserSet_.clear();
        for (const QString &item : userEmoji) {
            emojiUserSet_.insert(item);
        }
        kaomojiUserSet_.clear();
        for (const QString &item : userKaomoji) {
            kaomojiUserSet_.insert(item);
        }
        symbolUserSet_.clear();
        for (const QString &item : userSymbols) {
            symbolUserSet_.insert(item);
        }
        emojiItems_ = mergeUniqueItems(
            userEmoji,
            loadEmojiItems(findDataFile(QStringLiteral("emoji.tsv"))));
        kaomojiItems_ = mergeUniqueItems(
            userKaomoji,
            loadKaomojiItems(findDataFile(QStringLiteral("kaomoji.tsv"))));
        symbolItems_ = mergeUniqueItems(
            userSymbols,
            loadSymbolItems(findDataFile(QStringLiteral("symbols.tsv"))));
    }

    int gridTop() const {
        return kPickerPadTop +
               (kind_ == Kind::Emoji ? kPickerTabHeight + kPickerGap : 0);
    }

    int footerTop() const {
        const GridSpec grid = spec();
        const int gridHeight =
            grid.rows * grid.cellH + (grid.rows - 1) * kPickerGap;
        return gridTop() + gridHeight + kPickerGap;
    }

    void rebuildGeometry() {
        const GridSpec grid = spec();
        const int gridWidth =
            grid.cols * grid.cellW + (grid.cols - 1) * kPickerGap;
        const int width = gridWidth + kPickerPadX * 2;
        const int height = footerTop() + kPickerFooterHeight + kPickerPadTop;
        if (size() != QSize(width, height)) {
            setFixedSize(width, height);
        }
    }

    int itemAt(const QPoint &pos) const {
        const int count = pageItemCount();
        for (int i = 0; i < count; ++i) {
            if (cellRect(i).contains(pos)) {
                return i;
            }
        }
        return -1;
    }

    Kind kind_ = Kind::Emoji;
    int currentTab_ = 0;
    int pages_[3] = {0, 0, 0};
    int hoverIndex_ = -1;
    QStringList emojiItems_;
    QStringList kaomojiItems_;
    QStringList symbolItems_;
    QSet<QString> emojiUserSet_;
    QSet<QString> kaomojiUserSet_;
    QSet<QString> symbolUserSet_;
    std::function<void(const QString &)> commitHandler_;
};

/// 软键盘：数字行、符号行、QWERTY 三行、中文标点快捷与功能键；
/// 「符」切到两页符号键盘，「ABC」切回字母。Shift 由面板状态转成
/// 大写字母 / 上档符号，不走修饰键。
class VirtualKeyboardOverlay : public OverlayWindow {
public:
    explicit VirtualKeyboardOverlay(QWidget *parent = nullptr)
        : OverlayWindow(parent) {
        setWindowTitle(QStringLiteral("会心软键盘"));
        symbolItems_ = mergeUniqueItems(
            loadSymbolItems(userConfigFile(QStringLiteral("symbols-user.tsv"))),
            loadSymbolItems(findDataFile(QStringLiteral("symbols.tsv"))));
        if (symbolItems_.size() < 48) {
            symbolItems_ = fallbackSymbols();
        }
        rebuildKeys();
    }

    void setKeyHandler(std::function<void(const QString &, bool)> handler) {
        keyHandler_ = std::move(handler);
    }
    void setCommitHandler(std::function<void(const QString &)> handler) {
        commitHandler_ = std::move(handler);
    }
    void setCloseHandler(std::function<void()> handler) {
        closeHandler_ = std::move(handler);
    }
    void setSkin(const SkinPalette &palette) {
        skin_ = palette;
        hasSkin_ = true;
        update();
    }
    bool hasSkin() const { return hasSkin_; }

    bool englishMode() const { return englishMode_; }
    void setEnglishMode(bool english) {
        englishMode_ = english;
        update();
    }
    bool shiftActive() const { return shift_; }
    bool symbolsMode() const { return mode_ == Mode::Symbols; }
    int symbolPage() const { return symbolPage_; }

    int keyCount() const { return static_cast<int>(keys_.size()); }
    QRect keyRect(const QString &id) const {
        for (const Key &key : keys_) {
            if (key.id == id) {
                return key.rect;
            }
        }
        return {};
    }
    bool hasKey(const QString &id) const { return !keyRect(id).isEmpty(); }
    QString keyLabel(const QString &id) const {
        for (const Key &key : keys_) {
            if (key.id == id) {
                return key.label;
            }
        }
        return {};
    }
    QStringList letterKeys() const {
        QStringList letters;
        for (const Key &key : keys_) {
            if (key.kind == KeyKind::Letter) {
                letters << key.id;
            }
        }
        return letters;
    }
    QStringList digitKeys() const {
        QStringList digits;
        for (const Key &key : keys_) {
            if (key.kind == KeyKind::Digit) {
                digits << key.id;
            }
        }
        return digits;
    }
    bool allKeysAtLeast(int minWidth, int minHeight) const {
        if (keys_.empty()) {
            return false;
        }
        for (const Key &key : keys_) {
            if (key.rect.width() < minWidth ||
                key.rect.height() < minHeight) {
                return false;
            }
        }
        return true;
    }
    QString keyIdAt(const QPoint &pos) const {
        for (const Key &key : keys_) {
            if (key.rect.contains(pos)) {
                return key.id;
            }
        }
        return {};
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        const SkinPalette &paletteRef = hasSkin_ ? skin_ : defaultOverlaySkin();
        const QColor frameBackground = paletteRef.background;
        const QColor frameBorder = paletteRef.border;
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QRectF box(rect());
        painter.setPen(Qt::NoPen);
        painter.setBrush(frameBackground);
        painter.drawRoundedRect(box, kAltRadius, kAltRadius);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(frameBorder, 1));
        painter.drawRoundedRect(box.adjusted(0.5, 0.5, -0.5, -0.5),
                                kAltRadius, kAltRadius);
        painter.setRenderHint(QPainter::TextAntialiasing, true);
        const QColor normalBackground = paletteRef.buttonBackground;
        const QColor hoverBackground = paletteRef.buttonHover;
        const QColor keyBorder = paletteRef.border;
        const QColor textColor = paletteRef.text;
        const QColor accentColor = paletteRef.accent;
        for (const Key &key : keys_) {
            const bool active =
                (key.kind == KeyKind::Lang && englishMode_) ||
                (key.kind == KeyKind::Shift && shift_);
            QColor background = normalBackground;
            QColor foreground = textColor;
            if (active) {
                background = accentColor;
                const QColor white(Qt::white);
                foreground =
                    theme::contrastRatio(white, accentColor) >=
                            theme::contrastRatio(paletteRef.background, accentColor)
                        ? white
                        : paletteRef.background;
            } else if (key.id == hoverId_) {
                background = hoverBackground;
            }
            painter.setPen(Qt::NoPen);
            painter.setBrush(background);
            painter.drawRoundedRect(key.rect, 6, 6);
            painter.setPen(QPen(keyBorder, 1));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(key.rect.adjusted(0, 0, -1, -1), 6, 6);
            QFont keyFont = font();
            keyFont.setPixelSize(labelFontPx(key.kind));
            painter.setFont(keyFont);
            painter.setPen(foreground);
            painter.drawText(key.rect, Qt::AlignCenter, key.label);
        }
    }

    void mouseMoveEvent(QMouseEvent *event) override {
        const QString id = keyIdAt(event->pos());
        if (id != hoverId_) {
            hoverId_ = id;
            update();
        }
        QWidget::mouseMoveEvent(event);
    }

    void mousePressEvent(QMouseEvent *event) override {
        if (event->button() != Qt::LeftButton) {
            QWidget::mousePressEvent(event);
            return;
        }
        const QString id = keyIdAt(event->pos());
        if (id.isEmpty()) {
            QWidget::mousePressEvent(event);
            return;
        }
        Key key;
        bool found = false;
        for (const Key &candidate : keys_) {
            if (candidate.id == id) {
                key = candidate;
                found = true;
                break;
            }
        }
        if (!found) {
            QWidget::mousePressEvent(event);
            return;
        }
        switch (key.kind) {
        case KeyKind::Letter:
            if (shift_) {
                if (commitHandler_) {
                    commitHandler_(key.id.toUpper());
                }
            } else if (englishMode_) {
                if (commitHandler_) {
                    commitHandler_(key.id);
                }
            } else if (keyHandler_) {
                keyHandler_(key.id, false);
            }
            break;
        case KeyKind::Digit:
            if (!key.commitText.isEmpty()) {
                if (commitHandler_) {
                    commitHandler_(key.commitText);
                }
            } else if (!key.sym.isEmpty() && keyHandler_) {
                keyHandler_(key.sym, false);
            }
            break;
        case KeyKind::Symbol:
            if (!key.sym.isEmpty() && keyHandler_) {
                keyHandler_(key.sym, false);
            }
            break;
        case KeyKind::Punct:
            if (!key.commitText.isEmpty()) {
                if (commitHandler_) {
                    commitHandler_(key.commitText);
                }
            } else if (!key.sym.isEmpty() && keyHandler_) {
                keyHandler_(key.sym, true);
            }
            break;
        case KeyKind::SymbolItem:
            if (commitHandler_) {
                commitHandler_(key.label);
            }
            break;
        case KeyKind::Shift:
            shift_ = !shift_;
            rebuildKeys();
            break;
        case KeyKind::Symbols:
            mode_ = Mode::Symbols;
            symbolPage_ = 0;
            shift_ = false;
            rebuildKeys();
            break;
        case KeyKind::Alpha:
            mode_ = Mode::Letters;
            shift_ = false;
            rebuildKeys();
            break;
        case KeyKind::Page:
            symbolPage_ = symbolPage_ == 0 ? 1 : 0;
            rebuildKeys();
            break;
        case KeyKind::Lang:
            englishMode_ = !englishMode_;
            update();
            break;
        case KeyKind::Space:
            if (keyHandler_) {
                keyHandler_(QStringLiteral("space"), false);
            }
            break;
        case KeyKind::BackSpace:
            if (keyHandler_) {
                keyHandler_(QStringLiteral("BackSpace"), false);
            }
            break;
        case KeyKind::Return:
            if (keyHandler_) {
                keyHandler_(QStringLiteral("Return"), false);
            }
            break;
        case KeyKind::Close:
            if (closeHandler_) {
                closeHandler_();
            }
            break;
        }
        event->accept();
    }

private:
    enum class KeyKind {
        Letter,
        Digit,
        Symbol,
        Punct,
        SymbolItem,
        Space,
        BackSpace,
        Return,
        Lang,
        Shift,
        Symbols,
        Alpha,
        Page,
        Close,
    };
    enum class Mode { Letters, Symbols };
    struct Key {
        QString id;
        QString label;
        KeyKind kind;
        QRect rect;
        QString sym;
        QString commitText;
    };
    struct RowKey {
        QString id;
        QString label;
        KeyKind kind;
        int width;
        QString sym;
        QString commitText;
    };

    static constexpr int kKeyPad = 10;
    static constexpr int kKeyGap = 5;
    static constexpr int kKeyW = 36;
    static constexpr int kKeyH = 36;
    static constexpr int kMaxCols = 11;
    static constexpr int kInnerW =
        kMaxCols * kKeyW + (kMaxCols - 1) * kKeyGap;
    static constexpr int kWidth = kInnerW + kKeyPad * 2;
    static constexpr int kSymbolPageCols = 10;
    static constexpr int kSymbolPageRows = 4;
    static constexpr int kSymbolPageSize =
        kSymbolPageCols * kSymbolPageRows;

    static int labelFontPx(KeyKind kind) {
        switch (kind) {
        case KeyKind::Letter:
        case KeyKind::Digit:
        case KeyKind::Symbol:
        case KeyKind::Punct:
        case KeyKind::SymbolItem:
            return 14;
        case KeyKind::Shift:
        case KeyKind::BackSpace:
        case KeyKind::Return:
            return 16;
        default:
            return 12;
        }
    }

    static QStringList fallbackSymbols() {
        return {
            QStringLiteral("，"), QStringLiteral("。"),
            QStringLiteral("？"), QStringLiteral("！"),
            QStringLiteral("；"), QStringLiteral("："),
            QStringLiteral("、"), QStringLiteral("（"),
            QStringLiteral("）"), QStringLiteral("【"),
            QStringLiteral("】"), QStringLiteral("《"),
            QStringLiteral("》"), QStringLiteral("「"),
            QStringLiteral("」"), QStringLiteral("“"),
            QStringLiteral("”"), QStringLiteral("‘"),
            QStringLiteral("’"), QStringLiteral("…"),
            QStringLiteral("—"), QStringLiteral("＋"),
            QStringLiteral("－"), QStringLiteral("×"),
            QStringLiteral("÷"), QStringLiteral("＝"),
            QStringLiteral("≠"), QStringLiteral("≈"),
            QStringLiteral("≤"), QStringLiteral("≥"),
            QStringLiteral("∞"), QStringLiteral("√"),
            QStringLiteral("←"), QStringLiteral("→"),
            QStringLiteral("↑"), QStringLiteral("↓"),
            QStringLiteral("★"), QStringLiteral("☆"),
            QStringLiteral("●"), QStringLiteral("○"),
            QStringLiteral("◆"), QStringLiteral("◇"),
            QStringLiteral("■"), QStringLiteral("□"),
            QStringLiteral("①"), QStringLiteral("②"),
            QStringLiteral("③"), QStringLiteral("④"),
        };
    }

    void placeRow(int row, const std::vector<RowKey> &rowKeys) {
        int totalWidth = 0;
        for (const RowKey &key : rowKeys) {
            totalWidth += key.width;
        }
        if (!rowKeys.empty()) {
            totalWidth +=
                (static_cast<int>(rowKeys.size()) - 1) * kKeyGap;
        }
        int x = kKeyPad + (kInnerW - totalWidth) / 2;
        const int y = kKeyPad + row * (kKeyH + kKeyGap);
        for (const RowKey &key : rowKeys) {
            keys_.push_back(Key{key.id, key.label, key.kind,
                                QRect(x, y, key.width, kKeyH), key.sym,
                                key.commitText});
            x += key.width + kKeyGap;
        }
    }

    void rebuildKeys() {
        keys_.clear();
        hoverId_.clear();
        if (mode_ == Mode::Symbols) {
            buildSymbolKeys();
        } else {
            buildLetterKeys();
        }
        update();
    }

    void buildLetterKeys() {
        struct DigitDef {
            const char *id;
            const char *shiftLabel;
            const char *shiftSym;
        };
        static constexpr DigitDef kDigits[] = {
            {"1", "!", "exclam"},      {"2", "@", "at"},
            {"3", "#", "numbersign"},  {"4", "$", "dollar"},
            {"5", "%", "percent"},     {"6", "^", "asciicircum"},
            {"7", "&", "ampersand"},   {"8", "*", "asterisk"},
            {"9", "(", "parenleft"},   {"0", ")", "parenright"},
        };
        std::vector<RowKey> row;
        for (const DigitDef &digit : kDigits) {
            const QString id = QString::fromLatin1(digit.id);
            if (shift_) {
                row.push_back(RowKey{id,
                                     QString::fromLatin1(digit.shiftLabel),
                                     KeyKind::Digit, kKeyW,
                                     QString::fromLatin1(digit.shiftSym), {}});
            } else {
                row.push_back(RowKey{id, id, KeyKind::Digit, kKeyW, {}, id});
            }
        }
        placeRow(0, row);

        struct SymbolDef {
            const char *id;
            const char *label;
            const char *sym;
        };
        static constexpr SymbolDef kSymbols[] = {
            {"at", "@", "at"},
            {"numbersign", "#", "numbersign"},
            {"yen", "\xC2\xA5", "yen"},
            {"percent", "%", "percent"},
            {"ampersand", "&", "ampersand"},
            {"asterisk", "*", "asterisk"},
            {"parenleft", "(", "parenleft"},
            {"parenright", ")", "parenright"},
            {"minus", "-", "minus"},
            {"plus", "+", "plus"},
            {"equal", "=", "equal"},
        };
        row.clear();
        for (const SymbolDef &symbol : kSymbols) {
            row.push_back(RowKey{QString::fromLatin1(symbol.id),
                                 QString::fromUtf8(symbol.label),
                                 KeyKind::Symbol, kKeyW,
                                 QString::fromLatin1(symbol.sym), {}});
        }
        placeRow(1, row);

        const QStringList rows = {QStringLiteral("qwertyuiop"),
                                  QStringLiteral("asdfghjkl"),
                                  QStringLiteral("zxcvbnm")};
        const int letterRows[3] = {2, 3, 4};
        for (int index = 0; index < rows.size(); ++index) {
            row.clear();
            if (index == 2) {
                row.push_back(RowKey{QStringLiteral("shift"),
                                     QStringLiteral("⇧"), KeyKind::Shift,
                                     54, {}, {}});
            }
            const QString &letters = rows.at(index);
            for (const QChar ch : letters) {
                const QString id(ch);
                row.push_back(RowKey{
                    id, shift_ ? id.toUpper() : id, KeyKind::Letter, kKeyW,
                    {}, {}});
            }
            if (index == 2) {
                row.push_back(RowKey{QStringLiteral("backspace"),
                                     QStringLiteral("⌫"),
                                     KeyKind::BackSpace, 54, {}, {}});
            }
            placeRow(letterRows[index], row);
        }

        row.clear();
        struct PunctDef {
            const char *id;
            const char *label;
            const char *sym;
            const char *commitText;
        };
        static constexpr PunctDef kPunct[] = {
            {"comma", "\xEF\xBC\x8C", "comma", ""},
            {"period", "\xE3\x80\x82", "period", ""},
            {"question", "\xEF\xBC\x9F", "question", ""},
            {"exclam", "\xEF\xBC\x81", "exclam", ""},
            {"enumeration", "\xE3\x80\x81", "", "\xE3\x80\x81"},
            {"semicolon", "\xEF\xBC\x9B", "semicolon", ""},
            {"colon", "\xEF\xBC\x9A", "colon", ""},
        };
        for (const PunctDef &punct : kPunct) {
            row.push_back(RowKey{QString::fromLatin1(punct.id),
                                 QString::fromUtf8(punct.label),
                                 KeyKind::Punct, 44,
                                 QString::fromLatin1(punct.sym),
                                 QString::fromUtf8(punct.commitText)});
        }
        placeRow(5, row);

        const int fixedWidth = 54 + 48 + 52 + 54 + 54 + 5 * kKeyGap;
        const int spaceWidth = kInnerW - fixedWidth;
        row.clear();
        row.push_back(RowKey{QStringLiteral("lang"), QStringLiteral("中英"),
                             KeyKind::Lang, 54, {}, {}});
        row.push_back(RowKey{QStringLiteral("symbols"),
                             QStringLiteral("符"), KeyKind::Symbols, 48,
                             {}, {}});
        row.push_back(RowKey{QStringLiteral("alpha"),
                             QStringLiteral("ABC"), KeyKind::Alpha, 52,
                             {}, {}});
        row.push_back(RowKey{QStringLiteral("space"),
                             QStringLiteral("空格"), KeyKind::Space,
                             spaceWidth, {}, {}});
        row.push_back(RowKey{QStringLiteral("return"),
                             QStringLiteral("⏎"), KeyKind::Return, 54,
                             {}, {}});
        row.push_back(RowKey{QStringLiteral("close"),
                             QStringLiteral("收起"), KeyKind::Close, 54,
                             {}, {}});
        placeRow(6, row);

        const int rowsCount = 7;
        setFixedSize(kWidth,
                     kKeyPad * 2 + rowsCount * kKeyH +
                         (rowsCount - 1) * kKeyGap);
    }

    void buildSymbolKeys() {
        const int start = symbolPage_ * kSymbolPageSize;
        const int end =
            std::min(start + kSymbolPageSize,
                     static_cast<int>(symbolItems_.size()));
        for (int i = start; i < end; ++i) {
            const int local = i - start;
            const int row = local / kSymbolPageCols;
            const int col = local % kSymbolPageCols;
            const int x = kKeyPad + col * (kKeyW + kKeyGap);
            const int y = kKeyPad + row * (kKeyH + kKeyGap);
            keys_.push_back(Key{
                QStringLiteral("sym%1").arg(local),
                symbolItems_.at(i), KeyKind::SymbolItem,
                QRect(x, y, kKeyW, kKeyH), {}, {}});
        }
        const int fixedWidth =
            64 + 56 + 52 + 54 + 54 + 54 + 6 * kKeyGap;
        const int spaceWidth = kInnerW - fixedWidth;
        std::vector<RowKey> row;
        row.push_back(RowKey{QStringLiteral("page"),
                             symbolPage_ == 0 ? QStringLiteral("下一页")
                                              : QStringLiteral("上一页"),
                             KeyKind::Page, 64, {}, {}});
        row.push_back(RowKey{QStringLiteral("alpha"),
                             QStringLiteral("ABC"), KeyKind::Alpha, 56,
                             {}, {}});
        row.push_back(RowKey{QStringLiteral("lang"), QStringLiteral("中英"),
                             KeyKind::Lang, 52, {}, {}});
        row.push_back(RowKey{QStringLiteral("space"),
                             QStringLiteral("空格"), KeyKind::Space,
                             spaceWidth, {}, {}});
        row.push_back(RowKey{QStringLiteral("backspace"),
                             QStringLiteral("⌫"), KeyKind::BackSpace, 54,
                             {}, {}});
        row.push_back(RowKey{QStringLiteral("return"),
                             QStringLiteral("⏎"), KeyKind::Return, 54,
                             {}, {}});
        row.push_back(RowKey{QStringLiteral("close"),
                             QStringLiteral("收起"), KeyKind::Close, 54,
                             {}, {}});
        placeRow(kSymbolPageRows, row);
        const int rowsCount = kSymbolPageRows + 1;
        setFixedSize(kWidth,
                     kKeyPad * 2 + rowsCount * kKeyH +
                         (rowsCount - 1) * kKeyGap);
    }

    std::vector<Key> keys_;
    QStringList symbolItems_;
    QString hoverId_;
    bool englishMode_ = false;
    bool shift_ = false;
    Mode mode_ = Mode::Letters;
    int symbolPage_ = 0;
    bool hasSkin_ = false;
    SkinPalette skin_;
    std::function<void(const QString &, bool)> keyHandler_;
    std::function<void(const QString &)> commitHandler_;
    std::function<void()> closeHandler_;
};

/// 工具栏按钮开关小窗：三列网格复选框 + 底部设置/GitHub 入口。
class ShowMenuOverlay : public OverlayWindow {
public:
    struct Item {
        const char *key;
        const char *label;
    };

    static const std::vector<Item> &items() {
        static const std::vector<Item> list = {
            {"zh_en", "中/英"},   {"punct", "标点"},
            {"emoji", "表情"},    {"symbols", "符号"},
            {"fullwidth", "全半"}, {"keyboard", "键盘"},
            {"skin", "皮肤"},     {"settings", "设置"},
            {"hide", "隐藏(×)"},  {"logo", "logo"},
        };
        return list;
    }

    explicit ShowMenuOverlay(QWidget *parent = nullptr)
        : OverlayWindow(parent) {
        setWindowTitle(QStringLiteral("工具栏按钮"));
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(12, 10, 12, 10);
        layout->setSpacing(8);
        auto *grid = new QGridLayout;
        grid->setHorizontalSpacing(8);
        grid->setVerticalSpacing(6);
        const auto &list = items();
        for (int i = 0; i < static_cast<int>(list.size()); ++i) {
            auto *box = new QCheckBox(QString::fromUtf8(list[i].label), this);
            box->setObjectName(QStringLiteral("showToggle_") +
                              QLatin1String(list[i].key));
            box->setCursor(Qt::PointingHandCursor);
            box->setFocusPolicy(Qt::NoFocus);
            box->setChecked(true);
            connect(box, &QCheckBox::toggled, this, [this, i](bool on) {
                if (toggleHandler_) {
                    toggleHandler_(QString::fromLatin1(items()[i].key), on);
                }
            });
            grid->addWidget(box, i / 3, i % 3);
            boxes_.push_back(box);
        }
        layout->addLayout(grid);

        auto *footer = new QHBoxLayout;
        footer->setSpacing(8);
        settingsButton_ = new QPushButton(QStringLiteral("打开设置中心…"), this);
        settingsButton_->setObjectName(QStringLiteral("showMenuSettings"));
        githubButton_ = new QPushButton(QStringLiteral("打开 GitHub"), this);
        githubButton_->setObjectName(QStringLiteral("showMenuGithub"));
        for (QPushButton *button : {settingsButton_, githubButton_}) {
            button->setCursor(Qt::PointingHandCursor);
            button->setFocusPolicy(Qt::NoFocus);
            footer->addWidget(button);
        }
        connect(settingsButton_, &QPushButton::clicked, this, [this] {
            if (openSettingsHandler_) {
                openSettingsHandler_();
            }
        });
        connect(githubButton_, &QPushButton::clicked, this, [this] {
            if (openGithubHandler_) {
                openGithubHandler_();
            }
        });
        layout->addLayout(footer);

        setSkin(defaultOverlaySkin());
        adjustSize();
    }

    int itemCount() const { return static_cast<int>(boxes_.size()); }

    QString keyAt(int index) const {
        if (index < 0 || index >= itemCount()) {
            return {};
        }
        return QString::fromLatin1(items()[static_cast<std::size_t>(index)].key);
    }

    QCheckBox *checkBoxAt(int index) const {
        if (index < 0 || index >= itemCount()) {
            return nullptr;
        }
        return boxes_[static_cast<std::size_t>(index)];
    }

    QPushButton *settingsButton() const { return settingsButton_; }
    QPushButton *githubButton() const { return githubButton_; }

    void setCheckedStates(const ToolbarShowConfig &config) {
        for (int i = 0; i < itemCount(); ++i) {
            QCheckBox *box = boxes_[static_cast<std::size_t>(i)];
            const bool blocked = box->blockSignals(true);
            box->setChecked(toolbarShowValue(config, keyAt(i)));
            box->blockSignals(blocked);
        }
    }

    void setToggleHandler(
        std::function<void(const QString &, bool)> handler) {
        toggleHandler_ = std::move(handler);
    }
    void setOpenSettingsHandler(std::function<void()> handler) {
        openSettingsHandler_ = std::move(handler);
    }
    void setOpenGithubHandler(std::function<void()> handler) {
        openGithubHandler_ = std::move(handler);
    }

    void setSkin(const SkinPalette &palette) {
        OverlayWindow::setSkin(palette);
        const QString checkStyle = checkBoxStyle(palette);
        for (QCheckBox *box : boxes_) {
            box->setStyleSheet(checkStyle);
        }
        const QString buttonStyle = popupButtonStyle(palette);
        if (settingsButton_) {
            settingsButton_->setStyleSheet(buttonStyle);
        }
        if (githubButton_) {
            githubButton_->setStyleSheet(buttonStyle);
        }
    }

private:
    std::vector<QCheckBox *> boxes_;
    QPushButton *settingsButton_ = nullptr;
    QPushButton *githubButton_ = nullptr;
    std::function<void(const QString &, bool)> toggleHandler_;
    std::function<void()> openSettingsHandler_;
    std::function<void()> openGithubHandler_;
};

/// 皮肤小窗的色块项。
class SkinSwatchButton : public QAbstractButton {
public:
    SkinSwatchButton(const QString &theme, const QString &label,
                     const SkinPalette &swatch, QWidget *parent = nullptr)
        : QAbstractButton(parent),
          theme_(theme),
          label_(label),
          swatch_(swatch),
          chrome_(defaultOverlaySkin()) {
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setFixedSize(156, 46);
        setFocusPolicy(Qt::NoFocus);
        setToolTip(theme.isEmpty() ? QStringLiteral("进入设置中心自定义皮肤")
                                   : QStringLiteral("切换到 ") + label);
    }

    QString theme() const { return theme_; }
    QString label() const { return label_; }

    void setChromeSkin(const SkinPalette &palette) {
        chrome_ = palette;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QRectF box = QRectF(rect()).adjusted(1, 1, -1, -1);
        painter.setPen(Qt::NoPen);
        painter.setBrush(isChecked() ? theme::withAlpha(chrome_.accent, 42)
                                     : chrome_.buttonBackground);
        painter.drawRoundedRect(box, 8, 8);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(isChecked() ? chrome_.accent : chrome_.border,
                            isChecked() ? 2 : 1));
        painter.drawRoundedRect(box.adjusted(0.5, 0.5, -0.5, -0.5), 8, 8);

        const QRectF swatchRect(10, 9, 28, 28);
        painter.setPen(QPen(swatch_.border, 1));
        painter.setBrush(swatch_.background);
        painter.drawRoundedRect(swatchRect, 6, 6);
        painter.setPen(Qt::NoPen);
        painter.setBrush(swatch_.accent);
        painter.drawRoundedRect(QRectF(15, 29, 18, 4), 2, 2);

        painter.setPen(chrome_.text);
        QFont titleFont = font();
        titleFont.setPixelSize(13);
        titleFont.setBold(isChecked());
        painter.setFont(titleFont);
        painter.drawText(QRect(48, 7, width() - 54, 20),
                         Qt::AlignLeft | Qt::AlignVCenter, label_);
        QFont idFont = font();
        idFont.setPixelSize(10);
        painter.setFont(idFont);
        painter.setPen(chrome_.dimText);
        const QString sub = theme_.isEmpty()
                                ? QStringLiteral("进入设置中心自定义")
                                : theme_;
        painter.drawText(QRect(48, 25, width() - 54, 14),
                         Qt::AlignLeft | Qt::AlignVCenter, sub);
    }

private:
    QString theme_;
    QString label_;
    SkinPalette swatch_;
    SkinPalette chrome_;
};

/// 皮肤选择小窗：只列全部皮肤 + 自定义入口，不抢焦点。
class SkinPopupOverlay : public OverlayWindow {
public:
    explicit SkinPopupOverlay(QWidget *parent = nullptr)
        : OverlayWindow(parent) {
        setWindowTitle(QStringLiteral("皮肤切换"));
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(12, 12, 12, 12);
        layout->setSpacing(8);
        auto *grid = new QGridLayout;
        grid->setHorizontalSpacing(8);
        grid->setVerticalSpacing(8);
        int index = 0;
        for (const SkinMenuEntry &entry : skinMenuEntries()) {
            const QString theme = QString::fromLatin1(entry.theme);
            const QString label = QString::fromUtf8(entry.label);
            auto *button = new SkinSwatchButton(
                theme, label, skinPaletteForTheme(theme), this);
            button->setObjectName(QStringLiteral("skinItem_") + theme);
            connect(button, &QAbstractButton::clicked, this,
                    [this, theme] {
                        setCurrentTheme(theme);
                        if (selectHandler_) {
                            selectHandler_(theme);
                        }
                    });
            grid->addWidget(button, index / 2, index % 2);
            items_.push_back(button);
            ++index;
        }
        auto *custom = new SkinSwatchButton(
            QString(), QStringLiteral("自定义…"), defaultOverlaySkin(), this);
        custom->setObjectName(QStringLiteral("skinItem_custom"));
        connect(custom, &QAbstractButton::clicked, this, [this, custom] {
            setCurrentTheme(currentTheme_);
            custom->setChecked(false);
            if (openSettingsHandler_) {
                openSettingsHandler_();
            }
        });
        grid->addWidget(custom, index / 2, index % 2);
        items_.push_back(custom);
        layout->addLayout(grid);

        footerButton_ = new QPushButton(QStringLiteral("打开设置中心皮肤页…"),
                                        this);
        footerButton_->setObjectName(QStringLiteral("skinOpenSettings"));
        footerButton_->setCursor(Qt::PointingHandCursor);
        footerButton_->setFocusPolicy(Qt::NoFocus);
        connect(footerButton_, &QPushButton::clicked, this, [this] {
            if (openSettingsHandler_) {
                openSettingsHandler_();
            }
        });
        layout->addWidget(footerButton_);
        setSkin(defaultOverlaySkin());
        adjustSize();
    }

    int itemCount() const { return static_cast<int>(items_.size()); }

    QString itemThemeAt(int index) const {
        if (index < 0 || index >= itemCount()) {
            return {};
        }
        return items_[static_cast<std::size_t>(index)]->theme();
    }

    QAbstractButton *itemButton(int index) const {
        if (index < 0 || index >= itemCount()) {
            return nullptr;
        }
        return items_[static_cast<std::size_t>(index)];
    }

    QPushButton *footerButton() const { return footerButton_; }
    QString currentTheme() const { return currentTheme_; }

    void setCurrentTheme(const QString &theme) {
        currentTheme_ = theme;
        for (SkinSwatchButton *button : items_) {
            button->setChecked(!button->theme().isEmpty() &&
                               button->theme() == theme);
        }
    }

    void setSelectHandler(std::function<void(const QString &)> handler) {
        selectHandler_ = std::move(handler);
    }
    void setOpenSettingsHandler(std::function<void()> handler) {
        openSettingsHandler_ = std::move(handler);
    }

    void setSkin(const SkinPalette &palette) {
        OverlayWindow::setSkin(palette);
        for (SkinSwatchButton *button : items_) {
            button->setChromeSkin(palette);
        }
        if (footerButton_) {
            footerButton_->setStyleSheet(popupButtonStyle(palette));
        }
    }

private:
    std::vector<SkinSwatchButton *> items_;
    QPushButton *footerButton_ = nullptr;
    QString currentTheme_;
    std::function<void(const QString &)> selectHandler_;
    std::function<void()> openSettingsHandler_;
};

QString readConfiguredTheme(const QString &configPath) {
    QFile file(configPath);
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

SkinPalette skinPaletteForTheme(const QString &theme) {
    return skinPaletteFromThemePalette(theme::paletteForTheme(theme));
}

QString panelConfigPath() { return configBaseDir() + "/huixin/panel.conf"; }

bool ToolbarShowConfig::operator==(const ToolbarShowConfig &other) const {
    for (const ShowConfigField &field : showConfigFields()) {
        if ((this->*(field.member)) != (other.*(field.member))) {
            return false;
        }
    }
    return true;
}

bool ToolbarShowConfig::operator!=(const ToolbarShowConfig &other) const {
    return !(*this == other);
}

ToolbarShowConfig defaultToolbarShowConfig() {
    return ToolbarShowConfig{};
}

ToolbarShowConfig loadToolbarShowConfig(const QString &panelConfPath) {
    if (panelConfPath.isEmpty()) {
        return defaultToolbarShowConfig();
    }
    QSettings settings(panelConfPath, QSettings::IniFormat);
    return loadShowConfigFromSettings(settings);
}

bool saveToolbarShowConfig(const QString &panelConfPath,
                           const ToolbarShowConfig &config) {
    if (panelConfPath.isEmpty()) {
        return false;
    }
    QDir().mkpath(QFileInfo(panelConfPath).absolutePath());
    QSettings settings(panelConfPath, QSettings::IniFormat);
    storeShowConfig(settings, config);
    settings.sync();
    return settings.status() == QSettings::NoError;
}

bool toolbarShowValue(const ToolbarShowConfig &config, const QString &key) {
    for (const ShowConfigField &field : showConfigFields()) {
        if (key == QLatin1String(field.key)) {
            return config.*(field.member);
        }
    }
    return false;
}

bool setToolbarShowValue(ToolbarShowConfig &config, const QString &key,
                         bool value) {
    for (const ShowConfigField &field : showConfigFields()) {
        if (key == QLatin1String(field.key)) {
            config.*(field.member) = value;
            return true;
        }
    }
    return false;
}

QString panelLockPath() { return cacheBaseDir() + "/huixin/panel.lock"; }

QString panelSocketPath() { return cacheBaseDir() + "/huixin/panel.sock"; }

QString panelPickSocketPath() {
    return cacheBaseDir() + "/huixin/panel-pick.sock";
}

Qt::WindowFlags panelWindowFlags() {
    return Qt::FramelessWindowHint | Qt::Tool | Qt::WindowStaysOnTopHint |
           Qt::WindowDoesNotAcceptFocus;
}

bool isEnglishLayoutIm(const QString &im) {
    return im == QLatin1String("pinyin") ||
           im == QLatin1String("keyboard") ||
           im.startsWith(QLatin1String("keyboard-"));
}

bool shouldShowForIm(const QString &im, bool hideOnEnglish) {
    if (im.isEmpty()) {
        return false;
    }
    if (im == QLatin1String("huixin")) {
        return true;
    }
    return isEnglishLayoutIm(im) && !hideOnEnglish;
}

bool shouldHideForIm(const QString &im, bool autoShowEnabled, qint64 nowMs,
                     qint64 lastClickMs, bool dragging, bool hideOnEnglish) {
    if (!autoShowEnabled || im.isEmpty() || dragging) {
        return false;
    }
    if (shouldShowForIm(im, hideOnEnglish)) {
        return false;
    }
    if (nowMs - lastClickMs < kClickGuardMs) {
        return false;
    }
    return true;
}

bool sendCommand(const QString &command) {
    const QByteArray path = panelSocketPath().toLocal8Bit();
    if (path.size() >= static_cast<int>(sizeof(sockaddr_un::sun_path))) {
        return false;
    }
    // 主实例先拿锁再建 socket；刚启动的几百毫秒里要等一下。
    for (int attempt = 0; attempt < 40; ++attempt) {
        if (attempt > 0) {
            QThread::msleep(25);
        }
        const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (fd < 0) {
            return false;
        }
        sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        std::memcpy(addr.sun_path, path.constData(),
                    static_cast<std::size_t>(path.size()) + 1);
        const bool connected =
            ::connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) == 0;
        if (connected) {
            QByteArray data = command.toUtf8();
            data.append('\n');
            const ssize_t written = ::write(fd, data.constData(),
                                            static_cast<std::size_t>(data.size()));
            ::close(fd);
            return written == data.size();
        }
        ::close(fd);
    }
    return false;
}

namespace {

/// 往插件回传 socket 写一行；插件没起或连接失败返回 false。
bool sendPanelPickLine(const QByteArray &line) {
    const QByteArray path = panelPickSocketPath().toLocal8Bit();
    if (path.size() >= static_cast<int>(sizeof(sockaddr_un::sun_path))) {
        return false;
    }
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        return false;
    }
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::memcpy(addr.sun_path, path.constData(),
                static_cast<std::size_t>(path.size()) + 1);
    const bool connected =
        ::connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) == 0;
    if (!connected) {
        ::close(fd);
        return false;
    }
    QByteArray data = line;
    data.append('\n');
    const ssize_t written =
        ::write(fd, data.constData(), static_cast<std::size_t>(data.size()));
    ::close(fd);
    return written == data.size();
}

QByteArray commitProtocolLine(const QString &text) {
    QJsonObject object;
    object.insert(QStringLiteral("text"), text);
    const QByteArray json =
        QJsonDocument(object).toJson(QJsonDocument::Compact);
    return QByteArray("commit ") + json;
}

QByteArray keyProtocolLine(const QString &sym) {
    QJsonObject object;
    object.insert(QStringLiteral("sym"), sym);
    const QByteArray json =
        QJsonDocument(object).toJson(QJsonDocument::Compact);
    return QByteArray("key ") + json;
}

bool isChinesePunctKeySym(const QString &sym) {
    static const char *const kSyms[] = {
        "comma", "period", "question", "exclam",
        "semicolon", "colon", "enumeration",
    };
    for (const char *name : kSyms) {
        if (sym == QLatin1String(name)) {
            return true;
        }
    }
    return false;
}

/// 软键盘上需要会心处理（组句/中文标点）的键才切回会心；
/// 英文态下只有中文标点行的键切回，字母/数字/符号/空格/退格/回车不强制切换。
bool keyboardKeyNeedsChinese(const QString &sym, bool chinesePunctKey,
                             bool englishMode) {
    if (englishMode) {
        return chinesePunctKey && isChinesePunctKeySym(sym);
    }
    return true;
}

} // namespace

bool sendAltPick(int index) {
    if (index <= 0) {
        return false;
    }
    return sendPanelPickLine(
        QStringLiteral("alt_pick %1").arg(index).toUtf8());
}

bool sendCommitText(const QString &text) {
    if (text.isEmpty()) {
        return false;
    }
    return sendPanelPickLine(commitProtocolLine(text));
}

bool sendPanelKey(const QString &sym) {
    if (sym.isEmpty()) {
        return false;
    }
    return sendPanelPickLine(keyProtocolLine(sym));
}

bool sendToggleFullwidth() {
    return sendPanelPickLine(QByteArray("toggle_fullwidth"));
}

bool sendFullwidthQuery() {
    return sendPanelPickLine(QByteArray("fullwidth_query"));
}

const std::vector<Panel::ButtonSpec> &Panel::buttonSpecs() {
    static const std::vector<ButtonSpec> specs = {
        {"§", "huixin-symbols"},
        {"☺", "huixin-emoji"},
        {"☾", "huixin-fullwidth"},
        {"⌨", "huixin-vkeyboard"},
        {"⚙", "huixin-settings"},
        {"×", "huixin-hide"},
    };
    return specs;
}

Panel::Panel(const QString &configPath, QWidget *parent)
    : QWidget(parent), configPath_(configPath) {
    setWindowFlags(panelWindowFlags());
    // 点击按钮不抢输入框焦点。
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_X11DoNotAcceptFocus, true);
    setAttribute(Qt::WA_TranslucentBackground);
    setFocusPolicy(Qt::NoFocus);
    setWindowTitle(QStringLiteral("会心工具条"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("huixin")));
    setCursor(Qt::ArrowCursor);

    QDir().mkpath(QFileInfo(configPath_).absolutePath());
    settings_ = std::make_unique<QSettings>(configPath_, QSettings::IniFormat);
    lastShuangpinScheme_ =
        settings_->value(QStringLiteral("shuangpin/scheme"),
                         QStringLiteral("flypy"))
            .toString();
    if (!validShuangpinScheme(lastShuangpinScheme_) ||
        lastShuangpinScheme_ == QLatin1String("none")) {
        lastShuangpinScheme_ = QStringLiteral("flypy");
    }
    showConfig_ = loadToolbarShowConfig(configPath_);

    buildUi();
    altOverlay_ = std::make_unique<AltOverlay>();
    altOverlay_->setPickHandler([this](int index) { onAltPick(index); });
    applySkinFromConfig();
    relayout();
    restorePosition();
    wireDbus();

    // 盯 classicui.conf 即时换肤；定时轮询只作兜底。
    themeWatcher_ = new QFileSystemWatcher(this);
    connect(themeWatcher_, &QFileSystemWatcher::fileChanged, this,
            [this](const QString &) {
                checkExternalThemeChange();
                watchThemeConfig();
            });
    connect(themeWatcher_, &QFileSystemWatcher::directoryChanged, this,
            [this](const QString &) {
                watchThemeConfig();
                checkExternalThemeChange();
            });
    watchThemeConfig();
    skinTimer_ = new QTimer(this);
    skinTimer_->setInterval(1000);
    connect(skinTimer_, &QTimer::timeout, this,
            &Panel::checkExternalThemeChange);
    skinTimer_->start();

    // 首帧后按当前输入法校正中英按钮图标，不在构造里阻塞 D-Bus。
    QTimer::singleShot(0, this, [this] {
        const QString im = currentInputMethod();
        if (!im.isEmpty()) {
            const bool chinese = isChineseInputMethod(im);
            if (chinese != zhEnChinese_) {
                zhEnChinese_ = chinese;
                updateZhEnButton();
            }
        }
    });
}

void Panel::watchThemeConfig() {
    if (!themeWatcher_) {
        return;
    }
    const QString path = classicUiConfigPath();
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

Panel::~Panel() {
    if (serverNotifier_) {
        serverNotifier_->setEnabled(false);
    }
    if (serverFd_ >= 0) {
        ::close(serverFd_);
        serverFd_ = -1;
    }
    ::unlink(panelSocketPath().toLocal8Bit().constData());
}

void Panel::buildUi() {
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(10, 7, 10, 7);
    outer->setSpacing(3);

    toolbarLayout_ = new QVBoxLayout;
    toolbarLayout_->setContentsMargins(0, 0, 0, 0);
    toolbarLayout_->setSpacing(4);
    outer->addLayout(toolbarLayout_);

    // 按钮文字就是图标；不引图标主题之外的新资源。样式随皮肤在 applySkin 里设。
    logo_ = new QLabel(this);
    logo_->setObjectName(QStringLiteral("panelLogo"));
    logo_->setFixedSize(kLogoPixels, kLogoPixels);
    logo_->setAlignment(Qt::AlignCenter);
    logo_->setCursor(Qt::PointingHandCursor);
    logo_->setToolTip(QStringLiteral("会心输入法 · 工具栏按钮"));
    logo_->setFocusPolicy(Qt::NoFocus);

    // 全/双拼切换：紧挨 logo 右侧显示「全」或「双」，点一下切换并请求引擎重载。
    pinyinButton_ = new QToolButton(this);
    pinyinButton_->setObjectName(QStringLiteral("panelPinyinMode"));
    pinyinButton_->setFixedSize(kIconButtonWidth, kIconButtonHeight);
    pinyinButton_->setCursor(Qt::PointingHandCursor);
    pinyinButton_->setFocusPolicy(Qt::NoFocus);
    pinyinButton_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(pinyinButton_, &QWidget::customContextMenuRequested, this,
            [this](const QPoint &pos) {
                if (pinyinButton_) {
                    showContextMenu(pinyinButton_->mapToGlobal(pos));
                }
            });
    connect(pinyinButton_, &QToolButton::clicked, this,
            [this] { togglePinyinMode(); });

    auto makeButton = [this](const QString &actionName, const QString &label,
                             const QString &tooltip) -> QToolButton * {
        auto *button = new QToolButton(this);
        button->setText(label);
        button->setToolTip(tooltip);
        button->setFixedSize(kIconButtonWidth, kIconButtonHeight);
        button->setCursor(Qt::PointingHandCursor);
        button->setFocusPolicy(Qt::NoFocus);
        button->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(button, &QWidget::customContextMenuRequested, this,
                [this, button](const QPoint &pos) {
                    if (button) {
                        showContextMenu(button->mapToGlobal(pos));
                    }
                });
        connect(button, &QToolButton::clicked, this,
                [this, actionName] { onButtonClicked(actionName); });
        buttons_.push_back(button);
        return button;
    };

    zhEnButton_ = makeButton(QStringLiteral("huixin-zh-en"),
                             zhEnLabel(true), zhEnTooltip(true));
    punctButton_ = makeButton(QStringLiteral("huixin-punct"),
                              punctuationLabel(true), punctuationTooltip(true));
    emojiButton_ = makeButton(QStringLiteral("huixin-emoji"),
                              QStringLiteral("☺"),
                              buttonTooltip(QStringLiteral("huixin-emoji")));
    symbolsButton_ = makeButton(QStringLiteral("huixin-symbols"),
                                QStringLiteral("§"),
                                buttonTooltip(QStringLiteral("huixin-symbols")));
    fullwidthButton_ = makeButton(QStringLiteral("huixin-fullwidth"),
                                  fullwidthLabel(false),
                                  fullwidthTooltip(fullwidth_));
    keyboardButton_ = makeButton(
        QStringLiteral("huixin-vkeyboard"), QStringLiteral("⌨"),
        buttonTooltip(QStringLiteral("huixin-vkeyboard")));
    skinButton_ = makeButton(QStringLiteral("huixin-skin"), QStringLiteral("👕"),
                             buttonTooltip(QStringLiteral("huixin-skin")));
    settingsButton_ = makeButton(
        QStringLiteral("huixin-settings"), QStringLiteral("⚙"),
        buttonTooltip(QStringLiteral("huixin-settings")));
    hideButton_ = makeButton(QStringLiteral("huixin-hide"), QStringLiteral("×"),
                             buttonTooltip(QStringLiteral("huixin-hide")));

    // 反馈放在按钮下面一行，不盖住按钮，计时到点就收。
    toast_ = new QLabel(this);
    toast_->setAlignment(Qt::AlignCenter);
    toast_->setAttribute(Qt::WA_TransparentForMouseEvents);
    toast_->setFocusPolicy(Qt::NoFocus);
    toast_->hide();
    // 必须进外层布局：隐藏时布局不算它，显示后 adjustSize 才会把条增高。
    outer->addWidget(toast_);

    toastTimer_ = new QTimer(this);
    toastTimer_->setSingleShot(true);
    connect(toastTimer_, &QTimer::timeout, this, &Panel::clearToast);

    rebuildToolbar();
}

void Panel::rebuildToolbar() {
    if (!toolbarLayout_) {
        return;
    }
    setUpdatesEnabled(false);
    while (QLayoutItem *item = toolbarLayout_->takeAt(0)) {
        delete item;
    }
    struct Entry {
        const char *showKey;
        QWidget *widget;
    };
    const Entry entries[] = {
        {"logo", logo_},
        {nullptr, pinyinButton_},
        {"zh_en", zhEnButton_},
        {"punct", punctButton_},
        {"emoji", emojiButton_},
        {"symbols", symbolsButton_},
        {"fullwidth", fullwidthButton_},
        {"keyboard", keyboardButton_},
        {"skin", skinButton_},
        {"settings", settingsButton_},
        {"hide", hideButton_},
    };
    constexpr int kMaxRowWidth = 380;
    std::vector<QHBoxLayout *> rows;
    QHBoxLayout *row = nullptr;
    int rowWidth = 0;
    for (const Entry &entry : entries) {
        QWidget *widget = entry.widget;
        if (!widget) {
            continue;
        }
        const bool shown =
            entry.showKey == nullptr ||
            toolbarShowValue(showConfig_, QLatin1String(entry.showKey));
        if (!shown) {
            widget->hide();
            continue;
        }
        const int widgetWidth =
            std::max(widget->minimumWidth(), widget->sizeHint().width());
        if (!row || rowWidth + 4 + widgetWidth > kMaxRowWidth) {
            row = new QHBoxLayout;
            row->setContentsMargins(0, 0, 0, 0);
            row->setSpacing(4);
            toolbarLayout_->addLayout(row);
            rows.push_back(row);
            rowWidth = 0;
        } else {
            rowWidth += 4;
        }
        row->addWidget(widget);
        rowWidth += widgetWidth;
        widget->show();
    }
    for (QHBoxLayout *rowLayout : rows) {
        rowLayout->addStretch(1);
    }
    toolbarLayout_->activate();
    setUpdatesEnabled(true);
    relayout();
}

void Panel::onButtonClicked(const QString &action) {
    lastClickMs_ = QDateTime::currentMSecsSinceEpoch();
    if (action == QLatin1String("huixin-hide")) {
        hidePanel();
        return;
    }
    // 设置中心是纯界面操作，英文态也直接打开，不强制切回中文。
    if (action == QLatin1String("huixin-settings")) {
        openSettings();
    } else if (action == QLatin1String("huixin-symbols")) {
        toggleSymbolPicker();
    } else if (action == QLatin1String("huixin-emoji")) {
        toggleEmojiPicker();
    } else if (action == QLatin1String("huixin-fullwidth")) {
        // 状态归插件管：发切换请求，等插件回推 fullwidth_state 再换图标。
        sendToggleFullwidth();
    } else if (action == QLatin1String("huixin-vkeyboard")) {
        toggleVirtualKeyboard();
    } else if (action == QLatin1String("huixin-zh-en")) {
        toggleZhEn();
    } else if (action == QLatin1String("huixin-punct")) {
        togglePunctuation();
    } else if (action == QLatin1String("huixin-skin")) {
        toggleSkinPopup();
    }
}

void Panel::hidePopovers() {
    if (pickerOverlay_ && pickerOverlay_->isVisible()) {
        pickerOverlay_->hide();
    }
    if (keyboardOverlay_ && keyboardOverlay_->isVisible()) {
        keyboardOverlay_->hide();
    }
    if (showMenu_ && showMenu_->isVisible()) {
        showMenu_->hide();
    }
    if (skinPopup_ && skinPopup_->isVisible()) {
        skinPopup_->hide();
    }
}

void Panel::toggleEmojiPicker() { togglePicker(true); }

void Panel::toggleSymbolPicker() { togglePicker(false); }

void Panel::togglePicker(bool emoji) {
    lastClickMs_ = QDateTime::currentMSecsSinceEpoch();
    const PickerOverlay::Kind kind = emoji
                                         ? PickerOverlay::Kind::Emoji
                                         : PickerOverlay::Kind::Symbols;
    if (pickerOverlay_ && pickerOverlay_->isVisible() &&
        pickerOverlay_->kind() == kind) {
        pickerOverlay_->hide();
        return;
    }
    if (keyboardOverlay_ && keyboardOverlay_->isVisible()) {
        keyboardOverlay_->hide();
    }
    if (!pickerOverlay_) {
        pickerOverlay_ = std::make_unique<PickerOverlay>();
        pickerOverlay_->setSkin(palette_);
        pickerOverlay_->setCommitHandler([this](const QString &text) {
            lastClickMs_ = QDateTime::currentMSecsSinceEpoch();
            sendCommitText(text);
            // 选择器点一格就收起；软键盘才保持打开连打。
            if (pickerOverlay_) {
                pickerOverlay_->hide();
            }
        });
    }
    pickerOverlay_->setKind(kind);
    pickerOverlay_->placeNear(
        QRect(mapToGlobal(QPoint(0, 0)), size()));
    pickerOverlay_->show();
    pickerOverlay_->raise();
    lastClickMs_ = QDateTime::currentMSecsSinceEpoch();
}

void Panel::toggleVirtualKeyboard() {
    lastClickMs_ = QDateTime::currentMSecsSinceEpoch();
    if (keyboardOverlay_ && keyboardOverlay_->isVisible()) {
        keyboardOverlay_->hide();
        return;
    }
    if (pickerOverlay_ && pickerOverlay_->isVisible()) {
        pickerOverlay_->hide();
    }
    if (!keyboardOverlay_) {
        keyboardOverlay_ = std::make_unique<VirtualKeyboardOverlay>();
        keyboardOverlay_->setSkin(palette_);
        keyboardOverlay_->setKeyHandler([this](const QString &sym,
                                               bool chinesePunctKey) {
            lastClickMs_ = QDateTime::currentMSecsSinceEpoch();
            const bool english =
                keyboardOverlay_ && keyboardOverlay_->englishMode();
            if (keyboardKeyNeedsChinese(sym, chinesePunctKey, english)) {
                switchToHuixinIfNeeded();
            }
            sendPanelKey(sym);
        });
        keyboardOverlay_->setCommitHandler([this](const QString &text) {
            lastClickMs_ = QDateTime::currentMSecsSinceEpoch();
            sendCommitText(text);
        });
        keyboardOverlay_->setCloseHandler([this] {
            lastClickMs_ = QDateTime::currentMSecsSinceEpoch();
            if (keyboardOverlay_) {
                keyboardOverlay_->hide();
            }
        });
    }
    keyboardOverlay_->placeNear(
        QRect(mapToGlobal(QPoint(0, 0)), size()));
    keyboardOverlay_->show();
    keyboardOverlay_->raise();
    lastClickMs_ = QDateTime::currentMSecsSinceEpoch();
}

void Panel::applySkinFromConfig() {
    const QString theme = readConfiguredTheme(classicUiConfigPath());
    applySkin(theme, skinPaletteForTheme(theme));
}

void Panel::applySkin(const QString &theme, const SkinPalette &palette) {
    palette_ = palette;
    currentTheme_ = theme;
    const QString style = buttonStyle(palette_);
    for (QToolButton *button : buttons_) {
        if (button) {
            button->setStyleSheet(style);
        }
    }
    if (pinyinButton_) {
        pinyinButton_->setStyleSheet(style);
    }
    updateFullwidthButton();
    updatePinyinButton();
    updateZhEnButton();
    updatePunctuationButton();
    if (logo_) {
        logo_->clear();
        const qreal dpr = std::max<qreal>(1.0, logo_->devicePixelRatioF());
        const QPixmap pixmap =
            logoTintedPixmap(logoColorForTheme(theme), dpr);
        if (!pixmap.isNull()) {
            logo_->setPixmap(pixmap);
        } else {
            const QIcon icon = QIcon::fromTheme(QStringLiteral("huixin"));
            if (!icon.isNull()) {
                logo_->setPixmap(icon.pixmap(kLogoPixels, kLogoPixels));
            }
        }
        logo_->setFixedSize(kLogoPixels, kLogoPixels);
    }
    if (toast_) {
        toast_->setStyleSheet(toastStyle(palette_));
    }
    if (altOverlay_) {
        altOverlay_->setSkin(palette_);
    }
    if (pickerOverlay_) {
        pickerOverlay_->setSkin(palette_);
    }
    if (keyboardOverlay_) {
        keyboardOverlay_->setSkin(palette_);
    }
    if (showMenu_) {
        showMenu_->setSkin(palette_);
    }
    if (skinPopup_) {
        skinPopup_->setSkin(palette_);
    }
    update();
}

void Panel::checkExternalThemeChange() {
    const QString theme = readConfiguredTheme(classicUiConfigPath());
    if (theme != currentTheme_) {
        applySkinFromConfig();
    } else {
        updatePinyinButton();
        updatePunctuationButton();
    }
}

void Panel::openSettings(const QString &page) {
    const QString ui = toolExecutable(QStringLiteral("huixin-settings-ui"));
    if (!ui.isEmpty()) {
        QStringList args;
        if (!page.isEmpty()) {
            args << QStringLiteral("--page") << page;
        }
        if (QProcess::startDetached(ui, args)) {
            return;
        }
    }
    // 设置中心缺失：退回 huixin-settings --help 的首行文本。
    QString helpLine = QStringLiteral("huixin-settings --help");
    const QString cli = toolExecutable(QStringLiteral("huixin-settings"));
    if (!cli.isEmpty()) {
        QProcess process;
        process.start(cli, {QStringLiteral("--help")});
        if (process.waitForFinished(1500)) {
            QString text = QString::fromUtf8(process.readAllStandardOutput())
                               .trimmed();
            const int newline = text.indexOf(QLatin1Char('\n'));
            if (newline >= 0) {
                text = text.left(newline).trimmed();
            }
            if (!text.isEmpty()) {
                helpLine = text;
            }
        }
    }
    showToast(QStringLiteral("未找到设置中心：") + helpLine);
}

bool Panel::popupOpen() const {
    return (showMenu_ && showMenu_->isVisible()) ||
           (skinPopup_ && skinPopup_->isVisible()) ||
           (pickerOverlay_ && pickerOverlay_->isVisible()) ||
           (keyboardOverlay_ && keyboardOverlay_->isVisible());
}

void Panel::reloadAddonConfig(const QString &addon) {
    QDBusInterface iface(kService, kControllerPath, kControllerInterface,
                         QDBusConnection::sessionBus());
    iface.setTimeout(500);
    bool reloaded = false;
    if (iface.isValid()) {
        const QDBusMessage reply =
            iface.call(QStringLiteral("ReloadAddonConfig"), addon);
        reloaded = reply.type() == QDBusMessage::ReplyMessage;
    }
    if (!reloaded) {
        QProcess::startDetached(QStringLiteral("dbus-send"),
                                {QStringLiteral("--session"),
                                 QStringLiteral("--type=method_call"),
                                 QStringLiteral("--dest=org.fcitx.Fcitx5"),
                                 QStringLiteral("/controller"),
                                 QStringLiteral("org.fcitx.Fcitx.Controller1."
                                                "ReloadAddonConfig"),
                                 QStringLiteral("string:") + addon});
    }
}

void Panel::switchInputMethod(const QString &im) {
    if (im.isEmpty()) {
        return;
    }
    QDBusInterface iface(kService, kControllerPath, kControllerInterface,
                         QDBusConnection::sessionBus());
    iface.setTimeout(500);
    if (iface.isValid()) {
        const QDBusMessage reply =
            iface.call(QStringLiteral("SetCurrentIM"), im);
        if (reply.type() == QDBusMessage::ReplyMessage) {
            return;
        }
    }
    QProcess::startDetached(QStringLiteral("fcitx5-remote"),
                            {QStringLiteral("-s"), im});
}

void Panel::updateZhEnButton() {
    if (!zhEnButton_) {
        return;
    }
    zhEnButton_->setText(zhEnLabel(zhEnChinese_));
    zhEnButton_->setToolTip(zhEnTooltip(zhEnChinese_));
    zhEnButton_->setStyleSheet(buttonStyle(palette_, zhEnChinese_));
}

void Panel::toggleZhEn() {
    lastClickMs_ = QDateTime::currentMSecsSinceEpoch();
    const QString im = currentInputMethod();
    if (!im.isEmpty()) {
        zhEnChinese_ = isChineseInputMethod(im);
    }
    const QString target = zhEnToggleTarget(zhEnChinese_);
    switchInputMethod(target);
    zhEnChinese_ = isChineseInputMethod(target);
    updateZhEnButton();
    QTimer::singleShot(150, this, [this] {
        const QString nowIm = currentInputMethod();
        if (nowIm.isEmpty()) {
            return;
        }
        const bool chinese = isChineseInputMethod(nowIm);
        if (chinese != zhEnChinese_) {
            zhEnChinese_ = chinese;
            updateZhEnButton();
        }
    });
}

void Panel::updatePunctuationButton() {
    if (!punctButton_) {
        return;
    }
    punctuation_ = readPunctuationEnabled(huixinConfigPath());
    punctButton_->setText(punctuationLabel(punctuation_));
    punctButton_->setToolTip(punctuationTooltip(punctuation_));
    punctButton_->setStyleSheet(buttonStyle(palette_, punctuation_));
}

void Panel::togglePunctuation() {
    lastClickMs_ = QDateTime::currentMSecsSinceEpoch();
    const QString path = huixinConfigPath();
    const bool current = readPunctuationEnabled(path);
    const bool target = !current;
    bool ok = false;
    const QString cli = toolExecutable(QStringLiteral("huixin-settings"));
    if (!cli.isEmpty()) {
        QProcess process;
        process.start(cli,
                      {QStringLiteral("set"), QStringLiteral("Punctuation"),
                       target ? QStringLiteral("true") : QStringLiteral("false")});
        if (process.waitForStarted(1500) && process.waitForFinished(2500) &&
            process.exitStatus() == QProcess::NormalExit &&
            process.exitCode() == 0) {
            ok = true;
        } else if (process.state() != QProcess::NotRunning) {
            process.kill();
            process.waitForFinished(500);
        }
    }
    if (!ok) {
        ok = writePunctuationEnabled(path, target);
    }
    if (!ok) {
        showToast(QStringLiteral("标点切换失败：写不进配置"));
        return;
    }
    reloadAddonConfig(QStringLiteral("huixin"));
    if (settings_) {
        settings_->sync();
    }
    punctuation_ = target;
    updatePunctuationButton();
    showToast(target ? QStringLiteral("中文标点：开")
                     : QStringLiteral("中文标点：关"));
}

void Panel::toggleLogoMenu() {
    lastClickMs_ = QDateTime::currentMSecsSinceEpoch();
    if (!showMenu_) {
        showMenu_ = std::make_unique<ShowMenuOverlay>();
        showMenu_->setSkin(palette_);
        showMenu_->setToggleHandler([this](const QString &key, bool on) {
            lastClickMs_ = QDateTime::currentMSecsSinceEpoch();
            if (!setToolbarShowValue(showConfig_, key, on)) {
                return;
            }
            if (settings_) {
                storeShowConfig(*settings_, showConfig_);
                settings_->sync();
            } else {
                saveToolbarShowConfig(configPath_, showConfig_);
            }
            rebuildToolbar();
        });
        showMenu_->setOpenSettingsHandler([this] {
            lastClickMs_ = QDateTime::currentMSecsSinceEpoch();
            if (showMenu_) {
                showMenu_->hide();
            }
            openSettings();
        });
        showMenu_->setOpenGithubHandler([this] {
            lastClickMs_ = QDateTime::currentMSecsSinceEpoch();
            if (showMenu_) {
                showMenu_->hide();
            }
            QDesktopServices::openUrl(
                QUrl(QString::fromLatin1(kRepositoryUrl)));
        });
    }
    if (showMenu_->isVisible()) {
        showMenu_->hide();
        return;
    }
    if (pickerOverlay_ && pickerOverlay_->isVisible()) {
        pickerOverlay_->hide();
    }
    if (keyboardOverlay_ && keyboardOverlay_->isVisible()) {
        keyboardOverlay_->hide();
    }
    if (skinPopup_ && skinPopup_->isVisible()) {
        skinPopup_->hide();
    }
    showMenu_->setCheckedStates(showConfig_);
    showMenu_->adjustSize();
    const QRect anchor =
        (logo_ && logo_->isVisible())
            ? QRect(logo_->mapToGlobal(QPoint(0, 0)), logo_->size())
            : QRect(mapToGlobal(QPoint(0, 0)), size());
    showMenu_->placeNear(anchor);
    showMenu_->show();
    showMenu_->raise();
    lastClickMs_ = QDateTime::currentMSecsSinceEpoch();
}

void Panel::toggleSkinPopup() {
    lastClickMs_ = QDateTime::currentMSecsSinceEpoch();
    if (!skinPopup_) {
        skinPopup_ = std::make_unique<SkinPopupOverlay>();
        skinPopup_->setSkin(palette_);
        skinPopup_->setSelectHandler([this](const QString &theme) {
            lastClickMs_ = QDateTime::currentMSecsSinceEpoch();
            const QString tool = toolExecutable(QStringLiteral("huixin-theme"));
            if (tool.isEmpty()) {
                showToast(QStringLiteral("找不到 huixin-theme，无法切换皮肤"));
                return;
            }
            QProcess::startDetached(
                tool, {QStringLiteral("--json"), QStringLiteral("on"), theme});
            if (skinPopup_) {
                skinPopup_->setCurrentTheme(theme);
            }
            lastClickMs_ = QDateTime::currentMSecsSinceEpoch();
        });
        skinPopup_->setOpenSettingsHandler([this] {
            lastClickMs_ = QDateTime::currentMSecsSinceEpoch();
            if (skinPopup_) {
                skinPopup_->hide();
            }
            openSettings(QStringLiteral("skin"));
        });
    }
    if (skinPopup_->isVisible()) {
        skinPopup_->hide();
        return;
    }
    if (pickerOverlay_ && pickerOverlay_->isVisible()) {
        pickerOverlay_->hide();
    }
    if (keyboardOverlay_ && keyboardOverlay_->isVisible()) {
        keyboardOverlay_->hide();
    }
    if (showMenu_ && showMenu_->isVisible()) {
        showMenu_->hide();
    }
    QString current = readConfiguredTheme(classicUiConfigPath());
    if (current.isEmpty()) {
        current = QStringLiteral("huixin");
    }
    skinPopup_->setCurrentTheme(current);
    skinPopup_->adjustSize();
    const QRect anchor =
        (skinButton_ && skinButton_->isVisible())
            ? QRect(skinButton_->mapToGlobal(QPoint(0, 0)),
                    skinButton_->size())
            : QRect(mapToGlobal(QPoint(0, 0)), size());
    skinPopup_->placeNear(anchor);
    skinPopup_->show();
    skinPopup_->raise();
    lastClickMs_ = QDateTime::currentMSecsSinceEpoch();
}

void Panel::updateFullwidthButton() {
    if (!fullwidthButton_) {
        return;
    }
    fullwidthButton_->setText(fullwidthLabel(fullwidth_));
    fullwidthButton_->setToolTip(fullwidthTooltip(fullwidth_));
    fullwidthButton_->setStyleSheet(buttonStyle(palette_, fullwidth_));
}

void Panel::updatePinyinButton() {
    if (!pinyinButton_) {
        return;
    }
    const QString scheme = readShuangpinScheme(huixinConfigPath());
    const bool enabled = shuangpinEnabled(scheme);
    if (enabled) {
        lastShuangpinScheme_ = scheme;
        if (settings_) {
            settings_->setValue(QStringLiteral("shuangpin/scheme"), scheme);
        }
    }
    pinyinButton_->setText(pinyinModeLabel(enabled));
    pinyinButton_->setToolTip(pinyinModeTooltip(enabled, scheme));
    pinyinButton_->setStyleSheet(buttonStyle(palette_, enabled));
}

void Panel::togglePinyinMode() {
    lastClickMs_ = QDateTime::currentMSecsSinceEpoch();
    const QString path = huixinConfigPath();
    const QString current = readShuangpinScheme(path);
    const QString target = toggledShuangpinScheme(current, lastShuangpinScheme_);
    const bool wasEnabled = shuangpinEnabled(current);
    bool ok = false;
    const QString cli = toolExecutable(QStringLiteral("huixin-settings"));
    if (!cli.isEmpty()) {
        QProcess process;
        process.start(cli, {QStringLiteral("set"), QStringLiteral("Shuangpin"),
                            target});
        if (process.waitForStarted(1500) && process.waitForFinished(2500) &&
            process.exitStatus() == QProcess::NormalExit &&
            process.exitCode() == 0) {
            ok = true;
        } else if (process.state() != QProcess::NotRunning) {
            process.kill();
            process.waitForFinished(500);
        }
    }
    if (!ok) {
        ok = writeShuangpinScheme(path, target);
    }
    if (!ok) {
        showToast(QStringLiteral("方案切换失败：写不进配置"));
        return;
    }
    reloadAddonConfig(QStringLiteral("huixin"));
    if (settings_) {
        settings_->sync();
    }
    updatePinyinButton();
    if (wasEnabled) {
        showToast(QStringLiteral("输入方案：全拼"));
    } else {
        showToast(QStringLiteral("输入方案：") +
                  pinyinModeName(target));
    }
}

void Panel::showContextMenu(const QPoint &globalPos) {
    if (menuOpen_) {
        return;
    }
    menuOpen_ = true;
    lastClickMs_ = QDateTime::currentMSecsSinceEpoch();
    QMenu *menu = buildPanelContextMenu(
        this, palette_,
        [this] {
            lastClickMs_ = QDateTime::currentMSecsSinceEpoch();
            hidePanel();
        },
        [] { QCoreApplication::quit(); },
        [this] {
            lastClickMs_ = QDateTime::currentMSecsSinceEpoch();
            openSettings();
        },
        [this] {
            lastClickMs_ = QDateTime::currentMSecsSinceEpoch();
            showToast(QStringLiteral("会心输入法 · ") +
                      QString::fromLatin1(kRepositoryUrl));
        },
        [this] {
            lastClickMs_ = QDateTime::currentMSecsSinceEpoch();
            QDesktopServices::openUrl(
                QUrl(QString::fromLatin1(kRepositoryUrl)));
        },
        [this] {
            lastClickMs_ = QDateTime::currentMSecsSinceEpoch();
            QTimer::singleShot(0, this, [this] { toggleLogoMenu(); });
        });
    menu->exec(globalPos);
    delete menu;
    lastClickMs_ = QDateTime::currentMSecsSinceEpoch();
    menuOpen_ = false;
}

void Panel::switchToHuixin() {
    switchInputMethod(QStringLiteral("huixin"));
}

void Panel::switchToHuixinIfNeeded() {
    const QString im = currentInputMethod();
    if (im.isEmpty() || im == QLatin1String("huixin")) {
        return;
    }
    switchToHuixin();
}

QString Panel::currentInputMethod() const {
    QDBusInterface iface(kService, kControllerPath, kControllerInterface,
                         QDBusConnection::sessionBus());
    iface.setTimeout(400);
    if (!iface.isValid()) {
        return {};
    }
    const QDBusMessage reply =
        iface.call(QStringLiteral("CurrentInputMethod"));
    if (reply.type() != QDBusMessage::ReplyMessage ||
        reply.arguments().isEmpty()) {
        return {};
    }
    return reply.arguments().first().toString();
}

void Panel::wireDbus() {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        return;
    }
    // 5.1.22 没有输入法变更信号；主路径是引擎经 socket 发 auto-show /
    // auto-hide。下面的订阅只兜底开机、fcitx5 重启与将来的接口变化。
    bus.connect(kService, QLatin1String(kControllerPath),
                QLatin1String(kControllerInterface),
                QStringLiteral("InputMethodGroupsChanged"), this,
                SLOT(onInputMethodUpdated()));
    bus.connect(kService, QLatin1String(kControllerPath),
                QStringLiteral("org.freedesktop.DBus.Properties"),
                QStringLiteral("PropertiesChanged"), this,
                SLOT(onPropertiesChanged(QString, QVariantMap, QStringList)));
    bus.connect(QStringLiteral("org.freedesktop.DBus"),
                QStringLiteral("/org/freedesktop/DBus"),
                QStringLiteral("org.freedesktop.DBus"),
                QStringLiteral("NameOwnerChanged"), this,
                SLOT(onNameOwnerChanged(QString, QString, QString)));
}

void Panel::onInputMethodUpdated() {
    const QString im = currentInputMethod();
    if (!im.isEmpty()) {
        const bool chinese = isChineseInputMethod(im);
        if (chinese != zhEnChinese_) {
            zhEnChinese_ = chinese;
            updateZhEnButton();
        }
    }
    applyAutoShow();
}

void Panel::onPropertiesChanged(const QString &, const QVariantMap &,
                                const QStringList &) {
    const QString im = currentInputMethod();
    if (!im.isEmpty()) {
        const bool chinese = isChineseInputMethod(im);
        if (chinese != zhEnChinese_) {
            zhEnChinese_ = chinese;
            updateZhEnButton();
        }
    }
    applyAutoShow();
}

void Panel::onNameOwnerChanged(const QString &name, const QString &,
                               const QString &newOwner) {
    if (name != QLatin1String(kService)) {
        return;
    }
    if (newOwner.isEmpty()) {
        if (autoShow()) {
            hidePanel();
        }
        return;
    }
    applyAutoShow();
}

bool Panel::autoShow() const {
    return settings_->value(QStringLiteral("AutoShow"), true).toBool();
}

bool Panel::hideOnEnglish() const {
    return settings_->value(QStringLiteral("HideOnEnglish"), false).toBool();
}

void Panel::applyAutoShow() {
    if (!autoShow()) {
        return;
    }
    const QString im = currentInputMethod();
    if (im.isEmpty()) {
        // fcitx5 不在，保持现状，别把一个空条子翻来翻去。
        return;
    }
    if (shouldShowForIm(im, hideOnEnglish())) {
        showPanel();
    } else if (!menuOpen_ && !popupOpen() &&
               shouldHideForIm(im, true,
                               QDateTime::currentMSecsSinceEpoch(),
                               lastClickMs_, dragging_, hideOnEnglish())) {
        hidePanel();
    }
}

void Panel::autoHideIfNeeded() {
    if (!autoShow() || dragging_ || menuOpen_ || popupOpen()) {
        return;
    }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now - lastClickMs_ < kClickGuardMs) {
        return;
    }
    const QString im = currentInputMethod();
    if (im.isEmpty()) {
        // fcitx5 不可达/查询超时，保持现状。
        return;
    }
    const bool chinese = isChineseInputMethod(im);
    if (chinese != zhEnChinese_) {
        zhEnChinese_ = chinese;
        updateZhEnButton();
    }
    // 切到英文键盘/拼音英文态时保持显示；其它输入法才收起。
    if (shouldShowForIm(im, hideOnEnglish())) {
        return;
    }
    hidePanel();
}

void Panel::applyInitial(Mode mode) {
    const bool stored =
        settings_->value(QStringLiteral("visible"), true).toBool();
    switch (mode) {
    case Mode::Show:
        showPanel();
        break;
    case Mode::Hide:
        hidePanel();
        break;
    case Mode::Toggle:
        togglePanel();
        break;
    case Mode::Autostart: {
        if (!autoShow()) {
            stored ? showPanel() : hidePanel();
            break;
        }
        const QString im = currentInputMethod();
        // 开机时没有 fcitx5 就先藏着，等 NameOwnerChanged 再说。
        if (!im.isEmpty() && shouldShowForIm(im, hideOnEnglish())) {
            showPanel();
        } else {
            hidePanel();
        }
        break;
    }
    case Mode::ResetPosition:
        resetPosition();
        break;
    case Mode::Selftest:
    case Mode::Run:
    default:
        // 无参数启动把窗口呼出来；存下的 visible 只给 autostart 参考。
        showPanel();
        break;
    }
}

void Panel::showPanel() {
    if (!positionOnScreen(pos())) {
        restorePosition();
    }
    show();
    raise();
    saveVisible(true);
}

void Panel::hidePanel() {
    hidePopovers();
    hide();
    saveVisible(false);
}

void Panel::togglePanel() {
    if (isVisible()) {
        hidePanel();
    } else {
        showPanel();
    }
}

void Panel::resetPosition() {
    move(defaultPosition());
    savePosition();
    showPanel();
}

void Panel::applyAltMessage(const QString &payload) {
    if (altOverlay_) {
        altOverlay_->applyMessage(payload);
    }
}

void Panel::onAltPick(int index) {
    // 点击后沿用 lastClickMs_ 防隐藏：条与浮层都不被自动收起。
    lastClickMs_ = QDateTime::currentMSecsSinceEpoch();
    sendAltPick(index);
}

void Panel::handleCommand(const QString &command) {
    const QString cmd = command.trimmed();
    if (cmd == QLatin1String("alt") || cmd.startsWith(QLatin1String("alt "))) {
        applyAltMessage(cmd.mid(3).trimmed());
        return;
    }
    if (cmd.startsWith(QLatin1Char('{'))) {
        applyAltMessage(cmd);
        return;
    }
    if (cmd == QLatin1String("auto-show")) {
        // 插件刚切到会心：顺手问一次当前全角状态。
        sendFullwidthQuery();
        if (!zhEnChinese_) {
            zhEnChinese_ = true;
            updateZhEnButton();
        }
        if (autoShow()) {
            showPanel();
        }
    } else if (cmd == QLatin1String("fullwidth_state") ||
               cmd.startsWith(QLatin1String("fullwidth_state "))) {
        const QString value =
            cmd.mid(QStringLiteral("fullwidth_state").size()).trimmed();
        if (value == QLatin1String("0") || value == QLatin1String("1")) {
            const bool full = value == QLatin1String("1");
            if (full != fullwidth_) {
                fullwidth_ = full;
                updateFullwidthButton();
            }
        }
    } else if (cmd == QLatin1String("auto-hide")) {
        if (autoShow()) {
            const qint64 now = QDateTime::currentMSecsSinceEpoch();
            if (!dragging_ && !menuOpen_ && !popupOpen() &&
                now - lastClickMs_ >= kClickGuardMs) {
                // 等切换落定再查当前输入法，英文态不收起。
                QTimer::singleShot(80, this, [this] { autoHideIfNeeded(); });
            }
        }
    } else if (cmd == QLatin1String("toggle")) {
        // 显式命令不受 AutoShow 限制。
        togglePanel();
    } else if (cmd == QLatin1String("show")) {
        showPanel();
    } else if (cmd == QLatin1String("hide")) {
        hidePanel();
    } else if (cmd == QLatin1String("reset-position")) {
        resetPosition();
    }
}

bool Panel::startServer() {
    const QString socketPath = panelSocketPath();
    QDir().mkpath(QFileInfo(socketPath).absolutePath());
    if (!makeUnixListener(socketPath, serverFd_)) {
        return false;
    }
    serverNotifier_ = new QSocketNotifier(serverFd_, QSocketNotifier::Read, this);
    connect(serverNotifier_, &QSocketNotifier::activated, this,
            &Panel::onNewConnection);
    // 面板先起来时插件可能已经在跑，主动问一次全角状态。
    sendFullwidthQuery();
    return true;
}

void Panel::onNewConnection() {
    for (;;) {
        const int client = ::accept(serverFd_, nullptr, nullptr);
        if (client < 0) {
            break;
        }
        ::fcntl(client, F_SETFD, FD_CLOEXEC);
        // 客户端连上立刻写一行。给读一个很短的上限，拿全一行再处理；
        // 对端不发数据时最多等这么久，不阻塞界面。
        timeval timeout{};
        timeout.tv_sec = 0;
        timeout.tv_usec = 200 * 1000;
        ::setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &timeout,
                     sizeof(timeout));
        std::string line;
        char buffer[4096];
        while (line.size() < 65536) {
            const ssize_t n = ::read(client, buffer, sizeof(buffer));
            if (n <= 0) {
                break;
            }
            line.append(buffer, static_cast<std::size_t>(n));
            if (line.find('\n') != std::string::npos) {
                break;
            }
        }
        ::close(client);
        if (line.empty()) {
            continue;
        }
        handleCommand(QString::fromUtf8(line.data(),
                                        static_cast<int>(line.size())));
    }
}

void Panel::paintEvent(QPaintEvent *) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(Qt::NoPen);
    painter.setBrush(palette_.background);
    painter.drawRoundedRect(rect(), 14, 14);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(palette_.border, 1));
    painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5),
                            14, 14);
}

void Panel::contextMenuEvent(QContextMenuEvent *event) {
    lastClickMs_ = QDateTime::currentMSecsSinceEpoch();
    showContextMenu(event->globalPos());
    event->accept();
}

void Panel::mousePressEvent(QMouseEvent *event) {
    lastClickMs_ = QDateTime::currentMSecsSinceEpoch();
    if (event->button() == Qt::LeftButton) {
        logoPress_ = logo_ && childAt(event->pos()) == logo_;
        logoPressGlobal_ = event->globalPos();
        dragging_ = true;
        dragOffset_ = event->globalPos() - frameGeometry().topLeft();
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void Panel::mouseMoveEvent(QMouseEvent *event) {
    if (dragging_ && event->buttons().testFlag(Qt::LeftButton)) {
        move(event->globalPos() - dragOffset_);
        event->accept();
        return;
    }
    QWidget::mouseMoveEvent(event);
}

void Panel::mouseReleaseEvent(QMouseEvent *event) {
    if (dragging_ && event->button() == Qt::LeftButton) {
        const bool wasLogoPress = logoPress_;
        logoPress_ = false;
        const int moved =
            (event->globalPos() - logoPressGlobal_).manhattanLength();
        dragging_ = false;
        savePosition();
        if (wasLogoPress && moved <= QApplication::startDragDistance()) {
            lastClickMs_ = QDateTime::currentMSecsSinceEpoch();
            toggleLogoMenu();
        }
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void Panel::showToast(const QString &text) {
    if (!toast_ || !toastTimer_) {
        return;
    }
    toast_->setText(text);
    toast_->show();
    relayout();
    toastTimer_->start(kToastMs);
}

void Panel::clearToast() {
    if (!toast_) {
        return;
    }
    toast_->hide();
    relayout();
}

void Panel::relayout() {
    // 面板要随反馈行增高/收回。setFixedSize 会把尺寸钉住，
    // 先松到 qwidget 的默认上下限，再按 sizeHint 重新钉。
    setMinimumSize(0, 0);
    setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    adjustSize();
    setFixedSize(sizeHint());
}

QPoint Panel::defaultPosition() const {
    QScreen *screen = QGuiApplication::primaryScreen();
    if (!screen) {
        return QPoint(0, 0);
    }
    const QRect available = screen->availableGeometry();
    return QPoint(available.right() - width() - 24,
                  available.bottom() - height() - 24);
}

bool Panel::positionOnScreen(const QPoint &pos) const {
    const QRect box(pos, size());
    for (QScreen *screen : QGuiApplication::screens()) {
        if (screen->availableGeometry().intersects(box)) {
            return true;
        }
    }
    return false;
}

void Panel::restorePosition() {
    if (!settings_) {
        return;
    }
    const bool hasX = settings_->contains(QStringLiteral("pos/x"));
    const bool hasY = settings_->contains(QStringLiteral("pos/y"));
    const QPoint saved(settings_->value(QStringLiteral("pos/x"), 0).toInt(),
                       settings_->value(QStringLiteral("pos/y"), 0).toInt());
    if (hasX && hasY && positionOnScreen(saved)) {
        move(saved);
    } else {
        move(defaultPosition());
    }
}

void Panel::savePosition() {
    if (!settings_) {
        return;
    }
    settings_->setValue(QStringLiteral("pos/x"), pos().x());
    settings_->setValue(QStringLiteral("pos/y"), pos().y());
    settings_->sync();
}

void Panel::saveVisible(bool visible) {
    if (!settings_) {
        return;
    }
    settings_->setValue(QStringLiteral("visible"), visible);
    settings_->sync();
}

namespace {

bool selftestConfig() {
    QTemporaryDir dir;
    if (!dir.isValid()) {
        return false;
    }
    const QString path = dir.filePath(QStringLiteral("panel.conf"));
    {
        QSettings settings(path, QSettings::IniFormat);
        settings.setValue(QStringLiteral("pos/x"), 123);
        settings.setValue(QStringLiteral("pos/y"), 456);
        settings.setValue(QStringLiteral("visible"), false);
        settings.setValue(QStringLiteral("AutoShow"), true);
        settings.sync();
        if (settings.status() != QSettings::NoError) {
            return false;
        }
    }
    if (!QFileInfo::exists(path) || QFileInfo(path).size() <= 0) {
        return false;
    }
    QSettings settings(path, QSettings::IniFormat);
    return settings.value(QStringLiteral("pos/x")).toInt() == 123 &&
           settings.value(QStringLiteral("pos/y")).toInt() == 456 &&
           !settings.value(QStringLiteral("visible"), true).toBool() &&
           settings.value(QStringLiteral("AutoShow"), false).toBool();
}

bool selftestLock() {
    QTemporaryDir dir;
    if (!dir.isValid()) {
        return false;
    }
    const QString path = dir.filePath(QStringLiteral("panel.lock"));
    const bool idleAbsent = !panelRunning(path) && !QFileInfo::exists(path);
    QLockFile first(path);
    if (!first.tryLock(0)) {
        return false;
    }
    QLockFile second(path);
    const bool blocked = !second.tryLock(0);
    const bool runningWhileHeld = panelRunning(path);
    first.unlock();
    const bool idleAfterUnlock = !panelRunning(path);
    QLockFile third(path);
    const bool reusable = third.tryLock(0);
    third.unlock();
    return idleAbsent && blocked && runningWhileHeld && idleAfterUnlock &&
           reusable;
}

QString selftestDbus() {
    const QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        return QStringLiteral("na");
    }
    QDBusInterface iface(kService, kControllerPath, kControllerInterface, bus);
    iface.setTimeout(500);
    if (!iface.isValid()) {
        return QStringLiteral("na");
    }
    const QDBusMessage reply =
        iface.call(QStringLiteral("CurrentInputMethod"));
    if (reply.type() != QDBusMessage::ReplyMessage ||
        reply.arguments().isEmpty() ||
        reply.arguments().first().toString().isEmpty()) {
        return QStringLiteral("na");
    }
    return QStringLiteral("ok");
}

bool selftestMap() {
    const auto &specs = Panel::buttonSpecs();
    if (specs.size() != 6) {
        return false;
    }
    const QSet<QString> expected = {
        QStringLiteral("huixin-settings"),
        QStringLiteral("huixin-symbols"),
        QStringLiteral("huixin-emoji"),
        QStringLiteral("huixin-fullwidth"),
        QStringLiteral("huixin-vkeyboard"),
        QStringLiteral("huixin-hide"),
    };
    QSet<QString> actions;
    QSet<QString> labels;
    for (const auto &spec : specs) {
        const QString action = QString::fromLatin1(spec.action);
        const QString label = QString::fromUtf8(spec.label);
        if (label.isEmpty() || !expected.contains(action)) {
            return false;
        }
        actions.insert(action);
        labels.insert(label);
    }
    return actions == expected && labels.size() == 6 &&
           specs[4].action == QLatin1String("huixin-settings") &&
           specs[5].action == QLatin1String("huixin-hide");
}

bool selftestIcons() {
    if (kIconButtonWidth != 36 || kIconButtonHeight != 30) {
        return false;
    }
    const auto &specs = Panel::buttonSpecs();
    if (specs.size() != 6) {
        return false;
    }
    QSet<QString> glyphs;
    for (const auto &spec : specs) {
        const QString label = QString::fromUtf8(spec.label);
        const QString action = QString::fromLatin1(spec.action);
        const QString tooltip = buttonTooltip(action);
        if (label.isEmpty() || tooltip.isEmpty() ||
            glyphs.contains(label)) {
            return false;
        }
        glyphs.insert(label);
        if (action != QLatin1String("huixin-fullwidth") &&
            tooltip == fullwidthTooltip(false)) {
            return false;
        }
    }
    return QString::fromUtf8(specs[0].label) == QStringLiteral("§") &&
           QString::fromUtf8(specs[1].label) == QStringLiteral("☺") &&
           QString::fromUtf8(specs[2].label) == fullwidthLabel(false) &&
           QString::fromUtf8(specs[3].label) == QStringLiteral("⌨") &&
           QString::fromUtf8(specs[4].label) == QStringLiteral("⚙") &&
           QString::fromUtf8(specs[5].label) == QStringLiteral("×");
}

bool selftestFullwidthToggle() {
    if (fullwidthLabel(false) != QStringLiteral("☾") ||
        fullwidthLabel(true) != QStringLiteral("☀") ||
        fullwidthLabel(false) == fullwidthLabel(true)) {
        return false;
    }
    if (fullwidthTooltip(false) == fullwidthTooltip(true) ||
        fullwidthTooltip(false).isEmpty()) {
        return false;
    }
    bool state = false;
    state = toggleFullwidth(state);
    const bool once = state;
    state = toggleFullwidth(state);
    return once && !state;
}

bool selftestFullwidthIcon() {
    const auto &specs = Panel::buttonSpecs();
    return fullwidthLabel(false) == QStringLiteral("☾") &&
           fullwidthLabel(true) == QStringLiteral("☀") &&
           fullwidthLabel(false) != fullwidthLabel(true) &&
           specs.size() > 2 &&
           QString::fromUtf8(specs[2].action) ==
               QLatin1String("huixin-fullwidth") &&
           QString::fromUtf8(specs[2].label) == fullwidthLabel(false);
}

bool selftestPinyinToggle() {
    if (pinyinModeLabel(false) != QStringLiteral("全") ||
        pinyinModeLabel(true) != QStringLiteral("双") ||
        pinyinModeLabel(false) == pinyinModeLabel(true)) {
        return false;
    }
    if (toggledShuangpinScheme(QStringLiteral("none"),
                               QStringLiteral("ms")) !=
            QStringLiteral("ms") ||
        toggledShuangpinScheme(QStringLiteral("flypy"),
                               QStringLiteral("flypy")) !=
            QStringLiteral("none") ||
        toggledShuangpinScheme(QStringLiteral("none"),
                               QStringLiteral("bad")) !=
            QStringLiteral("flypy")) {
        return false;
    }
    QTemporaryDir dir;
    if (!dir.isValid()) {
        return false;
    }
    const QString path = dir.filePath(QStringLiteral("huixin.conf"));
    if (!writeShuangpinScheme(path, QStringLiteral("ms")) ||
        readShuangpinScheme(path) != QStringLiteral("ms") ||
        !writeShuangpinScheme(path, QStringLiteral("none")) ||
        readShuangpinScheme(path) != QStringLiteral("none") ||
        writeShuangpinScheme(path, QStringLiteral("bogus"))) {
        return false;
    }
    return pinyinModeTooltip(true, QStringLiteral("flypy")).contains(
               QStringLiteral("小鹤")) &&
           pinyinModeTooltip(false, QStringLiteral("none")).contains(
               QStringLiteral("全拼"));
}

bool selftestContextMenu() {
    std::unique_ptr<QMenu> menu(buildPanelContextMenu(
        nullptr, skinPaletteForTheme(QStringLiteral("huixin")),
        [] {}, [] {}, [] {}, [] {}, [] {}, [] {}));
    if (!menu || !menu->testAttribute(Qt::WA_ShowWithoutActivating) ||
        menu->styleSheet().isEmpty()) {
        return false;
    }
    QStringList texts;
    for (QAction *action : menu->actions()) {
        if (action && !action->isSeparator() && !action->text().isEmpty()) {
            texts << action->text();
        }
    }
    if (texts.size() < 3) {
        return false;
    }
    bool hasHide = false;
    bool hasClose = false;
    bool hasAbout = false;
    bool hasSettings = false;
    bool hasGithub = false;
    bool hasToolbar = false;
    for (const QString &text : texts) {
        hasHide = hasHide || text.contains(QStringLiteral("隐藏"));
        hasClose = hasClose || text.contains(QStringLiteral("关闭"));
        hasAbout = hasAbout || text.contains(QStringLiteral("关于"));
        hasSettings = hasSettings || text.contains(QStringLiteral("设置"));
        hasGithub = hasGithub || text.contains(QStringLiteral("GitHub"));
        hasToolbar = hasToolbar || text.contains(QStringLiteral("工具栏"));
    }
    return hasHide && hasClose && hasAbout && hasSettings && hasGithub &&
           hasToolbar;
}

bool selftestPhrasesGui() {
    // 已安装时在 PATH；从构建目录直接跑时在可执行文件旁边。
    // 自检不建 QCoreApplication，用 /proc/self/exe 找自身位置。
    const QFileInfo selfExe(QStringLiteral("/proc/self/exe"));
    if (selfExe.exists()) {
        const QString target = selfExe.canonicalFilePath();
        if (!target.isEmpty()) {
            const QString sibling =
                QFileInfo(target).absolutePath() +
                QStringLiteral("/huixin-phrases-gui");
            if (QFileInfo(sibling).isExecutable()) {
                return true;
            }
        }
    }
    return !QStandardPaths::findExecutable(
                QStringLiteral("huixin-phrases-gui"))
                .isEmpty();
}

bool selftestThemeMenu() {
    const auto &entries = skinMenuEntries();
    if (entries.size() != 6) {
        return false;
    }
    const QSet<QString> expectedThemes = {
        QStringLiteral("huixin"),
        QStringLiteral("huixin-ink"),
        QStringLiteral("huixin-ivory"),
        QStringLiteral("huixin-contrast"),
        QStringLiteral("huixin-fresh"),
        QStringLiteral("huixin-neon"),
    };
    QSet<QString> themes;
    QSet<QString> labels;
    for (const auto &entry : entries) {
        const QString theme = QString::fromLatin1(entry.theme);
        const QString label = QString::fromUtf8(entry.label);
        if (theme.isEmpty() || label.isEmpty()) {
            return false;
        }
        themes.insert(theme);
        labels.insert(label);
    }
    return themes == expectedThemes && labels.size() == 6;
}

bool selftestSkinFollow() {
    // 六套主题名都能映射到一份配色。
    const SkinPalette huixin = skinPaletteForTheme(QStringLiteral("huixin"));
    const SkinPalette ink = skinPaletteForTheme(QStringLiteral("huixin-ink"));
    const SkinPalette ivory =
        skinPaletteForTheme(QStringLiteral("huixin-ivory"));
    const SkinPalette contrast =
        skinPaletteForTheme(QStringLiteral("huixin-contrast"));
    const SkinPalette fresh =
        skinPaletteForTheme(QStringLiteral("huixin-fresh"));
    const SkinPalette neon =
        skinPaletteForTheme(QStringLiteral("huixin-neon"));
    if (huixin.isFallback || ink.isFallback || ivory.isFallback ||
        contrast.isFallback || fresh.isFallback || neon.isFallback) {
        return false;
    }
    if (huixin.background != QColor(QStringLiteral("#F4EEE2")) ||
        huixin.text != QColor(QStringLiteral("#1C2430")) ||
        !huixin.lightBackground) {
        return false;
    }
    if (ink.background != QColor(QStringLiteral("#1C2027")) ||
        ink.text != QColor(QStringLiteral("#E8E3D9")) ||
        ink.lightBackground) {
        return false;
    }
    if (ivory.background != QColor(QStringLiteral("#FAF7F0")) ||
        ivory.text != QColor(QStringLiteral("#2B3442")) ||
        !ivory.lightBackground) {
        return false;
    }
    if (fresh.background != QColor(QStringLiteral("#F7FBFF")) ||
        fresh.text != QColor(QStringLiteral("#1B3A5C")) ||
        fresh.accent != QColor(QStringLiteral("#1F6FD0")) ||
        !fresh.lightBackground) {
        return false;
    }
    if (neon.background != QColor(QStringLiteral("#0B1020")) ||
        neon.text != QColor(QStringLiteral("#C9D6F2")) ||
        neon.accent != QColor(QStringLiteral("#2CF2FF")) ||
        neon.buttonHover != QColor(44, 242, 255, 36) ||
        neon.lightBackground) {
        return false;
    }
    // 高对比主题从 theme.conf 读背景与文字色，不是写死的。
    if (contrast.background != QColor(QStringLiteral("#000000")) ||
        contrast.text != QColor(QStringLiteral("#FFFFFF")) ||
        contrast.lightBackground) {
        return false;
    }
    // 未知主题或读不到主题名时回落深色，不崩。
    const SkinPalette fallback =
        skinPaletteForTheme(QStringLiteral("no-such-theme"));
    const SkinPalette empty = skinPaletteForTheme(QString());
    if (!fallback.isFallback || !empty.isFallback ||
        fallback.background != empty.background) {
        return false;
    }
    // 只读 classicui.conf 的顶层 Theme=，不管段内同名键。
    QTemporaryDir dir;
    if (!dir.isValid()) {
        return false;
    }
    const QString path = dir.filePath(QStringLiteral("classicui.conf"));
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        return false;
    }
    file.write("Theme=huixin-ink\nFont=Sans Bold 10\n\n[General]\n"
               "Theme=huixin-ivory\n");
    file.close();
    if (readConfiguredTheme(path) != QLatin1String("huixin-ink")) {
        return false;
    }
    return readConfiguredTheme(dir.filePath(QStringLiteral("missing.conf")))
               .isEmpty();
}

bool selftestNoAcceptFocus() {
    const Qt::WindowFlags flags = panelWindowFlags();
    return flags.testFlag(Qt::WindowDoesNotAcceptFocus) &&
           flags.testFlag(Qt::FramelessWindowHint) &&
           flags.testFlag(Qt::Tool) &&
           flags.testFlag(Qt::WindowStaysOnTopHint);
}

bool selftestLogo() {
    // 无色剪影资源在，透明底黑图；运行时按主题填色。
    const QImage source = monoLogoSource();
    if (source.isNull() ||
        !QFile::exists(QString::fromLatin1(kMonoLogoHiResource)) ||
        !QFile::exists(QString::fromLatin1(kMonoLogoResource))) {
        return false;
    }
    bool hasOpaque = false;
    for (int y = 0; y < source.height() && !hasOpaque; ++y) {
        for (int x = 0; x < source.width(); ++x) {
            if (source.pixelColor(x, y).alpha() > 0) {
                hasOpaque = true;
                break;
            }
        }
    }
    if (!hasOpaque) {
        return false;
    }
    return QUrl(QString::fromLatin1(kRepositoryUrl)) ==
           QUrl(QStringLiteral("https://github.com/Antruly/huixin-ime"));
}

bool selftestLogoTint() {
    const QColor lightTint = logoColorForTheme(QStringLiteral("huixin"));
    const QColor inkTint = logoColorForTheme(QStringLiteral("huixin-ink"));
    const QColor neonTint = logoColorForTheme(QStringLiteral("huixin-neon"));
    const QColor contrastTint =
        logoColorForTheme(QStringLiteral("huixin-contrast"));
    if (lightTint != QColor(QStringLiteral("#1C2430")) ||
        inkTint != QColor(QStringLiteral("#E8E3D9")) ||
        neonTint != QColor(QStringLiteral("#2CF2FF")) ||
        contrastTint != QColor(QStringLiteral("#FFFFFF"))) {
        return false;
    }
    if (lightTint == inkTint || lightTint == neonTint) {
        return false;
    }
    const QImage one = logoTintedImage(lightTint, 1.0);
    const QImage two = logoTintedImage(inkTint, 2.0);
    if (one.isNull() || two.isNull() || one.size() != QSize(24, 24) ||
        two.size() != QSize(48, 48)) {
        return false;
    }
    // 填色后不透明像素的 RGB 都是主题色，透明像素保持透明。
    bool sawOpaque = false;
    bool sawTransparent = false;
    for (int y = 0; y < one.height(); ++y) {
        for (int x = 0; x < one.width(); ++x) {
            const QColor c = one.pixelColor(x, y);
            if (c.alpha() == 0) {
                sawTransparent = true;
            } else if (c.alpha() == 255) {
                sawOpaque = true;
                if (c.red() != lightTint.red() ||
                    c.green() != lightTint.green() ||
                    c.blue() != lightTint.blue()) {
                    return false;
                }
            }
        }
    }
    bool twoOpaque = false;
    for (int y = 0; y < two.height() && !twoOpaque; ++y) {
        for (int x = 0; x < two.width(); ++x) {
            const QColor c = two.pixelColor(x, y);
            if (c.alpha() == 255) {
                twoOpaque = true;
                if (c.red() != inkTint.red() ||
                    c.green() != inkTint.green() ||
                    c.blue() != inkTint.blue()) {
                    return false;
                }
                break;
            }
        }
    }
    return sawOpaque && sawTransparent && twoOpaque;
}
bool altOverlayChecks() {
    AltOverlay overlay;
    const Qt::WindowFlags flags = overlay.windowFlags();
    if (!flags.testFlag(Qt::FramelessWindowHint) ||
        !flags.testFlag(Qt::WindowDoesNotAcceptFocus) ||
        !overlay.testAttribute(Qt::WA_ShowWithoutActivating) ||
        overlay.focusPolicy() != Qt::NoFocus) {
        return false;
    }
    QScreen *screen = QGuiApplication::primaryScreen();
    if (!screen) {
        return false;
    }
    const QRect available = screen->availableGeometry();
    const QRect caret(available.x() + 40, available.y() + 300, 2, 18);
    const QString visibleMessage =
        QStringLiteral(
            "{\"keys\":\"jian\",\"preedit\":\"jian⌥\",\"items\":["
            "{\"i\":1,\"text\":\"吉安\",\"label\":\"⌥1\"},"
            "{\"i\":2,\"text\":\"济南\",\"label\":\"⌥2\"}],"
            "\"caret\":{\"x\":%1,\"y\":%2,\"w\":%3,\"h\":%4},"
            "\"visible\":true}")
            .arg(caret.x())
            .arg(caret.y())
            .arg(caret.width())
            .arg(caret.height());
    if (!overlay.applyMessage(visibleMessage)) {
        return false;
    }
    if (!overlay.isVisible() || overlay.itemCount() != 2) {
        return false;
    }
    // 浮层在光标上方 8px。
    if (overlay.y() + overlay.height() != caret.y() - 8) {
        return false;
    }
    // 点第 2 项回调 k=2，点击后浮层不消失。
    int picked = 0;
    overlay.setPickHandler([&picked](int index) { picked = index; });
    const QPoint rowCenter = overlay.rowRect(1).center();
    QMouseEvent press(QEvent::MouseButtonPress, QPointF(rowCenter),
                      QPointF(overlay.mapToGlobal(rowCenter)), Qt::LeftButton,
                      Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(&overlay, &press);
    if (picked != 2 || !overlay.isVisible()) {
        return false;
    }
    // visible:false 立即隐藏。
    if (!overlay.applyMessage(QStringLiteral(
            "{\"keys\":\"\",\"preedit\":\"\",\"items\":[],"
            "\"caret\":{\"x\":0,\"y\":0,\"w\":0,\"h\":0},"
            "\"visible\":false}"))) {
        return false;
    }
    if (overlay.isVisible() || overlay.itemCount() != 0) {
        return false;
    }
    // 候选清空也隐藏。
    if (!overlay.applyMessage(QStringLiteral(
            "{\"keys\":\"jian\",\"preedit\":\"jian⌥\",\"items\":[],"
            "\"caret\":{\"x\":0,\"y\":0,\"w\":0,\"h\":0},"
            "\"visible\":true}"))) {
        return false;
    }
    if (overlay.isVisible()) {
        return false;
    }
    // 拿不到光标坐标：贴屏幕底部居中。
    if (!overlay.applyMessage(QStringLiteral(
            "{\"keys\":\"jian\",\"preedit\":\"jian⌥\",\"items\":["
            "{\"i\":1,\"text\":\"吉安\",\"label\":\"⌥1\"}],"
            "\"caret\":{\"x\":0,\"y\":0,\"w\":0,\"h\":0},"
            "\"visible\":true}"))) {
        return false;
    }
    if (!overlay.isVisible() || overlay.itemCount() != 1) {
        return false;
    }
    const int expectedX =
        available.x() + (available.width() - overlay.width()) / 2;
    const int expectedY = std::max(
        available.y(),
        available.y() + available.height() - overlay.height() - 24);
    if (overlay.x() != expectedX || overlay.y() != expectedY) {
        return false;
    }
    // 坏消息不崩、不显示。
    overlay.hideOverlay();
    if (overlay.applyMessage(QStringLiteral("not json"))) {
        return false;
    }
    if (overlay.isVisible()) {
        return false;
    }
    return true;
}

void clickAt(QWidget *widget, const QPoint &pos) {
    QMouseEvent press(QEvent::MouseButtonPress, QPointF(pos),
                      QPointF(widget->mapToGlobal(pos)), Qt::LeftButton,
                      Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(widget, &press);
}

bool overlayNoFocus(const OverlayWindow &window) {
    const Qt::WindowFlags flags = window.windowFlags();
    return flags.testFlag(Qt::FramelessWindowHint) &&
           flags.testFlag(Qt::Tool) &&
           flags.testFlag(Qt::WindowStaysOnTopHint) &&
           flags.testFlag(Qt::WindowDoesNotAcceptFocus) &&
           window.testAttribute(Qt::WA_ShowWithoutActivating) &&
           window.focusPolicy() == Qt::NoFocus;
}

bool emojiGridChecks() {
    PickerOverlay picker;
    if (!overlayNoFocus(picker) || picker.emojiCount() <= 0) {
        return false;
    }
    QString committed;
    picker.setCommitHandler(
        [&committed](const QString &text) { committed = text; });
    picker.setKind(PickerOverlay::Kind::Emoji);
    picker.setCurrentTab(0);
    picker.setPage(0);
    if (picker.pageSize() < 24 || picker.pageSize() > 30 ||
        picker.pageItemCount() < 24) {
        return false;
    }
    const QString first = picker.itemText(0);
    clickAt(&picker, picker.cellRect(0).center());
    if (committed != first || first.isEmpty()) {
        return false;
    }
    // 翻页：下一页 → 第 2 页，上一页回第 1 页。
    if (picker.pageCount() > 1) {
        clickAt(&picker, picker.nextRect().center());
        if (picker.currentPage() != 1) {
            return false;
        }
        clickAt(&picker, picker.prevRect().center());
        if (picker.currentPage() != 0) {
            return false;
        }
    }
    // 符号选择器走同一张网格：数据读入且点选回调拿到符号。
    picker.setKind(PickerOverlay::Kind::Symbols);
    if (picker.symbolCount() <= 0 || picker.pageSize() < 24 ||
        picker.itemText(0).isEmpty()) {
        return false;
    }
    committed.clear();
    clickAt(&picker, picker.cellRect(0).center());
    if (committed != picker.itemText(0)) {
        return false;
    }
    // 协议行：commit / key 的 JSON 形态。
    return commitProtocolLine(QStringLiteral("😊")).startsWith(
               QByteArray("commit {\"text\":\"😊\"}")) &&
           keyProtocolLine(QStringLiteral("BackSpace")) ==
               QByteArray("key {\"sym\":\"BackSpace\"}");
}

bool kaomojiChecks() {
    PickerOverlay picker;
    if (!overlayNoFocus(picker) || picker.kaomojiCount() < 80) {
        return false;
    }
    QString committed;
    picker.setCommitHandler(
        [&committed](const QString &text) { committed = text; });
    picker.setKind(PickerOverlay::Kind::Emoji);
    // 切到「颜文字」Tab。
    clickAt(&picker, picker.tabRect(1).center());
    if (picker.currentTab() != 1 || picker.pageSize() < 24 ||
        picker.pageSize() > 30 || picker.pageItemCount() < 24) {
        return false;
    }
    const QString first = picker.itemText(0);
    clickAt(&picker, picker.cellRect(0).center());
    if (first.isEmpty() || committed != first) {
        return false;
    }
    if (picker.pageCount() > 1) {
        clickAt(&picker, picker.nextRect().center());
        if (picker.currentPage() != 1) {
            return false;
        }
    }
    // 切回表情 Tab。
    clickAt(&picker, picker.tabRect(0).center());
    return picker.currentTab() == 0 && picker.emojiCount() > 0;
}

bool userEmojiChecks() {
    QTemporaryDir dir;
    if (!dir.isValid()) {
        return false;
    }
    const QString root = dir.path() + QStringLiteral("/huixin");
    if (!QDir().mkpath(root)) {
        return false;
    }
    const auto write = [&root](const QString &name, const QByteArray &content) {
        QFile file(root + QLatin1Char('/') + name);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
            return false;
        }
        return file.write(content) == content.size();
    };
    if (!write(QStringLiteral("emoji-user.tsv"),
               "usertest\t🦄\t自测\n") ||
        !write(QStringLiteral("symbols-user.tsv"),
               "usym\t★\t用户符号\n") ||
        !write(QStringLiteral("kaomoji-user.tsv"), "自定义\t(o_o)\n")) {
        return false;
    }
    const bool hadConfig = qEnvironmentVariableIsSet("XDG_CONFIG_HOME");
    const QByteArray oldConfig = qgetenv("XDG_CONFIG_HOME");
    qputenv("XDG_CONFIG_HOME", dir.path().toLocal8Bit());
    bool ok = false;
    {
        PickerOverlay picker;
        picker.setKind(PickerOverlay::Kind::Emoji);
        picker.setCurrentTab(0);
        ok = picker.emojiCount() > 0 &&
             picker.itemText(0) == QStringLiteral("🦄");
        picker.setCurrentTab(1);
        ok = ok && picker.kaomojiCount() > 0 &&
             picker.itemText(0) == QStringLiteral("(o_o)");
        picker.setKind(PickerOverlay::Kind::Symbols);
        picker.setPage(0);
        ok = ok && picker.symbolCount() > 0 &&
             picker.itemText(0) == QStringLiteral("★");
    }
    if (hadConfig) {
        qputenv("XDG_CONFIG_HOME", oldConfig);
    } else {
        qunsetenv("XDG_CONFIG_HOME");
    }
    return ok;
}

bool writeFileBytes(const QString &path, const QByteArray &content) {
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    return file.write(content) == content.size();
}

QByteArray readFileBytes(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return file.readAll();
}

int findItemOnPage(const PickerOverlay &picker, const QString &text) {
    const int count = picker.pageItemCount();
    for (int i = 0; i < count; ++i) {
        if (picker.itemText(i) == text) {
            return i;
        }
    }
    return -1;
}

bool findItemOnAnyPage(PickerOverlay &picker, const QString &text, int &page,
                       int &index, bool &fromUser) {
    const int originalPage = picker.currentPage();
    bool found = false;
    for (int p = 0; p < picker.pageCount() && !found; ++p) {
        picker.setPage(p);
        for (int i = 0; i < picker.pageItemCount(); ++i) {
            if (picker.itemText(i) == text) {
                page = p;
                index = i;
                fromUser = picker.itemFromUser(i);
                found = true;
                break;
            }
        }
    }
    picker.setPage(originalPage);
    return found;
}

bool findNonUserOnAnyPage(PickerOverlay &picker, int &page, int &index) {
    const int originalPage = picker.currentPage();
    bool found = false;
    for (int p = 0; p < picker.pageCount() && !found; ++p) {
        picker.setPage(p);
        for (int i = 0; i < picker.pageItemCount(); ++i) {
            if (!picker.itemText(i).isEmpty() && !picker.itemFromUser(i)) {
                page = p;
                index = i;
                found = true;
                break;
            }
        }
    }
    picker.setPage(originalPage);
    return found;
}

QAction *findMenuAction(QMenu *menu, const QString &text) {
    for (QAction *action : menu->actions()) {
        if (action && !action->isSeparator() && action->text() == text) {
            return action;
        }
    }
    return nullptr;
}

bool customRemoveChecks() {
    QTemporaryDir dir;
    if (!dir.isValid()) {
        return false;
    }
    const QString root = dir.path() + QStringLiteral("/huixin");
    if (!QDir().mkpath(root)) {
        return false;
    }
    const QString emojiPath = root + QStringLiteral("/emoji-user.tsv");
    const QString symbolsPath = root + QStringLiteral("/symbols-user.tsv");
    const QString kaomojiPath = root + QStringLiteral("/kaomoji-user.tsv");

    const QStringList systemEmojiItems =
        loadEmojiItems(findDataFile(QStringLiteral("emoji.tsv")));
    if (systemEmojiItems.isEmpty() || systemEmojiItems.at(0).isEmpty()) {
        return false;
    }
    const QString systemEmoji = systemEmojiItems.at(0);

    const QByteArray emojiHead =
        QStringLiteral("# 表情用户注释\n\nbroken\t只有两列\n").toUtf8();
    const QByteArray emojiTail =
        QStringLiteral("\t同名覆盖\nusertest2\t🐬\t第二条\n").toUtf8();
    const QByteArray emojiInitial =
        emojiHead +
        QStringLiteral("usertest\t🦄\t自测表情\ndupuser\t").toUtf8() +
        systemEmoji.toUtf8() + emojiTail;
    const QByteArray emojiAfterUnicorn =
        emojiHead + QStringLiteral("dupuser\t").toUtf8() +
        systemEmoji.toUtf8() + emojiTail;
    const QByteArray emojiAfterDup =
        emojiHead + QStringLiteral("usertest2\t🐬\t第二条\n").toUtf8();
    const QByteArray symbolsInitial =
        QStringLiteral("# 符号用户注释\n\nbadonlyone\n"
                       "usym1\t★ ☆\t用户符号\n"
                       "usym2\t♥\t另一个\n")
            .toUtf8();
    const QByteArray symbolsAfter =
        QStringLiteral("# 符号用户注释\n\nbadonlyone\n"
                       "usym2\t♥\t另一个\n")
            .toUtf8();
    const QByteArray kaomojiInitial =
        QStringLiteral("# 颜文字用户注释\n\nbadkaomoji\n"
                       "customk\t(o_o)\n"
                       "customk2\t(^_^)\n")
            .toUtf8();
    const QByteArray kaomojiAfter =
        QStringLiteral("# 颜文字用户注释\n\nbadkaomoji\n"
                       "customk2\t(^_^)\n")
            .toUtf8();
    if (!writeFileBytes(emojiPath, emojiInitial) ||
        !writeFileBytes(symbolsPath, symbolsInitial) ||
        !writeFileBytes(kaomojiPath, kaomojiInitial)) {
        return false;
    }
    const bool hadConfig = qEnvironmentVariableIsSet("XDG_CONFIG_HOME");
    const QByteArray oldConfig = qgetenv("XDG_CONFIG_HOME");
    struct ConfigRestore {
        bool had;
        QByteArray old;
        ~ConfigRestore() {
            if (had) {
                qputenv("XDG_CONFIG_HOME", old);
            } else {
                qunsetenv("XDG_CONFIG_HOME");
            }
        }
    } restore{hadConfig, oldConfig};
    qputenv("XDG_CONFIG_HOME", dir.path().toLocal8Bit());

    {
        PickerOverlay picker;
        picker.setKind(PickerOverlay::Kind::Emoji);
        picker.setCurrentTab(0);
        picker.setPage(0);

        const int emojiBefore = picker.emojiCount();
        const int unicornIndex =
            findItemOnPage(picker, QStringLiteral("🦄"));
        if (unicornIndex < 0 || !picker.itemFromUser(unicornIndex)) {
            return false;
        }
        if (!picker.removeUserItem(unicornIndex)) {
            return false;
        }
        if (picker.emojiCount() != emojiBefore - 1 ||
            readFileBytes(emojiPath) != emojiAfterUnicorn) {
            return false;
        }

        const int dupIndex = findItemOnPage(picker, systemEmoji);
        if (dupIndex < 0 || !picker.itemFromUser(dupIndex)) {
            return false;
        }
        const int countBeforeDup = picker.emojiCount();
        if (!picker.removeUserItem(dupIndex)) {
            return false;
        }
        if (picker.emojiCount() != countBeforeDup ||
            readFileBytes(emojiPath) != emojiAfterDup) {
            return false;
        }
        int dupPage = -1;
        int dupAfterIndex = -1;
        bool dupFromUser = true;
        if (!findItemOnAnyPage(picker, systemEmoji, dupPage, dupAfterIndex,
                               dupFromUser) ||
            dupFromUser || dupPage < 0 || dupAfterIndex < 0) {
            return false;
        }

        picker.setKind(PickerOverlay::Kind::Symbols);
        picker.setPage(0);
        const QStringList systemSymbols =
            loadSymbolItems(findDataFile(QStringLiteral("symbols.tsv")));
        const int starIndex = findItemOnPage(picker, QStringLiteral("★"));
        if (starIndex < 0 || !picker.itemFromUser(starIndex)) {
            return false;
        }
        const int symbolsBefore = picker.symbolCount();
        if (!picker.removeUserItem(starIndex)) {
            return false;
        }
        const int symbolDrop =
            (systemSymbols.contains(QStringLiteral("★")) ? 0 : 1) +
            (systemSymbols.contains(QStringLiteral("☆")) ? 0 : 1);
        if (picker.symbolCount() != symbolsBefore - symbolDrop ||
            readFileBytes(symbolsPath) != symbolsAfter) {
            return false;
        }

        picker.setKind(PickerOverlay::Kind::Emoji);
        picker.setCurrentTab(1);
        picker.setPage(0);
        const QStringList systemKaomoji =
            loadKaomojiItems(findDataFile(QStringLiteral("kaomoji.tsv")));
        const int kaomojiIndex =
            findItemOnPage(picker, QStringLiteral("(o_o)"));
        if (kaomojiIndex < 0 || !picker.itemFromUser(kaomojiIndex)) {
            return false;
        }
        const int kaomojiBefore = picker.kaomojiCount();
        if (!picker.removeUserItem(kaomojiIndex)) {
            return false;
        }
        const int kaomojiDrop =
            systemKaomoji.contains(QStringLiteral("(o_o)")) ? 0 : 1;
        if (picker.kaomojiCount() != kaomojiBefore - kaomojiDrop ||
            readFileBytes(kaomojiPath) != kaomojiAfter) {
            return false;
        }

        picker.setKind(PickerOverlay::Kind::Emoji);
        picker.setCurrentTab(0);
        int sysPage = -1;
        int sysIndex = -1;
        if (!findNonUserOnAnyPage(picker, sysPage, sysIndex)) {
            return false;
        }
        picker.setPage(sysPage);
        const int countSnap = picker.emojiCount();
        if (picker.itemFromUser(sysIndex) ||
            picker.removeUserItem(sysIndex) ||
            picker.emojiCount() != countSnap ||
            readFileBytes(emojiPath) != emojiAfterDup ||
            readFileBytes(symbolsPath) != symbolsAfter ||
            readFileBytes(kaomojiPath) != kaomojiAfter) {
            return false;
        }

        picker.setKind(PickerOverlay::Kind::Emoji);
        picker.setCurrentTab(0);
        picker.setPage(0);
        const int dolphinIndex =
            findItemOnPage(picker, QStringLiteral("🐬"));
        if (dolphinIndex < 0 || !picker.itemFromUser(dolphinIndex)) {
            return false;
        }
        const int readOnlyBefore = picker.emojiCount();
        const QByteArray readOnlyFile = readFileBytes(emojiPath);
        if (::chmod(root.toLocal8Bit().constData(), 0500) != 0) {
            return false;
        }
        const bool readOnlyRemoved = picker.removeUserItem(dolphinIndex);
        const int chmodBack = ::chmod(root.toLocal8Bit().constData(), 0700);
        if (readOnlyRemoved || chmodBack != 0 ||
            picker.emojiCount() != readOnlyBefore ||
            !picker.itemFromUser(dolphinIndex) ||
            readFileBytes(emojiPath) != readOnlyFile) {
            return false;
        }

        if (!QFile::remove(emojiPath)) {
            return false;
        }
        const int missingIndex =
            findItemOnPage(picker, QStringLiteral("🐬"));
        if (missingIndex < 0 || !picker.itemFromUser(missingIndex)) {
            return false;
        }
        if (picker.removeUserItem(missingIndex) ||
            QFileInfo::exists(emojiPath) ||
            picker.emojiCount() != readOnlyBefore) {
            return false;
        }
    }

    QTemporaryDir pageDir;
    if (!pageDir.isValid()) {
        return false;
    }
    const QString pageRoot = pageDir.path() + QStringLiteral("/huixin");
    if (!QDir().mkpath(pageRoot)) {
        return false;
    }
    QStringList uniqueSystem;
    QSet<QString> seenSystem;
    for (const QString &item : systemEmojiItems) {
        if (!item.isEmpty() && !seenSystem.contains(item)) {
            seenSystem.insert(item);
            uniqueSystem << item;
        }
    }
    const int pageSize = 30;
    const int targetCount =
        ((uniqueSystem.size() / pageSize) + 1) * pageSize + 1;
    const int padCount = targetCount - uniqueSystem.size() - 1;
    QByteArray pageContent;
    for (int i = 0; i < uniqueSystem.size(); ++i) {
        pageContent += QByteArray("u") + QByteArray::number(i) + "\t" +
                       uniqueSystem.at(i).toUtf8() + "\t填充\n";
    }
    for (int i = 0; i < padCount; ++i) {
        pageContent += QByteArray("p") + QByteArray::number(i) +
                       "\t__zsy_pad_" + QByteArray::number(i) + "\t填充\n";
    }
    pageContent += "target\t__zsy_target__\t目标\n";
    if (!writeFileBytes(pageRoot + QStringLiteral("/emoji-user.tsv"),
                        pageContent)) {
        return false;
    }
    qputenv("XDG_CONFIG_HOME", pageDir.path().toLocal8Bit());
    {
        PickerOverlay picker;
        picker.setKind(PickerOverlay::Kind::Emoji);
        picker.setCurrentTab(0);
        if (picker.emojiCount() != targetCount) {
            return false;
        }
        picker.setPage(picker.pageCount() - 1);
        if (picker.pageCount() < 2) {
            return false;
        }
        const int lastIndex = picker.pageItemCount() - 1;
        if (lastIndex < 0 ||
            picker.itemText(lastIndex) !=
                QLatin1String("__zsy_target__") ||
            !picker.itemFromUser(lastIndex)) {
            return false;
        }
        if (!picker.removeUserItem(lastIndex)) {
            return false;
        }
        if (picker.pageCount() < 1 || picker.currentPage() < 0 ||
            picker.currentPage() >= picker.pageCount() ||
            picker.currentPage() != picker.pageCount() - 1 ||
            picker.emojiCount() != targetCount - 1) {
            return false;
        }
    }
    return true;
}

bool customMenuChecks() {
    QTemporaryDir dir;
    if (!dir.isValid()) {
        return false;
    }
    const QString root = dir.path() + QStringLiteral("/huixin");
    if (!QDir().mkpath(root)) {
        return false;
    }
    const QString emojiPath = root + QStringLiteral("/emoji-user.tsv");
    if (!writeFileBytes(
            emojiPath,
            QStringLiteral("menuuser\t🦄\t菜单\nkeepme\t🐬\t保留\n")
                .toUtf8())) {
        return false;
    }
    const bool hadConfig = qEnvironmentVariableIsSet("XDG_CONFIG_HOME");
    const QByteArray oldConfig = qgetenv("XDG_CONFIG_HOME");
    struct ConfigRestore {
        bool had;
        QByteArray old;
        ~ConfigRestore() {
            if (had) {
                qputenv("XDG_CONFIG_HOME", old);
            } else {
                qunsetenv("XDG_CONFIG_HOME");
            }
        }
    } restore{hadConfig, oldConfig};
    qputenv("XDG_CONFIG_HOME", dir.path().toLocal8Bit());

    PickerOverlay picker;
    picker.setKind(PickerOverlay::Kind::Emoji);
    picker.setCurrentTab(0);
    picker.setPage(0);
    const int userIndex = findItemOnPage(picker, QStringLiteral("🦄"));
    if (userIndex < 0 || !picker.itemFromUser(userIndex)) {
        return false;
    }
    const int countBefore = picker.emojiCount();
    QMenu *userMenu = picker.buildItemMenu(userIndex, nullptr);
    if (!userMenu ||
        userMenu->styleSheet() != contextMenuStyle(picker.skin())) {
        delete userMenu;
        return false;
    }
    QAction *removeAction =
        findMenuAction(userMenu, QStringLiteral("删除自定义条目"));
    QAction *settingsAction =
        findMenuAction(userMenu, QStringLiteral("在设置中心管理…"));
    if (!removeAction || !settingsAction || !removeAction->isEnabled() ||
        !settingsAction->isEnabled()) {
        delete userMenu;
        return false;
    }
    removeAction->trigger();
    delete userMenu;
    const int keepIndex = findItemOnPage(picker, QStringLiteral("🐬"));
    if (picker.emojiCount() != countBefore - 1 ||
        keepIndex < 0 || !picker.itemFromUser(keepIndex) ||
        readFileBytes(emojiPath) !=
            QStringLiteral("keepme\t🐬\t保留\n").toUtf8()) {
        return false;
    }

    picker.setKind(PickerOverlay::Kind::Emoji);
    picker.setCurrentTab(0);
    int sysPage = -1;
    int sysIndex = -1;
    if (!findNonUserOnAnyPage(picker, sysPage, sysIndex)) {
        return false;
    }
    picker.setPage(sysPage);
    QMenu *sysMenu = picker.buildItemMenu(sysIndex, nullptr);
    if (!sysMenu ||
        sysMenu->styleSheet() != contextMenuStyle(picker.skin())) {
        delete sysMenu;
        return false;
    }
    QAction *sysRemove =
        findMenuAction(sysMenu, QStringLiteral("删除自定义条目"));
    QAction *sysSettings =
        findMenuAction(sysMenu, QStringLiteral("在设置中心管理…"));
    const bool sysOk = sysRemove && sysSettings && !sysRemove->isEnabled() &&
                       sysSettings->isEnabled();
    delete sysMenu;
    return sysOk;
}

bool customAddChecks() {
    QTemporaryDir dir;
    if (!dir.isValid()) {
        return false;
    }
    const QString root = dir.path() + QStringLiteral("/huixin");
    if (!QDir().mkpath(root)) {
        return false;
    }
    const QString emojiPath = root + QStringLiteral("/emoji-user.tsv");
    const QString symbolsPath = root + QStringLiteral("/symbols-user.tsv");
    const QString kaomojiPath = root + QStringLiteral("/kaomoji-user.tsv");
    const QByteArray emojiInitial =
        QStringLiteral("# 表情用户注释\n\nbroken\t只有两列\n"
                       "olduser\t🦄\t原有")
            .toUtf8();
    const QByteArray symbolsInitial =
        QStringLiteral("# 符号用户注释\n\nbadonlyone\n"
                       "usym1\t♥\t用户符号\n")
            .toUtf8();
    const QByteArray kaomojiInitial =
        QStringLiteral("# 颜文字用户注释\n\nbadkaomoji\n"
                       "customk\t(o_o)\n")
            .toUtf8();
    if (!writeFileBytes(emojiPath, emojiInitial) ||
        !writeFileBytes(symbolsPath, symbolsInitial) ||
        !writeFileBytes(kaomojiPath, kaomojiInitial)) {
        return false;
    }
    const QStringList systemEmoji =
        loadEmojiItems(findDataFile(QStringLiteral("emoji.tsv")));
    const QStringList systemSymbols =
        loadSymbolItems(findDataFile(QStringLiteral("symbols.tsv")));
    const QStringList systemKaomoji =
        loadKaomojiItems(findDataFile(QStringLiteral("kaomoji.tsv")));
    const bool hadConfig = qEnvironmentVariableIsSet("XDG_CONFIG_HOME");
    const QByteArray oldConfig = qgetenv("XDG_CONFIG_HOME");
    struct ConfigRestore {
        bool had;
        QByteArray old;
        ~ConfigRestore() {
            if (had) {
                qputenv("XDG_CONFIG_HOME", old);
            } else {
                qunsetenv("XDG_CONFIG_HOME");
            }
        }
    } restore{hadConfig, oldConfig};
    qputenv("XDG_CONFIG_HOME", dir.path().toLocal8Bit());

    {
        PickerOverlay picker;
        picker.setKind(PickerOverlay::Kind::Emoji);
        picker.setCurrentTab(0);
        picker.setPage(0);
        const int emojiBefore = picker.emojiCount();
        if (!picker.addUserItem(QStringLiteral("新别名"),
                                QStringLiteral("🦊"),
                                QStringLiteral("新说明"))) {
            return false;
        }
        const QByteArray emojiExpected =
            emojiInitial +
            QStringLiteral("\n新别名\t🦊\t新说明\n").toUtf8();
        if (readFileBytes(emojiPath) != emojiExpected) {
            return false;
        }
        const int foxDelta =
            systemEmoji.contains(QStringLiteral("🦊")) ? 0 : 1;
        if (picker.emojiCount() != emojiBefore + foxDelta) {
            return false;
        }
        int foxPage = -1;
        int foxIndex = -1;
        bool foxUser = false;
        if (!findItemOnAnyPage(picker, QStringLiteral("🦊"), foxPage,
                               foxIndex, foxUser) ||
            !foxUser || foxPage < 0 || foxIndex < 0 ||
            picker.currentPage() != foxPage) {
            return false;
        }
        picker.setPage(foxPage);
        if (!picker.itemFromUser(foxIndex)) {
            return false;
        }
        const QByteArray emojiAfterFox = readFileBytes(emojiPath);
        const int emojiCountAfterFox = picker.emojiCount();
        if (picker.addUserItem(QStringLiteral("另一"),
                               QStringLiteral("🦊"), QStringLiteral("重复")) ||
            picker.emojiCount() != emojiCountAfterFox ||
            readFileBytes(emojiPath) != emojiAfterFox) {
            return false;
        }
        if (picker.addUserItem(QString(), QStringLiteral("🐺"),
                               QStringLiteral("说明")) ||
            picker.addUserItem(QStringLiteral("别名"), QStringLiteral("   "),
                               QStringLiteral("说明")) ||
            picker.addUserItem(QStringLiteral("别名"), QStringLiteral("🐺"),
                               QStringLiteral("  ")) ||
            picker.addUserItem(QStringLiteral("别\t名"),
                               QStringLiteral("🐺"),
                               QStringLiteral("说明")) ||
            picker.addUserItem(QStringLiteral("别名"),
                               QStringLiteral("🐺\n"),
                               QStringLiteral("说明")) ||
            picker.addUserItem(QStringLiteral("别名"), QStringLiteral("🐺"),
                               QStringLiteral("说\r明")) ||
            picker.emojiCount() != emojiCountAfterFox ||
            readFileBytes(emojiPath) != emojiAfterFox) {
            return false;
        }
        // 系统表已有 🦊 时合并计数不变；用唯一条目验证新增 +1。
        const int uniqueBefore = picker.emojiCount();
        const QByteArray uniqueBytes = readFileBytes(emojiPath);
        if (!picker.addUserItem(QStringLiteral("唯一别名"),
                                QStringLiteral("🐺"),
                                QStringLiteral("唯一说明")) ||
            picker.emojiCount() != uniqueBefore + 1 ||
            readFileBytes(emojiPath) !=
                uniqueBytes +
                    QStringLiteral("唯一别名\t🐺\t唯一说明\n").toUtf8()) {
            return false;
        }

        picker.setKind(PickerOverlay::Kind::Emoji);
        picker.setCurrentTab(1);
        picker.setPage(0);
        const int kaomojiBefore = picker.kaomojiCount();
        if (!picker.addUserItem(QStringLiteral("测试"),
                                QStringLiteral("(๑•̀ㅂ•́)و✧"), QString())) {
            return false;
        }
        const QByteArray kaomojiExpected =
            kaomojiInitial +
            QStringLiteral("测试\t(๑•̀ㅂ•́)و✧\n").toUtf8();
        const int kaomojiDelta =
            systemKaomoji.contains(QStringLiteral("(๑•̀ㅂ•́)و✧")) ? 0 : 1;
        if (readFileBytes(kaomojiPath) != kaomojiExpected ||
            picker.kaomojiCount() != kaomojiBefore + kaomojiDelta) {
            return false;
        }
        const int kaomojiUniqueBefore = picker.kaomojiCount();
        const QByteArray kaomojiBytes = readFileBytes(kaomojiPath);
        if (!picker.addUserItem(QStringLiteral("测试唯一"),
                                QStringLiteral("(__ca_unique__)"), QString()) ||
            picker.kaomojiCount() != kaomojiUniqueBefore + 1 ||
            readFileBytes(kaomojiPath) !=
                kaomojiBytes +
                    QStringLiteral("测试唯一\t(__ca_unique__)\n").toUtf8()) {
            return false;
        }

        picker.setKind(PickerOverlay::Kind::Symbols);
        picker.setPage(0);
        const int symbolsBefore = picker.symbolCount();
        if (!picker.addUserItem(QStringLiteral("新符号"),
                                QStringLiteral("★ ☆"),
                                QStringLiteral("说明"))) {
            return false;
        }
        const QByteArray symbolsAfterStar =
            symbolsInitial +
            QStringLiteral("新符号\t★ ☆\t说明\n").toUtf8();
        const int starDelta =
            (systemSymbols.contains(QStringLiteral("★")) ? 0 : 1) +
            (systemSymbols.contains(QStringLiteral("☆")) ? 0 : 1);
        if (readFileBytes(symbolsPath) != symbolsAfterStar ||
            picker.symbolCount() != symbolsBefore + starDelta) {
            return false;
        }
        const int starIndex = findItemOnPage(picker, QStringLiteral("★"));
        if (starIndex < 0 || !picker.itemFromUser(starIndex)) {
            return false;
        }
        if (picker.addUserItem(QStringLiteral("重复符号"),
                               QStringLiteral("★ ♥"),
                               QStringLiteral("说明")) ||
            picker.symbolCount() != symbolsBefore + starDelta ||
            readFileBytes(symbolsPath) != symbolsAfterStar) {
            return false;
        }
        const int pairBefore = picker.symbolCount();
        const QByteArray symbolsBeforePair = readFileBytes(symbolsPath);
        if (!picker.addUserItem(QStringLiteral("新符号2"),
                                QStringLiteral("__ca_sym_a__ __ca_sym_b__"),
                                QStringLiteral("说明")) ||
            picker.symbolCount() != pairBefore + 2 ||
            readFileBytes(symbolsPath) !=
                symbolsBeforePair +
                    QStringLiteral(
                        "新符号2\t__ca_sym_a__ __ca_sym_b__\t说明\n")
                        .toUtf8()) {
            return false;
        }

        picker.setKind(PickerOverlay::Kind::Emoji);
        picker.setCurrentTab(0);
        picker.setPage(0);
        const int readOnlyCount = picker.emojiCount();
        const QByteArray readOnlyFile = readFileBytes(emojiPath);
        if (::chmod(root.toLocal8Bit().constData(), 0500) != 0) {
            return false;
        }
        const bool readOnlyAdded =
            picker.addUserItem(QStringLiteral("只读"), QStringLiteral("🐯"),
                               QStringLiteral("不行"));
        const int chmodBack = ::chmod(root.toLocal8Bit().constData(), 0700);
        if (readOnlyAdded || chmodBack != 0 ||
            picker.emojiCount() != readOnlyCount ||
            readFileBytes(emojiPath) != readOnlyFile) {
            return false;
        }

        if (!QFile::remove(emojiPath)) {
            return false;
        }
        if (!picker.addUserItem(QStringLiteral("重建"), QStringLiteral("🐺"),
                                QStringLiteral("重建说明")) ||
            !QFileInfo::exists(emojiPath) ||
            readFileBytes(emojiPath) !=
                QStringLiteral("重建\t🐺\t重建说明\n").toUtf8()) {
            return false;
        }
    }

    {
        QTemporaryDir missingDir;
        if (!missingDir.isValid()) {
            return false;
        }
        qputenv("XDG_CONFIG_HOME",
                (missingDir.path() + QStringLiteral("/xdg")).toLocal8Bit());
        PickerOverlay picker;
        picker.setKind(PickerOverlay::Kind::Emoji);
        picker.setCurrentTab(0);
        if (!picker.addUserItem(QStringLiteral("新建"), QStringLiteral("🐺"),
                                QStringLiteral("新建说明"))) {
            return false;
        }
        const QString path =
            missingDir.path() + QStringLiteral("/xdg/huixin/emoji-user.tsv");
        if (!QFileInfo::exists(path) ||
            readFileBytes(path) !=
                QStringLiteral("新建\t🐺\t新建说明\n").toUtf8()) {
            return false;
        }
    }

    QTemporaryDir pageDir;
    if (!pageDir.isValid()) {
        return false;
    }
    const QString pageRoot = pageDir.path() + QStringLiteral("/huixin");
    if (!QDir().mkpath(pageRoot)) {
        return false;
    }
    const QString pagePath = pageRoot + QStringLiteral("/emoji-user.tsv");
    QByteArray pageInitial;
    for (int i = 0; i < 30; ++i) {
        pageInitial += "pad" + QByteArray::number(i) + "\t__ca_pad_" +
                       QByteArray::number(i) + "\t填充\n";
    }
    if (!writeFileBytes(pagePath, pageInitial)) {
        return false;
    }
    qputenv("XDG_CONFIG_HOME", pageDir.path().toLocal8Bit());
    {
        PickerOverlay picker;
        picker.setKind(PickerOverlay::Kind::Emoji);
        picker.setCurrentTab(0);
        picker.setPage(0);
        if (!picker.addUserItem(QStringLiteral("翻页"), QStringLiteral("🦊"),
                                QStringLiteral("翻页说明"))) {
            return false;
        }
        if (picker.pageCount() < 2 || picker.currentPage() != 1 ||
            readFileBytes(pagePath) !=
                pageInitial +
                    QStringLiteral("翻页\t🦊\t翻页说明\n").toUtf8()) {
            return false;
        }
        const int pageIndex =
            findItemOnPage(picker, QStringLiteral("🦊"));
        if (pageIndex < 0 || !picker.itemFromUser(pageIndex)) {
            return false;
        }
    }
    return true;
}

bool customAddMenuChecks() {
    PickerOverlay picker;
    picker.setKind(PickerOverlay::Kind::Emoji);
    picker.setCurrentTab(0);
    QMenu *emptyMenu = picker.buildEmptyCellMenu(nullptr);
    if (!emptyMenu ||
        emptyMenu->styleSheet() != contextMenuStyle(picker.skin()) ||
        !emptyMenu->testAttribute(Qt::WA_ShowWithoutActivating) ||
        !emptyMenu->testAttribute(Qt::WA_X11DoNotAcceptFocus)) {
        delete emptyMenu;
        return false;
    }
    QAction *addAction =
        findMenuAction(emptyMenu, QStringLiteral("添加自定义条目…"));
    QAction *settingsAction =
        findMenuAction(emptyMenu, QStringLiteral("在设置中心管理…"));
    const bool menuOk = addAction && settingsAction &&
                        addAction->isEnabled() &&
                        settingsAction->isEnabled();
    delete emptyMenu;
    if (!menuOk) {
        return false;
    }

    const auto checkDialog = [](QDialog *dialog, int expectedEdits,
                                const QStringList &labels) {
        if (!dialog) {
            return false;
        }
        const QList<QLineEdit *> edits =
            dialog->findChildren<QLineEdit *>();
        bool ok = edits.size() == expectedEdits &&
                  dialog->testAttribute(Qt::WA_DeleteOnClose) &&
                  !(dialog->windowFlags() & Qt::WindowDoesNotAcceptFocus) &&
                  dialog->focusProxy() != nullptr;
        for (QLineEdit *edit : edits) {
            ok = ok && edit != nullptr &&
                 edit->focusPolicy() != Qt::NoFocus;
        }
        for (const QString &label : labels) {
            bool found = false;
            for (QLabel *item : dialog->findChildren<QLabel *>()) {
                if (item && item->text() == label) {
                    found = true;
                    break;
                }
            }
            ok = ok && found;
        }
        const auto hasButton = [dialog](const QString &text) {
            for (QPushButton *button :
                 dialog->findChildren<QPushButton *>()) {
                if (button && button->text() == text) {
                    return true;
                }
            }
            return false;
        };
        ok = ok && hasButton(QStringLiteral("保存")) &&
             hasButton(QStringLiteral("取消"));
        delete dialog;
        return ok;
    };

    if (!checkDialog(picker.buildAddDialog(nullptr), 3,
                     {QStringLiteral("别名"), QStringLiteral("表情"),
                      QStringLiteral("说明")})) {
        return false;
    }
    picker.setCurrentTab(1);
    if (!checkDialog(picker.buildAddDialog(nullptr), 2,
                     {QStringLiteral("分类"), QStringLiteral("文本")})) {
        return false;
    }
    picker.setKind(PickerOverlay::Kind::Symbols);
    if (!checkDialog(picker.buildAddDialog(nullptr), 3,
                     {QStringLiteral("别名"), QStringLiteral("符号"),
                      QStringLiteral("说明")})) {
        return false;
    }
    return true;
}

bool vkeyboardChecks() {
    VirtualKeyboardOverlay keyboard;
    if (!overlayNoFocus(keyboard)) {
        return false;
    }
    keyboard.setSkin(skinPaletteForTheme(QStringLiteral("huixin-ink")));
    const int keyCount = keyboard.keyCount();
    const QStringList digits = keyboard.digitKeys();
    const QStringList letters = keyboard.letterKeys();
    const bool layoutOk =
        keyCount >= 50 && digits.size() == 10 &&
        digits.join(QString()) == QLatin1String("1234567890") &&
        letters.size() == 26 &&
        keyboard.hasKey(QStringLiteral("space")) &&
        keyboard.hasKey(QStringLiteral("backspace")) &&
        keyboard.hasKey(QStringLiteral("return")) &&
        keyboard.hasKey(QStringLiteral("lang")) &&
        keyboard.hasKey(QStringLiteral("shift")) &&
        keyboard.hasKey(QStringLiteral("symbols")) &&
        keyboard.hasKey(QStringLiteral("alpha")) &&
        keyboard.keyLabel(QStringLiteral("shift")) == QStringLiteral("⇧") &&
        keyboard.keyLabel(QStringLiteral("backspace")) == QStringLiteral("⌫") &&
        keyboard.keyLabel(QStringLiteral("return")) == QStringLiteral("⏎") &&
        keyboard.keyLabel(QStringLiteral("space")) == QStringLiteral("空格") &&
        keyboard.keyLabel(QStringLiteral("symbols")) == QStringLiteral("符") &&
        keyboard.keyLabel(QStringLiteral("alpha")) == QStringLiteral("ABC") &&
        keyboard.allKeysAtLeast(34, 34) && keyboard.hasSkin();
    std::cout << "vkeyboard: keys=" << keyCount
              << " digits=" << digits.size()
              << " digits_row=" << digits.join(QString()).toStdString()
              << " letters=" << letters.size()
              << " min_key>=34="
              << (keyboard.allKeysAtLeast(34, 34) ? 1 : 0)
              << " required=" << (layoutOk ? "ok" : "fail") << "\n";
    if (!layoutOk) {
        return false;
    }
    QString keySym;
    QString committed;
    keyboard.setKeyHandler(
        [&keySym](const QString &sym, bool) { keySym = sym; });
    keyboard.setCommitHandler(
        [&committed](const QString &text) { committed = text; });

    clickAt(&keyboard, keyboard.keyRect(QStringLiteral("q")).center());
    if (keySym != QLatin1String("q") || !committed.isEmpty()) {
        return false;
    }
    keySym.clear();
    clickAt(&keyboard, keyboard.keyRect(QStringLiteral("space")).center());
    if (keySym != QLatin1String("space")) {
        return false;
    }
    keySym.clear();
    clickAt(&keyboard, keyboard.keyRect(QStringLiteral("backspace")).center());
    if (keySym != QLatin1String("BackSpace")) {
        return false;
    }
    keySym.clear();
    clickAt(&keyboard, keyboard.keyRect(QStringLiteral("return")).center());
    if (keySym != QLatin1String("Return")) {
        return false;
    }
    // 中英键切换：英文模式下字母直接 commit，不再走 keyEvent。
    keySym.clear();
    clickAt(&keyboard, keyboard.keyRect(QStringLiteral("lang")).center());
    if (!keyboard.englishMode()) {
        return false;
    }
    clickAt(&keyboard, keyboard.keyRect(QStringLiteral("q")).center());
    if (keySym != QString() || committed != QLatin1String("q")) {
        return false;
    }
    clickAt(&keyboard, keyboard.keyRect(QStringLiteral("lang")).center());
    if (keyboard.englishMode()) {
        return false;
    }

    // 数字行：单独 commit，不进拼音组句。
    keySym.clear();
    committed.clear();
    clickAt(&keyboard, keyboard.keyRect(QStringLiteral("7")).center());
    if (keySym != QString() || committed != QLatin1String("7")) {
        return false;
    }
    // 中文标点快捷与符号行都发 key，让插件按情境标点处理。
    keySym.clear();
    committed.clear();
    clickAt(&keyboard, keyboard.keyRect(QStringLiteral("comma")).center());
    if (keySym != QLatin1String("comma") || !committed.isEmpty()) {
        return false;
    }
    keySym.clear();
    clickAt(&keyboard, keyboard.keyRect(QStringLiteral("parenleft")).center());
    if (keySym != QLatin1String("parenleft")) {
        return false;
    }

    // Shift 切换：字母显示变大写，点击发大写 commit；再点取消。
    if (keyboard.shiftActive() ||
        keyboard.keyLabel(QStringLiteral("a")) != QLatin1String("a")) {
        return false;
    }
    clickAt(&keyboard, keyboard.keyRect(QStringLiteral("shift")).center());
    if (!keyboard.shiftActive() ||
        keyboard.keyLabel(QStringLiteral("a")) != QLatin1String("A")) {
        return false;
    }
    keySym.clear();
    committed.clear();
    clickAt(&keyboard, keyboard.keyRect(QStringLiteral("a")).center());
    const bool shiftOk =
        keySym.isEmpty() && committed == QLatin1String("A");
    std::cout << "vkeyboard: shift label="
              << keyboard.keyLabel(QStringLiteral("a")).toStdString()
              << " committed=" << committed.toStdString()
              << " ok=" << (shiftOk ? 1 : 0) << "\n";
    if (!shiftOk) {
        return false;
    }
    clickAt(&keyboard, keyboard.keyRect(QStringLiteral("shift")).center());
    if (keyboard.shiftActive() ||
        keyboard.keyLabel(QStringLiteral("a")) != QLatin1String("a")) {
        return false;
    }

    // 符 → 两页符号键盘；ABC 切回字母。
    clickAt(&keyboard, keyboard.keyRect(QStringLiteral("symbols")).center());
    if (!keyboard.symbolsMode() || keyboard.symbolPage() != 0 ||
        !keyboard.hasKey(QStringLiteral("alpha")) ||
        keyboard.keyLabel(QStringLiteral("alpha")) != QLatin1String("ABC") ||
        !keyboard.hasKey(QStringLiteral("page")) ||
        !keyboard.hasKey(QStringLiteral("sym0"))) {
        return false;
    }
    keySym.clear();
    committed.clear();
    const QString firstSymbol = keyboard.keyLabel(QStringLiteral("sym0"));
    clickAt(&keyboard, keyboard.keyRect(QStringLiteral("sym0")).center());
    if (firstSymbol.isEmpty() || committed != firstSymbol) {
        return false;
    }
    clickAt(&keyboard, keyboard.keyRect(QStringLiteral("page")).center());
    if (keyboard.symbolPage() != 1 ||
        !keyboard.hasKey(QStringLiteral("sym0"))) {
        return false;
    }
    const QString secondFirst = keyboard.keyLabel(QStringLiteral("sym0"));
    if (secondFirst.isEmpty() || secondFirst == firstSymbol) {
        return false;
    }
    clickAt(&keyboard, keyboard.keyRect(QStringLiteral("alpha")).center());
    if (keyboard.symbolsMode() || keyboard.letterKeys().size() != 26) {
        return false;
    }

    // 收起键回调。
    bool closed = false;
    keyboard.setCloseHandler([&closed] { closed = true; });
    clickAt(&keyboard, keyboard.keyRect(QStringLiteral("close")).center());
    if (!closed) {
        return false;
    }
    std::cout << "vkeyboard: pages=2 symbol1="
              << firstSymbol.toStdString()
              << " symbol2=" << secondFirst.toStdString()
              << " close=ok ok=1\n";
    return true;
}

bool selftestLogoMenu() {
    ShowMenuOverlay menu;
    if (!overlayNoFocus(menu)) {
        return false;
    }
    if (menu.itemCount() < 8 ||
        menu.findChildren<QCheckBox *>().size() < 8) {
        return false;
    }
    const QSet<QString> expectedKeys = {
        QStringLiteral("zh_en"),     QStringLiteral("punct"),
        QStringLiteral("emoji"),     QStringLiteral("symbols"),
        QStringLiteral("fullwidth"), QStringLiteral("keyboard"),
        QStringLiteral("skin"),      QStringLiteral("settings"),
        QStringLiteral("hide"),      QStringLiteral("logo"),
    };
    QSet<QString> keys;
    menu.setCheckedStates(defaultToolbarShowConfig());
    for (int i = 0; i < menu.itemCount(); ++i) {
        QCheckBox *box = menu.checkBoxAt(i);
        const QString key = menu.keyAt(i);
        if (!box || key.isEmpty() || !box->isChecked()) {
            return false;
        }
        keys.insert(key);
    }
    if (keys != expectedKeys) {
        return false;
    }
    QString toggledKey;
    bool toggledValue = true;
    menu.setToggleHandler([&toggledKey, &toggledValue](const QString &key,
                                                       bool on) {
        toggledKey = key;
        toggledValue = on;
    });
    QCheckBox *emojiBox = menu.checkBoxAt(2);
    if (!emojiBox || menu.keyAt(2) != QLatin1String("emoji")) {
        return false;
    }
    emojiBox->setChecked(false);
    if (toggledKey != QLatin1String("emoji") || toggledValue) {
        return false;
    }
    return menu.settingsButton() != nullptr && menu.githubButton() != nullptr;
}

bool selftestToggleZhEn() {
    if (zhEnLabel(true) != QStringLiteral("中") ||
        zhEnLabel(false) != QStringLiteral("英") ||
        zhEnLabel(true) == zhEnLabel(false)) {
        return false;
    }
    if (zhEnLabelForIm(QStringLiteral("huixin")) != QStringLiteral("中") ||
        zhEnLabelForIm(QStringLiteral("keyboard-us")) != QStringLiteral("英")) {
        return false;
    }
    if (zhEnToggleTarget(QStringLiteral("huixin")) !=
            QLatin1String("keyboard-us") ||
        zhEnToggleTarget(QStringLiteral("keyboard-us")) !=
            QLatin1String("huixin") ||
        zhEnToggleTarget(QStringLiteral("pinyin")) != QLatin1String("huixin")) {
        return false;
    }
    return !zhEnTooltip(true).isEmpty() &&
           zhEnTooltip(true) != zhEnTooltip(false);
}

bool selftestTogglePunct() {
    if (punctuationLabel(true) != QStringLiteral("；。") ||
        punctuationLabel(false) != QStringLiteral(";.") ||
        punctuationLabel(true) == punctuationLabel(false)) {
        return false;
    }
    if (punctuationTooltip(true).isEmpty() ||
        punctuationTooltip(true) == punctuationTooltip(false)) {
        return false;
    }
    QTemporaryDir dir;
    if (!dir.isValid()) {
        return false;
    }
    const QString path = dir.filePath(QStringLiteral("huixin.conf"));
    if (!readPunctuationEnabled(path)) {
        return false;
    }
    if (!writePunctuationEnabled(path, false) ||
        readPunctuationEnabled(path)) {
        return false;
    }
    if (!writePunctuationEnabled(path, true) ||
        !readPunctuationEnabled(path)) {
        return false;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return false;
    }
    const QString content = QString::fromUtf8(file.readAll());
    if (!content.contains(QStringLiteral("Punctuation=true"))) {
        return false;
    }
    QFile other(dir.filePath(QStringLiteral("keep.conf")));
    if (!other.open(QIODevice::WriteOnly | QIODevice::Text)) {
        return false;
    }
    other.write("Shuangpin=ms\n");
    other.close();
    if (!writePunctuationEnabled(other.fileName(), false)) {
        return false;
    }
    QFile verify(other.fileName());
    if (!verify.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return false;
    }
    const QString kept = QString::fromUtf8(verify.readAll());
    return kept.contains(QStringLiteral("Shuangpin=ms")) &&
           kept.contains(QStringLiteral("Punctuation=false")) &&
           !readPunctuationEnabled(other.fileName());
}

bool selftestPanelConfRoundtrip() {
    const ToolbarShowConfig defaults = defaultToolbarShowConfig();
    if (!(defaults == ToolbarShowConfig{}) ||
        !toolbarShowValue(defaults, QStringLiteral("logo")) ||
        toolbarShowValue(defaults, QStringLiteral("no_such_key"))) {
        return false;
    }
    QTemporaryDir dir;
    if (!dir.isValid()) {
        return false;
    }
    const QString path = dir.filePath(QStringLiteral("panel.conf"));
    if (!(loadToolbarShowConfig(path) == defaults)) {
        return false;
    }
    ToolbarShowConfig changed = defaults;
    if (!setToolbarShowValue(changed, QStringLiteral("emoji"), false) ||
        !setToolbarShowValue(changed, QStringLiteral("settings"), false) ||
        !setToolbarShowValue(changed, QStringLiteral("logo"), false) ||
        setToolbarShowValue(changed, QStringLiteral("bogus"), false)) {
        return false;
    }
    if (!saveToolbarShowConfig(path, changed) ||
        !QFileInfo::exists(path) || QFileInfo(path).size() <= 0) {
        return false;
    }
    if (!(loadToolbarShowConfig(path) == changed)) {
        return false;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return false;
    }
    const QString content = QString::fromUtf8(file.readAll());
    if (!content.contains(QStringLiteral("Show.emoji=false")) ||
        !content.contains(QStringLiteral("Show.logo=false")) ||
        !content.contains(QStringLiteral("Show.zh_en=true"))) {
        return false;
    }
    const QString badPath = dir.filePath(QStringLiteral("bad.conf"));
    QFile bad(badPath);
    if (!bad.open(QIODevice::WriteOnly | QIODevice::Text)) {
        return false;
    }
    bad.write("[General]\nShow.zh_en=maybe\nShow.punct=false\n");
    bad.close();
    const ToolbarShowConfig tolerant = loadToolbarShowConfig(badPath);
    if (!tolerant.zhEn || tolerant.punct || !tolerant.emoji) {
        return false;
    }
    return true;
}

bool selftestSkinPopup() {
    SkinPopupOverlay popup;
    if (!overlayNoFocus(popup) || popup.itemCount() < 6) {
        return false;
    }
    const QSet<QString> expectedThemes = {
        QStringLiteral("huixin"),     QStringLiteral("huixin-ink"),
        QStringLiteral("huixin-ivory"), QStringLiteral("huixin-contrast"),
        QStringLiteral("huixin-fresh"), QStringLiteral("huixin-neon"),
    };
    QSet<QString> themes;
    bool hasCustom = false;
    int inkIndex = -1;
    int customIndex = -1;
    for (int i = 0; i < popup.itemCount(); ++i) {
        const QString theme = popup.itemThemeAt(i);
        if (theme.isEmpty()) {
            hasCustom = true;
            customIndex = i;
        } else {
            themes.insert(theme);
            if (theme == QLatin1String("huixin-ink")) {
                inkIndex = i;
            }
        }
    }
    if (themes != expectedThemes || !hasCustom || inkIndex < 0) {
        return false;
    }
    popup.setCurrentTheme(QStringLiteral("huixin-ink"));
    for (int i = 0; i < popup.itemCount(); ++i) {
        QAbstractButton *button = popup.itemButton(i);
        if (!button) {
            return false;
        }
        const bool wantChecked = (i == inkIndex);
        if (button->isChecked() != wantChecked) {
            return false;
        }
    }
    QString picked;
    popup.setSelectHandler([&picked](const QString &theme) { picked = theme; });
    bool settingsOpened = false;
    popup.setOpenSettingsHandler([&settingsOpened] { settingsOpened = true; });
    QAbstractButton *inkButton = popup.itemButton(inkIndex);
    if (!inkButton) {
        return false;
    }
    inkButton->click();
    if (picked != QLatin1String("huixin-ink")) {
        return false;
    }
    QAbstractButton *customButton = popup.itemButton(customIndex);
    if (!customButton) {
        return false;
    }
    customButton->click();
    if (!settingsOpened) {
        return false;
    }
    return popup.footerButton() != nullptr;
}

bool selftestOverlays(bool &altOk, bool &emojiOk, bool &kaomojiOk,
                      bool &vkeyboardOk, bool &contextMenuOk,
                      bool &logoMenuOk, bool &skinPopupOk,
                      bool &userEmojiOk, bool &customRemoveOk,
                      bool &customMenuOk, bool &customAddOk,
                      bool &customAddMenuOk) {
    const bool hadPlatform = qEnvironmentVariableIsSet("QT_QPA_PLATFORM");
    const QByteArray oldPlatform = qgetenv("QT_QPA_PLATFORM");
    const bool hadDisplay = qEnvironmentVariableIsSet("DISPLAY");
    const QByteArray oldDisplay = qgetenv("DISPLAY");
    // 无 DISPLAY 也要能建窗：用 Qt 的 offscreen 平台跑。
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qunsetenv("DISPLAY");
    altOk = false;
    emojiOk = false;
    kaomojiOk = false;
    vkeyboardOk = false;
    contextMenuOk = false;
    logoMenuOk = false;
    skinPopupOk = false;
    userEmojiOk = false;
    customRemoveOk = false;
    customMenuOk = false;
    customAddOk = false;
    customAddMenuOk = false;
    {
        std::unique_ptr<QApplication> owned;
        if (!QCoreApplication::instance()) {
            static int argc = 1;
            static char arg0[] = "huixin-panel";
            static char *argv[] = {arg0, nullptr};
            owned = std::make_unique<QApplication>(argc, argv);
        }
        altOk = altOverlayChecks();
        emojiOk = emojiGridChecks();
        kaomojiOk = kaomojiChecks();
        vkeyboardOk = vkeyboardChecks();
        contextMenuOk = selftestContextMenu();
        logoMenuOk = selftestLogoMenu();
        skinPopupOk = selftestSkinPopup();
        userEmojiOk = userEmojiChecks();
        customRemoveOk = customRemoveChecks();
        customMenuOk = customMenuChecks();
        customAddOk = customAddChecks();
        customAddMenuOk = customAddMenuChecks();
    }
    if (hadPlatform) {
        qputenv("QT_QPA_PLATFORM", oldPlatform);
    } else {
        qunsetenv("QT_QPA_PLATFORM");
    }
    if (hadDisplay) {
        qputenv("DISPLAY", oldDisplay);
    } else {
        qunsetenv("DISPLAY");
    }
    return altOk && emojiOk && kaomojiOk && vkeyboardOk && contextMenuOk &&
           logoMenuOk && skinPopupOk && userEmojiOk && customRemoveOk &&
           customMenuOk && customAddOk && customAddMenuOk;
}

bool selftestClickHides() {
    return !shouldHideForIm(QStringLiteral("rime"), true, 1000, 400,
                            false) &&
           shouldHideForIm(QStringLiteral("rime"), true, 1400, 400, false) &&
           !shouldHideForIm(QStringLiteral("rime"), true, 99999, 0, true) &&
           !shouldHideForIm(QStringLiteral("huixin"), true, 99999, 0, false);
}

bool selftestShowOnEnglish() {
    // 模拟 currentInputMethod=keyboard-us：英文态仍判定为显示。
    const bool englishShown =
        shouldShowForIm(QStringLiteral("keyboard-us"), false) &&
        !shouldHideForIm(QStringLiteral("keyboard-us"), true, 99999, 0, false,
                         false) &&
        shouldShowForIm(QStringLiteral("keyboard-gb"), false) &&
        shouldShowForIm(QStringLiteral("pinyin"), false) &&
        shouldShowForIm(QStringLiteral("huixin"), false);
    // HideOnEnglish=true 保底恢复英文态隐藏。
    const bool fallbackOff =
        !shouldShowForIm(QStringLiteral("keyboard-us"), true) &&
        shouldHideForIm(QStringLiteral("keyboard-us"), true, 99999, 0, false,
                        true);
    // 其它输入法仍按原规则隐藏。
    const bool otherHidden =
        !shouldShowForIm(QStringLiteral("rime"), false) &&
        shouldHideForIm(QStringLiteral("rime"), true, 99999, 0, false,
                        false);
    // 英文态只有中文标点行切回会心；符号行、上档符号与松手键不切换。
    const bool keySwitchOk =
        keyboardKeyNeedsChinese(QStringLiteral("comma"), true, true) &&
        keyboardKeyNeedsChinese(QStringLiteral("q"), false, false) &&
        !keyboardKeyNeedsChinese(QStringLiteral("equal"), false, true) &&
        !keyboardKeyNeedsChinese(QStringLiteral("exclam"), false, true) &&
        !keyboardKeyNeedsChinese(QStringLiteral("space"), false, true);
    return englishShown && fallbackOff && otherHidden && keySwitchOk;
}

} // namespace

std::string versionText() {
    return std::string("huixin-panel ") + HUIXIN_VERSION;
}

bool panelRunning(const QString &lockPath) {
    QFileInfo info(lockPath);
    if (!info.exists()) {
        return false;
    }
    QLockFile probe(lockPath);
    probe.setStaleLockTime(30 * 1000);
    if (probe.tryLock(0)) {
        probe.unlock();
        return false;
    }
    return true;
}

int runSelftest() {
    const bool configOk = selftestConfig();
    const bool lockOk = selftestLock();
    const QString dbusState = selftestDbus();
    const bool mapOk = selftestMap();
    const bool iconsOk = selftestIcons();
    const bool fullwidthOk = selftestFullwidthToggle();
    const bool fullwidthIconOk = selftestFullwidthIcon();
    const bool pinyinOk = selftestPinyinToggle();
    const bool clickHidesOk = selftestClickHides();
    const bool showOnEnglishOk = selftestShowOnEnglish();
    const bool noAcceptFocusOk = selftestNoAcceptFocus();
    const bool logoOk = selftestLogo();
    const bool logoTintOk = selftestLogoTint();
    const bool themeMenuOk = selftestThemeMenu();
    const bool skinFollowOk = selftestSkinFollow();
    const bool phrasesGuiOk = selftestPhrasesGui();
    const bool toggleZhEnOk = selftestToggleZhEn();
    const bool togglePunctOk = selftestTogglePunct();
    const bool confRoundtripOk = selftestPanelConfRoundtrip();
    bool altOverlayOk = false;
    bool emojiGridOk = false;
    bool kaomojiOk = false;
    bool vkeyboardOk = false;
    bool contextMenuOk = false;
    bool logoMenuOk = false;
    bool skinPopupOk = false;
    bool userEmojiOk = false;
    bool customRemoveOk = false;
    bool customMenuOk = false;
    bool customAddOk = false;
    bool customAddMenuOk = false;
    selftestOverlays(altOverlayOk, emojiGridOk, kaomojiOk, vkeyboardOk,
                     contextMenuOk, logoMenuOk, skinPopupOk, userEmojiOk,
                     customRemoveOk, customMenuOk, customAddOk,
                     customAddMenuOk);
    const int logoPx = kLogoPixels;
    const bool logoPxOk = logoPx == 24;
    const bool dbusOk = dbusState == QLatin1String("ok") ||
                        dbusState == QLatin1String("na");

    std::cout << "selftest: config=" << (configOk ? "ok" : "fail")
              << " lock=" << (lockOk ? "ok" : "fail")
              << " dbus=" << dbusState.toStdString()
              << " map=" << (mapOk ? "ok" : "fail")
              << " click_hides=" << (clickHidesOk ? "0" : "1")
              << " show_on_english=" << (showOnEnglishOk ? "ok" : "fail")
              << " no_accept_focus=" << (noAcceptFocusOk ? "1" : "0")
              << " logo=" << (logoOk ? "ok" : "fail")
              << " emoji_grid=" << (emojiGridOk ? "ok" : "fail")
              << " kaomoji=" << (kaomojiOk ? "ok" : "fail")
              << " vkeyboard=" << (vkeyboardOk ? "ok" : "fail")
              << " theme_menu=" << (themeMenuOk ? "ok" : "fail")
              << " skin_follow=" << (skinFollowOk ? "ok" : "fail")
              << " logo_tint=" << (logoTintOk ? "ok" : "fail")
              << " logo_style=" << kLogoStyleAuto
              << " logo_px=" << logoPx
              << " alt_overlay=" << (altOverlayOk ? "ok" : "fail")
              << " phrases_gui=" << (phrasesGuiOk ? "ok" : "fail")
              << " icons=" << (iconsOk ? "ok" : "fail")
              << " fullwidth_toggle=" << (fullwidthOk ? "ok" : "fail")
              << " fullwidth_icon=" << (fullwidthIconOk ? "ok" : "fail")
              << " pinyin_toggle=" << (pinyinOk ? "ok" : "fail")
              << " context_menu=" << (contextMenuOk ? "ok" : "fail")
              << " logo_menu=" << (logoMenuOk ? "ok" : "fail")
              << " toggle_zh_en=" << (toggleZhEnOk ? "ok" : "fail")
              << " toggle_punct=" << (togglePunctOk ? "ok" : "fail")
              << " skin_popup=" << (skinPopupOk ? "ok" : "fail")
              << " panel_conf_roundtrip=" << (confRoundtripOk ? "ok" : "fail")
              << " user_emoji=" << (userEmojiOk ? "ok" : "fail")
              << " custom_remove=" << (customRemoveOk ? "ok" : "fail")
              << " custom_menu=" << (customMenuOk ? "ok" : "fail")
              << " custom_add=" << (customAddOk ? "ok" : "fail")
              << " custom_add_menu=" << (customAddMenuOk ? "ok" : "fail")
              << "\n";

    const int passCount =
        (configOk ? 1 : 0) + (lockOk ? 1 : 0) + (dbusOk ? 1 : 0) +
        (mapOk ? 1 : 0) + (iconsOk ? 1 : 0) + (fullwidthOk ? 1 : 0) +
        (fullwidthIconOk ? 1 : 0) +
        (pinyinOk ? 1 : 0) + (clickHidesOk ? 1 : 0) + (noAcceptFocusOk ? 1 : 0) +
        (logoOk ? 1 : 0) + (emojiGridOk ? 1 : 0) + (kaomojiOk ? 1 : 0) +
        (vkeyboardOk ? 1 : 0) + (themeMenuOk ? 1 : 0) +
        (skinFollowOk ? 1 : 0) + (logoTintOk ? 1 : 0) +
        (showOnEnglishOk ? 1 : 0) +
        (logoPxOk ? 1 : 0) + (altOverlayOk ? 1 : 0) +
        (phrasesGuiOk ? 1 : 0) + (contextMenuOk ? 1 : 0) +
        (logoMenuOk ? 1 : 0) + (toggleZhEnOk ? 1 : 0) +
        (togglePunctOk ? 1 : 0) + (skinPopupOk ? 1 : 0) +
        (confRoundtripOk ? 1 : 0) + (userEmojiOk ? 1 : 0) +
        (customRemoveOk ? 1 : 0) + (customMenuOk ? 1 : 0) +
        (customAddOk ? 1 : 0) + (customAddMenuOk ? 1 : 0);
    const int failCount = 32 - passCount;
    std::cout << "total=32 pass=" << passCount << " fail=" << failCount
              << "\n";

    if (!configOk) {
        std::cerr << "selftest: 配置读写失败\n";
    }
    if (!lockOk) {
        std::cerr << "selftest: 单实例锁失败\n";
    }
    if (!mapOk) {
        std::cerr << "selftest: 按钮映射失败\n";
    }
    if (!iconsOk) {
        std::cerr << "selftest: 图标按钮失败\n";
    }
    if (!fullwidthOk) {
        std::cerr << "selftest: 全半切换失败\n";
    }
    if (!fullwidthIconOk) {
        std::cerr << "selftest: 全半图标失败\n";
    }
    if (!pinyinOk) {
        std::cerr << "selftest: 全/双拼切换失败\n";
    }
    if (!dbusOk) {
        std::cerr << "selftest: D-Bus 状态异常\n";
    }
    if (!clickHidesOk) {
        std::cerr << "selftest: 点击保护判定失败\n";
    }
    if (!showOnEnglishOk) {
        std::cerr << "selftest: 英文态保持显示判定失败\n";
    }
    if (!noAcceptFocusOk) {
        std::cerr << "selftest: 窗口标志失败\n";
    }
    if (!logoOk) {
        std::cerr << "selftest: logo 资源或链接失败\n";
    }
    if (!logoTintOk) {
        std::cerr << "selftest: logo 主题着色失败\n";
    }
    if (!themeMenuOk) {
        std::cerr << "selftest: 皮肤菜单失败\n";
    }
    if (!skinFollowOk) {
        std::cerr << "selftest: 皮肤跟随失败\n";
    }
    if (!logoPxOk) {
        std::cerr << "selftest: logo 尺寸不是 24\n";
    }
    if (!altOverlayOk) {
        std::cerr << "selftest: 备用集浮层失败\n";
    }
    if (!emojiGridOk) {
        std::cerr << "selftest: 表情/符号选择器失败\n";
    }
    if (!kaomojiOk) {
        std::cerr << "selftest: 颜文字选择器失败\n";
    }
    if (!vkeyboardOk) {
        std::cerr << "selftest: 软键盘失败\n";
    }
    if (!phrasesGuiOk) {
        std::cerr << "selftest: 短语编辑器不可用\n";
    }
    if (!contextMenuOk) {
        std::cerr << "selftest: 右键菜单失败\n";
    }
    if (!logoMenuOk) {
        std::cerr << "selftest: 工具栏按钮菜单失败\n";
    }
    if (!toggleZhEnOk) {
        std::cerr << "selftest: 中英切换判定失败\n";
    }
    if (!togglePunctOk) {
        std::cerr << "selftest: 标点切换判定失败\n";
    }
    if (!skinPopupOk) {
        std::cerr << "selftest: 皮肤小窗失败\n";
    }
    if (!confRoundtripOk) {
        std::cerr << "selftest: Show 配置往返失败\n";
    }
    if (!userEmojiOk) {
        std::cerr << "selftest: 用户表合并失败\n";
    }
    if (!customRemoveOk) {
        std::cerr << "selftest: 选择器删除自定义条目失败\n";
    }
    if (!customMenuOk) {
        std::cerr << "selftest: 选择器右键菜单失败\n";
    }
    if (!customAddOk) {
        std::cerr << "selftest: 选择器新增自定义条目失败\n";
    }
    if (!customAddMenuOk) {
        std::cerr << "selftest: 选择器空白格菜单或表单失败\n";
    }
    return (configOk && lockOk && mapOk && dbusOk && clickHidesOk &&
            showOnEnglishOk && noAcceptFocusOk && logoOk && logoTintOk &&
            emojiGridOk && kaomojiOk && vkeyboardOk && themeMenuOk &&
            skinFollowOk && logoPxOk && altOverlayOk && phrasesGuiOk &&
            iconsOk && fullwidthOk && fullwidthIconOk && pinyinOk &&
            contextMenuOk && logoMenuOk && toggleZhEnOk && togglePunctOk &&
            skinPopupOk && confRoundtripOk && userEmojiOk &&
            customRemoveOk && customMenuOk && customAddOk &&
            customAddMenuOk)
               ? 0
               : 1;
}

} // namespace panel
} // namespace huixin
