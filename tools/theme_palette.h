#pragma once

// 主题到调色板的统一映射：面板、设置中心、短语编辑器共用。
// 自带六套主题用内置表；其它名字按 theme.conf 的颜色键解析，缺键回退。

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QString>
#include <QStringList>

#include <algorithm>
#include <cmath>

namespace huixin {
namespace theme {

struct Palette {
    QColor bg;
    QColor border;
    QColor fg;
    QColor fgDim;
    QColor accent;
    QColor hlText;
    QColor hlBg;
    QColor hover;
    bool light = false;
    bool isFallback = true;
    QString name;
};

inline QString homeDir() {
    const QByteArray home = qgetenv("HOME");
    if (!home.isEmpty()) {
        return QString::fromLocal8Bit(home);
    }
    return QDir::homePath();
}

inline QString xdgDir(const char *variable, const char *fallback) {
    const QByteArray value = qgetenv(variable);
    if (!value.isEmpty() && QDir::isAbsolutePath(QString::fromLocal8Bit(value))) {
        return QString::fromLocal8Bit(value);
    }
    return homeDir() + QLatin1Char('/') + QLatin1String(fallback);
}

inline QString classicUiConfigPath() {
    return xdgDir("XDG_CONFIG_HOME", ".config") +
           QStringLiteral("/fcitx5/conf/classicui.conf");
}

/// 读 classicui.conf 顶层 Theme=；只读，文件不存在或没有该键返回空。
inline QString readConfiguredTheme(const QString &configPath) {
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

inline QString themeConfPath(const QString &theme) {
    if (theme.isEmpty() || theme.contains(QLatin1Char('/')) ||
        theme.contains(QLatin1String(".."))) {
        return {};
    }
    const QStringList candidates = {
        xdgDir("XDG_DATA_HOME", ".local/share") +
            QStringLiteral("/fcitx5/themes/%1/theme.conf").arg(theme),
        QStringLiteral("/usr/share/fcitx5/themes/%1/theme.conf").arg(theme),
#ifdef HUIXIN_SOURCE_DIR
        QStringLiteral(HUIXIN_SOURCE_DIR) +
            QStringLiteral("/data/themes/%1/theme.conf").arg(theme)
#endif
    };
    for (const QString &path : candidates) {
        if (QFileInfo(path).isReadable()) {
            return path;
        }
    }
    return {};
}

inline QString themeConfValue(const QString &path, const QString &section,
                              const QString &key) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return {};
    }
    const QStringList lines =
        QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'));
    QString current;
    for (QString line : lines) {
        line.remove(QLatin1Char('\r'));
        const QString trimmed = line.trimmed();
        if (trimmed.startsWith(QLatin1Char('[')) &&
            trimmed.endsWith(QLatin1Char(']'))) {
            current = trimmed.mid(1, trimmed.size() - 2).trimmed();
            continue;
        }
        if (current != section) {
            continue;
        }
        const int eq = line.indexOf(QLatin1Char('='));
        if (eq < 0 || line.left(eq).trimmed() != key) {
            continue;
        }
        QString value = line.mid(eq + 1).trimmed();
        if (value.size() >= 2 && value.startsWith(QLatin1Char('"')) &&
            value.endsWith(QLatin1Char('"'))) {
            value = value.mid(1, value.size() - 2);
        }
        return value;
    }
    return {};
}

inline QColor confColor(const QString &path, const QString &section,
                        const QString &key) {
    return QColor(themeConfValue(path, section, key));
}

inline QColor withAlpha(QColor color, int alpha) {
    color.setAlpha(alpha);
    return color;
}

inline QColor mixRgb(const QColor &base, const QColor &tint, qreal t) {
    const qreal u = std::clamp(t, 0.0, 1.0);
    return QColor::fromRgbF(base.redF() * (1.0 - u) + tint.redF() * u,
                            base.greenF() * (1.0 - u) + tint.greenF() * u,
                            base.blueF() * (1.0 - u) + tint.blueF() * u);
}

inline QString colorCss(const QColor &color) {
    if (color.alpha() == 255) {
        return color.name(QColor::HexRgb).toUpper();
    }
    return QStringLiteral("rgba(%1, %2, %3, %4)")
        .arg(color.red())
        .arg(color.green())
        .arg(color.blue())
        .arg(color.alpha());
}

inline qreal linearChannel(int value) {
    const qreal c = static_cast<qreal>(value) / 255.0;
    return c <= 0.03928 ? c / 12.92
                        : std::pow((c + 0.055) / 1.055, 2.4);
}

inline qreal relativeLuminance(const QColor &color) {
    return 0.2126 * linearChannel(color.red()) +
           0.7152 * linearChannel(color.green()) +
           0.0722 * linearChannel(color.blue());
}

inline qreal contrastRatio(const QColor &a, const QColor &b) {
    const qreal la = relativeLuminance(a);
    const qreal lb = relativeLuminance(b);
    const qreal hi = std::max(la, lb);
    const qreal lo = std::min(la, lb);
    return (hi + 0.05) / (lo + 0.05);
}

inline Palette fallbackPalette() {
    Palette p;
    p.bg = QColor(26, 26, 30, 235);
    p.border = QColor(255, 255, 255, 55);
    p.fg = QColor(0xf4, 0xf4, 0xf5);
    p.fgDim = QColor(0xa8, 0xa8, 0xb0);
    p.accent = QColor(0xc9, 0x49, 0x2f);
    p.hlText = QColor(0xf4, 0xf4, 0xf5);
    p.hlBg = QColor(58, 58, 66);
    p.hover = QColor(255, 255, 255, 52);
    p.light = false;
    p.isFallback = true;
    return p;
}

inline Palette builtinPalette(const QString &theme) {
    Palette p;
    p.isFallback = false;
    p.name = theme;
    if (theme == QLatin1String("huixin")) {
        p.bg = QColor(QStringLiteral("#F4EEE2"));
        p.border = QColor(QStringLiteral("#D9D2C4"));
        p.fg = QColor(QStringLiteral("#1C2430"));
        p.fgDim = QColor(QStringLiteral("#7C7568"));
        p.accent = QColor(QStringLiteral("#C9492F"));
        p.hlText = QColor(QStringLiteral("#C9492F"));
        p.hlBg = QColor(QStringLiteral("#EFDACC"));
        p.hover = withAlpha(p.fg, 26);
        p.light = true;
        return p;
    }
    if (theme == QLatin1String("huixin-ivory")) {
        p.bg = QColor(QStringLiteral("#FAF7F0"));
        p.border = QColor(QStringLiteral("#2B3442"));
        p.fg = QColor(QStringLiteral("#2B3442"));
        p.fgDim = QColor(QStringLiteral("#2B3442"));
        p.accent = QColor(QStringLiteral("#C9492F"));
        p.hlText = QColor(QStringLiteral("#2B3442"));
        p.hlBg = QColor(QStringLiteral("#EDE3C8"));
        p.hover = withAlpha(p.fg, 26);
        p.light = true;
        return p;
    }
    if (theme == QLatin1String("huixin-ink")) {
        p.bg = QColor(QStringLiteral("#1C2027"));
        p.border = QColor(QStringLiteral("#2B3442"));
        p.fg = QColor(QStringLiteral("#E8E3D9"));
        p.fgDim = QColor(QStringLiteral("#D9D2C4"));
        p.accent = QColor(QStringLiteral("#C9492F"));
        p.hlText = QColor(QStringLiteral("#E8E3D9"));
        p.hlBg = QColor(QStringLiteral("#3A2F2A"));
        p.hover = withAlpha(p.fg, 26);
        p.light = false;
        return p;
    }
    if (theme == QLatin1String("huixin-contrast")) {
        p.bg = QColor(QStringLiteral("#000000"));
        p.border = QColor(QStringLiteral("#FFFFFF"));
        p.fg = QColor(QStringLiteral("#FFFFFF"));
        p.fgDim = QColor(QStringLiteral("#FFFFFF"));
        p.accent = QColor(QStringLiteral("#FFD400"));
        p.hlText = QColor(QStringLiteral("#000000"));
        p.hlBg = QColor(QStringLiteral("#FFD400"));
        p.hover = withAlpha(p.fg, 26);
        p.light = false;
        return p;
    }
    if (theme == QLatin1String("huixin-fresh")) {
        p.bg = QColor(QStringLiteral("#F7FBFF"));
        p.border = QColor(QStringLiteral("#D3E2F0"));
        p.fg = QColor(QStringLiteral("#1B3A5C"));
        p.fgDim = QColor(QStringLiteral("#1B3A5C"));
        p.accent = QColor(QStringLiteral("#1F6FD0"));
        p.hlText = QColor(QStringLiteral("#1F6FD0"));
        p.hlBg = QColor(QStringLiteral("#DCEBFA"));
        p.hover = withAlpha(p.fg, 26);
        p.light = true;
        return p;
    }
    if (theme == QLatin1String("huixin-neon")) {
        p.bg = QColor(QStringLiteral("#0B1020"));
        p.border = QColor(QStringLiteral("#1E2A44"));
        p.fg = QColor(QStringLiteral("#C9D6F2"));
        p.fgDim = QColor(QStringLiteral("#5F7BA8"));
        p.accent = QColor(QStringLiteral("#2CF2FF"));
        p.hlText = QColor(QStringLiteral("#2CF2FF"));
        p.hlBg = QColor(QStringLiteral("#0E2C3F"));
        p.hover = QColor(44, 242, 255, 36);
        p.light = false;
        return p;
    }
    return fallbackPalette();
}

inline bool isBuiltinTheme(const QString &theme) {
    return theme == QLatin1String("huixin") ||
           theme == QLatin1String("huixin-ivory") ||
           theme == QLatin1String("huixin-ink") ||
           theme == QLatin1String("huixin-contrast") ||
           theme == QLatin1String("huixin-fresh") ||
           theme == QLatin1String("huixin-neon");
}

inline Palette paletteForTheme(const QString &theme) {
    if (isBuiltinTheme(theme)) {
        return builtinPalette(theme);
    }
    if (theme.isEmpty()) {
        return fallbackPalette();
    }
    const QString path = themeConfPath(theme);
    if (path.isEmpty()) {
        return fallbackPalette();
    }
    const QColor bg = confColor(path, QStringLiteral("InputPanel/Background"),
                                QStringLiteral("Color"));
    const QColor fg = confColor(path, QStringLiteral("InputPanel"),
                                QStringLiteral("NormalColor"));
    if (!bg.isValid() || !fg.isValid()) {
        return fallbackPalette();
    }
    Palette p;
    p.name = theme;
    p.isFallback = false;
    p.bg = bg;
    p.fg = fg;
    p.light = bg.lightness() > 128;
    QColor border = confColor(path,
                              QStringLiteral("InputPanel/Background"),
                              QStringLiteral("BorderColor"));
    p.border = border.isValid() ? border : fg;
    QColor fgDim = confColor(path, QStringLiteral("InputPanel"),
                             QStringLiteral("CandidateLabelColor"));
    p.fgDim = fgDim.isValid() ? fgDim : fg;
    QColor hlBg = confColor(path, QStringLiteral("InputPanel/Highlight"),
                            QStringLiteral("Color"));
    if (!hlBg.isValid()) {
        hlBg = confColor(path, QStringLiteral("InputPanel"),
                         QStringLiteral("HighlightBackgroundColor"));
    }
    p.hlBg = hlBg.isValid() ? hlBg : mixRgb(bg, fg, 0.12);
    QColor hlText = confColor(path, QStringLiteral("InputPanel"),
                              QStringLiteral("HighlightCandidateColor"));
    p.hlText = hlText.isValid() ? hlText : fg;
    QColor accent = hlText;
    if (!accent.isValid() || accent == fg) {
        const QColor highlightBorder =
            confColor(path, QStringLiteral("InputPanel/Highlight"),
                      QStringLiteral("BorderColor"));
        if (highlightBorder.isValid() && highlightBorder != p.hlBg &&
            highlightBorder != fg) {
            accent = highlightBorder;
        }
    }
    if (!accent.isValid()) {
        accent = QColor(QStringLiteral("#C9492F"));
    }
    p.accent = accent;
    p.hover = withAlpha(accent, 36);
    return p;
}

/// logo 着色：浅色用墨字 fg；深色用对比够的 hlText，不够就退回 fg。
inline QColor logoColor(const Palette &p) {
    if (!p.light && p.hlText.isValid() && p.hlText.alpha() > 0 &&
        contrastRatio(p.hlText, p.bg) >= 3.0) {
        return p.hlText;
    }
    return p.fg;
}

inline QColor dangerColor(const Palette &p) {
    return p.light ? QColor(QStringLiteral("#B00020"))
                   : QColor(QStringLiteral("#FF8A80"));
}

/// 卡片底色：浅色向白提，深色向字色提一点。
inline QColor surfaceColor(const Palette &p) {
    return p.light ? mixRgb(p.bg, QColor(Qt::white), 0.55)
                   : mixRgb(p.bg, p.fg, 0.07);
}

/// 次级底色：侧栏、按钮、表头、Tab 栏。
inline QColor subtleColor(const Palette &p) {
    return p.light ? mixRgb(p.bg, p.fg, 0.08)
                   : mixRgb(p.bg, p.fg, 0.14);
}

inline QColor zebraColor(const Palette &p) {
    return p.light ? mixRgb(p.bg, p.fg, 0.025)
                   : mixRgb(p.bg, p.fg, 0.035);
}

} // namespace theme
} // namespace huixin
