#pragma once

#include <QColor>
#include <QPoint>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QWidget>

#include <memory>
#include <string>
#include <vector>

class QFileSystemWatcher;
class QLabel;
class QSettings;
class QSocketNotifier;
class QTimer;
class QToolButton;

namespace huixin {
namespace panel {

/// 命令行给出的一次性动作。
enum class Mode {
    Run,           // 没有参数：恢复上次显隐，并把已有窗口呼出
    Autostart,     // 开机自启，交给 AutoShow 决定
    Toggle,
    Show,
    Hide,
    ResetPosition,
    Selftest,
};

struct Options {
    Mode mode = Mode::Run;
    bool help = false;
};

/// 面板配置路径：$XDG_CONFIG_HOME/huixin/panel.conf。
QString panelConfigPath();
/// 单实例锁：$XDG_CACHE_HOME/huixin/panel.lock。
QString panelLockPath();
/// 本地 socket：$XDG_CACHE_HOME/huixin/panel.sock。
QString panelSocketPath();
/// 面板回传选词的 socket：$XDG_CACHE_HOME/huixin/panel-pick.sock。
QString panelPickSocketPath();
/// 只读查询该单实例锁是否被其它实例持有（锁文件或目录不存在算没在跑，不建目录、不改文件）。
bool panelRunning(const QString &lockPath);

/// 向正在运行的实例发一条命令。没人在跑返回 false。
bool sendCommand(const QString &command);

/// 给插件回发 `alt_pick k`。插件没起或连接失败返回 false。
bool sendAltPick(int index);

/// 给插件回发 `commit {"text":"…"}`，把文本直接上屏。
bool sendCommitText(const QString &text);

/// 给插件回发 `key {"sym":"BackSpace"}`，交给插件的 keyEvent 处理。
bool sendPanelKey(const QString &sym);

/// 给插件发 `toggle_fullwidth`，切换全角/半角。
bool sendToggleFullwidth();

/// 给插件发 `fullwidth_query`，让它回推当前全角状态。
bool sendFullwidthQuery();

/// 面板窗口标志：无边框、工具窗、置顶，且不接受焦点。
Qt::WindowFlags panelWindowFlags();

/// 点击保护毫秒数：点击后这段时间内不因输入法切换而隐藏。
constexpr qint64 kClickGuardMs = 800;

/// logo 点击打开的项目主页。
constexpr const char *kRepositoryUrl = "https://github.com/Antruly/huixin-ime";

/// 面板 logo 边长（像素）。
constexpr int kLogoPixels = 24;

/// 图标按钮统一尺寸。
constexpr int kIconButtonWidth = 36;
constexpr int kIconButtonHeight = 30;

/// 当前输入法是否 fcitx5 的键盘/英文布局（keyboard-*、pinyin 等）。
bool isEnglishLayoutIm(const QString &im);

/// 当前输入法下悬浮条是否保持显示：会心或英文态（HideOnEnglish 关闭时）。
bool shouldShowForIm(const QString &im, bool hideOnEnglish);

/// 输入法不是会心/英文时是否该隐藏面板。
/// 点击保护期内或拖拽中不隐藏。
bool shouldHideForIm(const QString &im, bool autoShowEnabled, qint64 nowMs,
                     qint64 lastClickMs, bool dragging,
                     bool hideOnEnglish = false);

/// 版本行：huixin-panel <版本>，不带换行。
std::string versionText();

/// 不建窗，验证配置、锁、D-Bus、按钮映射、窗口标志、点击保护与皮肤跟随。
int runSelftest();

/// 跟当前 fcitx5 主题配套的悬浮条配色。
struct SkinPalette {
    QColor background;
    QColor border;
    QColor text;
    QColor dimText;
    QColor accent;
    QColor highlightBackground;
    QColor highlightText;
    QColor buttonBackground;
    QColor buttonHover;
    QColor buttonPressed;
    QColor toastBackground;
    QColor toastForeground;
    QColor toastBorder;
    bool lightBackground = false;
    bool isFallback = true;
};

/// 按主题名映射配色；未知或读不到时返回深色兜底。
SkinPalette skinPaletteForTheme(const QString &theme);
/// 读 classicui.conf 的顶层 Theme=；只读，文件不存在或没有该键返回空。
QString readConfiguredTheme(const QString &configPath);

class AltOverlay;
class PickerOverlay;
class VirtualKeyboardOverlay;

/// 无边框小条。只做窗口、按钮与事件订阅，不常驻轮询。
class Panel : public QWidget {
    Q_OBJECT

public:
    explicit Panel(const QString &configPath, QWidget *parent = nullptr);
    ~Panel() override;

    /// 单实例 socket 服务端。端口交给事件循环，不额外开线程。
    bool startServer();

    /// 启动时的动作：显式 show/hide/toggle 或恢复上次状态。
    void applyInitial(Mode mode);

    void showPanel();
    void hidePanel();
    void togglePanel();
    void resetPosition();

    /// 另一实例或引擎通过 socket 发来的命令。
    void handleCommand(const QString &command);

    /// 六个按钮的图标与动作名，自检也读这张表。
    struct ButtonSpec {
        const char *label;
        const char *action;
    };
    static const std::vector<ButtonSpec> &buttonSpecs();

protected:
    void paintEvent(QPaintEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private slots:
    void onNewConnection();
    void onInputMethodUpdated();
    void onPropertiesChanged(const QString &interfaceName,
                             const QVariantMap &changed,
                             const QStringList &invalidated);
    void onNameOwnerChanged(const QString &name, const QString &oldOwner,
                            const QString &newOwner);
    void clearToast();

private:
    void buildUi();
    /// 按当前内容收紧窗口尺寸；反馈行出现/消失时调用。
    void relayout();
    void onButtonClicked(const QString &action);

    void wireDbus();
    bool autoShow() const;
    bool hideOnEnglish() const;
    QString currentInputMethod() const;
    void applyAutoShow();
    void autoHideIfNeeded();

    void applyAltMessage(const QString &payload);
    void onAltPick(int index);

    void switchToHuixin();
    void switchToHuixinIfNeeded();
    void openSettings();
    void updateFullwidthButton();
    void updatePinyinButton();
    void togglePinyinMode();
    void showContextMenu(const QPoint &globalPos);
    void togglePicker(bool emoji);
    void toggleEmojiPicker();
    void toggleSymbolPicker();
    void toggleVirtualKeyboard();
    void hidePopovers();
    void applySkinFromConfig();
    void applySkin(const QString &theme, const SkinPalette &palette);
    void checkExternalThemeChange();
    void watchThemeConfig();
    /// 按钮做不到的动作在条上给一句可见反馈，不静默。
    void showToast(const QString &text);

    QPoint defaultPosition() const;
    bool positionOnScreen(const QPoint &pos) const;
    void restorePosition();
    void savePosition();
    void saveVisible(bool visible);

    QString configPath_;
    std::unique_ptr<QSettings> settings_;
    std::vector<QToolButton *> buttons_;
    QToolButton *fullwidthButton_ = nullptr;
    QToolButton *pinyinButton_ = nullptr;
    QString lastShuangpinScheme_;
    QLabel *logo_ = nullptr;
    QLabel *toast_ = nullptr;
    std::unique_ptr<AltOverlay> altOverlay_;
    std::unique_ptr<PickerOverlay> pickerOverlay_;
    std::unique_ptr<VirtualKeyboardOverlay> keyboardOverlay_;
    QTimer *toastTimer_ = nullptr;
    QTimer *skinTimer_ = nullptr;
    QFileSystemWatcher *themeWatcher_ = nullptr;

    SkinPalette palette_;
    QString currentTheme_;
    bool fullwidth_ = false;
    bool menuOpen_ = false;

    int serverFd_ = -1;
    QSocketNotifier *serverNotifier_ = nullptr;

    bool dragging_ = false;
    bool logoPress_ = false;
    QPoint logoPressGlobal_;
    QPoint dragOffset_;
    qint64 lastClickMs_ = 0;
};

} // namespace panel
} // namespace huixin
