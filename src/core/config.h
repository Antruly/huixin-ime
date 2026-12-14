#pragma once

#include <cstddef>

namespace huixin {

/// 页大小的边界。配置、probe、会话三处共用。
constexpr int kPageSizeMin = 3;
constexpr int kPageSizeMax = 9;

/// 备用集触发空闲的边界，单位秒。
constexpr int kSmartSetSecondsMin = 1;
constexpr int kSmartSetSecondsMax = 10;

/// 双拼方案。写进 conf 的字符串与值一一对应，顺序不能动。
/// 宿主那边用 FCITX_CONFIG_ENUM_NAME 补字符串映射，core 只认枚举本身。
enum class ShuangpinScheme { none, flypy, ms, abc };

/// 一项配置值的纯数据形态。与宿主的 fcitx::Option 同名接口：
/// value() 取值，setValue() 改值。core 与探针只认这一份，
/// 宿主负责读写文件与设置页。
template <typename T> class ConfigValue {
public:
    constexpr ConfigValue() = default;
    constexpr explicit ConfigValue(T value) : value_(value) {}

    constexpr T value() const { return value_; }
    constexpr void setValue(T value) { value_ = value; }

private:
    T value_{};
};

/// 与宿主无关的配置数据。默认值与线上一致；设置项的名字与顺序
/// 跟 conf 文件一一对应，宿主那边照这个建 fcitx 配置描述。
struct CoreConfig {
    ConfigValue<int> PageSize{5};
    ConfigValue<bool> DualTrack{false};
    ConfigValue<int> RetopSeconds{90};
    ConfigValue<bool> Learning{false};
    ConfigValue<bool> Migration{false};
    ConfigValue<bool> EventLog{false};
    ConfigValue<bool> ClearLearning{false};
    ConfigValue<ShuangpinScheme> Shuangpin{ShuangpinScheme::none};
    ConfigValue<bool> ShowFullPinyin{false};
    ConfigValue<bool> Traditional{false};
    ConfigValue<bool> Punctuation{true};
    ConfigValue<bool> SmartPunctuation{true};
    ConfigValue<bool> Assoc{false};
    ConfigValue<bool> SmartSet{true};
    ConfigValue<int> SmartSetSeconds{3};
    ConfigValue<bool> FuzzyZhiChiShi{false};
    ConfigValue<bool> FuzzyNL{false};
    ConfigValue<bool> FuzzyNasal{false};
    ConfigValue<bool> ProfCode{false};
    ConfigValue<bool> ProfMed{false};
    ConfigValue<bool> ProfLaw{false};
};

} // namespace huixin
