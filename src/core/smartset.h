#pragma once

#include "session_rank.h"

#include <chrono>
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace libime {
class PinyinIME;
} // namespace libime

namespace huixin {

/// 备用集里的一条候选。source 只说明分数来源，展示层不依赖它：
/// learn / retop / context / split / freq。
struct SmartWord {
    std::string text;
    std::string source;
    double score = 0.0;
};

/// 词典里与按键串同键的一条词形。canonical 表示来自最长优先切分
/// （`jian` 的 `jian`），其余是切分变体（`jian` 的 `ji'an`）。
struct SmartForm {
    std::string text;
    std::string pinyin;
    bool canonical = false;
    double frequency = 0.0;
};

/// 备用集的只读数据源。全部查内存，不读盘、不联网。
/// 每个钩子为空时对应来源不参与。
struct SmartSources {
    /// 学过的目标，按权重降序。
    GlobalTargets learned;
    /// (pattern, target) 的归一权重 [0,1]，来自 GlobalLearner::find。
    std::function<double(std::string_view, std::string_view)> weight;
    /// 会话置顶目标，来自 SessionRanker::retopTarget。
    std::function<std::string(std::string_view)> retop;
    /// 上文之后的后词与次数，来自 BigramModel::next。
    ContextPredict predict;
    /// 与按键串同键的其它词形，来自 dictionaryForms。
    std::function<std::vector<SmartForm>(std::string_view)> forms;
    /// 词频 [0,1]，来自语言模型单字分。
    std::function<double(std::string_view)> frequency;
    /// 词能否由当前 keys 打出来，上下文词只收兼容的。
    /// 入参第二个是当前按键串。
    std::function<bool(std::string_view, std::string_view)> compatible;
};

/// 一次构建的输入：主候选、当前串、上文、主候选是否翻过页。
struct SmartInput {
    std::string keys;
    std::vector<std::string> main;
    std::string context;
    bool paged = false;
};

/// 备用集打分配比：0.4 × 学习 + 0.3 × 上下文 + 0.2 × 词频 + 0.1 × 相似度。
/// 来源：任务 #318 的配比。四项可各调 ±0.1，调完保证和为 1；
/// 学习项已归一到 [0,1]，上下文项按本次最强搭配归一，词频项由语言模型
/// 单字分线性映射，相似度整串匹配为 1、只对得上声母为 0.5。
inline constexpr double kSmartLearnedWeight = 0.4;
inline constexpr double kSmartContextWeight = 0.3;
inline constexpr double kSmartFrequencyWeight = 0.2;
inline constexpr double kSmartSimilarityWeight = 0.1;

/// 一次最多展示几条备用候选。条数按实际来源走，不补齐到页大小。
inline constexpr std::size_t kSmartMaxWords = 12;

/// 备用模式时 preedit 末尾的标记。用符号而不用汉字「备」，
/// 免得和候选字混读；只占一个字符宽，改这里即可全局换。
inline constexpr std::string_view kSmartPreeditMark = "⌥";

/// 备用模式的 preedit：原串后直接贴标记，中间不加空格。
std::string smartPreedit(std::string_view preedit);

/// 备用候选序号后的标记，与联想、撤销标记同一套拼法。
/// 与 b43 的 preedit 标记同一个符号：候选列里不再出现汉字「备」。
inline constexpr std::string_view kSmartBadge = "⌥";

/// 空闲这么久且备用集非空，`↑` 才切换。
inline constexpr auto kSmartIdleTrigger = std::chrono::milliseconds(3000);

/// 备用模式空闲这么久自动退回主候选。
inline constexpr auto kSmartIdleTimeout = std::chrono::milliseconds(10000);

/// 备用集浮层发到面板的 socket 消息：`alt {json}`。
/// visible=false 时 items 为空；坐标来自 InputContext::cursorRect()，
/// 拿不到时传全 0，面板贴屏幕底部居中。
std::string smartAltMessage(std::string_view keys, std::string_view preedit,
                            const std::vector<SmartWord> &words,
                            int caretX, int caretY, int caretW, int caretH,
                            bool visible);

/// 解析面板回传的 `alt_pick k`，k 从 1 起。不合法返回 nullopt。
std::optional<int> parseAltPickCommand(std::string_view line);

/// 解析面板回传的 `commit {"text":"…"}`，返回上屏文本。
/// JSON 字符串里的转义（含 \uXXXX）都还原；坏行返回 nullopt。
std::optional<std::string> parsePanelCommitCommand(std::string_view line);

/// 解析面板回传的 `key {"sym":"BackSpace"}`，返回按键名。
/// 只认格式，按键名白名单由宿主判断；坏行返回 nullopt。
std::optional<std::string> parsePanelKeyCommand(std::string_view line);

/// 按键串按最长优先切成音节，枚举最多 limit 种切法。
/// 切不出音节时返回空；`zg` 这类简拼因此没有词典词形。
std::vector<std::vector<std::string>> syllableSplits(std::string_view keys,
                                                     std::size_t limit);

/// 按键串同键的词典词形：逐个切法查内存词库，只收 2–4 个汉字、
/// 全由非 ASCII 字节组成的词。不读盘。
std::vector<SmartForm> dictionaryForms(const libime::PinyinIME &ime,
                                       std::string_view keys,
                                       std::size_t maxWords = 24);

/// 语言模型单字分映射到 [0,1]；模型缺失时返回 0。
double languageModelFrequency(const libime::PinyinIME &ime,
                              std::string_view word);

/// 备用候选的状态机。不认识面板，也不自己取当前时间：
/// 模式、缓存与时间戳都在这里，时间由调用方传入。
class SmartController {
public:
    using Clock = std::chrono::steady_clock;

    void setSources(SmartSources sources) { sources_ = std::move(sources); }
    /// 学习关着（密码框等）时只出不学，来源钩子由调用方清空。
    void setLearningEnabled(bool enabled) { learning_ = enabled; }
    bool learningEnabled() const { return learning_; }

    /// 空闲多久之后 ↑ 才切进备用集。默认取 kSmartIdleTrigger。
    void setIdleTrigger(std::chrono::milliseconds ms) { idleTrigger_ = ms; }

    void reset();
    bool active() const { return active_; }
    const std::vector<SmartWord> &words() const { return words_; }
    const std::string &keys() const { return keys_; }

    /// 记一次用户动作，空闲判定从这里起算。
    void noteAction(Clock::time_point now) { lastAction_ = now; }
    Clock::time_point lastAction() const { return lastAction_; }

    /// 组设备用集：只读数据源，按文本去重，剔除主候选已有的词。
    std::vector<SmartWord> buildSet(const SmartInput &input) const;

    /// 组句时 `↑`：已在备用则无操作；否则翻过页或空闲 ≥3 s，
    /// 且备用集至少有一条主候选没有的词才切换。
    /// 组句路径恒返回 true，表示这一键归输入法。
    bool handleUp(const SmartInput &input, Clock::time_point now);

    /// 组句时 `↓`：备用 → 主候选。恒返回 true。
    bool handleDown();

    /// 空闲超过 10 s 自动退回；返回是否刚退回。
    bool tick(Clock::time_point now);

    /// 退回主候选；返回是否原本在备用模式。
    bool leave();

private:
    SmartSources sources_;
    bool learning_ = false;
    bool active_ = false;
    std::vector<SmartWord> words_;
    std::string keys_;
    Clock::time_point lastAction_{};
    Clock::time_point enteredAt_{};
    std::chrono::milliseconds idleTrigger_{kSmartIdleTrigger};
};

} // namespace huixin
