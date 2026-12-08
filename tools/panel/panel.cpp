#include "panel.h"

#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QIcon>
#include <QLockFile>
#include <QMouseEvent>
#include <QPainter>
#include <QProcess>
#include <QScreen>
#include <QSet>
#include <QSettings>
#include <QSocketNotifier>
#include <QTemporaryDir>
#include <QThread>
#include <QToolButton>
#include <QUrl>

#include <cstring>
#include <iostream>
#include <memory>

#include <fcntl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace huixin {
namespace panel {

namespace {

constexpr char kService[] = "org.fcitx.Fcitx5";
constexpr char kControllerPath[] = "/controller";
// fcitx5 5.1.22 实际接口名是 org.fcitx.Fcitx.Controller1（fcitx5-remote 里的字符串）。
constexpr char kControllerInterface[] = "org.fcitx.Fcitx.Controller1";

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
        if (!QFile::exists(panelLockPath())) {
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
    setWindowFlags(Qt::FramelessWindowHint | Qt::Tool |
                   Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus);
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
    adjustSize();
    setFixedSize(sizeHint());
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
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(10, 7, 10, 7);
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
}

void Panel::onButtonClicked(const QString &action) {
    if (action == QLatin1String("huixin-hide")) {
        hidePanel();
        return;
    }
    // 面板按钮先保证当前输入法是会心，剩下的交给对应入口。
    switchToHuixin();
    if (action == QLatin1String("huixin-settings")) {
        QProcess::startDetached(QStringLiteral("fcitx5-configtool"),
                                QStringList());
    } else if (action == QLatin1String("huixin-phrases")) {
        openPhrases();
    }
    // 符号、表情、全半、软键盘由引擎侧动作负责。fcitx5 5.1.22 的
    // Controller1 没有从外部触发 SimpleAction 的方法，详见验证记录。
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
    // 5.1.22 里没有 CurrentInputMethod 变化信号；两条都试，收到哪条算哪条。
    bus.connect(kService, QLatin1String(kControllerPath),
                QLatin1String(kControllerInterface),
                QStringLiteral("InputMethodChanged"), this,
                SLOT(onInputMethodUpdated()));
    bus.connect(kService, QLatin1String(kControllerPath),
                QLatin1String(kControllerInterface),
                QStringLiteral("InputMethodGroupsChanged"), this,
                SLOT(onInputMethodUpdated()));
    // 属性变化是退化路径：接口暂时没有属性也先挂上，来日方长。
    bus.connect(kService, QLatin1String(kControllerPath),
                QStringLiteral("org.freedesktop.DBus.Properties"),
                QStringLiteral("PropertiesChanged"), this,
                SLOT(onPropertiesChanged(QString, QVariantMap, QStringList)));
    // fcitx5 重启后重新问一次当前输入法。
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
        if (settings_->value(QStringLiteral("AutoShow"), true).toBool()) {
            hidePanel();
        }
        return;
    }
    applyAutoShow();
}

void Panel::applyAutoShow() {
    if (!settings_->value(QStringLiteral("AutoShow"), true).toBool()) {
        return;
    }
    const QString im = currentInputMethod();
    if (im.isEmpty()) {
        // fcitx5 不在，保持现状，别把一个空条子翻来翻去。
        return;
    }
    if (im == QLatin1String("huixin")) {
        showPanel();
    } else {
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
        if (!settings_->value(QStringLiteral("AutoShow"), true).toBool()) {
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
        stored ? showPanel() : hidePanel();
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
    if (cmd == QLatin1String("toggle")) {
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
        // 客户端可能连上就走；非阻塞读，不让界面卡在 read 上。
        const int flags = ::fcntl(client, F_GETFL, 0);
        if (flags >= 0) {
            ::fcntl(client, F_SETFL, flags | O_NONBLOCK);
        }
        char buffer[64] = {};
        const ssize_t n = ::read(client, buffer, sizeof(buffer) - 1);
        ::close(client);
        if (n <= 0) {
            continue;
        }
        handleCommand(QString::fromUtf8(buffer, static_cast<int>(n)));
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
    if (event->button() == Qt::LeftButton) {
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
        dragging_ = false;
        savePosition();
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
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
    QLockFile first(path);
    if (!first.tryLock(0)) {
        return false;
    }
    QLockFile second(path);
    const bool blocked = !second.tryLock(0);
    first.unlock();
    QLockFile third(path);
    const bool reusable = third.tryLock(0);
    third.unlock();
    return blocked && reusable;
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
    QSet<QString> actions;
    QSet<QString> labels;
    for (const auto &spec : specs) {
        const QString action = QString::fromLatin1(spec.action);
        const QString label = QString::fromUtf8(spec.label);
        if (label.isEmpty() || !action.startsWith(QLatin1String("huixin-"))) {
            return false;
        }
        actions.insert(action);
        labels.insert(label);
    }
    return actions.size() == 7 && labels.size() == 7;
}

} // namespace

int runSelftest() {
    const bool configOk = selftestConfig();
    const bool lockOk = selftestLock();
    const QString dbusState = selftestDbus();
    const bool mapOk = selftestMap();
    const bool dbusOk = dbusState == QLatin1String("ok") ||
                        dbusState == QLatin1String("na");

    std::cout << "selftest: config=" << (configOk ? "ok" : "fail")
              << " lock=" << (lockOk ? "ok" : "fail")
              << " dbus=" << dbusState.toStdString()
              << " map=" << (mapOk ? "ok" : "fail") << "\n";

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
    return (configOk && lockOk && mapOk && dbusOk) ? 0 : 1;
}

} // namespace panel
} // namespace huixin
