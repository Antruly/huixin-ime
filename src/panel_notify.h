#pragma once

#include <string>

namespace huixin {

/// 面板本地 socket 路径：$XDG_CACHE_HOME/huixin/panel.sock，
/// 没设 XDG_CACHE_HOME 时是 ~/.cache/huixin/panel.sock。
std::string panelSocketPath();

/// 给已在运行的面板发一行命令（auto-show / auto-hide）。
/// 面板没起、连接失败、总线被占都静默返回；不阻塞、不重试。
/// 只从 activate / deactivate 调，不进 keyEvent。
void notifyPanel(const char *command);

} // namespace huixin
