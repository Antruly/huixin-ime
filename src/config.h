#pragma once

#include <fcitx-config/configuration.h>
#include <fcitx-config/option.h>
#include <fcitx-config/rawconfig.h>

#include <cstddef>
#include <string>

namespace huixin {

class GlobalLearner;

/// 设置页的五项。页大小范围写进描述，越界值在 sanitizeConfigRaw 里夹取。
FCITX_CONFIGURATION(
    HuixinConfig,
    fcitx::Option<int, fcitx::IntConstrain> PageSize{
        this, "PageSize", "每页候选数", 5, fcitx::IntConstrain(3, 9)};
    fcitx::Option<bool> DualTrack{this, "DualTrack", "双轨展示", false};
    fcitx::Option<bool> Learning{this, "Learning", "全局学习", false};
    fcitx::Option<bool> EventLog{this, "EventLog", "事件日志", false};
    fcitx::Option<bool> ClearLearning{this, "ClearLearning", "清空学习数据",
                                      false};);

/// 页大小的边界。配置、probe、会话三处共用。
constexpr int kPageSizeMin = 3;
constexpr int kPageSizeMax = 9;

/// 读 conf。文件缺失或坏行都退到默认值，返回是否读到了文件。
bool loadConfig(HuixinConfig &config, const std::string &path);

/// 原子写 conf。目录不存在会先建，失败返回 false。
bool saveConfig(const HuixinConfig &config, const std::string &path);

/// fcitx5 标准配置路径：<xdg-config>/fcitx5/conf/huixin.conf。
/// 拿不到用户目录时返回空串。
std::string defaultConfigPath();

/// 先夹取页大小、把布尔值归一成 True/False，再交给 Configuration::load。
/// 解析不了的值直接删掉，让默认值兜底。
void sanitizeConfigRaw(fcitx::RawConfig &raw);

/// ClearLearning 置位时的统一处理：清空学习数据，并把开关写回 false。
/// 返回被删条数。引擎与 probe 都走这里，保证断言的就是线上行为。
std::size_t clearLearningData(HuixinConfig &config, GlobalLearner &learner);

} // namespace huixin
