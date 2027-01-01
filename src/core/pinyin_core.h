#pragma once

#include "backtrack.h"
#include "candidate.h"
#include "correction.h"
#include "emoji_table.h"
#include "fuzzy.h"
#include "phrase_table.h"
#include "prof_dict.h"
#include "session_rank.h"
#include "shuangpin.h"
#include "typo_fix.h"
#include "user_dict.h"
#include "vmenu.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace libime {
class PinyinContext;
class PinyinIME;
class SentenceResult;
} // namespace libime

namespace huixin {

class GlobalLearner;

/// 单字读音表：字 → 带引号的拼音读法，如 `打 → da`、`的 → de, di`。
/// 多音字各记一条。按拼音前缀匹配按键串，不再只有首字母。
using PinyinOfChar = std::unordered_map<std::string, std::vector<std::string>>;

/// 词库里的词形：词文本 + 带引号的拼音读法。
/// 多音词每个读法各记一条；用来把预测单字扩成词。
struct WordForm {
    std::string text;
    std::string pinyin;
};

/// 词首字 → 以它开头的词形。按首字索引，补词只查这里。
using WordIndex = std::unordered_map<std::string, std::vector<WordForm>>;

/// 缩写串下的一个词形。prob 是词库给出的词频；系统词库这一档恒为 0，
/// 同键内实际按文本升序排。见 buildDictionaries() 的注释。
/// 学习数据并进来的词形 prob 是学习权重（> 0），排在同键系统词形之前。
struct AbbrevForm {
    std::string text;
    float prob = 0.0f;
    /// 来自学习数据。系统词库这一档为 false。
    bool learned = false;
    /// 该键下权重够前置门槛：候选表原本没有它时前置到第 1 条。
    bool promote = false;
    /// 来源置信档（见 loadLearnedAbbrev 的 sourceRank）。前置落位时
    /// 先比档、再比权重。系统词形恒为 0。
    int rank = 0;
};

/// 学习权重表的读盘结果，只给启动日志与探针看。按键路径不碰。
struct LearnedAbbrevStats {
    /// 读到的正权重行数。
    std::size_t rows = 0;
    /// 不同目标词数。
    std::size_t targets = 0;
    /// 入表的简拼键数与词形数。
    std::size_t keys = 0;
    std::size_t forms = 0;
    /// 缺全拼锚点、音节数不符、键超长的目标数（互斥计数，一条目标只记一类）。
    std::size_t noAnchor = 0;
    std::size_t syllableMismatch = 0;
    std::size_t keyTooLong = 0;
    /// 行格式坏、权重非正的跳过数。
    std::size_t badRows = 0;
};

/// 音节首字母序列 → 词形，如 `yigu` → `yg`、`zhengchang` → `zc`。
/// 只收 2–4 个汉字、音节数与字数一致的词形；构造时排好，按键路径只查表。
using AbbrevIndex = std::unordered_map<std::string, std::vector<AbbrevForm>>;

/// 该键下有没有系统词库来的词形。简拼串的解析类前置判断只看这一档：
/// 学习词形的入表不改变「这个键本来有没有简拼候选」的结论。
bool hasSystemAbbrev(const AbbrevIndex *index, std::string_view key);

/// 键串里的音节分隔符。用户打 `ji'an` 时撇号只断音节，不进学习键串。
/// 新增分隔符只改这一处。
inline constexpr char kKeySeparator = '\'';

/// 学习用的归一键串：去掉全部分隔符，`ji'an` → `jian`。
/// 只给权重表的读写与检索用；切分、缓冲、退格仍保留用户敲的原样。
std::string stripKeySeparators(std::string_view keys);

/// 只把 A–Z 折成小写，别的字节原样。宿主把大写键当英文直通，
/// 会话层不碰大小写；留这个接口给探针与将来的宿主改动。
std::string toLowerAscii(std::string_view text);

/// 词能否按当前按键串打出来：逐字查读音，每个音节至少吃一键、键正好分完。
/// 与候选组装、上下文补词同一口径。给备用集的上下文词做兼容判定。
bool textConsumesKeys(std::string_view text, std::string_view keys,
                      const PinyinOfChar &chars);

/// 词库与语言模型全进程只加载一次，可被多个会话共享。
class PinyinCore {
public:
    /// dataRoot 非空时用它当数据根目录，probe 用临时夹具；
    /// 为空时按 XDG_DATA_HOME / HOME 取的用户数据目录。
    explicit PinyinCore(const std::string &dataRoot = {});
    ~PinyinCore();

    PinyinCore(const PinyinCore &) = delete;
    PinyinCore &operator=(const PinyinCore &) = delete;

    /// 词库或语言模型缺一个就返回 false，此时按键原样交给应用。
    bool available() const { return ime_ != nullptr; }
    std::shared_ptr<libime::PinyinIME> ime() const { return ime_; }
    const Corrector &corrector() const { return corrector_; }

    /// 读敲错表，接 libime 的 Qwerty 纠错档。
    void setupCorrection();

    /// 单字读音表，构造时从词库建一次；按键路径只读。
    const PinyinOfChar &charPinyin() const { return charPinyin_; }

    /// 词首字 → 词形，构造时从词库建一次；上下文补词只查内存。
    const WordIndex &wordIndex() const { return wordIndex_; }

    /// 音节首字母串 → 词形，构造时从词库建一次；简拼补档只查内存。
    const AbbrevIndex &abbrevIndex() const { return abbrevIndex_; }

    /// 加载 <数据目录>/learning/ngram.tsv（user-ngram 导入产物）。
    /// 文件不存在时为空，重排不受影响。
    void loadBigram();

    /// 加载 <数据目录>/learning/weights.tsv，把学过的词并进简拼表。
    /// 文件不存在、读不动、坏行都不影响启动，只记数。
    void loadLearnedAbbrev();

    const LearnedAbbrevStats &learnedAbbrevStats() const {
        return learnedStats_;
    }

    const BigramModel *bigram() const { return bigram_.get(); }

    /// 表情/符号表，启动时读一次；文件缺失时表为空。
    const EmojiTable *emoji() const { return &emoji_; }

    /// 颜文字表，启动时读一次；文件缺失时表为空。
    const KaomojiTable *kaomoji() const { return &kaomoji_; }

    /// 用户手写词库，构造时读一次 `<数据根>/userdict.txt`。
    /// 文件不存在时为空表，enabled() 为 false。
    const UserDict &userDict() const { return userdict_; }

    /// 专业词库包，构造时读一次三张 prof-*.tsv。
    /// 表缺失时对应包为空，开关打开也不出词。
    const ProfDict &profDict() const { return profdict_; }

    /// 常错表（B326）：启动时读 <数据根>/learning/typo-fix.tsv。
    TypoFixStore &typoFix() { return typoFix_; }
    const TypoFixStore &typoFix() const { return typoFix_; }

    /// 纠正对硬约束：错串与正确词的简拼必须一致（简拼按音节首字母）。
    /// 词读音取自词典（整词读音优先，缺词按单字首读音兜底）；取不到返回 false。
    bool typoJianpinConsistent(std::string_view wrongKeys,
                               std::string_view rightText) const;

private:
    /// 数据根目录；空表示按环境变量现取。
    std::string dataRoot_;
    std::shared_ptr<libime::PinyinIME> ime_;
    Corrector corrector_;
    std::shared_ptr<const BigramModel> bigram_;
    PinyinOfChar charPinyin_;
    WordIndex wordIndex_;
    AbbrevIndex abbrevIndex_;
    LearnedAbbrevStats learnedStats_;
    EmojiTable emoji_;
    KaomojiTable kaomoji_;
    UserDict userdict_;
    ProfDict profdict_;
    TypoFixStore typoFix_;
};

/// 一次解码的一条结果：文本、句子分、音节数。
/// 宽 n-best 与逐切法解码共用同一份形状，跨路比句子分时按音节数归一。
struct DecodedSentence {
    std::string text;
    float score = 0.0f;
    std::size_t syllables = 1;
    bool correction = false;
    bool multi = false;
};

/// 一个输入框一个拼音缓冲与一份会话排序器。
class PinyinSession {
public:
    /// corrector 可以为空，此时只出原始串的候选。
    /// clock 为空时用 steady_clock；probe 注入虚拟时钟。
    PinyinSession(std::shared_ptr<libime::PinyinIME> ime,
                  const Corrector *corrector, SessionClock clock = {});
    ~PinyinSession();

    PinyinSession(const PinyinSession &) = delete;
    PinyinSession &operator=(const PinyinSession &) = delete;

    bool available() const { return context_ != nullptr; }
    bool empty() const;

    bool type(std::string_view text);
    /// 宿主已把大写字母当英文直通，这里只收小写给探针与批处理。
    bool typeLower(std::string_view text);
    bool backspace();
    void clear();

    /// 原始按键串（只有 a–z），日志的 keys 字段。
    const std::string &keys() const { return keys_; }

    /// 修正串候选在前，按 text 去重，总量不超过 20。
    const std::vector<Candidate> &candidates() const;
    /// 选中第 idx 条并取回上屏文本。修正串的候选直接返回文本。
    /// complete 非空时回传是否已整段选完；部分选择时 text 只是前缀，
    /// 剩余拼音留在缓冲里。
    bool select(std::size_t idx, std::string &text, bool *complete = nullptr);

    /// 拼音预览，日志的 pinyin 字段。
    std::string preedit() const;

    /// 当前修正串，probe 用。
    const std::vector<CorrectionVariant> &variants() const { return variants_; }

    /// 诊断用：目标是否在不设候选上限的解码结果里。
    /// 会按配对的修键规则再解一遍，不改当前缓存。replay 的 miss 分桶用。
    bool decodesTarget(std::string_view target) const;

    /// 会话信号采集与排序器。证据只在内存，随会话清空。
    SessionRanker &ranker() { return ranker_; }
    const SessionRanker &ranker() const { return ranker_; }
    /// 全局权重查询，透传给排序器；默认空。
    void setGlobalLookup(GlobalLookup lookup) {
        ranker_.setGlobalLookup(std::move(lookup));
    }
    /// 应用层权重查询，透传给排序器；默认空。
    void setAppLookup(AppLookup lookup) {
        ranker_.setAppLookup(std::move(lookup));
    }
    /// 全局抑制查询，透传给排序器；默认空。
    void setGlobalSuppress(GlobalSuppress lookup) {
        ranker_.setGlobalSuppress(std::move(lookup));
    }
    /// 按 pattern 列已学目标，按权重降序；默认空。
    /// 候选组装时把 libime 没给出的目标补进来，缺这个钩子就不补。
    void setGlobalTargets(GlobalTargets lookup) {
        globalTargets_ = std::move(lookup);
    }
    /// 上下文 bigram 查询，透传给排序器；默认空。
    void setContextLookup(ContextLookup lookup) {
        ranker_.setContextLookup(std::move(lookup));
    }
    /// 上下文预测下一词，把语言模型没给出的简拼目标补进候选；默认空。
    void setContextPredict(ContextPredict predict) {
        contextPredict_ = std::move(predict);
    }
    /// 单字读音表；上下文补词判定简拼要不要收这条候选。空指针时补词关闭。
    void setCharPinyin(const PinyinOfChar *table) {
        charPinyin_ = table;
        cacheValid_ = false;
    }
    /// 词库词形表；把预测单字扩成词时用。空指针时只补单字。
    void setWordIndex(const WordIndex *index) {
        wordIndex_ = index;
        cacheValid_ = false;
    }
    /// 首字母缩写表；简拼串补同键低频词用。空指针时补档关闭。
    void setAbbrevIndex(const AbbrevIndex *index) {
        abbrevIndex_ = index;
        cacheValid_ = false;
    }
    /// 全局提位查询，透传给排序器；默认空。
    void setGlobalPromotion(GlobalPromotion promotion) {
        ranker_.setGlobalPromotion(std::move(promotion));
    }
    /// 应用层提位查询，透传给排序器；默认空。
    void setAppPromotion(AppPromotion promotion) {
        ranker_.setAppPromotion(std::move(promotion));
    }
    /// 重打置顶有效时长（秒），透传给排序器；0 关闭。
    /// 变了才让候选缓存失效：按键路径每键都会调它。
    void setRetopSeconds(int seconds) {
        if (ranker_.retopSeconds() == seconds) {
            return;
        }
        ranker_.setRetopSeconds(seconds);
        cacheValid_ = false;
    }
    /// 上下文（贪心）打分权重，透传给排序器；变了几下的候选缓存失效。
    void setContextWeight(double weight) {
        if (ranker_.contextWeight() == weight) {
            return;
        }
        ranker_.setContextWeight(weight);
        cacheValid_ = false;
    }
    /// 贪心长效渐进衰减：模式 / 时长 / 字数，变化时候选缓存失效。
    void setGreedyDecayMode(GreedyDecayType mode) {
        if (ranker_.greedyDecayMode() == mode) {
            return;
        }
        ranker_.setGreedyDecayMode(mode);
        cacheValid_ = false;
    }
    void setGreedyDecayTime(int seconds) {
        if (ranker_.greedyDecayTime() == seconds) {
            return;
        }
        ranker_.setGreedyDecayTime(seconds);
        cacheValid_ = false;
    }
    void setGreedyDecayChars(int chars) {
        if (ranker_.greedyDecayChars() == chars) {
            return;
        }
        ranker_.setGreedyDecayChars(chars);
        cacheValid_ = false;
    }
    /// 重打 / 撤回交给全局学习。会话里判定为纠错的每次上屏调用一次；
    /// 参数是串、上屏文本与被否掉的旧上屏文本（退格重打时为空）。
    /// 钩子只写内存，落盘走学习器自己的节流。空钩子什么都不记。
    void setCorrectionHook(std::function<void(
                               std::string_view, std::string_view,
                               std::string_view)> hook) {
        correctionHook_ = std::move(hook);
        tracker_.setCorrectionHook(correctionHook_);
    }
    SessionTracker &tracker() { return tracker_; }
    const SessionTracker &tracker() const { return tracker_; }

    /// 上一次 candidates() 的逐条得分，与列表同序；probe 的 trace 用。
    const std::vector<RankedIndex> &rankScores() const { return ranked_; }

    /// 删除 n 个已上屏字符，走整句删除判定。
    void deleteCommitted(std::size_t count);
    /// 单次输入最多撤销的候选数。
    static constexpr int kUnlearnMaxPerInput = 3;
    /// 两次有效撤销之间的最短间隔。
    static constexpr std::chrono::milliseconds kUnlearnCooldown{1000};
    /// 当前是否还能撤销：学习开、没撤满、不在冷却里。
    /// 按键层据此判断吞键后要不要刷新界面；不要直接调 unlearn 试。
    bool unlearnAllowed() const;
    /// 已上屏文本的简拼（每字声母）：全拼键串按音节取首字母，取不到
    /// 再按单字读音表逐字取；都取不到返回空串。回溯纠正学简拼与删除
    /// 短时记忆共用同一推导。
    std::string jianpinFor(std::string_view keys,
                           std::string_view text) const;
    /// 回溯纠正：退格删掉 oldText 后在同一连续操作期重打并上屏 text。
    /// canLearn 为 false（密码框 / 学习关闭）时不记。生成并应用时返回 true，
    /// 记录落在 state.lastCorrection。
    bool finishBacktrackCommit(BacktrackState &state, GlobalLearner *learner,
                               const std::string &app,
                               const std::string &keys,
                               const std::string &text,
                               std::chrono::steady_clock::time_point now,
                               bool canLearn);
    /// 新词随后又被退格：1 秒内把这次纠正学习整段作废。
    bool cancelBacktrackCorrection(BacktrackState &state,
                                   GlobalLearner *learner,
                                   std::chrono::steady_clock::time_point now);
    /// 宿主接管回溯纠正时，跳过旧的撤回改选全局写入。
    void suppressNextRetract() { tracker_.suppressNextRetract(); }
    void clearSuppressNextRetract() { tracker_.clearSuppressNextRetract(); }
    /// 候选上按 Delete：撤销 (keys, text)。会话证据与置顶立即清掉，
    /// 全局入口由调用方接上。返回会话里是否真清掉了东西。
    /// 冷却中或已撤满时直接返回 false，不动任何状态。
    /// 撤销不算学习信号，不进证据。
    bool unlearn(const std::string &pattern, const std::string &text);
    /// 本次输入已撤销的次数，probe 用。
    int unlearnUsed() const { return unlearnUsed_; }
    /// 全局抑制钩子，撤销时由调用方设置；空时不写全局抑制。
    void setUnlearnHook(
        std::function<void(std::string_view, std::string_view)> hook) {
        unlearnHook_ = std::move(hook);
    }
    /// 该 (keys, text) 是否被本会话撤销过，展示层据此换成撤销标记。
    bool suppressed(const std::string &pattern,
                    const std::string &text) const {
        return ranker_.suppressed(pattern, text);
    }
    /// 空闲超过 5 分钟就结束会话。
    void expireSession();
    /// 结束会话：证据清零。
    void resetSession();
    /// 会话按 app 分，换应用就重开。
    void noteApp(std::string_view app);
    /// 放弃当前缓冲（Esc）。退格到空的串记为拼装证据。
    void cancelCompose();
    /// 一次操作（选词、翻页）刷新连续操作期，不清分次选词 run。
    void noteOperation() {
        tracker_.noteOperation();
        cacheValid_ = false;
    }
    /// 输入边界（空格、回车、光标移动等）：草稿立即清空，不学。
    void noteBoundary() {
        tracker_.noteBoundary();
        cacheValid_ = false;
    }
    /// 退格作废时通知宿主（撤掉刚写出的当场纠正）。
    void setLearningInvalidateHook(std::function<void()> hook) {
        tracker_.setInvalidateHook(std::move(hook));
    }
    /// 密码框等场景关掉学习，行为与没有会话证据时一致。
    void setLearningEnabled(bool enabled) {
        if (!enabled) {
            ranker_.clearDeletedMemory();
        }
        learning_ = enabled;
    }
    bool learningEnabled() const { return learning_; }

    /// 用户短语表；空指针表示功能关闭。
    /// generation 变化（文件重载）时丢掉候选缓存；其余情况不动。
    /// 短语只在候选缓存失效后查一次，不参与 session_rank 的加权。
    void setPhrases(const PhraseTable *table, std::uint64_t generation = 0) {
        if (phrases_ == table && phraseGeneration_ == generation) {
            return;
        }
        phrases_ = table;
        phraseGeneration_ = generation;
        cacheValid_ = false;
    }
    const PhraseTable *phrases() const { return phrases_; }
    std::uint64_t phraseGeneration() const { return phraseGeneration_; }

    /// 用户词库；空指针表示功能关闭。整串拼音命中就直接出词，
    /// 与短语同一层排在拼音候选之前，不参与 session_rank 加权。
    void setUserDict(const UserDict *table) {
        if (userdict_ == table) {
            return;
        }
        userdict_ = table;
        cacheValid_ = false;
    }
    const UserDict *userDict() const { return userdict_; }

    /// 专业词库；空指针表示三包都关。开关 mask 全关时一条都不插。
    void setProfDict(const ProfDict *table, const ProfMask &mask) {
        if (profdict_ == table && profmask_ == mask) {
            return;
        }
        profdict_ = table;
        profmask_ = mask;
        cacheValid_ = false;
    }
    const ProfDict *profDict() const { return profdict_; }
    const ProfMask &profMask() const { return profmask_; }

    /// 表情/符号表；空指针表示功能关闭。
    /// 与短语同层，排在拼音候选之前；短语又排在表情之前。
    /// 只在按键串以 `v` 开头时查一次，不参与 session_rank 的加权与学习。
    void setEmoji(const EmojiTable *table) {
        if (emoji_ == table) {
            return;
        }
        emoji_ = table;
        cacheValid_ = false;
    }
    const EmojiTable *emojiTable() const { return emoji_; }

    /// 双轨展示：本会话最优与通用最优各占一条。默认开。
    void setDualTrack(bool enabled) {
        if (dualTrack_ == enabled) {
            return;
        }
        dualTrack_ = enabled;
        // 会话可能在候选缓存建好之后才切轨，标记与顺序要重算。
        cacheValid_ = false;
    }
    bool dualTrack() const { return dualTrack_; }

    /// 模糊音开关。变了就重算候选；全关时与原行为完全一致。
    void setFuzzy(const FuzzyOptions &options);
    const FuzzyOptions &fuzzyOptions() const { return fuzzy_; }

    /// 模糊候选延迟开关。默认关（沿用旧的立即追加口径）；
    /// 引擎按 FuzzyDelay 配置打开：先只出精确候选，等停顿 / 翻页 /
    /// 重复尝试信号触发后再追加带拼音标注的模糊候选。
    /// 同时是 B326 常错提示的总开关：关掉则常错不记录也不提示。
    void setFuzzyDelay(bool enabled);
    bool fuzzyDelay() const { return fuzzyDelay_; }
    /// 当前串仍在等模糊候选的延迟触发信号；宿主据此挂停顿定时器。
    bool fuzzyDelayPending() const;
    /// 停顿定时器到点：把当前串的模糊候选放出来。返回是否新触发。
    bool revealFuzzyDelayed();
    /// 用户按过翻页键：计数达到阈值就触发；返回是否新触发。
    bool noteFuzzyPageTurn();
    /// 候选里是否已出现延迟模糊候选（探针断言用）。
    bool fuzzyDelayedRevealed() const;

    /// 常错表（B326）。空指针表示不挂常错功能；会话不拥有表。
    void setTypoFixStore(TypoFixStore *store);
    TypoFixStore *typoFixStore() const { return typoFix_; }
    /// 常用打快错（B327）与学到的纠正对立即候选开关。默认开；
    /// 关掉后两类纠正候选都不出现（B326 的延迟提示另由 FuzzyDelay 管）。
    void setTypoFixEnabled(bool enabled);
    bool typoFixEnabled() const { return typoFixEnabled_; }
    /// 常错提示阈值；0 关闭提示，默认 kTypoFixThreshold。
    void setTypoFixThreshold(std::size_t threshold);
    std::size_t typoFixThreshold() const { return typoFixThreshold_; }
    /// 当前串仍在等常错提示的 2 秒停顿；宿主据此挂定时器。
    bool typoFixDelayPending() const;
    /// 2 秒到点：把当前串的常错提示放出来。返回是否新触发。
    bool revealTypoFixDelayed();
    /// 候选里是否已出现延迟常错候选（探针断言用）。
    bool typoFixDelayedRevealed() const;
    /// 当前串是否还挂着任一延迟候选（模糊与常错各 2 s）。
    bool delayPending() const {
        return fuzzyDelayPending() || typoFixDelayPending();
    }
    /// 离最早到期的延迟候选还有多久；没有待触发时返回 0。
    std::chrono::milliseconds delayPendingWait() const;
    /// 到点后按各自阈值放行（模糊 / 常错各 2 s）；返回是否新触发。
    bool revealDelayedDue();

    /// 每页候选数，3–9。只影响展示，下一键起生效。
    void setPageSize(int size);
    int pageSize() const { return pageSize_; }

    /// 双拼方案。None 时按键原样当全拼走，行为与旧版完全一致。
    /// 切换方案会清掉当前缓冲：旧键在新方案下的还原不一样。
    void setShuangpin(Scheme scheme);
    Scheme shuangpin() const { return shuangpin_; }

    /// preedit 显示还原后的全拼音节；默认关，只显示用户敲的原始键。
    void setShowFullPinyin(bool enabled) { showFullPinyin_ = enabled; }
    bool showFullPinyin() const { return showFullPinyin_; }

private:
    /// 混输切分结果：已拼好的上屏文本。
    struct MixedSplit {
        std::string text;
    };
    /// 混输判定：整串切不出音节时，按「拼音片段 / 英文片段」切开。
    /// 纯拼音串调用前已被挡掉，这里只处理非法串。
    bool mixedSplit(std::string_view keys, MixedSplit &out) const;
    /// 一段拼音片段解出的首条文本；解不出来返回空。
    std::string decodeFragment(std::string_view piece) const;
    /// 解码一个串，结果追加到 out；topScore 非空时回传首条得分。
    /// requireSyllables=false 时放行切不出音节的串，简拼补充候选要它。
    /// scores 非空时逐条回传 libime 句子分，与 out 追加的部分一一对应。
    void decodeInto(const std::string &keys, bool correction,
                    const std::string &rule,
                    std::vector<Candidate> &out,
                    double *topScore = nullptr,
                    bool requireSyllables = true,
                    std::vector<float> *scores = nullptr,
                    std::size_t perVariant = 0) const;
    /// 按键串按当前双拼方案还原成音节串。scheme 为 None 或还原失败时
    /// 返回 false，调用方按全拼处理。
    std::string analyzeKeys() const;
    /// 整串能否按当前方案还原成音节。None 方案下恒为 false。
    bool converts() const { return shuangpin_ != Scheme::None && hasConverted_; }
    /// 原始键到还原串的字节映射。还原串的前 convertedOffset 个字节
    /// 对应原始键的前多少个字节；落不到音节边界时原样返回。
    std::size_t rawOffsetForConverted(std::size_t convertedOffset) const;
    /// 按 raw 重新灌 context_：双拼时灌还原串，否则灌原始键。
    /// 返回 false 表示灌不进去，调用方需要回退。
    bool refillContext(const std::string &raw);
    /// 在展开的模糊写法里选最合适的一条追加到 out（最多一条）。
    /// textSeen 是已有候选文本，keySeen 是「文本 + 音节位置」，两处命中都跳过。
    /// 返回是否追加了一条。
    bool decodeFuzzy(const std::vector<std::string> &variants,
                     const std::string &decodeKeys,
                     std::unordered_set<std::string> &textSeen,
                     std::unordered_set<std::string> &keySeen,
                     std::vector<Candidate> &out, bool annotate) const;
    /// 当前按键串能否生成模糊候选：规则开着，且非延迟模式或已触发。
    bool fuzzyActiveNow() const;
    /// 停顿已满阈值就触发延迟模糊候选；candidates() 每次进来先查一次。
    bool maybeRevealFuzzyOnPause() const;
    /// 按键串变了就重置当前串的延迟信号与停顿计时。
    void syncFuzzyDelayKeys();
    /// 常错延迟的键串同步；与模糊共用按键路径，另记 2 s 计时。
    void syncTypoFixKeys() const;
    /// 停顿满 2 秒就触发常错提示候选；candidates() 每次进来先查一次。
    bool maybeRevealTypoFixOnPause() const;
    /// 把常错表命中的纠正对作为附加候选插进列表。
    void injectTypoFix() const;
    /// 把内置/学到的纠正对作为 correction=true 的附加候选插进列表（B327）。
    void injectTypoCorrections() const;
    /// 新敲进一个键：记下本轮键串，看看是不是放弃后重打的那一串。
    void noteFuzzyTyped();
    /// 重排缓存。cacheValid_ 置位后调用。
    void rerank() const;
    /// 把短语与表情/符号候选按给定顺序插到最前；与已有同文本候选去重。
    /// 传入顺序决定展示顺序，调用方保证短语在表情之前。
    void insertWhole(const std::vector<Candidate> &whole) const;
    /// 上下文预测：简拼串按上文补出候选，只认声母对得上的词。
    void injectContext(const std::string &decodeKeys,
                       std::unordered_set<std::string> &seen) const;
    /// 单键缺失回捞：合法全拼或末尾差半音节的串，逐位插一个字母再解。
    /// 只收整句分高过 topScore 的插入串，串内按解码器顺序取前几条。
    /// 同一个串只找一次，结果进会话解码缓存。
    std::vector<DecodedSentence> missingKeyTargets(const std::string &keys,
                                                   double topScore) const;
    /// 解析类召回：严格切分不过的串，按音节补成合法串再解一遍。
    /// 一般接在列表末尾；collect=true 时只收进 recall_，由调用方按句子分
    /// 与原串候选并在一起落位。
    void appendSegmentCandidates(const std::string &decodeKeys,
                                 bool collect = false) const;
    /// 整串图放宽 n-best，低名次的整句补在列表里，不进 base_，
    /// 不改已有候选的名次；学习关闭时只补候选、不补得分占位。
    /// collect 含义同 appendSegmentCandidates。
    void appendLooseCandidates(const std::string &decodeKeys,
                               bool collect = false) const;
    /// 会话级解码缓存的一项：同一个串在一组候选里只解一次。
    /// 键按去掉分隔符后的串归一；超容量整体清空。
    struct DecodeCache {
        std::vector<DecodedSentence> decoded;
        std::vector<CorrectionVariant> segments;
        std::vector<DecodedSentence> wide;
        /// 当前 wide 是按多深的 n-best 解的；换深度要重解。
        std::size_t wideNBest = 0;
        /// 单键缺失回捞的目标：插入串按首条句子分降序，串内保持解码器顺序。
        /// 只留首条分高过原串首条的串。
        std::vector<DecodedSentence> missing;
        bool hasDecoded = false;
        bool hasSegments = false;
        bool hasWide = false;
        bool hasMissing = false;
    };
    /// 缓存容量。超了整体清空，不做逐条淘汰。
    static constexpr std::size_t kDecodeCacheCap = 256;
    /// 取一项缓存；不存在时插入空项。缓存满时先整体清空。
    DecodeCache &decodeCacheEntry(const std::string &key) const;
    /// 宽解结果按 (串, n-best) 缓存：同一个串同一深度只解一次。
    /// 不带撇号的串与 decodeInto 共用缓存项；带撇号的不进缓存，
    /// 解到 wideScratch_，返回值在下一次调用前有效。
    const std::vector<DecodedSentence> &
    wideDecoded(const std::string &key, std::size_t nbest) const;
    /// 带撇号串的宽解暂存，只为让 wideDecoded 按引用返回。
    mutable std::vector<DecodedSentence> wideScratch_;
    /// 长句增量解码的一条路径词：键串里的字节终点 + 词文本。
    struct LongPathWord {
        std::size_t end = 0;
        std::string word;
    };
    /// 已解码前缀缓存项：键串 → 首条路径与候选。
    struct LongPrefixEntry {
        std::string keys;
        std::string text;
        double score = 0.0;
        bool correction = false;
        std::vector<LongPathWord> words;
    };
    /// 长句增量解码：纯小写全拼、未开模糊音、没有分隔符，且键数超过阈值。
    bool longIncrementActive() const;
    /// 键串本身是否适合走长句增量路径（只判字符与方案）。
    bool longIncrementEligible(std::string_view keys) const;
    /// 上一键到本键只解尾部窗口，复用已解码前缀；返回是否成功建表。
    bool longIncrementRebuild() const;
    /// 从整串解码结果取首条路径，记进前缀缓存。
    void recordLongEntry(const std::string &keys,
                         const libime::SentenceResult &top) const;
    /// 按给定路径数据记一项前缀缓存；超上限丢最旧。
    void storeLongEntry(LongPrefixEntry entry) const;
    /// 取一项前缀缓存；没有就整串解一次补进去。
    const LongPrefixEntry *ensureLongEntry(const std::string &keys) const;
    /// 尾部窗口解码上下文；按需创建，只给长句增量用。
    libime::PinyinContext *longTailContext() const;
    /// 清掉与当前键串不再兼容的前缀缓存，并清空尾部上下文。
    void pruneLongCache() const;
    /// 清空长句增量状态；清空缓冲、切方案与重置会话时调。
    void clearLongCache() const;
    /// context_ 落后于 keys_ 时整串补灌一次（退格、离开长句路径时调）。
    void resyncContext();
    /// 当前时刻；没有注入时钟时取 steady_clock。
    std::chrono::steady_clock::time_point now() const;
    /// 撤销防误触状态清零：上屏、会话结束各调一次。
    void resetUnlearnGuard();
    /// 被删词的简拼：全拼键取音节首字母，取不到再按字查读音表；
    /// 都取不到返回空串，调用方跳过简拼部分。
    std::string jianpinOfDeleted(std::string_view keys,
                                 std::string_view text) const;
    /// 整串的简拼键串：优先按按键音节取声母，对不上再按文本逐字查读音表。
    /// 2–10 字且每个字都能取到声母才返回，否则空串。
    std::string assemblyJianpin(std::string_view keys,
                                std::string_view text) const;

    std::shared_ptr<libime::PinyinIME> ime_;
    const Corrector *corrector_ = nullptr;
    std::unique_ptr<libime::PinyinContext> context_;
    std::unique_ptr<libime::PinyinContext> scratch_;
    /// 长句增量：已解码前缀缓存，条数有上限。
    mutable std::vector<LongPrefixEntry> longPrefixCache_;
    /// 长句增量：尾部窗口解码上下文，随会话释放。
    mutable std::unique_ptr<libime::PinyinContext> longTailContext_;
    /// 超过阈值后按键不再灌 context_，退格或离开长句路径时再补灌。
    bool contextStale_ = false;
    std::string keys_;
    /// 用户敲的原样串：只在大写字母进来时与 keys_ 不同。
    /// 混输英文片段与整串英文都按它保留大小写。
    std::string rawKeys_;
    /// 分次选词时的原始整串与已拼出的文本；输入 / 退格 / 清空即作废。
    std::string assemblyKeys_;
    std::string assemblyText_;
    /// 本会话拼装完成的整串：keys → 完整文本，补齐候选用。
    std::unordered_map<std::string, std::string> assembledTargets_;
    /// 会话时钟；ranker 与 tracker 各持一份同一来源的拷贝。
    SessionClock clock_;
    SessionRanker ranker_;
    GlobalTargets globalTargets_;
    ContextPredict contextPredict_;
    std::function<void(std::string_view, std::string_view)> unlearnHook_;
    /// 重打 / 撤回的全局学习钩子；空时不记。
    std::function<void(std::string_view, std::string_view, std::string_view)>
        correctionHook_;
    const PinyinOfChar *charPinyin_ = nullptr;
    const WordIndex *wordIndex_ = nullptr;
    const AbbrevIndex *abbrevIndex_ = nullptr;
    SessionTracker tracker_;
    const PhraseTable *phrases_ = nullptr;
    std::uint64_t phraseGeneration_ = 0;
    const UserDict *userdict_ = nullptr;
    const ProfDict *profdict_ = nullptr;
    ProfMask profmask_;
    const EmojiTable *emoji_ = nullptr;
    bool learning_ = true;
    bool dualTrack_ = true;
    /// 撤销防误触状态：本串已撤几次、上一次有效撤销的时刻。
    int unlearnUsed_ = 0;
    bool hasUnlearn_ = false;
    std::chrono::steady_clock::time_point lastUnlearnAt_{};
    FuzzyOptions fuzzy_;
    bool fuzzyDelay_ = false;
    /// 延迟信号状态：当前串已触发？翻了几页？最后按键时刻？
    mutable bool fuzzyRevealed_ = false;
    mutable int fuzzyPageTurns_ = 0;
    mutable std::chrono::steady_clock::time_point fuzzyInputAt_{};
    mutable std::string fuzzyDelayKeys_;
    bool fuzzyBackspaceRun_ = false;
    /// 本轮会话里被退格 / 清空放弃过的串 → 放弃次数。重打同串达到阈值触发。
    std::unordered_map<std::string, int> fuzzyAbandonedKeys_;
    /// 常错表指针（PinyinCore 持有）；空时不提示也不记录。
    TypoFixStore *typoFix_ = nullptr;
    bool typoFixEnabled_ = true;
    std::size_t typoFixThreshold_ = kTypoFixThreshold;
    /// 常错延迟状态：当前串是否已触发、最后按键时刻与键串。
    mutable bool typoFixRevealed_ = false;
    mutable std::chrono::steady_clock::time_point typoFixInputAt_{};
    mutable std::string typoFixKeys_;
    int pageSize_ = 5;
    Scheme shuangpin_ = Scheme::None;
    bool showFullPinyin_ = false;
    /// 上一次 analyzeKeys 的结果；converted_ 为 true 时有效。
    mutable std::string converted_;
    mutable bool hasConverted_ = false;
    /// 每个已还原音节在还原串与原始键里的起点。部分上屏时截 keys_ 用。
    mutable std::vector<std::pair<std::size_t, std::size_t>> spans_;
    mutable std::vector<CorrectionVariant> variants_;
    /// 原始串候选在 context_->candidates() 里的下标，-1 表示修正串候选。
    mutable std::vector<std::size_t> originIndex_;
    mutable std::vector<Candidate> cache_;
    /// 会话级解码缓存，随会话清空；按键路径只读复用。
    mutable std::unordered_map<std::string, DecodeCache> decodeCache_;
    /// 前置时收集的解析类候选，与 recallScore_ 同序：libime 句子分按字数
    /// 归一后的值，越小越省。由调用方与原串候选一起按这个值落位。
    mutable std::vector<Candidate> recall_;
    mutable std::vector<double> recallScore_;
    /// 与 recall_ 同序：0 = 切分组，1 = 宽解组，2 = 切法宽解组。
    /// 0 / 1 前置名额各一份；2 只接末尾，不参前置。
    mutable std::vector<int> recallRoute_;
    /// 未重排的基础列表。
    mutable std::vector<Candidate> base_;
    /// rank() 输出的基础下标顺序，与 cache_ 同序。
    mutable std::vector<RankedIndex> ranked_;
    /// 与 base_ 同序：本条候选能否整串吃完按键，决定它有没有资格拿上下文分。
    mutable std::vector<bool> contextEligible_;
    /// cache_ 里短语候选的条数，都在最前面。
    mutable std::size_t phraseCount_ = 0;
    mutable bool cacheValid_ = false;
};

} // namespace huixin
