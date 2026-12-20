#pragma once

#include <string>
#include <vector>

namespace huixin::platform {

/// 系统拼音词库的候选位置，按优先级排。宿主提供，core 不拼系统路径。
/// Linux 实现见 src/platform/posix/platform_posix.cpp。
std::vector<std::string> systemDictionaryPaths();

/// 系统语言模型的候选位置，按优先级排。
std::vector<std::string> systemModelPaths();

} // namespace huixin::platform
