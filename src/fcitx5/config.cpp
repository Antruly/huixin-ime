#include "config.h"

#include "core/global_learner.h"

#include <fcitx-config/rawconfig.h>
#include <fcitx-utils/standardpath.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace huixin {

namespace {

constexpr const char *kConfSubPath = "fcitx5/conf/huixin.conf";

std::vector<huixin::ConfigEntry> rawEntries(const fcitx::RawConfig &raw) {
    std::vector<huixin::ConfigEntry> entries;
    for (const auto &key : configKeyNames()) {
        const auto node = raw.get(key);
        if (!node) {
            continue;
        }
        std::string value = node->value();
        if (!sanitizeConfigEntry(key, value)) {
            continue;
        }
        entries.push_back({key, std::move(value)});
    }
    return entries;
}

} // namespace

bool loadConfig(HuixinConfig &config, const std::string &path) {
    if (path.empty()) {
        return false;
    }
    std::vector<ConfigEntry> entries;
    if (!readConfigFile(path, entries)) {
        return false;
    }
    sanitizeConfigEntries(entries);
    fcitx::RawConfig raw;
    for (const auto &entry : entries) {
        raw[entry.key] = entry.value;
    }
    // partial=true：raw 里没有的键保持当前值（默认值）。
    config.load(raw, true);
    return true;
}

bool saveConfig(const HuixinConfig &config, const std::string &path) {
    if (path.empty()) {
        return false;
    }
    fcitx::RawConfig raw;
    config.save(raw);
    return writeConfigFile(path, rawEntries(raw));
}

std::string defaultConfigPath() {
    // 只 include 单数 standardpath.h：Ubuntu 22.04 / 24.04 的 utils 包只有这份，
    // 传进来的 iniparser.h 也是按单数写的。5.1 起标 deprecated，只出警告。
    const auto &paths = fcitx::StandardPath::global();
    const std::string config =
        paths.userDirectory(fcitx::StandardPath::Type::Config);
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
    return (std::filesystem::path(config) / kConfSubPath).string();
}

void sanitizeConfigRaw(fcitx::RawConfig &raw) {
    for (const auto &key : configKeyNames()) {
        auto node = raw.get(key);
        if (!node) {
            continue;
        }
        std::string value = node->value();
        if (!sanitizeConfigEntry(key, value)) {
            raw.remove(key);
            continue;
        }
        node->setValue(value);
    }
}

std::size_t clearLearningData(HuixinConfig &config, GlobalLearner &learner) {
    const std::size_t removed = learner.clear();
    config.ClearLearning.setValue(false);
    return removed;
}

} // namespace huixin
