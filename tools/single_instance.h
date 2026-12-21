// 单实例守卫：同一用户下同一个 appId 只保留一个窗口。
// QLockFile 决定谁是主实例，QLocalServer/QLocalSocket 把“提到最前”请求递给它。

#pragma once

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QObject>
#include <QStandardPaths>
#include <QString>
#include <QThread>
#include <QVariant>
#include <QWidget>
#include <QWindow>

#include <functional>
#include <memory>

#include <unistd.h>

namespace huixin {

/// 状态目录：优先 $XDG_RUNTIME_DIR/huixin，缺省退回 ~/.cache/huixin。
inline QString singleInstanceStateDir() {
    const QString runtime =
        QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (!runtime.isEmpty()) {
        return runtime + QStringLiteral("/huixin");
    }
    const QByteArray cache = qgetenv("XDG_CACHE_HOME");
    if (!cache.isEmpty() &&
        QDir::isAbsolutePath(QString::fromLocal8Bit(cache))) {
        return QString::fromLocal8Bit(cache) + QStringLiteral("/huixin");
    }
    const QByteArray home = qgetenv("HOME");
    const QString base =
        home.isEmpty() ? QDir::homePath() : QString::fromLocal8Bit(home);
    return base + QStringLiteral("/.cache/huixin");
}

/// socket 名带 uid，不同用户互不干扰。
inline QString singleInstanceSocketPath(const QString &appId) {
    const QString uid = QString::number(::getuid());
    const QString path =
        singleInstanceStateDir() + QLatin1Char('/') + appId +
        QLatin1Char('-') + uid + QStringLiteral(".sock");
    // unix socket 路径上限 108 字节，家目录很长时退到 /tmp 下的按 uid 目录。
    if (path.toLocal8Bit().size() >= 100) {
        return QDir::tempPath() + QStringLiteral("/huixin-") + uid +
               QLatin1Char('/') + appId + QStringLiteral(".sock");
    }
    return path;
}

inline QString singleInstanceLockPath(const QString &appId) {
    return singleInstanceStateDir() + QLatin1Char('/') + appId +
           QLatin1Char('-') + QString::number(::getuid()) +
           QStringLiteral(".lock");
}

/// 把窗口带到最前；Wayland 下合成器可能忽略激活请求，至少保证不最小化。
inline void bringWindowToFront(QWidget *widget) {
    if (!widget) {
        return;
    }
    if (widget->isMinimized()) {
        widget->showNormal();
    }
    widget->show();
    widget->raise();
    widget->activateWindow();
    if (QWindow *handle = widget->windowHandle()) {
        handle->requestActivate();
    }
}

class SingleInstanceGuard : public QObject {
public:
    enum class AcquireResult { Primary, Existing, Error };

    explicit SingleInstanceGuard(const QString &appId,
                                 QObject *parent = nullptr)
        : QObject(parent),
          socketPath_(singleInstanceSocketPath(appId)),
          lockPath_(singleInstanceLockPath(appId)) {}

    SingleInstanceGuard(const QString &socketPath, const QString &lockPath,
                        QObject *parent = nullptr)
        : QObject(parent), socketPath_(socketPath), lockPath_(lockPath) {}

    ~SingleInstanceGuard() override { release(); }

    /// Primary：拿到锁并开始监听；Existing：已有实例；Error：通道建不起来。
    AcquireResult acquire(QString *error = nullptr) {
        if (error) {
            error->clear();
        }
        if (primary_) {
            return AcquireResult::Primary;
        }
        const QString dir = QFileInfo(socketPath_).absolutePath();
        if (!QDir().mkpath(dir)) {
            if (error) {
                *error = QStringLiteral("建不了状态目录: ") + dir;
            }
            return AcquireResult::Error;
        }
        lock_ = std::make_unique<QLockFile>(lockPath_);
        // 崩溃后的僵尸锁最多拖 30 秒，与悬浮条面板同一口径。
        lock_->setStaleLockTime(30 * 1000);
        if (!lock_->tryLock(100)) {
            const QLockFile::LockError lockError = lock_->error();
            lock_.reset();
            if (lockError == QLockFile::LockFailedError) {
                return AcquireResult::Existing;
            }
            if (error) {
                *error = QStringLiteral("拿不到单实例锁: ") + lockPath_;
            }
            return AcquireResult::Error;
        }
        // 锁在手里说明没有存活的主实例，上次崩溃残留的 socket 可以清掉。
        QFile::remove(socketPath_);
        server_ = new QLocalServer(this);
        server_->setSocketOptions(QLocalServer::UserAccessOption);
        QObject::connect(server_, &QLocalServer::newConnection, this,
                         [this] { acceptConnections(); });
        if (!server_->listen(socketPath_)) {
            if (error) {
                *error = server_->errorString();
            }
            delete server_;
            server_ = nullptr;
            lock_->unlock();
            lock_.reset();
            QFile::remove(lockPath_);
            return AcquireResult::Error;
        }
        primary_ = true;
        return AcquireResult::Primary;
    }

    /// 向已有实例发 raise 请求；主实例刚拿锁还没监听的几十毫秒里重试几次。
    bool notifyExisting(QString *error = nullptr) {
        if (error) {
            error->clear();
        }
        for (int attempt = 0; attempt < 40; ++attempt) {
            if (attempt > 0) {
                QThread::msleep(25);
            }
            QLocalSocket socket;
            socket.connectToServer(socketPath_);
            if (!socket.waitForConnected(200)) {
                socket.abort();
                continue;
            }
            const QByteArray request("raise\n");
            if (socket.write(request) != request.size() ||
                !socket.waitForBytesWritten(500)) {
                socket.abort();
                continue;
            }
            socket.flush();
            return true;
        }
        if (error) {
            *error = QStringLiteral("连接已有实例失败: ") + socketPath_;
        }
        return false;
    }

    void setRaiseHandler(std::function<void()> handler) {
        raiseHandler_ = std::move(handler);
    }

    bool isPrimary() const { return primary_; }
    QString socketPath() const { return socketPath_; }
    QString lockPath() const { return lockPath_; }

private:
    void acceptConnections() {
        while (server_ && server_->hasPendingConnections()) {
            QLocalSocket *conn = server_->nextPendingConnection();
            if (!conn) {
                continue;
            }
            QObject::connect(conn, &QLocalSocket::readyRead, this,
                             [this, conn] { readRequest(conn); });
            QObject::connect(conn, &QLocalSocket::disconnected, conn,
                             &QObject::deleteLater);
            if (conn->bytesAvailable() > 0) {
                readRequest(conn);
            }
        }
    }

    void readRequest(QLocalSocket *conn) {
        QByteArray buffer = conn->property("huixinRequest").toByteArray();
        buffer.append(conn->readAll());
        if (!buffer.contains('\n') && buffer.size() < 64) {
            conn->setProperty("huixinRequest", buffer);
            return;
        }
        conn->disconnect(this);
        conn->disconnectFromServer();
        conn->deleteLater();
        if (buffer.contains("raise") && raiseHandler_) {
            raiseHandler_();
        }
    }

    void release() {
        if (server_) {
            server_->close();
            delete server_;
            server_ = nullptr;
        }
        if (primary_) {
            QFile::remove(socketPath_);
            primary_ = false;
        }
        if (lock_) {
            lock_->unlock();
            lock_.reset();
        }
    }

    QString socketPath_;
    QString lockPath_;
    QLocalServer *server_ = nullptr;
    std::unique_ptr<QLockFile> lock_;
    std::function<void()> raiseHandler_;
    bool primary_ = false;
};

} // namespace huixin
