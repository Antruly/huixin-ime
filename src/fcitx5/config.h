#pragma once

#include <fcitx-config/configuration.h>
#include <fcitx-config/enum.h>
#include <fcitx-config/option.h>
#include <fcitx-config/rawconfig.h>

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "core/config.h"
#include "core/fuzzy.h"
#include "core/session_rank.h"
#include "core/shuangpin.h"

namespace fcitx {
template <>
struct OptionTypeName<double> {
    static std::string get() { return "String"; }
};
}

namespace huixin {

class GlobalLearner;

/// 出厂值只写一处：core 的 CoreConfig。宿主的配置描述从这里取。
inline constexpr CoreConfig kCoreDefaults{};

/// 带悬停说明的布尔项。fcitx5 的说明走 ToolTipAnnotation，
/// 5.0 起就有；不用 OptionWithAnnotation 别名，老版本没有。
using ToolTipBool =
    fcitx::Option<bool, fcitx::NoConstrain<bool>, fcitx::DefaultMarshaller<bool>,
                   fcitx::ToolTipAnnotation>;

/// 带悬停说明的整数项，约束与页大小共用。
using ToolTipInt =
    fcitx::Option<int, fcitx::IntConstrain, fcitx::DefaultMarshaller<int>,
                   fcitx::ToolTipAnnotation>;

/// 浮点配置项：fcitx5 只内置了 int / bool / string 的 marshaller，
/// 这里把 double 按两位小数写成字符串，读回时完整解析。
struct DoubleMarshaller {
    void marshall(fcitx::RawConfig &config, double value) const {
        char buffer[32];
        std::snprintf(buffer, sizeof(buffer), "%.2f", value);
        fcitx::marshallOption(config, std::string(buffer));
    }
    bool unmarshall(double &value, const fcitx::RawConfig &config,
                    bool partial) const {
        std::string text;
        if (!fcitx::unmarshallOption(text, config, partial)) {
            return false;
        }
        if (text.empty()) {
            return false;
        }
        char *end = nullptr;
        const double parsed = std::strtod(text.c_str(), &end);
        if (end == text.c_str() || end == nullptr || *end != '\0' ||
            !std::isfinite(parsed)) {
            return false;
        }
        value = parsed;
        return true;
    }
};

using ToolTipDouble =
    fcitx::Option<double, fcitx::NoConstrain<double>, DoubleMarshaller,
                   fcitx::ToolTipAnnotation>;

/// 双拼方案：枚举本体在 core/config.h，这里只补 fcitx5 要的字符串映射。
/// 设置页会按 dumpDescription 里的 Enum 列表列出来。
FCITX_CONFIG_ENUM_NAME(ShuangpinScheme, "none", "flypy", "ms", "abc");
FCITX_CONFIG_ENUM_NAME(GreedyDecayType, "off", "time", "chars");

using ToolTipShuangpin =
    fcitx::Option<ShuangpinScheme, fcitx::NoConstrain<ShuangpinScheme>,
                   fcitx::DefaultMarshaller<ShuangpinScheme>,
                   fcitx::ToolTipAnnotation>;
using ToolTipGreedyDecayMode =
    fcitx::Option<GreedyDecayType, fcitx::NoConstrain<GreedyDecayType>,
                   fcitx::DefaultMarshaller<GreedyDecayType>,
                   fcitx::ToolTipAnnotation>;

/// 设置页。页大小范围写进描述，越界值在 sanitizeConfigRaw 里夹取。
/// 三个模糊音开关默认全关，展开成 FuzzyOptions 交给会话。
FCITX_CONFIGURATION(
    HuixinConfig,
    ToolTipInt PageSize{
        this, "PageSize", "每页候选数", kCoreDefaults.PageSize.value(),
        fcitx::IntConstrain(kPageSizeMin, kPageSizeMax), {},
        fcitx::ToolTipAnnotation("每页候选数，取值 3–9，默认 5。")};
    ToolTipBool DualTrack{
        this, "DualTrack", "双轨展示",
        kCoreDefaults.DualTrack.value(), {}, {},
        fcitx::ToolTipAnnotation("双轨展示，取值 true/false；打开后候选窗排"
                                 "出学习排序与原始顺序两条轨，默认 true。")};
    ToolTipBool Traditional{
        this, "Traditional", "繁体输出",
        kCoreDefaults.Traditional.value(), {}, {},
        fcitx::ToolTipAnnotation("繁体输出，取值 true/false；打开后上屏的汉字"
                                 "按单字简转繁，一简对多繁取常用形，默认 false。")};
    ToolTipInt RetopSeconds{
        this, "RetopSeconds", "重打置顶时长",
        kCoreDefaults.RetopSeconds.value(),
        fcitx::IntConstrain(kRetopSecondsMin, kRetopSecondsMax), {},
        fcitx::ToolTipAnnotation(
            "重打置顶时长（秒），取值 0–600，默认 90。退格重打或撤回改选后，"
            "该串在此时长内第一条固定为改选的目标；0 关闭，只走加权。")};
    ToolTipBool Learning{
        this, "Learning", "全局学习",
        kCoreDefaults.Learning.value(), {}, {},
        fcitx::ToolTipAnnotation("全局学习，取值 true/false；打开后按你的"
                                 "退格、重选与撤回调整候选顺序，默认 false。")};
    ToolTipBool Migration{
        this, "Migration", "从现用输入法迁移",
        kCoreDefaults.Migration.value(), {}, {},
        fcitx::ToolTipAnnotation(
            "从现用输入法迁移，取值 true/false；打开后 "
            "huixin-settings migrate --apply 才会写入学习数据，默认 false。")};
    ToolTipBool EventLog{
        this, "EventLog", "事件日志",
        kCoreDefaults.EventLog.value(), {}, {},
        fcitx::ToolTipAnnotation("事件日志，取值 true/false；打开后把按键"
                                 "与选择写成 JSONL 便于回放，默认 false。")};
    ToolTipBool ClearLearning{
        this, "ClearLearning", "清空学习数据",
        kCoreDefaults.ClearLearning.value(), {}, {},
        fcitx::ToolTipAnnotation("清空学习数据，取值 true/false；置 true 后"
                                 "下次退出时清空并写回 false，默认 false。")};
    ToolTipShuangpin Shuangpin{
        this, "Shuangpin", "双拼方案",
        kCoreDefaults.Shuangpin.value(), {}, {},
        fcitx::ToolTipAnnotation(
            "双拼方案，取值 none / flypy / ms / abc，默认 none（全拼）。")};
    ToolTipBool ShowFullPinyin{
        this, "ShowFullPinyin", "显示全拼",
        kCoreDefaults.ShowFullPinyin.value(), {}, {},
        fcitx::ToolTipAnnotation("双拼时 preedit 同时显示还原后的全拼音节，"
                                 "默认关，只显示敲的原始键。")};
    ToolTipBool Punctuation{
        this, "Punctuation", "中文标点",
        kCoreDefaults.Punctuation.value(), {}, {},
        fcitx::ToolTipAnnotation("打开后中文状态下打 , . ? ! ; : ( ) [ ] "
                                 "输出全角标点；Shift + 同键仍输出半角。默认开。")};
    ToolTipBool SmartPunctuation{
        this, "SmartPunctuation", "情境标点",
        kCoreDefaults.SmartPunctuation.value(), {}, {},
        fcitx::ToolTipAnnotation(
            "情境标点，取值 true/false；打开后数字后面打 . 出小数点、"
            "英文后面打 ; , . : 出半角、网址里的标点也出半角，其余仍用全角。"
            "同一场景里的半角标点被退格删掉一次后改回全角。默认开。")};
    ToolTipBool Assoc{
        this, "Assoc", "联想下一词",
        kCoreDefaults.Assoc.value(), {}, {},
        fcitx::ToolTipAnnotation(
            "上屏后按上文列出几条下一词，标记 ↳ 显示在候选序号后；按字母、"
            "退格、Esc、空格、回车或失焦即收起。词对来自学习数据，默认关。")};
    ToolTipBool Money{
        this, "Money", "金额大写",
        false, {}, {},
        fcitx::ToolTipAnnotation(
            "兼容旧配置的金额大写开关，默认关；数字始终字面输出，不再拦截"
            "数字键。只能通过 j/ 触发金额候选，该通道始终启用。")};
    ToolTipBool SmartSet{
        this, "SmartSet", "智能备用集",
        kCoreDefaults.SmartSet.value(), {}, {},
        fcitx::ToolTipAnnotation("智能备用集，取值 true/false；打开后组句时按 "
                                 "↑ 切到另一组候选，默认开。")};
    ToolTipInt SmartSetSeconds{
        this, "SmartSetSeconds", "备用集触发空闲",
        kCoreDefaults.SmartSetSeconds.value(),
        fcitx::IntConstrain(kSmartSetSecondsMin, kSmartSetSecondsMax), {},
        fcitx::ToolTipAnnotation("备用集触发空闲（秒），取值 1–10，默认 3。")};
    ToolTipBool FuzzyZhiChiShi{
        this, "FuzzyZhiChiShi", "模糊音 zh/z ch/c sh/s",
        kCoreDefaults.FuzzyZhiChiShi.value(), {}, {},
        fcitx::ToolTipAnnotation(
            "打开后 zh、ch、sh 与 z、c、s 互通，模糊出来的候选排在精确"
            "候选之后。默认关。")};
    ToolTipBool FuzzyNL{
        this, "FuzzyNL", "模糊音 n/l",
        kCoreDefaults.FuzzyNL.value(), {}, {},
        fcitx::ToolTipAnnotation("打开后音节开头的 n 与 l 互通，模糊出来的"
                                 "候选排在精确候选之后。默认关。")};
    ToolTipBool FuzzyNasal{
        this, "FuzzyNasal", "模糊音前后鼻音",
        kCoreDefaults.FuzzyNasal.value(), {}, {},
        fcitx::ToolTipAnnotation("打开后 en/eng、in/ing、an/ang 互通，模糊"
                                 "出来的候选排在精确候选之后。默认关。")};
    ToolTipBool FuzzyDelay{
        this, "FuzzyDelay", "模糊音延迟优选",
        kCoreDefaults.FuzzyDelay.value(), {}, {},
        fcitx::ToolTipAnnotation(
            "打开后模糊候选只在犹豫 2 秒、翻页或重复尝试后才出现，每次一条，并附"
            "正确拼音标注；关掉按模糊音各开关立即给出。默认开。")};
    ToolTipBool TypoFix{
        this, "TypoFix", "高频打快错纠正",
        kCoreDefaults.TypoFix.value(), {}, {},
        fcitx::ToolTipAnnotation(
            "打开后内置与学到的打快错纠正对停顿 2 秒后作为附加候选给出，每次"
            "一条，简拼必须一致才生效，不抢原首条；默认开。")};
    ToolTipBool ProfCode{
        this, "ProfCode", "专业词库包（编程）",
        kCoreDefaults.ProfCode.value(), {}, {},
        fcitx::ToolTipAnnotation("专业词库包，默认 false；打开后整串拼音命中"
                                 "编程词条时在候选前部给出，标记「专」。")};
    ToolTipBool ProfMed{
        this, "ProfMed", "专业词库包（医学）",
        kCoreDefaults.ProfMed.value(), {}, {},
        fcitx::ToolTipAnnotation("专业词库包，默认 false；打开后整串拼音命中"
                                 "医学词条时在候选前部给出，标记「专」。")};
    ToolTipBool ProfLaw{
        this, "ProfLaw", "专业词库包（法律）",
        kCoreDefaults.ProfLaw.value(), {}, {},
        fcitx::ToolTipAnnotation("专业词库包，默认 false；打开后整串拼音命中"
                                 "法律词条时在候选前部给出，标记「专」。")};
    ToolTipDouble ContextWeight{
        this, "ContextWeight", "贪心强度（上下文权重）",
        kCoreDefaults.ContextWeight.value(), {}, {},
        fcitx::ToolTipAnnotation(
            "上下文（贪心）打分权重，取值 0–5，默认 1.70；"
            "越高越优先采纳最近的上下文搭配与重打置顶。")};
    ToolTipGreedyDecayMode GreedyDecayMode{
        this, "GreedyDecayMode", "贪心长效衰减模式",
        kCoreDefaults.GreedyDecayMode.value(), {}, {},
        fcitx::ToolTipAnnotation(
            "上下文贪心在换上下文、清空、切应用或会话重置后的留存方式，"
            "取值 off / time / chars，默认 chars（按新上屏字数线性衰减）。"
            "off 立即失效，time 按时长线性降到 0，chars 按切换后新上屏字数"
            "线性降到 0。")};
    ToolTipInt GreedyDecayTime{
        this, "GreedyDecayTime", "贪心衰减时长（秒）",
        kCoreDefaults.GreedyDecayTime.value(),
        fcitx::IntConstrain(kGreedyDecayTimeMin, kGreedyDecayTimeMax), {},
        fcitx::ToolTipAnnotation(
            "按时间衰减的时长（秒），预设 3600（1 小时）/ 86400（1 天）/ "
            "604800（1 周），默认 3600；从切换时刻起线性衰减，到 0 移除。")};
    ToolTipInt GreedyDecayChars{
        this, "GreedyDecayChars", "贪心衰减字数",
        kCoreDefaults.GreedyDecayChars.value(),
        fcitx::IntConstrain(kGreedyDecayCharsMin, kGreedyDecayCharsMax), {},
        fcitx::ToolTipAnnotation(
            "按字数衰减的字数上限，预设 1000 / 10000，默认 1000；"
            "切换后开始统计新上屏的字数，在线性降到 0 后移除条目。")};);

/// 三个开关合成会话要的那一组。
inline FuzzyOptions fuzzyOptionsOf(const HuixinConfig &config) {
    FuzzyOptions options;
    options.zhiChiShi = config.FuzzyZhiChiShi.value();
    options.nl = config.FuzzyNL.value();
    options.nasal = config.FuzzyNasal.value();
    return options;
}

/// 配置里的方案换成解码器认的那个。两边枚举顺序一致，仍逐项映射，
/// 免得以后加方案时默认值悄悄错位。
inline Scheme schemeOf(ShuangpinScheme scheme) {
    switch (scheme) {
    case ShuangpinScheme::flypy:
        return Scheme::Flypy;
    case ShuangpinScheme::ms:
        return Scheme::Ms;
    case ShuangpinScheme::abc:
        return Scheme::Abc;
    case ShuangpinScheme::none:
        break;
    }
    return Scheme::None;
}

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
