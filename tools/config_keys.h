#pragma once

#include "../src/config.h"

#include <string>
#include <string_view>
#include <vector>

namespace huixin_cli {

/// 设置页的显示与写盘顺序。config_probe 与 huixin-settings 共用。
const std::vector<std::string> &configKeys();

/// 去掉 -/_ 并转小写，`PageSize` 与 `page-size` 归一到同一个名字。
std::string normalizeKey(std::string_view key);

/// 归一后的键名还原成配置文件里的写法；未知键返回空串。
std::string canonicalKey(std::string_view key);

/// 宽松布尔：true/false/1/0/yes/no，大小写不敏感。配置探针用。
bool parseBool(std::string_view text, bool &out);

/// 严格布尔：只认 true/false/1/0，大小写不敏感。命令行 set 用。
bool parseBoolStrict(std::string_view text, bool &out);

/// 完整整数，不接受尾随字符或空白。
bool parseInt(std::string_view text, int &out);

/// 该键是不是布尔项。
bool isBoolKey(std::string_view canonical);

/// 取当前值，布尔统一成小写 true/false。未知键返回 false。
bool readKeyValue(const huixin::HuixinConfig &config, std::string_view key,
                  std::string &out);

} // namespace huixin_cli
