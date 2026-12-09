#include "panel_notify.h"

#include <cstdlib>
#include <cstring>
#include <string>

#include <sys/socket.h>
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

} // namespace huixin
