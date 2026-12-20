#include "panel.h"

#include <QApplication>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QIcon>
#include <QImage>
#include <QLabel>
#include <QLockFile>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QProcess>
#include <QScreen>
#include <QSet>
#include <QSettings>
#include <QSocketNotifier>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <cstring>
#include <iostream>
#include <memory>
#include <string>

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

constexpr char kLogoResource[] = ":/huixin/icons/huixin-22.png";

/// 面板 logo：仓库里的 22px 图标缩到 18px。
QPixmap logoScaledPixmap() {
    QPixmap source(QString::fromLatin1(kLogoResource));
    if (source.isNull()) {
        return {};
    }
    return source.scaled(kLogoPixels, kLogoPixels, Qt::KeepAspectRatio,
                         Qt::SmoothTransformation);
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

QString cacheBaseDir() { return xdgDir("XDG_CACHE_HOME", ".cache"); }

QString phrasesPath() { return configBaseDir() + "/huixin/phrases.txt"; }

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

QString panelConfigPath() { return configBaseDir() + "/huixin/panel.conf"; }

QString panelLockPath() { return cacheBaseDir() + "/huixin/panel.lock"; }

QString panelSocketPath() { return cacheBaseDir() + "/huixin/panel.sock"; }

Qt::WindowFlags panelWindowFlags() {
    return Qt::FramelessWindowHint | Qt::Tool | Qt::WindowStaysOnTopHint |
           Qt::WindowDoesNotAcceptFocus;
}

bool shouldHideForIm(const QString &im, bool autoShowEnabled, qint64 nowMs,
                     qint64 lastClickMs, bool dragging) {
    if (!autoShowEnabled || im.isEmpty() || dragging) {
        return false;
    }
    if (im == QLatin1String("huixin")) {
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

const std::vector<Panel::ButtonSpec> &Panel::buttonSpecs() {
    static const std::vector<ButtonSpec> specs = {
        {"设置", "huixin-settings"},
        {"符号", "huixin-symbols"},
        {"表情", "huixin-emoji"},
        {"全半", "huixin-fullwidth"},
        {"键盘", "huixin-vkeyboard"},
        {"短语", "huixin-phrases"},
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

    buildUi();
    relayout();
    restorePosition();
    wireDbus();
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

    auto *layout = new QHBoxLayout();
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);

    // 按钮文字就是图标；不引图标主题之外的新资源。
    const QString style = QStringLiteral(
        "QToolButton {"
        "  color: #f4f4f5;"
        "  background: rgba(255, 255, 255, 18);"
        "  border: none;"
        "  border-radius: 7px;"
        "  font-size: 11px;"
        "  padding: 0px;"
        "}"
        "QToolButton:hover { background: rgba(255, 255, 255, 52); }"
        "QToolButton:pressed { background: rgba(255, 255, 255, 90); }");

    logo_ = new QLabel(this);
    logo_->setObjectName(QStringLiteral("panelLogo"));
    const QPixmap logoPixmap = logoScaledPixmap();
    if (!logoPixmap.isNull()) {
        logo_->setPixmap(logoPixmap);
    }
    logo_->setFixedSize(kLogoPixels, kLogoPixels);
    logo_->setAlignment(Qt::AlignCenter);
    logo_->setCursor(Qt::PointingHandCursor);
    logo_->setToolTip(QStringLiteral("会心输入法 · 打开项目主页"));
    logo_->setFocusPolicy(Qt::NoFocus);
    layout->addWidget(logo_);

    for (const auto &spec : buttonSpecs()) {
        auto *button = new QToolButton(this);
        button->setText(QString::fromUtf8(spec.label));
        button->setToolTip(QString::fromUtf8(spec.label));
        button->setFixedSize(38, 30);
        button->setCursor(Qt::PointingHandCursor);
        button->setStyleSheet(style);
        button->setFocusPolicy(Qt::NoFocus);
        const QString action = QString::fromLatin1(spec.action);
        connect(button, &QToolButton::clicked, this,
                [this, action] { onButtonClicked(action); });
        layout->addWidget(button);
        buttons_.push_back(button);
    }
    outer->addLayout(layout);

    // 反馈放在按钮下面一行，不盖住按钮，计时到点就收。
    toast_ = new QLabel(this);
    toast_->setAlignment(Qt::AlignCenter);
    toast_->setAttribute(Qt::WA_TransparentForMouseEvents);
    toast_->setFocusPolicy(Qt::NoFocus);
    toast_->setStyleSheet(QStringLiteral(
        "QLabel {"
        "  color: #f4f4f5;"
        "  background: rgba(26, 26, 30, 235);"
        "  border: 1px solid rgba(255, 255, 255, 55);"
        "  border-radius: 14px;"
        "  font-size: 12px;"
        "}"));
    toast_->hide();
    // 必须进外层布局：隐藏时布局不算它，显示后 adjustSize 才会把条增高。
    outer->addWidget(toast_);

    toastTimer_ = new QTimer(this);
    toastTimer_->setSingleShot(true);
    connect(toastTimer_, &QTimer::timeout, this, &Panel::clearToast);
}

void Panel::onButtonClicked(const QString &action) {
    lastClickMs_ = QDateTime::currentMSecsSinceEpoch();
    if (action == QLatin1String("huixin-hide")) {
        hidePanel();
        return;
    }
    // 设置与短语先保证当前输入法是会心，再交给各自入口。
    if (action == QLatin1String("huixin-settings")) {
        switchToHuixin();
        QProcess::startDetached(QStringLiteral("fcitx5-configtool"),
                                QStringList());
    } else if (action == QLatin1String("huixin-phrases")) {
        switchToHuixin();
        openPhrases();
    } else if (action == QLatin1String("huixin-symbols")) {
        // fcitx5 5.1.22 没有跨进程触发 SimpleAction 的入口。给可见反馈，
        // 不假装上屏了；降级办法见 docs/verification/b8.md。
        showToast(QStringLiteral("符号：Ctrl+;"));
    } else if (action == QLatin1String("huixin-emoji")) {
        showToast(QStringLiteral("表情：Ctrl+."));
    } else if (action == QLatin1String("huixin-fullwidth")) {
        showToast(QStringLiteral("全半：Shift+Space"));
    } else if (action == QLatin1String("huixin-vkeyboard")) {
        showToast(QStringLiteral("键盘：请用系统软键盘快捷键"));
    }
}

void Panel::openPhrases() {
    const QString path = phrasesPath();
    QDir().mkpath(QFileInfo(path).absolutePath());
    if (!QFile::exists(path)) {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly)) {
            return;
        }
        file.close();
    }
    QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

void Panel::switchToHuixin() {
    QDBusInterface iface(kService, kControllerPath, kControllerInterface,
                         QDBusConnection::sessionBus());
    iface.setTimeout(500);
    if (iface.isValid()) {
        const QDBusMessage reply = iface.call(
            QStringLiteral("SetCurrentIM"), QStringLiteral("huixin"));
        if (reply.type() == QDBusMessage::ReplyMessage) {
            return;
        }
    }
    // 兜底：命令行工具存在就用它，失败也静默。
    QProcess::startDetached(QStringLiteral("fcitx5-remote"),
                            {QStringLiteral("-s"), QStringLiteral("huixin")});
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

void Panel::onInputMethodUpdated() { applyAutoShow(); }

void Panel::onPropertiesChanged(const QString &, const QVariantMap &,
                                const QStringList &) {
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

void Panel::applyAutoShow() {
    if (!autoShow()) {
        return;
    }
    const QString im = currentInputMethod();
    if (im.isEmpty()) {
        // fcitx5 不在，保持现状，别把一个空条子翻来翻去。
        return;
    }
    if (im == QLatin1String("huixin")) {
        showPanel();
    } else if (shouldHideForIm(im, true,
                               QDateTime::currentMSecsSinceEpoch(),
                               lastClickMs_, dragging_)) {
        hidePanel();
    }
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
        if (!im.isEmpty() && im == QLatin1String("huixin")) {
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

void Panel::handleCommand(const QString &command) {
    const QString cmd = command.trimmed();
    if (cmd == QLatin1String("auto-show")) {
        if (autoShow()) {
            showPanel();
        }
    } else if (cmd == QLatin1String("auto-hide")) {
        if (autoShow()) {
            const qint64 now = QDateTime::currentMSecsSinceEpoch();
            if (!dragging_ && now - lastClickMs_ >= kClickGuardMs) {
                hidePanel();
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
        char buffer[64];
        for (;;) {
            const ssize_t n = ::read(client, buffer, sizeof(buffer));
            if (n <= 0) {
                break;
            }
            line.append(buffer, static_cast<std::size_t>(n));
            if (line.find('\n') != std::string::npos ||
                line.size() >= sizeof(buffer)) {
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
    painter.setBrush(QColor(26, 26, 30, 235));
    painter.drawRoundedRect(rect(), 14, 14);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QColor(255, 255, 255, 55));
    painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5),
                            14, 14);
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
            QDesktopServices::openUrl(
                QUrl(QString::fromLatin1(kRepositoryUrl)));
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
    if (specs.size() != 7) {
        return false;
    }
    // B7 的六个动作名加面板自己的隐藏。
    const QSet<QString> expected = {
        QStringLiteral("huixin-settings"),
        QStringLiteral("huixin-symbols"),
        QStringLiteral("huixin-emoji"),
        QStringLiteral("huixin-fullwidth"),
        QStringLiteral("huixin-vkeyboard"),
        QStringLiteral("huixin-phrases"),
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
    return actions == expected && labels.size() == 7;
}

bool selftestNoAcceptFocus() {
    const Qt::WindowFlags flags = panelWindowFlags();
    return flags.testFlag(Qt::WindowDoesNotAcceptFocus) &&
           flags.testFlag(Qt::FramelessWindowHint) &&
           flags.testFlag(Qt::Tool) &&
           flags.testFlag(Qt::WindowStaysOnTopHint);
}

bool selftestLogo() {
    QImage source(QString::fromLatin1(kLogoResource));
    if (source.isNull()) {
        return false;
    }
    const QImage scaled = source.scaled(kLogoPixels, kLogoPixels,
                                        Qt::KeepAspectRatio,
                                        Qt::SmoothTransformation);
    if (scaled.isNull() || scaled.width() != kLogoPixels ||
        scaled.height() != kLogoPixels) {
        return false;
    }
    return QUrl(QString::fromLatin1(kRepositoryUrl)) ==
           QUrl(QStringLiteral("https://github.com/Antruly/huixin-ime"));
}

bool selftestClickHides() {
    return !shouldHideForIm(QStringLiteral("pinyin"), true, 1000, 400,
                            false) &&
           shouldHideForIm(QStringLiteral("pinyin"), true, 1400, 400, false) &&
           !shouldHideForIm(QStringLiteral("pinyin"), true, 99999, 0, true) &&
           !shouldHideForIm(QStringLiteral("huixin"), true, 99999, 0, false);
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
    const bool clickHidesOk = selftestClickHides();
    const bool noAcceptFocusOk = selftestNoAcceptFocus();
    const bool logoOk = selftestLogo();
    const bool dbusOk = dbusState == QLatin1String("ok") ||
                        dbusState == QLatin1String("na");

    std::cout << "selftest: config=" << (configOk ? "ok" : "fail")
              << " lock=" << (lockOk ? "ok" : "fail")
              << " dbus=" << dbusState.toStdString()
              << " map=" << (mapOk ? "ok" : "fail")
              << " click_hides=" << (clickHidesOk ? "0" : "1")
              << " no_accept_focus=" << (noAcceptFocusOk ? "1" : "0")
              << " logo=" << (logoOk ? "ok" : "fail")
              << "\n";

    const int passCount = (configOk ? 1 : 0) + (lockOk ? 1 : 0) +
                          (dbusOk ? 1 : 0) + (mapOk ? 1 : 0) +
                          (clickHidesOk ? 1 : 0) + (noAcceptFocusOk ? 1 : 0) +
                          (logoOk ? 1 : 0);
    const int failCount = 7 - passCount;
    std::cout << "total=7 pass=" << passCount << " fail=" << failCount << "\n";

    if (!configOk) {
        std::cerr << "selftest: 配置读写失败\n";
    }
    if (!lockOk) {
        std::cerr << "selftest: 单实例锁失败\n";
    }
    if (!mapOk) {
        std::cerr << "selftest: 按钮映射失败\n";
    }
    if (!dbusOk) {
        std::cerr << "selftest: D-Bus 状态异常\n";
    }
    if (!clickHidesOk) {
        std::cerr << "selftest: 点击保护判定失败\n";
    }
    if (!noAcceptFocusOk) {
        std::cerr << "selftest: 窗口标志失败\n";
    }
    if (!logoOk) {
        std::cerr << "selftest: logo 资源或链接失败\n";
    }
    return (configOk && lockOk && mapOk && dbusOk && clickHidesOk &&
            noAcceptFocusOk && logoOk)
               ? 0
               : 1;
}

} // namespace panel
} // namespace huixin
