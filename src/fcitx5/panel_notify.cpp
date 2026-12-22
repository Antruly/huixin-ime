#include "panel_notify.h"

#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>

#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

namespace huixin {

namespace {

/// XDG 路径；变量是相对路径时按规则忽略。
std::string xdgCacheDir() {
    if (const char *xdg = std::getenv("XDG_CACHE_HOME"); xdg && *xdg) {
        if (xdg[0] == '/') {
            return xdg;
        }
    }
    if (const char *home = std::getenv("HOME"); home && *home) {
        return std::string(home) + "/.cache";
    }
    return {};
}

} // namespace

std::string panelSocketPath() {
    const std::string cache = xdgCacheDir();
    if (cache.empty()) {
        return {};
    }
    return cache + "/huixin/panel.sock";
}

std::string panelPickSocketPath() {
    const std::string cache = xdgCacheDir();
    if (cache.empty()) {
        return {};
    }
    return cache + "/huixin/panel-pick.sock";
}

void notifyPanel(const char *command) {
    try {
        if (!command || !*command) {
            return;
        }
        const std::string path = panelSocketPath();
        if (path.empty() || path.size() >= sizeof(sockaddr_un::sun_path)) {
            return;
        }

        // 非阻塞 + CLOEXEC：面板没起或队列满都立即返回，不让 fcitx5 主循环等。
        const int fd =
            ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
        if (fd < 0) {
            return;
        }

        sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        std::memcpy(addr.sun_path, path.c_str(), path.size() + 1);
        if (::connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) !=
            0) {
            // 面板没起、socket 不存在、队列满：都当没人在听。
            ::close(fd);
            return;
        }

        std::string line(command);
        line.push_back('\n');
        const ssize_t sent =
            ::send(fd, line.data(), line.size(), MSG_NOSIGNAL);
        ::close(fd);
        (void)sent;
    } catch (...) {
        // 面板是附加品，任何失败都不许带崩输入法。
    }
}

void notifyPanel(const std::string &command) {
    notifyPanel(command.c_str());
}

int openPanelPickListener(const std::string &path) {
    if (path.empty() || path.size() >= sizeof(sockaddr_un::sun_path)) {
        return -1;
    }
    std::error_code ec;
    const std::filesystem::path parent =
        std::filesystem::path(path).parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent, ec);
        if (ec) {
            return -1;
        }
    }
    const int fd =
        ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (fd < 0) {
        return -1;
    }
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::memcpy(addr.sun_path, path.c_str(), path.size() + 1);
    ::unlink(path.c_str());
    if (::bind(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0 ||
        ::listen(fd, 8) != 0) {
        ::close(fd);
        return -1;
    }
    ::chmod(path.c_str(), 0600);
    return fd;
}

std::string acceptPanelPickLine(int listenerFd,
                                const PanelPickResponder &responder) {
    for (;;) {
        const int client = ::accept(listenerFd, nullptr, nullptr);
        if (client < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }
        ::fcntl(client, F_SETFD, FD_CLOEXEC);
        timeval timeout{};
        timeout.tv_sec = 0;
        timeout.tv_usec = 100 * 1000;
        ::setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &timeout,
                     sizeof(timeout));
        ::setsockopt(client, SOL_SOCKET, SO_SNDTIMEO, &timeout,
                     sizeof(timeout));
        std::string line;
        char buffer[128];
        const auto readDeadline =
            std::chrono::steady_clock::now() + std::chrono::milliseconds(100);
        while (line.size() < 1024 &&
               std::chrono::steady_clock::now() < readDeadline) {
            const ssize_t n = ::read(client, buffer, sizeof(buffer));
            if (n <= 0) {
                break;
            }
            line.append(buffer, static_cast<std::size_t>(n));
            if (line.find('\n') != std::string::npos) {
                break;
            }
        }
        while (!line.empty() &&
               (line.back() == '\n' || line.back() == '\r' ||
                line.back() == ' ' || line.back() == '\t')) {
            line.pop_back();
        }
        if (!line.empty() && responder) {
            try {
                const auto reply = responder(line);
                if (reply && !reply->empty()) {
                    const auto deadline =
                        std::chrono::steady_clock::now() +
                        std::chrono::milliseconds(100);
                    std::size_t offset = 0;
                    while (offset < reply->size()) {
                        const auto left =
                            std::chrono::duration_cast<std::chrono::milliseconds>(
                                deadline -
                                std::chrono::steady_clock::now())
                                .count();
                        if (left <= 0) {
                            break;
                        }
                        pollfd waiter{client, POLLOUT, 0};
                        const int ready =
                            ::poll(&waiter, 1, static_cast<int>(left));
                        if (ready < 0) {
                            if (errno == EINTR) {
                                continue;
                            }
                            break;
                        }
                        if (ready == 0) {
                            break;
                        }
                        const ssize_t n =
                            ::send(client, reply->data() + offset,
                                   reply->size() - offset, MSG_NOSIGNAL);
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
            } catch (...) {
                // 回包失败不影响输入法。
            }
        }
        ::close(client);
        if (!line.empty()) {
            return line;
        }
    }
    return {};
}

std::string acceptPanelPickLine(int listenerFd) {
    return acceptPanelPickLine(listenerFd, PanelPickResponder{});
}

} // namespace huixin
