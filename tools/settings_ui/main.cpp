// huixin-settings-ui：会心输入法的自有设置中心窗口。
// 五个页面：常规 / 短语 / 皮肤 / 词库导入 / 关于。
// 配置直接读写 huixin.conf；皮肤调用 huixin-theme；不启动 fcitx5-configtool。

#include "config_keys.h"
#include "core/user_dict.h"
#include "fcitx5/config.h"

#include <QAbstractButton>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMap>
#include <QStringList>
#include <QPainter>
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
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTemporaryDir>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <cstddef>
#include <cstdlib>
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

#ifndef HUIXIN_VERSION
#define HUIXIN_VERSION "0.0.0"
#endif

namespace {

constexpr int kExitOk = 0;
constexpr int kExitFail = 1;
constexpr int kExitUsage = 2;

constexpr char kRepositoryUrl[] = "https://github.com/Antruly/huixin-ime";

void usage(std::ostream &out) {
    out << "用法: huixin-settings-ui [--selftest]\n"
           "  --version          打版本号（配合 --json 输出单行 JSON {\"version\":\"…\"}）\n"
           "  --selftest         不开窗，验五页构造、配置写盘、皮肤卡片与词库导入\n"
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
        {"DualTrack", "双轨展示", "候选窗排出学习排序与原始顺序两条轨。",
         KnobKind::Bool, 0, 0},
        {"Traditional", "繁体输出", "上屏汉字按单字简转繁。",
         KnobKind::Bool, 0, 0},
        {"RetopSeconds", "重打置顶时长（秒）",
         "退格重打或撤回改选后的置顶时长，0 关闭。", KnobKind::Int,
         huixin::kRetopSecondsMin, huixin::kRetopSecondsMax},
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
        title->setStyleSheet(QStringLiteral(
            "font-size: 18px; font-weight: bold; color: #1C2430;"));
        layout->addWidget(title);

        auto *subtitle = new QLabel(
            QStringLiteral("修改即写入 huixin.conf 并请求输入法重载。"), this);
        subtitle->setStyleSheet(QStringLiteral("color: #6B6358;"));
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
                combo->addItem(QStringLiteral("全拼 (none)"),
                               QStringLiteral("none"));
                combo->addItem(QStringLiteral("小鹤双拼 (flypy)"),
                               QStringLiteral("flypy"));
                combo->addItem(QStringLiteral("微软双拼 (ms)"),
                               QStringLiteral("ms"));
                combo->addItem(QStringLiteral("智能 ABC (abc)"),
                               QStringLiteral("abc"));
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
        layout->addWidget(status_);
    }

    void setStatus(const QString &text, bool error) {
        if (!status_) {
            return;
        }
        status_->setStyleSheet(
            error ? QStringLiteral("color: #B00020;")
                  : QStringLiteral("color: #4B4439;"));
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
            const int index = combo->findData(value);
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
        title->setStyleSheet(QStringLiteral(
            "font-size: 18px; font-weight: bold; color: #1C2430;"));
        layout->addWidget(title);

        auto *subtitle = new QLabel(
            QStringLiteral("保存到用户短语表，文件变化后输入法下一次按键自动重载。"),
            this);
        subtitle->setStyleSheet(QStringLiteral("color: #6B6358;"));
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
        layout->addWidget(hint_);

        pathLabel_ = new QLabel(path_, this);
        pathLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
        pathLabel_->setStyleSheet(QStringLiteral("color: #6B6358;"));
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
        hint_->setStyleSheet(error ? QStringLiteral("color: #B00020;")
                                   : QStringLiteral("color: #4B4439;"));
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

// ---- 皮肤页 ----

struct ThemeSpec {
    const char *theme;
    const char *title;
    const char *background;
    const char *border;
    const char *text;
    const char *accent;
};

const std::vector<ThemeSpec> &themeSpecs() {
    static const std::vector<ThemeSpec> specs = {
        {"huixin", "会心·纸墨", "#F4EEE2", "#D9D2C4", "#1C2430",
         "#C9492F"},
        {"huixin-ink", "会心·墨", "#1C2027", "#2B3442", "#E8E3D9",
         "#C9492F"},
        {"huixin-ivory", "会心·象牙", "#FAF7F0", "#D9D2C4", "#2B3442",
         "#C9492F"},
        {"huixin-contrast", "会心·高对比", "#000000", "#FFFFFF", "#FFFFFF",
         "#C9492F"},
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
            painter.setPen(QPen(accent, 2));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(box.adjusted(1, 1, -1, -1), 8, 8);
            painter.setPen(accent);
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

    bool applyTheme(const QString &theme) {
        if (!liveTools_) {
            setStatus(QStringLiteral("自检模式不切换皮肤"), false);
            return false;
        }
        if (!runThemeTool({QStringLiteral("on"), theme})) {
            setStatus(QStringLiteral("切换失败: ") + theme, true);
            return false;
        }
        refreshCurrent();
        setStatus(QStringLiteral("已切换皮肤: ") + theme, false);
        return true;
    }

    bool restoreTheme() {
        if (!liveTools_) {
            setStatus(QStringLiteral("自检模式不还原主题"), false);
            return false;
        }
        if (!runThemeTool({QStringLiteral("off")})) {
            setStatus(QStringLiteral("没有可还原的原主题"), true);
            return false;
        }
        refreshCurrent();
        setStatus(QStringLiteral("已还原原主题"), false);
        return true;
    }

private:
    void buildUi() {
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(18, 16, 18, 14);
        layout->setSpacing(12);

        auto *title = new QLabel(QStringLiteral("皮肤"), this);
        title->setStyleSheet(QStringLiteral(
            "font-size: 18px; font-weight: bold; color: #1C2430;"));
        layout->addWidget(title);

        auto *subtitle = new QLabel(
            QStringLiteral("一键切换会心皮肤（写入 classicui.conf 的 Theme 与 Font）。"),
            this);
        subtitle->setStyleSheet(QStringLiteral("color: #6B6358;"));
        subtitle->setWordWrap(true);
        layout->addWidget(subtitle);

        auto *cardsRow = new QHBoxLayout;
        cardsRow->setSpacing(12);
        for (const ThemeSpec &spec : themeSpecs()) {
            auto *card = new ThemeCard(spec, this);
            const QString theme = card->themeName();
            connect(card, &QAbstractButton::clicked, this,
                    [this, theme] { applyTheme(theme); });
            cardsRow->addWidget(card);
            cards_.push_back(card);
        }
        cardsRow->addStretch();
        layout->addLayout(cardsRow);

        auto *actions = new QHBoxLayout;
        auto *restoreButton = new QPushButton(QStringLiteral("还原原主题"), this);
        restoreButton->setObjectName(QStringLiteral("skinRestore"));
        connect(restoreButton, &QPushButton::clicked, this,
                [this] { restoreTheme(); });
        actions->addWidget(restoreButton);
        actions->addStretch();
        layout->addLayout(actions);

        hint_ = new QLabel(
            QStringLiteral("切换后需重启输入法生效；悬浮条每秒读取主题并跟随换肤。"),
            this);
        hint_->setStyleSheet(QStringLiteral("color: #6B6358;"));
        hint_->setWordWrap(true);
        layout->addWidget(hint_);
        layout->addStretch();
    }

    void setStatus(const QString &text, bool error) {
        if (!hint_) {
            return;
        }
        hint_->setStyleSheet(error ? QStringLiteral("color: #B00020;")
                                   : QStringLiteral("color: #4B4439;"));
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

    bool runThemeTool(const QStringList &args) {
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
        return process.exitStatus() == QProcess::NormalExit &&
               process.exitCode() == 0;
    }

    QString classicUiPath_;
    bool liveTools_ = true;
    QString currentTheme_;
    std::vector<ThemeCard *> cards_;
    QLabel *hint_ = nullptr;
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
        title->setStyleSheet(QStringLiteral(
            "font-size: 18px; font-weight: bold; color: #1C2430;"));
        layout->addWidget(title);

        auto *subtitle = new QLabel(
            QStringLiteral("选一个 txt 文件导入常用词，每行「词<TAB>拼音」；也支持导出文件头行。"),
            this);
        subtitle->setStyleSheet(QStringLiteral("color: #6B6358;"));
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
        layout->addWidget(status_);

        pathLabel_ = new QLabel(dictPath_, this);
        pathLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
        pathLabel_->setStyleSheet(QStringLiteral("color: #6B6358;"));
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
        status_->setStyleSheet(error ? QStringLiteral("color: #B00020;")
                                     : QStringLiteral("color: #4B4439;"));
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

// ---- 关于页 ----

class AboutPage : public QWidget {
public:
    explicit AboutPage(QWidget *parent = nullptr) : QWidget(parent) {
        setObjectName(QStringLiteral("aboutPage"));
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(18, 16, 18, 14);
        layout->setSpacing(12);

        auto *title = new QLabel(QStringLiteral("关于"), this);
        title->setStyleSheet(QStringLiteral(
            "font-size: 18px; font-weight: bold; color: #1C2430;"));
        layout->addWidget(title);

        auto *name = new QLabel(QStringLiteral("会心输入法"), this);
        name->setStyleSheet(QStringLiteral(
            "font-size: 22px; font-weight: bold; color: #C9492F;"));
        layout->addWidget(name);

        versionLabel_ = new QLabel(
            QStringLiteral("版本：") + QString::fromLatin1(HUIXIN_VERSION), this);
        versionLabel_->setObjectName(QStringLiteral("aboutVersion"));
        versionLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
        layout->addWidget(versionLabel_);

        auto *description = new QLabel(
            QStringLiteral("会从你的退格、重选和撤回里学习的拼音输入法。"), this);
        description->setStyleSheet(QStringLiteral("color: #4B4439;"));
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

// ---- 主窗口 ----

struct WindowOptions {
    QString configPath;
    QString phrasesPath;
    QString userDictPath;
    QString classicUiPath;
    bool liveTools = true;
};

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
        if (opts.phrasesPath.isEmpty()) {
            opts.phrasesPath = defaultPhrasesFile();
        }
        if (opts.userDictPath.isEmpty()) {
            opts.userDictPath = defaultUserDictFile();
        }
        if (opts.classicUiPath.isEmpty()) {
            opts.classicUiPath = defaultClassicUiFile();
        }
        buildUi(opts);
    }

    int pageCount() const { return stack_->count(); }

    QWidget *pageAt(int index) const { return stack_->widget(index); }

    QListWidget *tabs() const { return tabs_; }

    GeneralPage *generalPage() const { return generalPage_; }
    PhrasePage *phrasePage() const { return phrasePage_; }
    SkinPage *skinPage() const { return skinPage_; }
    DictPage *dictPage() const { return dictPage_; }
    AboutPage *aboutPage() const { return aboutPage_; }

private:
    void buildUi(const WindowOptions &opts) {
        setStyleSheet(QStringLiteral(R"(
QWidget { background: #F4EEE2; color: #1C2430; font-size: 13px; }
QListWidget#settingsTabs {
    background: #EDE5D6; border: none; outline: 0; padding: 6px;
    border-radius: 8px;
}
QListWidget#settingsTabs::item {
    padding: 10px 12px; border-radius: 6px; margin: 2px 0;
}
QListWidget#settingsTabs::item:selected {
    background: #EFDACC; color: #C9492F; font-weight: bold;
}
QListWidget#settingsTabs::item:hover:!selected { background: #F4EEE2; }
QPushButton {
    background: #E9E1D2; border: 1px solid #D9D2C4;
    border-radius: 6px; padding: 6px 12px;
}
QPushButton:hover { background: #EFDACC; }
QPushButton:disabled { color: #A89F8F; }
QLineEdit, QSpinBox, QComboBox, QPlainTextEdit, QTableWidget {
    background: #FAF7F0; border: 1px solid #D9D2C4;
    border-radius: 5px; padding: 3px;
}
QTableWidget::item:selected { background: #EFDACC; color: #1C2430; }
QHeaderView::section {
    background: #EDE5D6; color: #1C2430; border: none;
    border-bottom: 1px solid #D9D2C4; padding: 4px;
}
QCheckBox { spacing: 8px; }
)"));

        auto *root = new QHBoxLayout(this);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(0);

        auto *side = new QVBoxLayout;
        side->setContentsMargins(14, 16, 10, 16);
        side->setSpacing(10);
        auto *brand = new QLabel(QStringLiteral("会心设置中心"), this);
        brand->setStyleSheet(QStringLiteral(
            "font-size: 16px; font-weight: bold; color: #C9492F;"));
        side->addWidget(brand);

        tabs_ = new QListWidget(this);
        tabs_->setObjectName(QStringLiteral("settingsTabs"));
        tabs_->setFixedWidth(132);
        tabs_->setFrameShape(QFrame::NoFrame);
        const QStringList names = {QStringLiteral("常规"), QStringLiteral("短语"),
                                   QStringLiteral("皮肤"),
                                   QStringLiteral("词库导入"),
                                   QStringLiteral("关于")};
        tabs_->addItems(names);
        side->addWidget(tabs_, 1);
        root->addLayout(side);

        stack_ = new QStackedWidget(this);
        stack_->setObjectName(QStringLiteral("settingsStack"));
        generalPage_ = new GeneralPage(opts.configPath, opts.liveTools, this);
        phrasePage_ = new PhrasePage(opts.phrasesPath, this);
        skinPage_ = new SkinPage(opts.classicUiPath, opts.liveTools, this);
        dictPage_ = new DictPage(opts.userDictPath, this);
        aboutPage_ = new AboutPage(this);
        stack_->addWidget(generalPage_);
        stack_->addWidget(phrasePage_);
        stack_->addWidget(skinPage_);
        stack_->addWidget(dictPage_);
        stack_->addWidget(aboutPage_);
        root->addWidget(stack_, 1);

        connect(tabs_, &QListWidget::currentRowChanged, stack_,
                &QStackedWidget::setCurrentIndex);
        tabs_->setCurrentRow(0);
    }

    QListWidget *tabs_ = nullptr;
    QStackedWidget *stack_ = nullptr;
    GeneralPage *generalPage_ = nullptr;
    PhrasePage *phrasePage_ = nullptr;
    SkinPage *skinPage_ = nullptr;
    DictPage *dictPage_ = nullptr;
    AboutPage *aboutPage_ = nullptr;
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
        WindowOptions options;
        options.configPath = dir.filePath(QStringLiteral("huixin.conf"));
        options.phrasesPath = dir.filePath(QStringLiteral("phrases.txt"));
        options.userDictPath = dir.filePath(QStringLiteral("userdict.txt"));
        options.classicUiPath = dir.filePath(QStringLiteral("classicui.conf"));
        options.liveTools = false;

        writeFileUtf8(options.phrasesPath, "demo\t示例\n");
        writeFileUtf8(options.classicUiPath,
                      "Theme=huixin\nFont=Sans 10\n");

        SettingsWindow window(options);
        harness.check("pages",
                      window.pageCount() == 5 && window.tabs()->count() == 5 &&
                          window.generalPage() && window.phrasePage() &&
                          window.skinPage() && window.dictPage() &&
                          window.aboutPage(),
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
        const bool controlsOk = general->controlCount() >= 22;
        const bool writePageSize = general->setConfigValue(
            QStringLiteral("PageSize"), QStringLiteral("8"));
        const bool writeLearning = general->setConfigValue(
            QStringLiteral("Learning"), QStringLiteral("true"));
        const bool writeShuangpin = general->setConfigValue(
            QStringLiteral("Shuangpin"), QStringLiteral("flypy"));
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
            general->widgetValue(QStringLiteral("PageSize")) ==
                QLatin1String("8") &&
            confText.find("PageSize=8\n") != std::string::npos &&
            confText.find("Learning=True\n") != std::string::npos;
        if (fileLines.size() >= 2) {
            for (const QString &line : fileLines) {
                std::cout << "config-line: " << line.toStdString() << '\n';
            }
        }
        harness.check("config-write",
                      controlsOk && writePageSize && writeLearning &&
                          writeShuangpin && fileLines.size() >= 2,
                      fileLines.join(QStringLiteral(" | ")));
        harness.check("config-readback", diskOk,
                      QStringLiteral("PageSize=") +
                          general->diskValue(QStringLiteral("PageSize")) +
                          QStringLiteral(" Learning=") +
                          general->diskValue(QStringLiteral("Learning")));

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
            skin->cardCount() == 4 &&
            skins.contains(QStringLiteral("huixin")) &&
            skins.contains(QStringLiteral("huixin-ink")) &&
            skins.contains(QStringLiteral("huixin-ivory")) &&
            skins.contains(QStringLiteral("huixin-contrast")) &&
            skin->currentTheme() == QLatin1String("huixin");
        harness.check("skin-cards", skinOk,
                      skins.join(QStringLiteral(",")));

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

        harness.check("offscreen",
                      QGuiApplication::platformName() ==
                          QLatin1String("offscreen"),
                      QGuiApplication::platformName());

        std::cout << "total=" << harness.total << " pass=" << harness.pass
                  << " fail=" << harness.fail << '\n';
        result = harness.fail == 0 ? kExitOk : kExitFail;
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
        }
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
    SettingsWindow window(WindowOptions{});
    window.resize(820, 580);
    window.show();
    return app.exec();
}
