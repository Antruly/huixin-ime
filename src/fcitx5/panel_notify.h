#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace huixin {

/// 面板本地 socket 路径：$XDG_CACHE_HOME/huixin/panel.sock，
/// 没设 XDG_CACHE_HOME 时是 ~/.cache/huixin/panel.sock。
std::string panelSocketPath();

/// 插件侧回传 socket：$XDG_CACHE_HOME/huixin/panel-pick.sock。
/// 面板点击备用集浮层时往这里发 `alt_pick k`。
std::string panelPickSocketPath();

/// 给已在运行的面板发一行命令（auto-show / auto-hide / alt {...}）。
/// 面板没起、连接失败、总线被占都静默返回；不阻塞、不重试。
/// 不进 keyEvent：面板消息都在事件循环里排出去。
void notifyPanel(const char *command);

/// 同上，消息为 std::string 时用这个重载。
void notifyPanel(const std::string &command);

/// 插件启动时打开只读监听 socket。非阻塞，失败返回 -1。
/// 路径过长、父目录建不了、已被占用都当失败，不抛异常。
int openPanelPickListener(const std::string &path);

/// 一行请求的应答回调；返回空 optional 表示不回包，只处理请求。
using PanelPickResponder =
    std::function<std::optional<std::string>(std::string_view)>;

/// 从监听 fd 接受连接并读出一行（去掉行尾）。没连接时返回空串。
/// 调用方在事件循环的 IO 回调里调，不阻塞：单条连接最多等 100 ms。
/// responder 返回应答时写回并关闭连接；收发都设 100 ms 超时。
std::string acceptPanelPickLine(int listenerFd,
                                const PanelPickResponder &responder);
std::string acceptPanelPickLine(int listenerFd);

} // namespace huixin
