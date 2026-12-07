#include "config.h"

#include "global_learner.h"

#include <fcitx-config/iniparser.h>
#include <fcitx-utils/standardpaths.h>

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

namespace huixin {

namespace {

constexpr const char *kConfSubPath = "fcitx5/conf/huixin.conf";

bool parseBool(const std::string &text, bool &out) {
    std::string lower;
    lower.reserve(text.size());
    for (const char ch : text) {
        lower.push_back(static_cast<char>(
            ch >= 'A' && ch <= 'Z' ? ch - 'A' + 'a' : ch));
    }
    if (lower == "true" || lower == "1" || lower == "yes") {
        out = true;
        return true;
    }
    if (lower == "false" || lower == "0" || lower == "no") {
        out = false;
        return true;
    }
    return false;
}

bool parseInt(const std::string &text, int &out) {
    int value = 0;
    const auto *begin = text.data();
    const auto *end = begin + text.size();
    const auto result = std::from_chars(begin, end, value);
    if (result.ec != std::errc() || result.ptr != end) {
        return false;
    }
    out = value;
    return true;
}

/// 页大小：能解析就夹到 3–9，解析不了整条删掉，交给默认值。
void sanitizeInt(fcitx::RawConfig &raw, const char *key, int min,
                 int max) {
    auto node = raw.get(key);
    if (!node) {
        return;
    }
    int value = 0;
    if (!parseInt(node->value(), value)) {
        raw.remove(key);
        return;
    }
    value = std::clamp(value, min, max);
    node->setValue(std::to_string(value));
}

/// 布尔：认 True/False/1/0/yes/no，其余删掉走默认。统一写成 True/False。
void sanitizeBool(fcitx::RawConfig &raw, const char *key) {
    auto node = raw.get(key);
    if (!node) {
        return;
    }
    bool value = false;
    if (!parseBool(node->value(), value)) {
        raw.remove(key);
        return;
    }
    node->setValue(value ? "True" : "False");
}

} // namespace

bool loadConfig(HuixinConfig &config, const std::string &path) {
    if (path.empty()) {
        return false;
    }
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) {
        // 缺文件不是错误：保留构造时的默认值。
        return false;
    }
    fcitx::RawConfig raw;
    fcitx::readAsIni(raw, path);
    sanitizeConfigRaw(raw);
    // partial=true：raw 里没有的键保持当前值（默认值）。
    config.load(raw, true);
    return true;
}

bool saveConfig(const HuixinConfig &config, const std::string &path) {
    if (path.empty()) {
        return false;
    }
    const std::filesystem::path target(path);
    std::error_code ec;
    if (!target.parent_path().empty()) {
        std::filesystem::create_directories(target.parent_path(), ec);
        if (ec) {
            return false;
        }
    }
    fcitx::RawConfig raw;
    config.save(raw);
    const std::string tmp = path + ".tmp";
    {
        std::ofstream out(tmp, std::ios::out | std::ios::trunc |
                                   std::ios::binary);
        if (!out) {
            return false;
        }
        if (!fcitx::writeAsIni(raw, out)) {
            out.close();
            std::filesystem::remove(tmp, ec);
            return false;
        }
        out.flush();
        if (!out) {
            out.close();
            std::filesystem::remove(tmp, ec);
            return false;
        }
    }
    std::filesystem::rename(tmp, target, ec);
    if (ec) {
        std::error_code ignored;
        std::filesystem::remove(tmp, ignored);
        return false;
    }
    return true;
}

std::string defaultConfigPath() {
    const auto &paths = fcitx::StandardPaths::global();
    const auto &config = paths.userDirectory(fcitx::StandardPathsType::Config);
    if (config.empty()) {
        // 兜底：跟 XDG 规范一致，配置库本身也这么取。
        if (const char *xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg) {
            return (std::filesystem::path(xdg) / kConfSubPath).string();
        }
        if (const char *home = std::getenv("HOME"); home && *home) {
            return (std::filesystem::path(home) / ".config" / kConfSubPath)
                .string();
        }
        return {};
    }
    return (config / kConfSubPath).string();
}

void sanitizeConfigRaw(fcitx::RawConfig &raw) {
    sanitizeInt(raw, "PageSize", kPageSizeMin, kPageSizeMax);
    sanitizeBool(raw, "DualTrack");
    sanitizeBool(raw, "Learning");
    sanitizeBool(raw, "EventLog");
    sanitizeBool(raw, "ClearLearning");
}

std::size_t clearLearningData(HuixinConfig &config, GlobalLearner &learner) {
    const std::size_t removed = learner.clear();
    config.ClearLearning.setValue(false);
    return removed;
}

} // namespace huixin
