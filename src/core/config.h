#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace huixin {

/// 页大小的边界。配置、probe、会话三处共用。
constexpr int kPageSizeMin = 3;
constexpr int kPageSizeMax = 9;

/// 备用集触发空闲的边界，单位秒。
constexpr int kSmartSetSecondsMin = 1;
constexpr int kSmartSetSecondsMax = 10;

/// 上下文（贪心）打分权重：默认 1.70，与 SessionRanker::kContextWeight 一致。
constexpr double kContextWeightDefault = 1.70;
constexpr double kContextWeightMin = 0.0;
constexpr double kContextWeightMax = 5.0;

/// 双拼方案。写进 conf 的字符串与值一一对应，顺序不能动。
/// 宿主那边用 FCITX_CONFIG_ENUM_NAME 补字符串映射，core 只认枚举本身。
enum class ShuangpinScheme { none, flypy, ms, abc };

/// 上下文贪心（会话置顶 / 上下文加权）的长效渐进衰减模式。
/// off 立即失效（默认，与旧行为一致）；time 按时间线性衰减；chars 按新上屏字数线性衰减。
enum class GreedyDecayType { off, time, chars };

/// 衰减时长（秒）与字数预设 / 范围。
inline constexpr int kGreedyDecayTimeDefault = 3600;
inline constexpr int kGreedyDecayTimeMin = 1;
inline constexpr int kGreedyDecayTimeMax = 2592000;
inline constexpr int kGreedyDecayCharsDefault = 1000;
inline constexpr int kGreedyDecayCharsMin = 1;
inline constexpr int kGreedyDecayCharsMax = 1000000;

/// 模式与 conf 文本互转；非法文本解析失败，调用方回退 off。
const char *greedyDecayModeText(GreedyDecayType mode);
bool parseGreedyDecayMode(std::string_view text, GreedyDecayType &mode);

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
    ConfigValue<bool> Money{false};
    ConfigValue<bool> SmartSet{true};
    ConfigValue<int> SmartSetSeconds{3};
    ConfigValue<bool> FuzzyZhiChiShi{false};
    ConfigValue<bool> FuzzyNL{false};
    ConfigValue<bool> FuzzyNasal{false};
    ConfigValue<bool> FuzzyDelay{true};
    ConfigValue<bool> TypoFix{true};
    ConfigValue<bool> ProfCode{false};
    ConfigValue<bool> ProfMed{false};
    ConfigValue<bool> ProfLaw{false};
    ConfigValue<double> ContextWeight{kContextWeightDefault};
    ConfigValue<GreedyDecayType> GreedyDecayMode{GreedyDecayType::off};
    ConfigValue<int> GreedyDecayTime{kGreedyDecayTimeDefault};
    ConfigValue<int> GreedyDecayChars{kGreedyDecayCharsDefault};
};

/// 配置文件里的一条 `Key=Value`。顺序就是写盘顺序。
struct ConfigEntry {
    std::string key;
    std::string value;
};

/// 设置项的标准键名，顺序与配置文件一致。
const std::vector<std::string> &configKeyNames();

/// 读 INI 文本配置。空行、注释与坏行跳过；文件不存在或读不动返回 false。
bool readConfigFile(const std::string &path,
                    std::vector<ConfigEntry> &entries);

/// 原子写回 INI 配置，父目录不存在先建。失败返回 false。
bool writeConfigFile(const std::string &path,
                     const std::vector<ConfigEntry> &entries);

/// 规范化一条配置值：布尔归一成 True/False、整数夹取、双拼只认四个值。
/// 值解析不了返回 false，调用方应删掉该键让默认值兜底。
bool sanitizeConfigEntry(std::string_view key, std::string &value);

/// 规范化整份条目：值坏的键删掉，已知键标准化，未知键原样保留。
void sanitizeConfigEntries(std::vector<ConfigEntry> &entries);

/// CoreConfig 与条目列表互转。
std::vector<ConfigEntry> coreConfigEntries(const CoreConfig &config);
void applyConfigEntries(CoreConfig &config,
                        const std::vector<ConfigEntry> &entries);

/// 按配置文件口径读写 CoreConfig。load 时文件缺失返回 false 且保持原值。
bool loadConfig(CoreConfig &config, const std::string &path);
bool saveConfig(const CoreConfig &config, const std::string &path);

class GlobalLearner;

/// ClearLearning 置位时清空学习数据并把开关写回 false。返回被删条数。
std::size_t clearLearningData(CoreConfig &config, GlobalLearner &learner);

} // namespace huixin
