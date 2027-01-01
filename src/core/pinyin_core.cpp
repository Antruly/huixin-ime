#include "pinyin_core.h"

#include "global_learner.h"
#include "platform.h"
#include "system_data.h"

#include <libime/core/languagemodel.h>
#include <libime/core/lattice.h>
#include <libime/core/userlanguagemodel.h>
#include <libime/pinyin/pinyincontext.h>
#include <libime/pinyin/pinyindata.h>
#include <libime/pinyin/pinyindecoder.h>
#include <libime/pinyin/pinyindictionary.h>
#include <libime/pinyin/pinyinencoder.h>
#include <libime/pinyin/pinyinime.h>

// 纠错档从 libime 1.1.7 才有；老的 1.0.x 上只用内置邻键表。
#if __has_include(<libime/pinyin/pinyincorrectionprofile.h>)
#define HUIXIN_HAS_PINYIN_CORRECTION 1
#include <libime/pinyin/pinyincorrectionprofile.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <source_location>
#include <sstream>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace huixin {

namespace {

/// 拼一条日志。where 由调用点显式传入，日志里保留 core 的源文件名与行号。
template <typename... Args>
void logLine(std::source_location where, platform::LogLevel level,
             const Args &...args) {
    std::ostringstream out;
    (out << ... << args);
    platform::appendLog(out.str(), level, where);
}

/// 22.04 的 libime 只有 candidateFullPinyin(size_t) 这一个重载，
/// 传 SentenceResult 的版本在 CI 上编不过。调用一律走这里。
std::string candidateFullPinyinAt(const libime::PinyinContext &context,
                                  std::size_t index) {
    return context.candidateFullPinyin(index);
}

/// 原始串的候选条数上限。合法串就出这么多，与旧行为一致。
constexpr std::size_t kMaxCandidates = 20;

/// 单音节合法全拼的原始串候选上限。单字候选远多于 20 条，
/// 截在 20 会丢掉璟、轲这类生僻字；只放宽单音节，多音节与简拼不动。
constexpr std::size_t kMaxSingleSyllableCandidates = 160;

/// 修正串候选之外另给原始串 n-best 的名额。
/// 修正串先占位；若总共只给 20 条，修键会把原始串的候选挤掉一半，
/// 像 yongbul 这种本来能解出正确句子的串反而丢了目标。
constexpr std::size_t kMaxTotalCandidates = 30;

/// 修正串的候选只有在明显优于原串解码时才采用。
/// 简拼串（dyi、wdang）按音节切不开，也会被当成敲错而生成大量单字修正，
/// 把原串自己解出的正确整句挤到后面。差距小于这个值就按简拼处理。
constexpr double kCorrectionMargin = 3.0;

/// 模糊音打开后候选总数上限：现有总上限的 1.5 倍。
constexpr std::size_t kMaxFuzzyCandidates = kMaxTotalCandidates * 3 / 2;

/// 每次按键最多解码几个修正串。再多就是白花时间。
constexpr std::size_t kMaxDecodedVariants = 2;

/// 容错切分最多取几个切法，以及它们合计最多补几条候选。
/// 与规则修键分开计数：切出来的串更贴近原意，不该被单键增删挤掉名额。
constexpr std::size_t kMaxSegmentVariants = 8;
constexpr std::size_t kMaxSegmentCandidates = 20;
/// 每种切法最多取几条。切法多解时轮转分配，别让最省的那种吃光名额。
constexpr std::size_t kPerSegmentVariant = 5;

/// 容错切分只处理这么长的串。三个字母以内多半是简拼（yig、smd），
/// 缩写通道本来就解得出，再从切分补一批只会挤乱原有名次。
constexpr std::size_t kMinSegmentKeys = 4;

/// 宽 n-best 回捞：整串图最多取这么多条句子，末尾最多再补这么多条。
/// 只给严格切分不过的串用，且补在列表末尾，不改已有候选的名次。
/// 整串图只解一次；取多少条不增加解码次数，但会改变末尾补几行候选。
/// 取 32：p99 硬线优先。整串宽解越深，每次击键的格解码越贵；
/// 72 能把 `sigjiao → 四个角`（宽解第 64 条）也召回来，96 同样，
/// 但两者同机配对 p99 都出现过 8.5 ms 以上（见 docs/verification/b61.md）。
/// `doujais`（第 31 条）与 `dygwei`（第 20 条）在 32 条内都看得到，
/// 保留这两位；`sigjiao` 按任务允许放弃。
constexpr std::size_t kWideNBest = 32;
/// 收集上限只决定「有多少条宽解结果可接末尾」，与前置名额无关：
/// 前置仍每路最多 kFrontMaxPerRoute 条，其余都从尾部接。
/// 取满整份 n-best，目标落在第 32 条以内都能收进来。
constexpr std::size_t kMaxLooseCandidates = kWideNBest;

/// 合法串宽解的门槛：首条重排分低于这个值才值得对整串宽解。
/// 来源 docs/verification/b65.md §4.2：1.50 → 1.55 覆盖 5→6 条，
/// 1.55 → 1.60 覆盖不变、触发面更大，1.55 是拐点。
/// 学习关着时没有重排分，合法串不宽解，保持 main 行为。
constexpr double kLegalLooseScoreGate = 1.55;

/// 切法串宽解：每种切法按名次取前几条。
/// 每次宽解都是一次格解码，逐键跑会把 p99 顶出线；整串宽解取深之后
/// 三条目标都已覆盖，这里不再开（0 = 关）。保留常量与代码，
/// 重开只需改这一个值。
constexpr std::size_t kPerSegmentWideVariant = 10;
/// 只对前几个不同切法串做宽解。0 表示不做：`sigjiao` 需要整串宽解
/// 取到 64 条才看得到，代价超 p99，本阶段放弃。
constexpr std::size_t kMaxSegmentWideVariants = 0;
/// 切法串宽解合计最多接几条到末尾。只补召回、不进前置，
/// 名额换完就停，别让八种切法把列表拉成几百条。
constexpr std::size_t kMaxSegmentWideCandidates = 96;

/// 解析类召回整组收集时最多收几条，与原串候选同一份名额落位。
constexpr std::size_t kMaxRecallCandidates = 10;
/// 前置名额：放最前面的召回条目最多几条。
/// 前置名额：切分组与宽解组各取几条。两路名额分开，一路高分不会挤空另一路。
constexpr std::size_t kFrontMaxPerRoute = 3;
/// 前置只在前这么多条召回里挑（每路各算）。收集可以更宽，
/// 但放宽收集不该改变谁有资格前置：main 上每路就是前 10 条，
/// 这一段与 main 逐条一致，多出来的只走尾部。
constexpr std::size_t kFrontScanPerRoute = 10;

/// 每个修正串最多取几条候选。留一页，其余名额给原始串，
/// 免得修键把词库候选整个挤掉。
constexpr std::size_t kPerVariantCandidates = 5;

/// 整串切不出音节时，裸串（英文/缩写）在尾部时的目标位置。
/// 前三名不动，头部顺序不受影响。
constexpr std::size_t kLiteralPosition = 3;

/// 规则修键只处理这么长的串。再长基本是乱敲，逐位试没有意义。
constexpr std::size_t kMaxRepairableKeys = 16;

/// 长句增量解码阈值：逐键输入超过它且当前不是合法全拼时不再整串复算，
/// 只解尾部窗口；合法全拼和整串一次喂入照旧走完整解码。
constexpr std::size_t kLongIncrementKeys = 4;
/// 尾部窗口目标键数：切点取离「末 N 键」最近的词边界，只解最后 N 键附近。
constexpr std::size_t kLongIncrementWindow = 6;
/// 长句前缀缓存条数上限；超了丢最旧的一项。
constexpr std::size_t kLongPrefixCacheCap = 64;
/// 单条前缀路径最多记几个词，防异常长串把缓存撑大。
constexpr std::size_t kLongPathWordsCap = 256;

/// 双读串（整串也是合法单音节）的切法解码最多取几条候选。
/// 这类串的切法不参与学习召回，条目再多也不压原串读音；
/// 取 10 是为了让词频靠后的整词（`图案` 在 `tu'an` 里第 0 条，
/// 其余同音词都在它后面）也能进候选表。
constexpr std::size_t kReadingSplitCandidates = 10;
/// 双读切法放行的分数门槛：切法首条的句子分不得比整串首条低出这么多。
/// 句子分是负对数，越大越好。这条门只让解码器自己认为「两种读法差不多」
/// 的串进来（`tuan` 的 `tu'an` 差 0.18、`xian` 的 `xi'an` 差 0.76），
/// 硬拆出来的读法通常差 2 分以上（`dian` 的 `di'an` 差 2.57、
/// `jiao` 的 `ji'ao` 差 2.82），不进候选，免得每个 -ian/-uan 音节都在
/// 第 4 名多一条噪声。
constexpr double kReadingSplitLead = 1.0;
/// 双读串切法的首条插在第 4 名（0 起算 3）：整串读音的第 1 条与前三名
/// 都不动，报告按前三名判跌出，这一格不越线。`图案`、`西安` 都落在
/// 这里；其余切法候选接列表末尾。
constexpr std::size_t kReadingSplitPosition = 3;

/// 冷启动少键串提位：没有会话证据、全局权重与上下文时，换位读法与双读串
/// 的重切分读法落在第 3 名（0 起算 2）。榜首与第 2 名不动，目标原先在
/// 第 4 名以后才挪；两种通道都只换同一串字母的读法，原串解码的其余候选
/// 相对顺序不变。
constexpr std::size_t kColdRepairPosition = 2;
/// 只提两字以上的词：单字同音候选只是同一格换个写法，不是少键串的目标。
constexpr std::size_t kColdRepairMinChars = 2;

/// 单键缺失回捞：3–16 键的串，目标读音比按键多一个字母。
/// 合法全拼按音节形状收；非法串只收末尾差半个音节的（阈值 4 键）。
/// 首条落第 2 名：学习召回把邻近 pattern 的目标提到第 3 名，
/// 回捞目标不会因此被挤回第 4 名。
/// 其余接列表末尾；有学习目标钩子时整批接末尾。
constexpr std::size_t kMinMissingKeyKeys = 3;
constexpr std::size_t kMissingKeyPosition = 1;
constexpr std::size_t kMaxMissingKeyTargets = 8;
/// 每个插入串取前几条候选；整串读法不止一条，目标未必是首条。
constexpr std::size_t kPerMissingKeyCandidate = 5;
/// 回捞目标的首条句子分必须高过原串首条，才值得插进头部。
constexpr double kMissingKeyLead = 0.0;

/// 补 g 解码只处理这么长的串，口径与规则修键一致。
constexpr std::size_t kMaxCodaKeys = 16;

/// 补 g 解码最多并入几条候选。只并首条：补 g 是漏键补全，
/// 原串的其余候选仍按原序在后，多并会把合法串的首条顶下去。
constexpr std::size_t kCodaCandidates = 1;

/// 补 g 侧首条并入的门槛：原串读音与按键等长、且补后侧是单个字时，
/// 等于拿一个同音字顶掉原串的第一条，风险最高，要求明显领先（3.5）。
/// 其余情形 2.0 就够：`zhenchang` 2.45、`zhenshifabu` 2.43、`den` 3.61
/// 通过；`zhenshu` 1.72、`bin` 2.64 不通过，合法串的首条不因猜测被顶掉。
/// 门槛只决定并或不并，不进得分。
constexpr double kCodaLead = 2.0;
constexpr double kCodaLeadSingle = 3.5;

/// 冷启动换位补读：原串首条读音比按键多几个字母才值得试换位。
/// 多 2 个（`jiek` 的「接口 jie'kou」）说明首条是被逼着凑出来的，
/// 换位读法 `jike` 才是本意；只多 1 个的不动，那更像同音的短读法。
constexpr std::size_t kSwapMinExcess = 2;
/// 每个换位读法取几条候选，最多试几个读法。只补读法，不改原串候选。
constexpr std::size_t kSwapPerReading = 4;
constexpr std::size_t kSwapMaxReadings = 2;
/// 换位补读最多顶掉几条碎片候选。
constexpr std::size_t kSwapMaxPlaced = 4;
/// 换出来的串严格切分不过、只差末尾半个音节时（`tognc` 换出 `tongc`，
/// 末尾 c 补成 chang），严格切分按音节边界挡掉，但 libime 读得出整词。
/// 换位串首条整词分要比原串首条高出这么多才收：原串首条本身是碎片
/// （分通常很低），换位串读得出整词才会拉开差距；换位噪声（`hello`
/// 换出的 `helol`）拉不开。
constexpr double kSwapCompleteAdmit = 4.0;

/// 串尾漏 g 的补全：`n` 后接辅音（`g` 除外）只能是 `ng`，所以每个这样的
/// `n` 后面补一个 `g`；串末的 `n` 同样按漏 `g` 补（前一位已经是 `g` 的不补）。
/// 这不是纠错，是漏键补全。
bool hasCodaGap(std::string_view keys) {
    if (keys.size() < 2 || keys.size() > kMaxCodaKeys) {
        return false;
    }
    for (std::size_t i = 0; i < keys.size(); ++i) {
        const char c = keys[i];
        if (c < 'a' || c > 'z') {
            return false;
        }
        if (c != 'n') {
            continue;
        }
        // 下一个是元音或 g，说明这个 n 是下一音节的声母或已经是 ng。
        if (i + 1 < keys.size()) {
            const char next = keys[i + 1];
            if (next == 'a' || next == 'e' || next == 'i' || next == 'o' ||
                next == 'u' || next == 'v' || next == 'g') {
                continue;
            }
            return true;
        }
        // 串末 n：前一位是 g 说明已经是 ng，不补。
        return i == 0 || keys[i - 1] != 'g';
    }
    return false;
}

/// 首条候选的完整读音比用户敲的字母多几个。多出来的部分是解码器
/// 为了凑出整句硬补的，差值越大越不可信。`din` 的「地暖 di'nuan」多 3 个，
/// 合法串 `haiy` 的「还有 hai'you」多 3 个。
std::size_t topSpellExcess(const libime::SentenceResult &result,
                           std::string_view keys) {
    std::size_t typed = 0;
    for (const char c : keys) {
        if (c >= 'a' && c <= 'z') {
            ++typed;
        }
    }
    std::size_t spelled = 0;
    for (const auto *node : result.sentence()) {
        if (node->word().empty()) {
            continue;
        }
        const auto *pinyinNode =
            static_cast<const libime::PinyinLatticeNode *>(node);
        const std::string decoded = libime::PinyinEncoder::decodeFullPinyin(
            pinyinNode->encodedPinyin());
        for (const char c : decoded) {
            if (c >= 'a' && c <= 'z') {
                ++spelled;
            }
        }
    }
    return spelled > typed ? spelled - typed : 0;
}

/// 原串首条是否把按键用完还差一截：候选的完整读音比用户敲的字母多，
/// 说明这一条是被逼着凑出来的（`din` 的「地暖 di'nuan」只敲了 din）。
/// 这种情形补出来的 g 才是漏键；原串读音与按键等长的（`zhenshu`、
/// `bin`）不算漏，只看分数是否明显领先。
bool topPartiallyConsumes(const libime::SentenceResult &result,
                          std::string_view keys) {
    return topSpellExcess(result, keys) > 0;
}

/// 在原串的每个该补的 n 后插入 g。调用前先用 hasCodaGap 确认。
void normalizeCodaG(std::string keys, std::string &out) {
    out.clear();
    out.reserve(keys.size() + 2);
    for (std::size_t i = 0; i < keys.size(); ++i) {
        const char c = keys[i];
        out.push_back(c);
        if (c != 'n') {
            continue;
        }
        if (i + 1 == keys.size()) {
            if (i == 0 || keys[i - 1] != 'g') {
                out.push_back('g');
            }
            continue;
        }
        const char next = keys[i + 1];
        if (next == 'a' || next == 'e' || next == 'i' || next == 'o' ||
            next == 'u' || next == 'v' || next == 'g') {
            continue;
        }
        out.push_back('g');
    }
}

/// originIndex_ 里表示「这条来自修正串，不对应原始缓冲的候选」。
constexpr std::size_t kCorrectionItem = static_cast<std::size_t>(-1);

/// originIndex_ 里表示「这条来自用户短语表」。
constexpr std::size_t kPhraseItem = static_cast<std::size_t>(-2);

/// originIndex_ 里表示「这条来自表情/符号表」。
constexpr std::size_t kEmojiItem = static_cast<std::size_t>(-3);

/// 一次按键最多展示几条短语候选。同缩写多行一般只有几条，
/// 上限只防文件被写坏时候选列表无限长。
constexpr std::size_t kMaxPhraseCandidates = 20;

/// 一次按键最多展示几条表情/符号候选。符号组一行几十个，留够。
constexpr std::size_t kMaxEmojiCandidates = 64;

/// 短语候选的固定分。高于拼音候选的任何可能得分，只用来标记，
/// 不参与排序器对所有拼音候选的相对顺序。
constexpr double kPhraseScore = 1000.0;

/// 表情/符号候选的固定分，略低于短语，仍高于任何拼音候选。
constexpr double kEmojiScore = 900.0;

/// 双轨下会话最优要压过通用最优所需的最小 B_sess。
constexpr double kDualMinSession = 0.25;

/// 上下文补词一次最多插几条。先过滤再截断，取上文里最可能的几条。
constexpr std::size_t kMaxContextCandidates = 3;

/// 简拼补档一次最多追加几条。低频词只补不退：排序交给学习。
/// 系统词库同键词形的 prob 恒为 0，同键内只能按文本排：
/// 「一股」是 yg 键第 19 条补档、「木有」是 my 键第 119 条，8 条名额够不到。
/// 名额按「一页 9 条、翻十几页」放宽到 128，作为尾部补档的上限。
constexpr std::size_t kMaxAbbrevSupplements = 128;

/// 简拼补档只处理 2–6 个键的串：1 键是单字首字母，7 键以上翻页也找不到。
constexpr std::size_t kMinAbbrevKeys = 2;
constexpr std::size_t kMaxAbbrevKeys = 6;
/// 学习简拼表收的键长上限：与分段组装 10 字上限对齐。
constexpr std::size_t kMaxLearnedAbbrevKeys = 10;

/// 学习词形在候选表尾部最多补几条，与学习键下其它补档同档位。
/// 前置每键最多 1 条，名额由 AbbrevForm::promote 显式标记，单独算。
constexpr std::size_t kMaxLearnedAbbrevSupplements = 8;

/// 学习召回每键最多补几个目标：与「学过目标」补齐同一档，只补头部一小段。
constexpr std::size_t kMaxLearnedNearTargets = 3;
/// 学习召回落位：接在第 4 条之后。召回是猜测，原串头部与前三名一条不动，
/// 第 5 名起才让位。
constexpr std::size_t kLearnedNearInsertPosition = 4;
/// 本串自己在权重表里没有目标时，召回就是唯一的学习证据，提前到第 3 条：
/// 原串前两条仍是解码原序，猜出来的目标只抢第 3 名。表里已有本串目标时
/// 走上面的落位，不越过解码器已经认出、学习又确认过的那几条。
constexpr std::size_t kLearnedNearInsertPositionUnseen = 2;
/// 学习目标已在候选表里、却排在第四名之后的提位落点：进第 3 名。
/// 只挪这一条，原第 3、4 条各退一位，前两名不动。
constexpr std::size_t kLearnedGoalPosition = 2;
/// 只提「紧跟在第 3 名之后」的目标：当前名次 3–4（第 4、5 名）。
/// 更深的目标是解码器本来就不要的，提上来会打掉别的候选，
/// 不在这个通路的范围内。第 5 名以内照旧只按「读音学过」判，
/// 第 6 名（`kMissingKeyGoalPosition`）另加少键形状门，见循环里的判断。
constexpr std::size_t kLearnedGoalMaxSource = 4;
/// 少键目标的提位上限：第 6 名（0 起算 5）。只对读音比按键长、
/// 按键是读音子序列的候选生效，其余串的通路到上一条为止。
constexpr std::size_t kMissingKeyGoalPosition = 5;
/// 少键目标的深位扫描上限：第 10 名（0 起算 9）。少键串的目标常被
/// 解码器压到第 7 名以后（`jianc` 的 `检测`、`lje` 的 `连接`），
/// 扫到第 6 名够不着。合法全拼不走这一段（`zieng` 的 `智能` 是学习
/// 召回插进来的，不是原串解码项）。深位一格只认「候选自己的
/// 整句读音在权重表里学过、且按键是这段读音的子序列」——少打的字母
/// 插回去能一一对上，同音误读与多打一位的串都过不去。不放宽到
/// 「按键是任意学过 pattern 的子序列」：那会把同音串一起提上来，
/// 挤掉解码器已经排在第 3 名的正解（`shanc` 的 `上传`）。
constexpr std::size_t kMissingKeyGoalDeepPosition = 9;

/// 学习词形的全拼锚点最多几个音节：与分段组装 10 字上限对齐。
constexpr std::size_t kMaxLearnedSyllables = 10;

/// 学习词形要前置的最低权重。低于它只进尾部补档，不占第 1 条。
/// 按来源档分开给：选择信号的权重是 0.004 一档累加的，导入是 1.0 一档。
/// 用同一个门槛，用户当场选过的词永远够不着前置，只有迁移数据能占第 1。
constexpr double kPromoteMinWeight = 0.5;
/// 普通选择与全拼转记（sibling）一档：一次「yigu → 一股」的转记增量
/// 约 0.0032，门槛取它以下，跨表示授过权的词一次就能进简拼前三。
/// 普通选择也要累到同一量级才够，一次误点不会把某词钉在第 1。
constexpr double kPromoteMinSiblingWeight = 0.0025;
/// 拼装、重打、撤回一档：强信号一次约 0.3，取 0.05 留出衰减余量。
constexpr double kPromoteMinStrongWeight = 0.04;

std::string firstExisting(const std::vector<std::string> &paths) {
    std::error_code ec;
    for (const auto &path : paths) {
        if (std::filesystem::is_regular_file(path, ec)) {
            return path;
        }
    }
    return {};
}

/// 候选在解码串里结束的字节位置，去重键的「音节位置」。
std::size_t sentenceEnd(const libime::SentenceResult &result) {
    if (result.sentence().empty()) {
        return 0;
    }
    return result.sentence().back()->to()->index();
}

/// UTF-8 码点切片，空串返回空。
std::vector<std::string_view> utf8Units(std::string_view text) {
    std::vector<std::string_view> out;
    std::size_t pos = 0;
    while (pos < text.size()) {
        const auto lead = static_cast<unsigned char>(text[pos]);
        std::size_t length = 1;
        if ((lead & 0xE0) == 0xC0) {
            length = 2;
        } else if ((lead & 0xF0) == 0xE0) {
            length = 3;
        } else if ((lead & 0xF8) == 0xF0) {
            length = 4;
        }
        length = std::min(length, text.size() - pos);
        out.push_back(text.substr(pos, length));
        pos += length;
    }
    return out;
}

/// 整串切成合法音节的最少段数；切不开返回 0。
/// 单键缺失回捞要求插入一个字母后段数不变，用来挡掉「多出一个音节」。
std::size_t syllableCount(std::string_view keys) {
    const std::size_t n = keys.size();
    const std::size_t none = n + 1;
    std::vector<std::size_t> best(n + 1, none);
    best[0] = 0;
    for (std::size_t i = 0; i < n; ++i) {
        if (best[i] == none) {
            continue;
        }
        const std::size_t maxLen = std::min<std::size_t>(6, n - i);
        for (std::size_t len = 1; len <= maxLen; ++len) {
            if (!Corrector::isPinyinSyllable(keys.substr(i, len))) {
                continue;
            }
            const std::size_t parts = best[i] + 1;
            if (parts < best[i + len]) {
                best[i + len] = parts;
            }
        }
    }
    return best[n] == none ? 0 : best[n];
}

/// 带引号的拼音串按 ' 分音节。空音节跳过；非字母返回空。
std::vector<std::string> splitPinyin(std::string_view pinyin) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (start <= pinyin.size()) {
        const auto quote = pinyin.find('\'', start);
        const auto end = quote == std::string_view::npos ? pinyin.size()
                                                         : quote;
        if (end > start) {
            std::string syllable(pinyin.substr(start, end - start));
            for (const char c : syllable) {
                if (c < 'a' || c > 'z') {
                    return {};
                }
            }
            out.push_back(std::move(syllable));
        }
        if (quote == std::string_view::npos) {
            break;
        }
        start = quote + 1;
    }
    return out;
}

/// 同键内按词频降序、文本升序，构造后不再改。系统词库这一档 prob 对同键词形
/// 恒为 0，排序实际退化为文本升序；学过的词形 prob 带权重，排在同键系统词形之前。
/// 同一词形多音读法会重复入键，排完按文本去重，留排在最前的那条。
void sortAbbrevForms(std::vector<AbbrevForm> &forms) {
    std::stable_sort(forms.begin(), forms.end(),
                     [](const AbbrevForm &a, const AbbrevForm &b) {
                         if (a.prob != b.prob) {
                             return a.prob > b.prob;
                         }
                         return a.text < b.text;
                     });
    forms.erase(std::unique(forms.begin(), forms.end(),
                            [](const AbbrevForm &a, const AbbrevForm &b) {
                                return a.text == b.text;
                            }),
                forms.end());
}

/// 从词库建单字读音表、按首字索引的词形表与首字母缩写表：
/// 键格式是「编码拼音 + ! + 词」。一次约 40ms，构造时跑一遍，按键路径只查内存。
void buildDictionaries(const libime::PinyinIME &ime, PinyinOfChar &chars,
                       WordIndex &index, AbbrevIndex &abbrev) {
    const auto *dict = ime.dict();
    if (dict == nullptr) {
        return;
    }
    const auto *trie = dict->trie(libime::PinyinDictionary::SystemDict);
    if (trie == nullptr) {
        return;
    }
    // 同一首字下同一词可能有多音读法；按「词 + 读法」去重，读法都留下。
    std::unordered_map<std::string, std::unordered_set<std::string>> seen;
    trie->foreach([&chars, &index, &abbrev, &seen,
                   trie](float prob, std::size_t len, std::uint64_t pos) {
        std::string key;
        trie->suffix(key, len, pos);
        const auto bang = key.find('!');
        if (bang == std::string::npos) {
            return true;
        }
        const std::string word = key.substr(bang + 1);
        const auto units = utf8Units(word);
        if (units.empty()) {
            return true;
        }
        std::string pinyin;
        try {
            pinyin = libime::PinyinEncoder::decodeFullPinyin(
                key.substr(0, bang));
        } catch (const std::exception &) {
            return true;
        }
        if (pinyin.empty()) {
            return true;
        }
        if (units.size() == 1) {
            chars[word].push_back(std::move(pinyin));
            return true;
        }
        // 补词只认 2–4 字的短词：再长基本是成语，简拼补进来噪声大。
        if (units.size() > 4) {
            return true;
        }
        const std::string first(units.front());
        if (!seen[first].insert(word + "\x1f" + pinyin).second) {
            return true;
        }
        // 简拼补档：音节首字母串，如 yigu → yg。只收 2–4 个汉字、且
        // 音节数与字数一致的词形；单字与 5 字以上在上面已经挡掉，
        // 这里再显式写一遍，后续重构也挡得住。音节对不上（少数字词混写）
        // 的不收，缩写出错位。
        const auto syllables = splitPinyin(pinyin);
        if (units.size() >= 2 && units.size() <= 4 &&
            syllables.size() == units.size()) {
            std::string abbrevKey;
            abbrevKey.reserve(syllables.size());
            for (const auto &syllable : syllables) {
                abbrevKey.push_back(syllable.front());
            }
            abbrev[abbrevKey].push_back(AbbrevForm{word, prob});
        }
        index[first].push_back(WordForm{word, std::move(pinyin)});
        return true;
    });
    // 同键内按词频降序、文本升序，构造后不再改。
    // 系统词库这一档 prob 对同键词形恒为 0，排序实际退化为文本升序；
    // 保留 prob 分支是为了用户词库将来带词频时不用再改这里。
    // 同一词形多音读法会重复入键，排完按文本去重，留排在最前的那条。
    for (auto &[key, forms] : abbrev) {
        (void)key;
        sortAbbrevForms(forms);
    }
}

/// 一个词的全部音节切法。只收「音节数 = 字数」的全拼读法，
/// 每种切法拼回带撇号的串，用来给学习词形生成简拼键。
/// 同一目标词可能有多条全拼 pattern：先按 pattern 归组，再取唯一的那条。
struct SyllableSplit {
    std::vector<std::string> syllables;
    std::string pinyin;
};

/// 判断 pattern 能否正好切成 syllables 个音节；能就写进 out。
/// 切法用 libime 的贪心长音节优先，与 session_rank 的 parseSyllables 同一口径：
/// `wurenzhishou` → wu + ren + zhi + shou。音节数不等于字数就算切不开，
/// 不拿别的切法凑数，也不猜读音。
bool splitFullPinyin(std::string_view pattern, std::size_t syllables,
                     SyllableSplit &out) {
    if (pattern.empty() || syllables == 0 || syllables > kMaxLearnedSyllables) {
        return false;
    }
    for (const char c : pattern) {
        if (c < 'a' || c > 'z') {
            return false;
        }
    }
    std::vector<std::string> picked;
    std::size_t pos = 0;
    while (pos < pattern.size()) {
        const std::size_t maxLen =
            std::min<std::size_t>(6, pattern.size() - pos);
        std::size_t take = 0;
        for (std::size_t len = maxLen; len >= 1; --len) {
            if (Corrector::isPinyinSyllable(pattern.substr(pos, len))) {
                take = len;
                break;
            }
        }
        if (take == 0) {
            return false;
        }
        picked.emplace_back(pattern.substr(pos, take));
        pos += take;
    }
    if (picked.size() != syllables) {
        return false;
    }
    out.syllables = std::move(picked);
    out.pinyin.clear();
    for (const auto &syllable : out.syllables) {
        if (!out.pinyin.empty()) {
            out.pinyin.push_back(kKeySeparator);
        }
        out.pinyin += syllable;
    }
    return true;
}

/// 学习词形生成简拼键：音节首字母。键长要落在补档的 2–6 键窗口里。
std::string abbrevKeyOf(const SyllableSplit &split) {
    std::string key;
    key.reserve(split.syllables.size());
    for (const auto &syllable : split.syllables) {
        key.push_back(syllable.front());
    }
    return key;
}

/// 学习键串能否整串吃完这条全拼读音：每个音节至少吃一键、键正好分完。
/// `wurzs` 对 `wu'ren'zhi'shou` 为真（wu + r + z + s）。
/// 用「每段两个下标」的集合形式，只保留可达位置，不做笛卡尔积。
bool keysConsumeReading(std::string_view keys, const SyllableSplit &split) {
    if (keys.empty() || split.syllables.empty()) {
        return false;
    }
    for (const char c : keys) {
        if (c < 'a' || c > 'z') {
            return false;
        }
    }
    std::vector<bool> reach(keys.size() + 1, false);
    reach[0] = true;
    for (const auto &syllable : split.syllables) {
        std::vector<bool> next(keys.size() + 1, false);
        for (std::size_t pos = 0; pos < keys.size(); ++pos) {
            if (!reach[pos]) {
                continue;
            }
            const std::size_t limit =
                std::min(syllable.size(), keys.size() - pos);
            for (std::size_t take = 1; take <= limit; ++take) {
                if (keys.substr(pos, take) !=
                    std::string_view(syllable).substr(0, take)) {
                    break;
                }
                next[pos + take] = true;
            }
        }
        reach = std::move(next);
        if (std::none_of(reach.begin(), reach.end(),
                         [](bool hit) { return hit; })) {
            return false;
        }
    }
    return reach[keys.size()];
}

/// 学习权重表的一行。只留正向、非抑制、有汉字目标的。
struct LearnedWeightRow {
    std::string pattern;
    std::string target;
    double w = 0.0;
    /// 来源列（第 8 列）：select / sibling / assemble / retype / retract /
    /// import。简拼前置按来源定优先级，数字大小不是唯一依据。
    std::string source;
};

/// 来源的置信档：用户当场纠正 > 亲手拼装 > 全拼转记 / 跨会话选择 >
/// 迁移导入。同一简拼键下前置名额有限，按这一档先排，再比权重。
int sourceRank(std::string_view source) {
    if (source == "retype" || source == "retract") {
        return 3;
    }
    if (source == "assemble") {
        return 2;
    }
    if (source == "sibling") {
        return 1;
    }
    if (source == "select" || source == "fuzzy" || source == "typo") {
        return 1;
    }
    return 0;
}

/// 按来源置信档取前置门槛。导入（档 0）保持旧值 0.5；
/// 拼装与当场纠正（档 2、3）同按强信号门槛。
double promoteMinWeight(int rank) {
    if (rank >= 2) {
        return kPromoteMinStrongWeight;
    }
    if (rank == 1) {
        return kPromoteMinSiblingWeight;
    }
    return kPromoteMinWeight;
}

/// 按 tab 拆列，行尾 \r 去掉。
std::vector<std::string> splitTabFields(std::string_view line) {
    std::vector<std::string> fields;
    std::string::size_type start = 0;
    for (;;) {
        const auto tab = line.find('\t', start);
        if (tab == std::string_view::npos) {
            fields.emplace_back(line.substr(start));
            return fields;
        }
        fields.emplace_back(line.substr(start, tab - start));
        start = tab + 1;
    }
}

/// 读一行权重。列数与 GlobalLearner 的落盘格式一致：pattern / target / w
/// 之后是次数、时间、来源；至少 8 列才认。抑制行与坏行返回 false。
bool parseLearnedWeightRow(std::string_view line, LearnedWeightRow &out) {
    while (!line.empty() && line.back() == '\r') {
        line.remove_suffix(1);
    }
    if (line.empty() || line.front() == '#') {
        return false;
    }
    const auto fields = splitTabFields(line);
    if (fields.size() < 8) {
        return false;
    }
    if (fields[7] == "suppress") {
        return false;
    }
    try {
        out.w = std::stod(fields[2]);
    } catch (const std::exception &) {
        return false;
    }
    if (!(out.w > 0.0) || !std::isfinite(out.w)) {
        return false;
    }
    out.pattern = stripKeySeparators(fields[0]);
    out.target = fields[1];
    out.source = fields[7];
    if (out.pattern.empty() || out.target.empty()) {
        return false;
    }
    // 目标必须全是汉字之外的 UTF-8 字母也挡掉：这里只要求有汉字。
    bool hasHanzi = false;
    for (const auto unit : utf8Units(out.target)) {
        if (unit.size() >= 3) {
            hasHanzi = true;
            break;
        }
    }
    return hasHanzi;
}

/// 目标词能否由词库里的整词恰好拼成，读音是什么。
/// 只认「整词、至少 2 字、逐段正好盖满」，不查单字表、不猜读音；
/// 超过 64 种走法或出现两种以上读法就放弃。全拼 pattern 缺位时用它当锚点。
std::vector<std::string> dictionaryReadings(const WordIndex &index,
                                            const std::string &target) {
    std::vector<std::string> readings;
    const auto units = utf8Units(target);
    std::size_t visited = 0;
    std::string current;
    std::function<void(std::size_t)> step = [&](std::size_t charPos) {
        if (readings.size() > 1 || ++visited > 64) {
            return;
        }
        if (charPos >= units.size()) {
            readings.push_back(current);
            return;
        }
        const auto iter = index.find(std::string(units[charPos]));
        if (iter == index.end()) {
            return;
        }
        for (const auto &form : iter->second) {
            if (readings.size() > 1) {
                return;
            }
            const auto formUnits = utf8Units(form.text);
            if (formUnits.size() < 2 ||
                charPos + formUnits.size() > units.size()) {
                continue;
            }
            bool prefix = true;
            for (std::size_t i = 0; i < formUnits.size(); ++i) {
                if (formUnits[i] != units[charPos + i]) {
                    prefix = false;
                    break;
                }
            }
            if (!prefix) {
                continue;
            }
            const std::size_t saved = current.size();
            if (!current.empty()) {
                current.push_back(kKeySeparator);
            }
            current += form.pinyin;
            step(charPos + formUnits.size());
            current.resize(saved);
        }
    };
    step(0);
    return readings;
}

/// 正确词的词典读音：多字词优先整词读音，缺整词时按单字首读音拼一条；
/// 单字直接查字表。取不到返回空表。
std::vector<std::string> wordReadingsOf(std::string_view word,
                                        const PinyinOfChar &chars,
                                        const WordIndex &index) {
    std::vector<std::string> readings;
    const auto units = utf8Units(word);
    if (units.empty()) {
        return readings;
    }
    if (units.size() == 1) {
        const auto iter = chars.find(std::string(units.front()));
        if (iter != chars.end()) {
            for (const auto &pinyin : iter->second) {
                if (!pinyin.empty()) {
                    readings.push_back(pinyin);
                }
            }
        }
        return readings;
    }
    const auto iter = index.find(std::string(units.front()));
    if (iter != index.end()) {
        for (const auto &form : iter->second) {
            if (form.text == word && !form.pinyin.empty() &&
                std::find(readings.begin(), readings.end(), form.pinyin) ==
                    readings.end()) {
                readings.push_back(form.pinyin);
            }
        }
    }
    if (!readings.empty()) {
        return readings;
    }
    // 整词不在词形表（如超过 4 字）：逐字取首读音，要求每个字都能取到。
    std::string joined;
    for (const auto unit : units) {
        const auto found = chars.find(std::string(unit));
        if (found == chars.end() || found->second.empty() ||
            found->second.front().empty()) {
            readings.clear();
            return readings;
        }
        if (!joined.empty()) {
            joined.push_back(kKeySeparator);
        }
        joined += found->second.front();
    }
    if (!joined.empty()) {
        readings.push_back(std::move(joined));
    }
    return readings;
}

/// 一条目标词的全部候选读音：由它的全拼 pattern 得到。要唯一、
/// 音节数等于字数，且键长落在补档窗口里。拿不到就不入表，不猜。
struct LearnedSplit {
    SyllableSplit split;
    bool ok = false;
    /// 跳过原因：1 缺全拼、2 音节数不符、3 键超长。
    int skip = 0;
};

/// 把一条「带撇号读音」按全拼切回音节。只作校验，不猜。
bool splitReading(std::string_view pinyin, std::size_t syllables,
                  SyllableSplit &out) {
    SyllableSplit split;
    split.syllables = splitPinyin(pinyin);
    if (split.syllables.size() != syllables) {
        return false;
    }
    for (const auto &syllable : split.syllables) {
        if (!Corrector::isPinyinSyllable(syllable)) {
            return false;
        }
    }
    split.pinyin = std::string(pinyin);
    out = std::move(split);
    return true;
}

/// 一条学习目标的锚点读音。先按全拼 pattern 切；pattern 里找不到或
/// 切不出「音节数 = 字数」的，再用词库整词拼出的读音兜底。
/// 两路都拿不到就跳过，不猜读音、不按单字表拼。
LearnedSplit resolveLearnedSplit(const std::string &target,
                                 const std::vector<std::string> &patterns,
                                 const WordIndex &index) {
    LearnedSplit out;
    const auto units = utf8Units(target);
    if (units.size() < kMinAbbrevKeys) {
        out.skip = 1;
        return out;
    }
    if (units.size() > kMaxLearnedSyllables) {
        out.skip = 3;
        return out;
    }
    // 先按全拼 pattern 切；多条 pattern 可能给出不同读法，按读法去重。
    std::vector<SyllableSplit> splits;
    for (const auto &pattern : patterns) {
        SyllableSplit split;
        if (!splitFullPinyin(pattern, units.size(), split)) {
            continue;
        }
        bool duplicate = false;
        for (const auto &kept : splits) {
            if (kept.pinyin == split.pinyin) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate) {
            splits.push_back(std::move(split));
        }
    }
    // 全拼 pattern 缺位：用词库整词拼出的读音，要求唯一且音节数等于字数。
    if (splits.empty() && !index.empty()) {
        const auto readings = dictionaryReadings(index, target);
        if (readings.size() == 1) {
            SyllableSplit split;
            if (splitReading(readings.front(), units.size(), split)) {
                splits.push_back(std::move(split));
            }
        }
    }
    if (splits.empty()) {
        out.skip = 1;
        return out;
    }
    // 取能放进补档窗口的第一个读法：多条读法都放不下才算超长。
    for (auto &split : splits) {
        const std::string key = abbrevKeyOf(split);
        if (key.size() < kMinAbbrevKeys ||
            key.size() > kMaxLearnedAbbrevKeys) {
            continue;
        }
        out.split = std::move(split);
        out.ok = true;
        return out;
    }
    out.skip = 3;
    return out;
}

/// 一条目标词的简拼键集合：锚点全拼按首字母生成的键一律入表；
/// 另外每条能整串吃完锚点读音、又不是合法全拼的 pattern（`wurzs`）也按原串入表。
/// 合法全拼串不入表：它本来就由解码器给出，补档只补首字母串。
std::vector<std::string> learnedKeysFor(
    const std::vector<std::string> &patterns, const SyllableSplit &split) {
    std::vector<std::string> keys;
    keys.push_back(abbrevKeyOf(split));
    for (const auto &pattern : patterns) {
        // 合法全拼串不入表：它本来由解码器给出，补档只补首字母串。
        if (Corrector::isValidPinyin(pattern)) {
            continue;
        }
        if (!keysConsumeReading(pattern, split)) {
            continue;
        }
        if (pattern.size() < kMinAbbrevKeys ||
            pattern.size() > kMaxLearnedAbbrevKeys) {
            continue;
        }
        if (std::find(keys.begin(), keys.end(), pattern) == keys.end()) {
            keys.push_back(pattern);
        }
    }
    return keys;
}

/// 按键串能否按顺序吃掉这段拼音：每个音节至少吃一个键，吃掉的键必须是
/// 该音节拼音的前缀，键要正好分完。`dal` 能匹配 `da'le`（da + l）。
bool keysMatchPinyin(std::string_view keys, std::string_view pinyin) {
    const auto syllables = splitPinyin(pinyin);
    if (syllables.empty() || keys.empty()) {
        return false;
    }
    // f[i][pos]：前 i 个音节正好吃掉前 pos 个按键。
    std::vector<std::vector<bool>> reach(syllables.size() + 1,
                                         std::vector<bool>(keys.size() + 1,
                                                           false));
    reach[0][0] = true;
    for (std::size_t i = 0; i < syllables.size(); ++i) {
        const std::string &syllable = syllables[i];
        const std::size_t need = syllables.size() - i - 1;
        for (std::size_t pos = 0; pos < keys.size(); ++pos) {
            if (!reach[i][pos]) {
                continue;
            }
            const std::size_t limit = std::min(syllable.size(),
                                               keys.size() - pos);
            for (std::size_t take = 1; take <= limit; ++take) {
                // 剩下的键要够后面每个音节至少一个。
                if (keys.size() - (pos + take) < need) {
                    break;
                }
                if (keys.substr(pos, take) !=
                    std::string_view(syllable).substr(0, take)) {
                    break;
                }
                reach[i + 1][pos + take] = true;
            }
        }
    }
    return reach[syllables.size()][keys.size()];
}

/// 一个词的候选读音：单字查字表，词查词形表。
std::vector<std::string> wordPinyin(std::string_view word,
                                    const PinyinOfChar &chars,
                                    const WordIndex *index) {
    std::vector<std::string> out;
    const auto units = utf8Units(word);
    if (units.empty()) {
        return out;
    }
    if (units.size() == 1) {
        const auto iter = chars.find(std::string(units.front()));
        if (iter != chars.end()) {
            out = iter->second;
        }
        return out;
    }
    if (index == nullptr) {
        return out;
    }
    const auto iter = index->find(std::string(units.front()));
    if (iter == index->end()) {
        return out;
    }
    for (const auto &form : iter->second) {
        if (form.text == word) {
            out.push_back(form.pinyin);
        }
    }
    return out;
}

/// 候选文本能否整串吃完按键：逐字查读音，每个音节至少吃一键、键正好
/// 分完。逐字取读音，多音字各试一遍。只看读音，
/// 不看词条：`打了` 不是词条，但 `da` + `le` 能吃完 `dale`。
bool consumesKeysImpl(std::string_view text, std::string_view keys,
                      const PinyinOfChar &chars) {
    if (text.empty() || keys.empty()) {
        return false;
    }
    std::vector<std::vector<std::string>> perChar;
    for (const auto unit : utf8Units(text)) {
        const auto iter = chars.find(std::string(unit));
        if (iter == chars.end() || iter->second.empty()) {
            return false;
        }
        perChar.push_back(iter->second);
    }
    // 逐字读音拼成整串读法。多音字只取各字读音的全组合会爆炸，
    // 按键串不长，按字节位置做可达性判定，每字读法都试。
    std::vector<std::vector<bool>> reach(keys.size() + 1,
                                         std::vector<bool>(perChar.size() + 1,
                                                           false));
    reach[0][0] = true;
    for (std::size_t i = 0; i < perChar.size(); ++i) {
        const std::size_t need = perChar.size() - i - 1;
        for (std::size_t pos = 0; pos <= keys.size(); ++pos) {
            if (!reach[pos][i]) {
                continue;
            }
            for (const auto &pinyin : perChar[i]) {
                if (pinyin.empty()) {
                    continue;
                }
                const std::size_t limit =
                    std::min(pinyin.size(), keys.size() - pos);
                for (std::size_t take = 1; take <= limit; ++take) {
                    if (keys.size() - (pos + take) < need) {
                        break;
                    }
                    if (keys.substr(pos, take) !=
                        std::string_view(pinyin).substr(0, take)) {
                        break;
                    }
                    reach[pos + take][i + 1] = true;
                }
            }
        }
    }
    return reach[keys.size()][perChar.size()];
}

/// 候选词（单字或词形）能否被按键串打出来。
bool matchesKeys(std::string_view word, std::string_view keys,
                 const PinyinOfChar &chars, const WordIndex *index) {
    if (word.empty() || keys.empty()) {
        return false;
    }
    for (const auto &pinyin : wordPinyin(word, chars, index)) {
        if (keysMatchPinyin(keys, pinyin)) {
            return true;
        }
    }
    return false;
}

/// 两个词接起来（如「打」+「了」）能否被按键串打出来。
/// 词库没有「打了」这个词条，但两个真实后词可以接成这条候选。
bool matchesJoinedKeys(std::string_view head, std::string_view tail,
                       std::string_view keys, const PinyinOfChar &chars,
                       const WordIndex *index) {
    const auto headPinyin = wordPinyin(head, chars, index);
    const auto tailPinyin = wordPinyin(tail, chars, index);
    if (headPinyin.empty() || tailPinyin.empty()) {
        return false;
    }
    for (const auto &first : headPinyin) {
        for (const auto &second : tailPinyin) {
            std::string joined = first;
            joined.push_back('\'');
            joined += second;
            if (keysMatchPinyin(keys, joined)) {
                return true;
            }
        }
    }
    return false;
}

/// 候选路径上只要有一段是纠错出来的，就认为整条是纠错候选。
bool hasCorrection(const libime::SentenceResult &result) {
#ifdef HUIXIN_HAS_PINYIN_CORRECTION
    for (const auto *node : result.sentence()) {
        if (node->word().empty()) {
            continue;
        }
        const auto *pinyinNode =
            static_cast<const libime::PinyinLatticeNode *>(node);
        if (pinyinNode->anyCorrectionOnPath()) {
            return true;
        }
    }
#else
    (void)result;
#endif
    return false;
}

/// 宽 n-best 的一条整句：文本、句子分、音节数。句子分逐词累加，
/// 音节越多越吃亏，跨切法比较前先按音节数归一。
/// 严格切分不过的串，libime 仍按整串的图解出句子，只是默认 n-best
/// 太少，排在后面的整句看不到。这里按大 n-best 把整张图解一遍。
std::vector<DecodedSentence>
decodeWide(const libime::PinyinIME &ime, const std::string &keys,
           std::size_t nbest) {
    std::vector<DecodedSentence> out;
    if (keys.empty() || ime.decoder() == nullptr || ime.model() == nullptr) {
        return out;
    }
    const auto graph =
        libime::PinyinEncoder::parseUserPinyin(keys, ime.fuzzyFlags());
    libime::Lattice lattice;
    if (!ime.decoder()->decode(lattice, graph, nbest,
                               ime.model()->beginState(), ime.maxDistance(),
                               ime.minPath(), ime.beamSize(),
                               ime.frameSize())) {
        return out;
    }
    for (std::size_t i = 0; i < lattice.sentenceSize(); ++i) {
        const auto &sentence = lattice.sentence(i);
        out.push_back({sentence.toString(), sentence.score(),
                       std::max<std::size_t>(1, sentence.size()),
                       hasCorrection(sentence), sentence.size() > 1});
    }
    return out;
}

/// 混输判定里英文片段的最小长度。规则 1 写死 ≥2。
constexpr std::size_t kMinEnglishFragment = 2;

/// 混输切分里拼音片段的最小长度。单个音节的首字母（`he`、`lv`）切出来
/// 只剩一个单字，整串更像敲错或英文，不切。
constexpr std::size_t kMinPinyinFragment = 3;

/// 切分位置上英文片段的最小长度。两字母的头（`vi`、`he`）太短，
/// 既可能是一门拼音的开头，又拼不出意思；整串判定仍按规则 1 的 2 字母。
constexpr std::size_t kMinSplitEnglish = 3;

/// 混输判定的最长串。再长基本是整句拼音，逐位试前缀没有意义。
constexpr std::size_t kMaxMixedKeys = 24;

/// 整串英文的最长串。`hello` 7 键，再长基本是整句拼音或缩写，
/// 整串原样上屏会把简拼（`zgdm`、`sjtu`）整个抢走。
constexpr std::size_t kMaxEnglishKeys = 7;

/// 混输让位的句子分门槛。原串首条解码分高于它（负得少），说明这一条
/// 是整串拼出来的句子（`fabyu` → 发表于）；低于它的是硬凑的碎片
/// （`hello` → 和来咯），混合条目仍占第 1。
constexpr double kMixedHoldScore = -17.0;

/// 一段片段是否全 ASCII 字母。大小写都算：判定前先折小写。
bool isAsciiWord(std::string_view piece) {
    if (piece.empty()) {
        return false;
    }
    for (const char c : piece) {
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))) {
            return false;
        }
    }
    return true;
}

/// 片段能否按现有音节表切成合法拼音。判定一律走这条，
/// 不另立一套切分口径。
bool splitsAsPinyin(std::string_view piece) {
    return Corrector::isValidPinyin(piece);
}

/// 最长的合法拼音前缀字节数；一个音节都切不出时返回 0。
/// 逐长度试，最长优先，与 mixedSplit 的「最长前缀」同一口径。
std::size_t longestPinyinPrefix(std::string_view piece) {
    const std::size_t limit = std::min<std::size_t>(piece.size(), 16);
    for (std::size_t len = limit; len >= 1; --len) {
        if (splitsAsPinyin(piece.substr(0, len))) {
            return len;
        }
    }
    return 0;
}

/// 最长的合法拼音后缀字节数（至少 2 个音节位）；切不出时返回 0。
std::size_t longestPinyinSuffix(std::string_view piece) {
    const std::size_t limit = std::min<std::size_t>(piece.size(), 16);
    for (std::size_t len = limit; len >= 2; --len) {
        if (splitsAsPinyin(piece.substr(piece.size() - len))) {
            return len;
        }
    }
    return 0;
}

/// 某个字母能否作为一个拼音音节的开头。简拼串的字母都落在这里。
bool isPinyinInitialChar(char c) {
    static const std::unordered_set<char> initials = [] {
        std::unordered_set<char> out;
        for (const auto &entry : libime::getPinyinMap()) {
            const std::string pinyin(entry.pinyin());
            if (!pinyin.empty() && pinyin.front() >= 'a' &&
                pinyin.front() <= 'z') {
                out.insert(pinyin.front());
            }
        }
        return out;
    }();
    return initials.contains(c);
}

/// 某个字母能否当简拼里的一个声母。零声母音节（a / e / o 开头）
/// 不是声母，`hello` 的 `llo` 因此不算简拼。
bool isConsonantInitial(char c) {
    return c != 'a' && c != 'e' && c != 'i' && c != 'o' && c != 'u' &&
           isPinyinInitialChar(c);
}

/// 串尾只差一个字母就是合法拼音：`din`（di + n）、`hev`（he + v）。
/// 这类是没打完的拼音，交给纠错，不判英文。
bool hasOneLetterPinyinGap(std::string_view piece) {
    if (piece.size() < 3) {
        return false;
    }
    const std::size_t prefix = longestPinyinPrefix(piece);
    if (prefix >= 2 && prefix + 1 == piece.size()) {
        return true;
    }
    const std::size_t suffix = longestPinyinSuffix(piece);
    if (suffix >= 2 && suffix + 1 == piece.size()) {
        return true;
    }
    // 两侧都不够长时，看「去掉最后一个字母」是否整段是拼音：
    // `din` → `di` 是拼音，只差 n。`vim` → `vi` 不是拼音。
    return prefix >= 2 && splitsAsPinyin(piece.substr(0, piece.size() - 1));
}

/// 串尾是否只缺一个字母：`shjian`（sh + jian 之外还差一位）、
/// `laosh`（lao + sh，缺 i）、`shjie`（sh + jie，缺 i）。
/// 判据：末尾 1–2 个字母是辅音声母，且去掉它后整串能切成拼音音节。
/// `npm` 去掉 n 剩 pm、去掉 pm 剩 n，都不是拼音，不进这一档。
bool hasCodaLetterGaps(std::string_view piece) {
    for (std::size_t tail = 1; tail <= 2 && tail < piece.size(); ++tail) {
        const std::string_view rest = piece.substr(0, piece.size() - tail);
        if (rest.size() < 3 || !splitsAsPinyin(rest)) {
            continue;
        }
        const std::string_view last = piece.substr(piece.size() - tail);
        if (std::all_of(last.begin(), last.end(),
                        [](char c) { return isConsonantInitial(c); })) {
            return true;
        }
    }
    return false;
}

/// 简拼形状：整串去掉一段合法拼音（≥2 键）后，剩下的字母全是辅音声母。
/// `sjtu`（sj + tu）、`shjie`（sh + jie）、`zgdm`（全声母）。
/// `hello` 的 `llo` 含零声母开头，不算；`npm` 去掉拼音后不足 2 个声母，
/// 也不算——三键缩写仍判英文。
bool looksLikeAbbreviation(std::string_view piece) {
    const auto initialsOnly = [](std::string_view rest, std::size_t minSize) {
        return rest.size() >= minSize &&
               std::all_of(rest.begin(), rest.end(), [](char c) {
                   return isConsonantInitial(c);
               });
    };
    if (initialsOnly(piece, 4)) {
        return true;
    }
    const std::size_t prefix = longestPinyinPrefix(piece);
    if (prefix >= 2 && initialsOnly(piece.substr(prefix), 2)) {
        return true;
    }
    // 前缀侧切不开时看后缀：`wmde` 的前缀是 0，后缀 de 之后剩 wm。
    const std::size_t suffix = longestPinyinSuffix(piece);
    return suffix >= 2 &&
           initialsOnly(piece.substr(0, piece.size() - suffix), 2);
}

/// 英文片段：连续 ASCII 字母 ≥2，且该段不构成任何合法拼音音节切分。
/// 片段里 `v` 不在首位时按拼音输入看待（`v` 是 ü 的输入键，
/// `nv`、`lv` 是 nü、lü；`dvde`、`hev`、`nihaov` 这类是拼音没打完）：
/// 这只是不判英文，不反过来把任何串钉成英文。
bool isEnglishFragment(std::string_view piece) {
    if (piece.size() < kMinEnglishFragment || !isAsciiWord(piece)) {
        return false;
    }
    const std::string lower = toLowerAscii(piece);
    if (splitsAsPinyin(lower)) {
        return false;
    }
    return lower.find('v', 1) == std::string::npos;
}

/// 整串判英文前的最后一道：拼音只差一点、或形似简拼时不抢。
/// - 以 v 开头、后面整段是合法拼音：`vde`（ü + de），交给纠错；
/// - 只差一个字母就是拼音：`din`、`hev`；
/// - 去掉一段拼音后剩全首字母：`sjtu`、`wmde`、`shjian`、`zgdm`。
bool pinyinWantsKeys(std::string_view lower) {
    if (lower.size() > 1 && lower.front() == 'v' &&
        splitsAsPinyin(lower.substr(1))) {
        return true;
    }
    return hasOneLetterPinyinGap(lower) || hasCodaLetterGaps(lower) ||
           looksLikeAbbreviation(lower);
}

} // namespace

/// 只折 A–Z，别的字节原样。
std::string toLowerAscii(std::string_view text) {
    std::string out(text);
    for (char &c : out) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return out;
}

std::string stripKeySeparators(std::string_view keys) {
    std::string out;
    out.reserve(keys.size());
    for (const char c : keys) {
        if (c != kKeySeparator) {
            out.push_back(c);
        }
    }
    return out;
}

bool textConsumesKeys(std::string_view text, std::string_view keys,
                      const PinyinOfChar &chars) {
    return consumesKeysImpl(text, keys, chars);
}

bool hasSystemAbbrev(const AbbrevIndex *index, std::string_view key) {
    if (index == nullptr) {
        return false;
    }
    const auto forms = index->find(std::string(key));
    if (forms == index->end()) {
        return false;
    }
    for (const auto &form : forms->second) {
        if (!form.learned) {
            return true;
        }
    }
    return false;
}

PinyinCore::PinyinCore(const std::string &dataRoot)
    : dataRoot_(dataRoot),
      userdict_(dataRoot.empty() ? defaultUserDictPath()
                                 : dataRoot + "/userdict.txt"),
      typoFix_(defaultTypoFixPath(dataRoot)) {
    const auto dictPath = firstExisting(platform::systemDictionaryPaths());
    if (userdict_.size() > 0) {
        logLine(std::source_location::current(), platform::LogLevel::Info,
                "用户词库 ", userdict_.size(), " 条，坏行 ",
                userdict_.badLines());
    }
    if (dictPath.empty()) {
        logLine(std::source_location::current(), platform::LogLevel::Warn, "找不到拼音词库，拼音输入退化为无候选");
        return;
    }

    const auto modelPath = firstExisting(platform::systemModelPaths());

    try {
        auto dict = std::make_unique<libime::PinyinDictionary>();
        dict->load(libime::PinyinDictionary::SystemDict, dictPath.c_str(),
                   libime::PinyinDictFormat::Binary);

        std::unique_ptr<libime::UserLanguageModel> model;
        if (!modelPath.empty()) {
            model = std::make_unique<libime::UserLanguageModel>(
                modelPath.c_str());
        } else {
            // 路径不在约定表里时，交给 libime 自己找。
            model = std::make_unique<libime::UserLanguageModel>(
                libime::DefaultLanguageModelResolver::instance()
                    .languageModelFileForLanguage("zh_CN"));
        }

        ime_ = std::make_shared<libime::PinyinIME>(std::move(dict),
                                                   std::move(model));
        logLine(std::source_location::current(), platform::LogLevel::Info, "拼音词库: ", dictPath, " 语言模型: ",
                (modelPath.empty() ? "libime 默认" : modelPath));
    } catch (const std::exception &e) {
        logLine(std::source_location::current(), platform::LogLevel::Warn, "拼音资源加载失败，退化为无候选: ", e.what());
        ime_.reset();
    }
    // 单字读音表与词形表在构造时建好，上下文补词只查内存。
    if (ime_) {
        buildDictionaries(*ime_, charPinyin_, wordIndex_, abbrevIndex_);
        std::size_t words = 0;
        for (const auto &[first, forms] : wordIndex_) {
            (void)first;
            words += forms.size();
        }
        std::size_t abbrevForms = 0;
        for (const auto &[key, forms] : abbrevIndex_) {
            (void)key;
            abbrevForms += forms.size();
        }
        logLine(std::source_location::current(), platform::LogLevel::Info, "单字读音表: ", charPinyin_.size(), " 字，词形 ", words,
                " 条，简拼索引 ", abbrevIndex_.size(), " 键 / ", abbrevForms,
                " 条");
    }
    // 学习纠正对的硬约束：错串与正确词简拼必须一致。校验回调要在读盘前挂好，
    // 旧表里不过校验的行也不会进内存。
    typoFix_.setValidator(
        [this](std::string_view wrongKeys, std::string_view rightText) {
            return typoJianpinConsistent(wrongKeys, rightText);
        });
    typoFix_.load();
    loadBigram();
    // 学习权重并进简拼表：与 ngram 同一个根、同一个时机，只在这里读盘。
    loadLearnedAbbrev();
    logLine(std::source_location::current(), platform::LogLevel::Info, "简拼学习表: 权重 ", learnedStats_.rows, " 条 / 目标 ",
            learnedStats_.targets, " 个，入表 ", learnedStats_.keys, " 键 / ",
            learnedStats_.forms, " 词形，跳过 缺全拼 ",
            learnedStats_.noAnchor, " / 音节数不符 ",
            learnedStats_.syllableMismatch, " / 键超长 ",
            learnedStats_.keyTooLong, "，坏行 ", learnedStats_.badRows);
    // 表情/符号表只在启动时读一次，按键路径上不碰文件。
    // 用户表先装，同别名/同文本去重时保留用户条目并排在前面。
    emoji_.loadUser(userEmojiPath());
    emoji_.load(defaultEmojiPath());
    emoji_.loadUser(userSymbolsPath());
    emoji_.load(defaultSymbolsPath());
    if (emoji_.enabled()) {
        logLine(std::source_location::current(), platform::LogLevel::Info, "huixin: 表情 ", emoji_.size(), " 条，符号 ",
                emoji_.symbolCount(), " 条，坏行 ", emoji_.badLines());
    }
    // 颜文字表同理，启动时读入内存供 v/ 快捷菜单使用；用户表在前。
    kaomoji_.loadUser(userKaomojiPath());
    kaomoji_.load(defaultKaomojiPath());
    if (kaomoji_.enabled()) {
        logLine(std::source_location::current(), platform::LogLevel::Info,
                "huixin: 颜文字 ", kaomoji_.size(), " 条，坏行 ",
                kaomoji_.badLines());
    }
}

PinyinCore::~PinyinCore() = default;

void PinyinCore::loadBigram() {
    const std::string root =
        dataRoot_.empty() ? platform::dataDir() : dataRoot_;
    if (root.empty()) {
        bigram_.reset();
        return;
    }
    const auto path = std::filesystem::path(root) / "learning" / "ngram.tsv";
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec) || ec) {
        bigram_.reset();
        return;
    }
    auto model = std::make_shared<BigramModel>();
    if (!model->load(path.string()) || model->size() == 0) {
        bigram_.reset();
        return;
    }
    bigram_ = std::move(model);
}

void PinyinCore::loadLearnedAbbrev() {
    learnedStats_ = LearnedAbbrevStats{};
    const std::string root =
        dataRoot_.empty() ? platform::dataDir() : dataRoot_;
    if (root.empty()) {
        return;
    }
    const auto path =
        std::filesystem::path(root) / "learning" / "weights.tsv";
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec) || ec) {
        return;
    }
    std::ifstream input(path);
    if (!input) {
        logLine(std::source_location::current(), platform::LogLevel::Warn, "学习权重表读不动，简拼表不并学习数据: ", path.string());
        return;
    }
    // 目标 → (代表权重, 来源置信档, 全部 pattern)。同一目标可能有多条
    // pattern：权重取来源档最高的那条，档相同取最大。只按最大权重会让
    // 一次迁移导入盖掉用户刚做的选择；档位先比，导入永远排在后面。
    struct TargetGroup {
        double w = 0.0;
        int rank = -1;
        std::vector<std::string> patterns;
    };
    std::unordered_map<std::string, TargetGroup> groups;
    std::string line;
    while (std::getline(input, line)) {
        LearnedWeightRow row;
        if (!parseLearnedWeightRow(line, row)) {
            ++learnedStats_.badRows;
            continue;
        }
        ++learnedStats_.rows;
        TargetGroup &group = groups[row.target];
        const int rank = sourceRank(row.source);
        if (rank > group.rank || (rank == group.rank && row.w > group.w)) {
            group.rank = rank;
            group.w = row.w;
        }
        if (std::find(group.patterns.begin(), group.patterns.end(),
                      row.pattern) == group.patterns.end()) {
            group.patterns.push_back(std::move(row.pattern));
        }
    }
    if (!input.eof() && input.bad()) {
        logLine(std::source_location::current(), platform::LogLevel::Warn, "学习权重表读到一半出错，已读部分照样入表: ", path.string());
    }
    learnedStats_.targets = groups.size();
    if (groups.empty()) {
        return;
    }
    // 只为本数据根下的简拼表补词形：键已存在就并进去，没有就新建。
    // 每条目标先算出锚点读法与全部键，再统一打 promote。
    struct Entry {
        std::string target;
        double w = 0.0;
        int rank = 0;
        std::vector<std::string> keys;
    };
    std::vector<Entry> entries;
    entries.reserve(groups.size());
    for (auto &[target, group] : groups) {
        LearnedSplit split =
            resolveLearnedSplit(target, group.patterns, wordIndex_);
        if (!split.ok) {
            if (split.skip == 2) {
                ++learnedStats_.syllableMismatch;
            } else if (split.skip == 3) {
                ++learnedStats_.keyTooLong;
            } else {
                ++learnedStats_.noAnchor;
            }
            continue;
        }
        Entry entry;
        entry.target = target;
        entry.w = group.w;
        entry.rank = group.rank;
        entry.keys = learnedKeysFor(group.patterns, split.split);
        entries.push_back(std::move(entry));
    }
    // 前置资格按来源档给权重门槛，逐条打在词形上；真正落位时再跳过
    // 候选表里本来就有的词（见 candidates()）。不在装载期挑「唯一的
    // 那条」：候选表里已有的词插入会被去重跳过，名额白扔，跨表示授过
    // 权的低频词反而进不来。
    std::unordered_set<std::string> learnedKeySet;
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const Entry &entry = entries[i];
        for (const auto &key : entry.keys) {
            // 前置的最低权重按来源档分：选择信号量级只有 0.01 上下，
            // 导入是 1.0，用同一个门槛等于只给导入开前置。
            // 每个键可以有多条「够格前置」的词形：落位时按
            // (来源档, 权重) 取第一条候选表里还没有的。表里已有的
            // 那条已经看得见，不该再白占唯一的插入名额。
            const bool promote = entry.w >= promoteMinWeight(entry.rank);
            abbrevIndex_[key].push_back(AbbrevForm{
                entry.target, static_cast<float>(entry.w), true, promote,
                entry.rank});
            ++learnedStats_.forms;
            learnedKeySet.insert(key);
        }
    }
    learnedStats_.keys = learnedKeySet.size();
    // 并入后整键重排：学习词形按权重排在同键系统词形之前，文本去重。
    for (auto &[key, forms] : abbrevIndex_) {
        (void)key;
        sortAbbrevForms(forms);
    }
}

bool PinyinCore::typoJianpinConsistent(std::string_view wrongKeys,
                                       std::string_view rightText) const {
    const std::string wrong = typoJianpin(wrongKeys);
    if (wrong.empty() || rightText.empty()) {
        return false;
    }
    for (const auto &reading :
         wordReadingsOf(rightText, charPinyin_, wordIndex_)) {
        const std::string right = pinyinJianpin(reading);
        if (!right.empty() && right == wrong) {
            return true;
        }
    }
    return false;
}

void PinyinCore::setupCorrection() {
    // 敲错表启动时读一次，按键路径上只查内存。
    corrector_.load(defaultSystemTyposPath(), defaultUserTyposPath());
    // 常用打快错表：每条都要过简拼一致性校验，不过的直接丢弃不生效。
    std::vector<TypoCommonEntry> common;
    const std::string commonPath = defaultSystemTypoCommonPath();
    const auto rawCommon = loadTypoCommonFile(commonPath);
    std::size_t rejectedCommon = 0;
    for (auto entry : rawCommon) {
        if (typoJianpinConsistent(entry.wrongKeys, entry.rightText)) {
            common.push_back(std::move(entry));
        } else {
            ++rejectedCommon;
        }
    }
    corrector_.setCommonTypos(std::move(common));
    logLine(std::source_location::current(), platform::LogLevel::Info,
            "常用打快错: ", corrector_.commonTypoCount(), " 条，简拼不一致丢弃 ",
            rejectedCommon, " 条");

#ifdef HUIXIN_HAS_PINYIN_CORRECTION
    std::unordered_map<char, std::string> neighbors;
    if (ime_) {
        auto profile = std::make_shared<libime::PinyinCorrectionProfile>(
            libime::BuiltinPinyinCorrectionProfile::Qwerty);
        // 只借邻键表，不打开 FuzzyFlag::Correction：
        // 打开后 de / shi 这类合法串的候选集也会变，破坏不回归条件。
        for (const auto &[from, to] : profile->correctionMap()) {
            neighbors.emplace(from, std::string(to.begin(), to.end()));
        }
        ime_->setCorrectionProfile(std::move(profile));
    }
    corrector_.setNeighborMap(neighbors);
    logLine(std::source_location::current(), platform::LogLevel::Info, "纠错档: libime Qwerty, 敲错表 ", corrector_.typoCount(), " 条");
#else
    corrector_.setNeighborMap({});
    logLine(std::source_location::current(), platform::LogLevel::Info, "纠错档: 内置邻键表, 敲错表 ", corrector_.typoCount(), " 条");
#endif
}

PinyinSession::PinyinSession(std::shared_ptr<libime::PinyinIME> ime,
                             const Corrector *corrector,
                             SessionClock clock)
    : ime_(std::move(ime)), corrector_(corrector), clock_(std::move(clock)),
      ranker_(clock_), tracker_(ranker_, clock_) {
    tracker_.setJianpinBuilder(
        [this](std::string_view keys, std::string_view target) {
            return assemblyJianpin(keys, target);
        });
    tracker_.setTypoFixHook(
        [this](std::string_view wrongKeys, std::string_view rightKeys,
               std::string_view rightText) {
            if (typoFix_ && fuzzyDelay_ && learning_) {
                typoFix_->record(wrongKeys, rightKeys, rightText);
            }
        });
    if (!ime_) {
        return;
    }
    context_ = std::make_unique<libime::PinyinContext>(ime_.get());
    context_->setMaxSentenceLength(35);
    scratch_ = std::make_unique<libime::PinyinContext>(ime_.get());
    scratch_->setMaxSentenceLength(35);
}

PinyinSession::~PinyinSession() = default;

std::chrono::steady_clock::time_point PinyinSession::now() const {
    return clock_ ? clock_() : platform::monotonicNow();
}

bool PinyinSession::empty() const {
    return !context_ || context_->empty();
}

namespace {

struct FragmentDecode {
    std::string text;
    double score = 0.0;
};

/// 片段解码首条与句子分；片段短，解到独立上下文，不污染 scratch_ 与缓存。
FragmentDecode decodeFragmentTop(libime::PinyinIME *ime,
                                 std::string_view piece) {
    FragmentDecode out;
    if (ime == nullptr || piece.empty()) {
        return out;
    }
    libime::PinyinContext probe(ime);
    probe.setMaxSentenceLength(35);
    if (!probe.type(std::string(piece))) {
        return out;
    }
    const auto &results = probe.candidates();
    if (results.empty()) {
        return out;
    }
    out.text = results.front().toString();
    out.score = static_cast<double>(results.front().score());
    return out;
}

} // namespace

std::string PinyinSession::decodeFragment(std::string_view piece) const {
    return decodeFragmentTop(ime_.get(), piece).text;
}

bool PinyinSession::mixedSplit(std::string_view keys, MixedSplit &out) const {
    // 带分隔符的串不判：撇号是用户显式划的音节边界。
    if (!ime_ || keys.size() < 2 || keys.size() > kMaxMixedKeys ||
        keys.find(kKeySeparator) != std::string_view::npos) {
        return false;
    }
    std::string lower(keys);
    for (char &c : lower) {
        if (c < 'a' || c > 'z') {
            return false;
        }
    }
    // 纯拼音串不进来；调用方已挡过，这里再守一道。
    if (splitsAsPinyin(lower)) {
        return false;
    }
    // 原样串等长才按同一位置切：英文片段保留用户敲的大小写。
    const std::string_view raw =
        rawKeys_.size() == keys.size() ? std::string_view(rawKeys_) : keys;
    // 1. 最长合法拼音前缀 + 英文后缀，两边都够长。
    //    最长的头先试，第一个成立的就是最长前缀：`nihaovim` → nihao + vim，
    //    不会切成 `ni` + `haovim`。
    if (lower.size() >= kMinPinyinFragment + kMinSplitEnglish) {
        for (std::size_t end = lower.size() - kMinSplitEnglish;
             end >= kMinPinyinFragment; --end) {
            const std::string_view head =
                std::string_view(lower).substr(0, end);
            const std::string_view rest = std::string_view(lower).substr(end);
            if (!splitsAsPinyin(head) || !isEnglishFragment(rest)) {
                continue;
            }
            const std::string text = decodeFragment(head);
            if (text.empty()) {
                continue;
            }
            out.text = text;
            out.text.append(raw.substr(end));
            return true;
        }
    }
    // 2. 英文前缀 + 合法拼音后缀：`vimnihao` → vim + 你好。
    //    后缀至少 3 个字母，英文前缀同样要过片段判定。
    //    多个切分都成立时，不能只取最短英文前缀：`hellozhongguo`
    //    的 `hel` + `lozhongguo` 也能拼成拼音。逐个解后缀，按「单位键
    //    解码分」（首条句子分 / 后缀字母数）取最高；同分保留更短前缀。
    if (lower.size() >= kMinSplitEnglish + kMinPinyinFragment) {
        bool found = false;
        double bestQuality = 0.0;
        std::size_t bestStart = 0;
        std::string bestText;
        for (std::size_t start = kMinSplitEnglish;
             start + kMinPinyinFragment <= lower.size(); ++start) {
            const std::string_view head =
                std::string_view(lower).substr(0, start);
            const std::string_view rest = std::string_view(lower).substr(start);
            if (!isEnglishFragment(head) || !splitsAsPinyin(rest)) {
                continue;
            }
            const FragmentDecode decoded =
                decodeFragmentTop(ime_.get(), rest);
            if (decoded.text.empty()) {
                continue;
            }
            const double quality =
                decoded.score / static_cast<double>(rest.size());
            if (!found || quality > bestQuality) {
                found = true;
                bestQuality = quality;
                bestStart = start;
                bestText = decoded.text;
            }
        }
        if (found) {
            out.text = std::string(raw.substr(0, bestStart));
            out.text.append(bestText);
            return true;
        }
    }
    // 3. 整串英文：整段切不出合法拼音、也不是「拼音只差一点 / 形似简拼」。
    //    后者（`vde`、`din`、`hev`、`sjtu`、`wmde`、`zgdm`）留给纠错与缩写。
    //    长度上限 7：再长的整串原样上屏会把整句拼音的候选整个顶掉。
    if (lower.size() <= kMaxEnglishKeys && isEnglishFragment(lower) &&
        !pinyinWantsKeys(lower)) {
        out.text = std::string(raw);
        return true;
    }
    return false;
}

bool PinyinSession::type(std::string_view text) {
    if (!context_) {
        return false;
    }
    // 按键打断分次选词：已有的前缀不再是同一次输入。
    assemblyKeys_.clear();
    assemblyText_.clear();
    // 纯小写路径不碰 rawKeys_：一个分支都不多，也不多一次分配。
    bool upper = false;
    for (const char c : text) {
        if (c >= 'A' && c <= 'Z') {
            upper = true;
            break;
        }
    }
    if (!upper) {
        return typeLower(text);
    }
    // 夹了大写：缓冲只吃小写，原样串另记，供混输输出保留大小写。
    const std::string lower = toLowerAscii(text);
    if (!typeLower(lower)) {
        return false;
    }
    if (rawKeys_.empty()) {
        // 之前全是小写：rawKeys 与 keys 同串，补上前缀。
        rawKeys_.assign(keys_, 0, keys_.size() - lower.size());
    } else {
        // typeLower 刚追了小写，换回用户敲的原样。
        rawKeys_.resize(rawKeys_.size() - lower.size());
    }
    rawKeys_.append(text);
    return true;
}

bool PinyinSession::typeLower(std::string_view text) {
    // 双拼：缓冲存原始键，context_ 里是还原过的音节串。
    // 还原不了就按全拼走，旧路径不变。
    if (shuangpin_ != Scheme::None) {
        const std::string before = keys_;
        keys_.append(text);
        if (refillContext(keys_)) {
            if (learning_) {
                tracker_.noteActivity();
            }
            // 从空缓冲起一个新串：上一次输入的撤销额度不再算数。
            if (before.empty()) {
                resetUnlearnGuard();
                ranker_.armDeletedMemory();
            }
            cacheValid_ = false;
            noteFuzzyTyped();
            return true;
        }
        // 退不回旧状态就没法继续拼，整段作废。
        keys_ = before;
        if (!refillContext(before)) {
            keys_.clear();
            context_->clear();
            converted_.clear();
            hasConverted_ = false;
            spans_.clear();
        }
        return false;
    }
    // 长句路径不灌 context_：超过阈值后按前缀缓存 + 尾部窗口解，
    // 避免每键整串复算。离开长句路径时再补灌 context_。
    bool lettersOnly = true;
    for (const char c : text) {
        if (c < 'a' || c > 'z') {
            lettersOnly = false;
            break;
        }
    }
    // 增量前缀缓存只服务逐键输入：一次喂整串（回放 / 粘贴）没有
    // 中间前缀，直接走完整解码保证候选逐条一致。无效串才进增量，
    // 合法全拼整串解码本来就快且要按原路径给出候选。
    bool longNext =
        text.size() == 1 && lettersOnly && longIncrementEligible(keys_) &&
        keys_.size() + text.size() > kLongIncrementKeys;
    if (longNext) {
        std::string combined = keys_;
        combined.append(text);
        longNext = !Corrector::isValidPinyin(combined);
    }
    if (contextStale_ && !longNext) {
        resyncContext();
    }
    if (longNext) {
        if (keys_.empty()) {
            resetUnlearnGuard();
            ranker_.armDeletedMemory();
        }
        keys_.append(text);
        if (!rawKeys_.empty()) {
            rawKeys_.append(text);
        }
        if (learning_) {
            tracker_.noteActivity();
        }
        contextStale_ = true;
        cacheValid_ = false;
        noteFuzzyTyped();
        return true;
    }
    if (!context_->type(text)) {
        return false;
    }
    // 从空缓冲起一个新串：上一次输入的撤销额度不再算数。
    if (keys_.empty()) {
        resetUnlearnGuard();
        ranker_.armDeletedMemory();
    }
    keys_.append(text);
    // 已经分叉的串要同步追键：后面还可能有小写。未分叉时不动 rawKeys_，
    // 纯小写路径不新增一次分配。
    if (!rawKeys_.empty()) {
        rawKeys_.append(text);
    }
    if (learning_) {
        tracker_.noteActivity();
    }
    cacheValid_ = false;
    noteFuzzyTyped();
    return true;
}

bool PinyinSession::backspace() {
    if (!context_) {
        return false;
    }
    // 退格回到已拼出的前缀上，这次拼装不算数了。
    assemblyKeys_.clear();
    assemblyText_.clear();
    const std::string before = keys_;
    // 同一串连续退格只记开头那一下：记的是被改掉的完整串，
    // 后面重新敲回这一串才算「反复退格重打」。
    if (!before.empty() && !fuzzyBackspaceRun_ && fuzzyDelay_ &&
        fuzzy_.any()) {
        if (fuzzyAbandonedKeys_.size() >= 64) {
            fuzzyAbandonedKeys_.clear();
        }
        ++fuzzyAbandonedKeys_[before];
        fuzzyBackspaceRun_ = true;
    }
    if (contextStale_ && shuangpin_ == Scheme::None) {
        resyncContext();
    }
    if (shuangpin_ != Scheme::None && !keys_.empty()) {
        const std::string next = keys_.substr(0, keys_.size() - 1);
        if (!refillContext(next)) {
            // 删完这一键还原不了，就停在原处；缓冲要放回删之前的样子。
            keys_ = before;
            refillContext(before);
            return false;
        }
        keys_ = next;
    } else if (!context_->backspace()) {
        return false;
    } else if (!keys_.empty()) {
        keys_.pop_back();
        if (!rawKeys_.empty()) {
            rawKeys_.pop_back();
        }
    }
    if (learning_) {
        tracker_.noteBackspace(before, keys_);
    }
    if (keys_.empty()) {
        ranker_.armDeletedMemory();
    }
    pruneLongCache();
    cacheValid_ = false;
    syncFuzzyDelayKeys();
    syncTypoFixKeys();
    return true;
}

void PinyinSession::setPageSize(int size) {
    pageSize_ = std::clamp(size, 3, 9);
}

void PinyinSession::setShuangpin(Scheme scheme) {
    if (shuangpin_ == scheme) {
        return;
    }
    // 旧缓冲的键在新方案下的还原不一样，干脆作废。
    clear();
    shuangpin_ = scheme;
    converted_.clear();
    hasConverted_ = false;
    spans_.clear();
}

std::string PinyinSession::analyzeKeys() const {
    converted_.clear();
    hasConverted_ = false;
    spans_.clear();
    if (shuangpin_ == Scheme::None || keys_.empty()) {
        return {};
    }
    std::string out;
    std::size_t i = 0;
    // 末尾单独的声母只给候选用，判断整串像不像拼音时要摘掉。
    std::size_t coreLen = 0;
    while (i < keys_.size()) {
        std::size_t rawLen = 0;
        bool trailingInitial = false;
        std::string piece;
        if (i + 1 < keys_.size() &&
            decode(shuangpin_, keys_[i], keys_[i + 1], piece)) {
            rawLen = 2;
        } else if (decodeSingle(shuangpin_, keys_[i], piece)) {
            // a / o / e 这类零声母音节。
            rawLen = 1;
        } else if (i + 1 == keys_.size() &&
                   decodeInitial(shuangpin_, keys_[i], piece)) {
            // 最后一个键还差韵母，按声母先给候选。
            rawLen = 1;
            trailingInitial = true;
        }
        if (rawLen == 0) {
            // 不是合法双拼：整串按全拼处理，不再猜。
            spans_.clear();
            return {};
        }
        out += piece;
        i += rawLen;
        if (!trailingInitial) {
            coreLen = out.size();
        }
        spans_.emplace_back(out.size(), i);
    }
    // 还原串与原始键一样（两端都按全拼解），按全拼处理。
    if (out == keys_) {
        spans_.clear();
        return {};
    }
    // 还原出的整串不像拼音、原始键反而像全拼时，按全拼处理。
    // 例如小鹤下把 xianzai 逐对切成 xianzach，对用户没有意义。
    if (coreLen > 0 &&
        !Corrector::isValidPinyin(std::string_view(out).substr(0, coreLen)) &&
        Corrector::isValidPinyin(keys_)) {
        spans_.clear();
        return {};
    }
    converted_ = out;
    hasConverted_ = true;
    return out;
}

bool PinyinSession::refillContext(const std::string &raw) {
    if (!context_) {
        return false;
    }
    const std::string saved = keys_;
    keys_ = raw;
    const std::string converted = analyzeKeys();
    keys_ = saved;
    if (raw.empty()) {
        context_->clear();
        return true;
    }
    // 完整还原出音节串才清掉旧缓冲重灌；还原失败就按全拼灌原始键。
    context_->clear();
    if (!context_->type(hasConverted_ ? converted : raw)) {
        return false;
    }
    return true;
}

std::size_t
PinyinSession::rawOffsetForConverted(std::size_t convertedOffset) const {
    // 落不到音节边界时按原样截，宁可多删一个键也不留错位。
    for (const auto &[converted, raw] : spans_) {
        if (converted == convertedOffset) {
            return raw;
        }
    }
    return convertedOffset;
}

void PinyinSession::setFuzzy(const FuzzyOptions &options) {
    if (fuzzy_.zhiChiShi == options.zhiChiShi && fuzzy_.nl == options.nl &&
        fuzzy_.nasal == options.nasal) {
        return;
    }
    fuzzy_ = options;
    fuzzyRevealed_ = false;
    fuzzyPageTurns_ = 0;
    clearLongCache();
    if (contextStale_) {
        resyncContext();
    }
    cacheValid_ = false;
}

void PinyinSession::setFuzzyDelay(bool enabled) {
    if (fuzzyDelay_ == enabled) {
        return;
    }
    fuzzyDelay_ = enabled;
    fuzzyRevealed_ = false;
    fuzzyPageTurns_ = 0;
    tracker_.setTypoFixEnabled(enabled);
    if (!enabled) {
        typoFixRevealed_ = false;
    }
    cacheValid_ = false;
}

void PinyinSession::setTypoFixStore(TypoFixStore *store) {
    if (typoFix_ == store) {
        return;
    }
    typoFix_ = store;
    cacheValid_ = false;
}

void PinyinSession::setTypoFixEnabled(bool enabled) {
    if (typoFixEnabled_ == enabled) {
        return;
    }
    typoFixEnabled_ = enabled;
    cacheValid_ = false;
}

void PinyinSession::setTypoFixThreshold(std::size_t threshold) {
    if (typoFixThreshold_ == threshold) {
        return;
    }
    typoFixThreshold_ = threshold;
    cacheValid_ = false;
}

void PinyinSession::syncTypoFixKeys() const {
    if (typoFixKeys_ == keys_) {
        return;
    }
    typoFixKeys_ = keys_;
    typoFixRevealed_ = false;
    typoFixInputAt_ = now();
}

bool PinyinSession::typoFixDelayPending() const {
    if (!fuzzyDelay_ || !typoFix_ || !learning_ || keys_.empty()) {
        return false;
    }
    if (typoFixRevealed_ && typoFixKeys_ == keys_) {
        return false;
    }
    return typoFix_->hasEntriesFor(keys_, typoFixThreshold_);
}

bool PinyinSession::typoFixDelayedRevealed() const {
    return fuzzyDelay_ && typoFixRevealed_ && typoFixKeys_ == keys_;
}

bool PinyinSession::revealTypoFixDelayed() {
    if (!typoFixDelayPending()) {
        return false;
    }
    if (typoFixKeys_ != keys_) {
        syncTypoFixKeys();
    }
    if (!typoFixDelayPending()) {
        return false;
    }
    typoFixRevealed_ = true;
    typoFixKeys_ = keys_;
    cacheValid_ = false;
    return true;
}

bool PinyinSession::maybeRevealTypoFixOnPause() const {
    if (!typoFixDelayPending()) {
        return false;
    }
    if (typoFixKeys_ != keys_) {
        syncTypoFixKeys();
    }
    if (!typoFixDelayPending()) {
        return false;
    }
    if (now() - typoFixInputAt_ < kTypoFixDelay) {
        return false;
    }
    typoFixRevealed_ = true;
    typoFixKeys_ = keys_;
    cacheValid_ = false;
    return true;
}

std::chrono::milliseconds PinyinSession::delayPendingWait() const {
    if (!delayPending()) {
        return std::chrono::milliseconds{0};
    }
    const auto current = now();
    const auto remaining = [current](auto deadline,
                                     std::chrono::steady_clock::time_point at) {
        const auto elapsed =
            std::chrono::duration_cast<std::chrono::milliseconds>(
                current - at);
        const auto wait = deadline - elapsed;
        return wait > std::chrono::milliseconds{0}
                   ? wait
                   : std::chrono::milliseconds{0};
    };
    std::chrono::milliseconds wait{0};
    bool has = false;
    if (typoFixDelayPending()) {
        wait = remaining(kTypoFixDelay, typoFixInputAt_);
        has = true;
    }
    if (fuzzyDelayPending()) {
        const auto fuzzyWait =
            remaining(kFuzzyDelayPause, fuzzyInputAt_);
        if (!has || fuzzyWait < wait) {
            wait = fuzzyWait;
        }
        has = true;
    }
    return has ? wait : std::chrono::milliseconds{0};
}

bool PinyinSession::revealDelayedDue() {
    bool changed = false;
    if (maybeRevealFuzzyOnPause()) {
        changed = true;
    }
    if (maybeRevealTypoFixOnPause()) {
        changed = true;
    }
    return changed;
}

void PinyinSession::syncFuzzyDelayKeys() {
    if (fuzzyDelayKeys_ == keys_) {
        return;
    }
    fuzzyDelayKeys_ = keys_;
    fuzzyRevealed_ = false;
    fuzzyPageTurns_ = 0;
    fuzzyInputAt_ = now();
}

void PinyinSession::noteFuzzyTyped() {
    syncFuzzyDelayKeys();
    syncTypoFixKeys();
    fuzzyBackspaceRun_ = false;
    if (keys_.empty() || !fuzzyDelay_ || !fuzzy_.any()) {
        return;
    }
    // 这一串之前被放弃过：当前是第 2 次尝试，放出模糊候选。
    const auto iter = fuzzyAbandonedKeys_.find(keys_);
    if (iter != fuzzyAbandonedKeys_.end() &&
        iter->second + 1 >= kFuzzyDelayRepeatAttempts) {
        fuzzyRevealed_ = true;
    }
}

bool PinyinSession::fuzzyActiveNow() const {
    if (!fuzzy_.any()) {
        return false;
    }
    if (!fuzzyDelay_) {
        return true;
    }
    return fuzzyRevealed_ && fuzzyDelayKeys_ == keys_;
}

bool PinyinSession::fuzzyDelayPending() const {
    return fuzzyDelay_ && fuzzy_.any() && !keys_.empty() &&
           !(fuzzyRevealed_ && fuzzyDelayKeys_ == keys_);
}

bool PinyinSession::fuzzyDelayedRevealed() const {
    return fuzzyDelay_ && fuzzyRevealed_ && fuzzyDelayKeys_ == keys_;
}

bool PinyinSession::revealFuzzyDelayed() {
    if (!fuzzyDelayPending()) {
        return false;
    }
    if (fuzzyDelayKeys_ != keys_) {
        syncFuzzyDelayKeys();
    }
    if (!fuzzyDelayPending()) {
        return false;
    }
    fuzzyRevealed_ = true;
    fuzzyDelayKeys_ = keys_;
    cacheValid_ = false;
    return true;
}

bool PinyinSession::maybeRevealFuzzyOnPause() const {
    if (!fuzzyDelayPending()) {
        return false;
    }
    if (now() - fuzzyInputAt_ < kFuzzyDelayPause) {
        return false;
    }
    fuzzyRevealed_ = true;
    fuzzyDelayKeys_ = keys_;
    cacheValid_ = false;
    return true;
}

bool PinyinSession::noteFuzzyPageTurn() {
    if (!fuzzyDelay_ || !fuzzy_.any() || keys_.empty()) {
        return false;
    }
    syncFuzzyDelayKeys();
    ++fuzzyPageTurns_;
    if (fuzzyRevealed_ && fuzzyDelayKeys_ == keys_) {
        return false;
    }
    if (fuzzyPageTurns_ >= kFuzzyDelayPageTurns) {
        fuzzyRevealed_ = true;
        fuzzyDelayKeys_ = keys_;
        cacheValid_ = false;
        return true;
    }
    return false;
}

void PinyinSession::clear() {
    // 清空 / 上屏也算放弃了一次当前串，下次重打同串算多次尝试。
    if (!keys_.empty() && fuzzyDelay_ && fuzzy_.any()) {
        if (fuzzyAbandonedKeys_.size() >= 64) {
            fuzzyAbandonedKeys_.clear();
        }
        ++fuzzyAbandonedKeys_[keys_];
    }
    keys_.clear();
    rawKeys_.clear();
    variants_.clear();
    converted_.clear();
    hasConverted_ = false;
    spans_.clear();
    assemblyKeys_.clear();
    assemblyText_.clear();
    decodeCache_.clear();
    clearLongCache();
    contextStale_ = false;
    fuzzyDelayKeys_.clear();
    fuzzyRevealed_ = false;
    fuzzyPageTurns_ = 0;
    fuzzyInputAt_ = now();
    fuzzyBackspaceRun_ = false;
    typoFixKeys_.clear();
    typoFixRevealed_ = false;
    typoFixInputAt_ = now();
    // 缓冲清空表示这一轮组合结束：Delete 记下的短时记忆开始可命中。
    ranker_.armDeletedMemory();
    if (!context_) {
        return;
    }
    context_->clear();
    cacheValid_ = false;
}

PinyinSession::DecodeCache &
PinyinSession::decodeCacheEntry(const std::string &key) const {
    if (const auto iter = decodeCache_.find(key); iter != decodeCache_.end()) {
        return iter->second;
    }
    if (decodeCache_.size() >= kDecodeCacheCap) {
        decodeCache_.clear();
    }
    return decodeCache_[key];
}

const std::vector<DecodedSentence> &
PinyinSession::wideDecoded(const std::string &key,
                           std::size_t nbest) const {
    static const std::vector<DecodedSentence> empty;
    if (!ime_) {
        return empty;
    }
    // 不带撇号的串与 decodeInto 共用同一项缓存，收集与落位两趟只解一次。
    if (key.find(kKeySeparator) == std::string::npos) {
        DecodeCache &entry = decodeCacheEntry(stripKeySeparators(key));
        if (!entry.hasWide || entry.wideNBest != nbest) {
            entry.wide = decodeWide(*ime_, key, nbest);
            entry.wideNBest = nbest;
            entry.hasWide = true;
        }
        return entry.wide;
    }
    // 带撇号的串归一后结果不同，不进共享项，解到本会话的临时槽。
    wideScratch_ = decodeWide(*ime_, key, nbest);
    return wideScratch_;
}

void PinyinSession::decodeInto(const std::string &keys, bool correction,
                               const std::string &rule,
                               std::vector<Candidate> &out,
                               double *topScore,
                               bool requireSyllables,
                               std::vector<float> *scores,
                               std::size_t perVariant) const {
    if (!scratch_) {
        return;
    }
    // 解码前先过一遍解析：整串切不成音节的串，解码只会给出逐字结果。
    // 简拼补充候选不看这一条：wj 这类串本来就切不出音节。
    if (requireSyllables && !Corrector::isValidPinyin(keys)) {
        return;
    }
    // 撇号位置决定音节边界，带撇号与不带撇号的串解码结果不同，
    // 缓存键因此保留原串：只有逐字节相同的串才复用。
    DecodeCache &entry = decodeCacheEntry(keys);
    if (!entry.hasDecoded) {
        scratch_->clear();
        if (scratch_->type(keys)) {
            const auto &results = scratch_->candidates();
            entry.decoded.reserve(results.size());
            for (std::size_t i = 0; i < results.size(); ++i) {
                entry.decoded.push_back(
                    {results[i].toString(), results[i].score(),
                     std::max<std::size_t>(1, results[i].size()),
                     hasCorrection(results[i]), results[i].size() > 1});
            }
        }
        entry.hasDecoded = true;
    }
    const auto &decoded = entry.decoded;
    if (topScore && !decoded.empty()) {
        *topScore = static_cast<double>(decoded.front().score);
    }
    // 调用方没给名额时按通用上限取。
    if (perVariant == 0) {
        perVariant = kPerVariantCandidates;
    }
    const std::size_t take = std::min<std::size_t>(
        {decoded.size(), perVariant, kMaxCandidates - out.size()});
    for (std::size_t i = 0; i < take; ++i) {
        const auto &hit = decoded[i];
        out.push_back(Candidate{hit.text, correction || hit.correction,
                                hit.multi, rule, keys, {}});
        if (scores != nullptr) {
            scores->push_back(hit.score);
        }
    }
}

/// 长句增量：纯小写全拼、未开模糊音、没有分隔符，且键数超过阈值。
/// 键串本身适不适合走增量（不含「逐键无效串」判定）。
bool PinyinSession::longIncrementEligible(std::string_view keys) const {
    if (!ime_ || keys.empty() || shuangpin_ != Scheme::None ||
        fuzzy_.any()) {
        return false;
    }
    for (const char c : keys) {
        if (c < 'a' || c > 'z') {
            return false;
        }
    }
    return true;
}

bool PinyinSession::longIncrementActive() const {
    return contextStale_ && keys_.size() > kLongIncrementKeys &&
           longIncrementEligible(keys_);
}

libime::PinyinContext *PinyinSession::longTailContext() const {
    if (!ime_) {
        return nullptr;
    }
    if (!longTailContext_) {
        longTailContext_ = std::make_unique<libime::PinyinContext>(ime_.get());
        longTailContext_->setMaxSentenceLength(35);
    }
    return longTailContext_.get();
}

void PinyinSession::storeLongEntry(LongPrefixEntry entry) const {
    if (entry.keys.empty()) {
        return;
    }
    for (auto iter = longPrefixCache_.begin();
         iter != longPrefixCache_.end(); ++iter) {
        if (iter->keys == entry.keys) {
            longPrefixCache_.erase(iter);
            break;
        }
    }
    if (longPrefixCache_.size() >= kLongPrefixCacheCap) {
        longPrefixCache_.erase(longPrefixCache_.begin());
    }
    longPrefixCache_.push_back(std::move(entry));
}

void PinyinSession::recordLongEntry(const std::string &keys,
                                    const libime::SentenceResult &top) const {
    if (!longIncrementEligible(keys)) {
        return;
    }
    LongPrefixEntry entry;
    entry.keys = keys;
    entry.text = top.toString();
    entry.score = static_cast<double>(top.score());
    entry.correction = hasCorrection(top);
    entry.words.reserve(std::min<std::size_t>(top.size(), kLongPathWordsCap));
    for (const auto *node : top.sentence()) {
        if (node == nullptr || entry.words.size() >= kLongPathWordsCap) {
            break;
        }
        const std::string &word = node->word();
        if (word.empty()) {
            continue;
        }
        const std::size_t end =
            node->to() != nullptr ? node->to()->index() : 0;
        entry.words.push_back({end, word});
    }
    storeLongEntry(std::move(entry));
}

const PinyinSession::LongPrefixEntry *
PinyinSession::ensureLongEntry(const std::string &keys) const {
    for (auto iter = longPrefixCache_.rbegin();
         iter != longPrefixCache_.rend(); ++iter) {
        if (iter->keys == keys) {
            return &*iter;
        }
    }
    if (!longIncrementEligible(keys)) {
        return nullptr;
    }
    libime::PinyinContext *ctx = longTailContext();
    if (ctx == nullptr) {
        return nullptr;
    }
    ctx->clear();
    if (!ctx->type(keys)) {
        return nullptr;
    }
    const auto &results = ctx->candidates();
    if (results.empty()) {
        return nullptr;
    }
    recordLongEntry(keys, results.front());
    for (auto iter = longPrefixCache_.rbegin();
         iter != longPrefixCache_.rend(); ++iter) {
        if (iter->keys == keys) {
            return &*iter;
        }
    }
    return nullptr;
}

void PinyinSession::clearLongCache() const {
    longPrefixCache_.clear();
    if (longTailContext_) {
        longTailContext_->clear();
    }
}

void PinyinSession::pruneLongCache() const {
    longPrefixCache_.erase(
        std::remove_if(longPrefixCache_.begin(), longPrefixCache_.end(),
                       [this](const LongPrefixEntry &entry) {
                           return entry.keys.size() > keys_.size() ||
                                  keys_.compare(0, entry.keys.size(),
                                                entry.keys) != 0;
                       }),
        longPrefixCache_.end());
    if (longTailContext_) {
        longTailContext_->clear();
    }
}

void PinyinSession::resyncContext() {
    contextStale_ = false;
    if (!context_) {
        return;
    }
    context_->clear();
    if (!keys_.empty()) {
        if (!context_->type(keys_)) {
            context_->clear();
        }
    }
}

/// 长句增量重建：超过阈值时只解尾部窗口，前缀路径从上一键缓存里截取。
bool PinyinSession::longIncrementRebuild() const {
    const std::size_t total = keys_.size();
    LongPrefixEntry prev;
    bool havePrev = false;
    if (total > 1) {
        if (const auto *found = ensureLongEntry(keys_.substr(0, total - 1))) {
            prev = *found;
            havePrev = !prev.words.empty();
        }
    }
    cache_.clear();
    base_.clear();
    originIndex_.clear();
    ranked_.clear();
    variants_.clear();
    recall_.clear();
    recallScore_.clear();
    recallRoute_.clear();
    contextEligible_.clear();
    phraseCount_ = 0;

    std::vector<Candidate> decodedCandidates;
    LongPrefixEntry current;
    bool built = false;
    if (havePrev) {
        const std::size_t target =
            total > kLongIncrementWindow ? total - kLongIncrementWindow : 0;
        std::size_t cut = 0;
        std::size_t bestDist = static_cast<std::size_t>(-1);
        const std::size_t prevLimit =
            std::min(total - 1, prev.keys.size());
        for (const auto &word : prev.words) {
            if (word.end == 0 || word.end >= total || word.end > prevLimit) {
                continue;
            }
            const std::size_t dist =
                word.end > target ? word.end - target : target - word.end;
            if (dist < bestDist || (dist == bestDist && word.end > cut)) {
                bestDist = dist;
                cut = word.end;
            }
        }
        libime::PinyinContext *ctx = longTailContext();
        if (cut > 0 && cut < total && ctx != nullptr) {
            std::string prefixText;
            std::vector<LongPathWord> prefixWords;
            for (const auto &word : prev.words) {
                if (word.end > cut) {
                    break;
                }
                prefixText += word.word;
                prefixWords.push_back(word);
            }
            const std::string prefixKeys = keys_.substr(0, cut);
            bool havePrefix = false;
            for (const auto &entry : longPrefixCache_) {
                if (entry.keys == prefixKeys) {
                    havePrefix = true;
                    break;
                }
            }
            if (!havePrefix) {
                LongPrefixEntry prefixEntry;
                prefixEntry.keys = prefixKeys;
                prefixEntry.text = prefixText;
                prefixEntry.score = prev.score;
                prefixEntry.correction = prev.correction;
                prefixEntry.words = prefixWords;
                storeLongEntry(std::move(prefixEntry));
            }
            const std::string tailKeys = keys_.substr(cut);
            // 尾段末尾可能是没打完的半音节（`yiqiq` 的 q）。libime 对
            // 非法半音节整段解码要 2ms 上下，这里剥掉未成音节的尾巴，
            // 只解已经成音节的部分，命中提交前的最后几键也不拖慢。
            std::string decodeTail = tailKeys;
            if (!Corrector::isValidPinyin(decodeTail)) {
                std::size_t validLen = 0;
                for (std::size_t len = decodeTail.size() - 1; len >= 1;
                     --len) {
                    if (Corrector::isValidPinyin(
                            std::string_view(decodeTail).substr(0, len))) {
                        validLen = len;
                        break;
                    }
                }
                if (validLen > 0) {
                    decodeTail.resize(validLen);
                }
            }
            ctx->clear();
            if (ctx->type(decodeTail)) {
                const auto &tail = ctx->candidates();
                if (!tail.empty()) {
                    std::unordered_set<std::string> seen;
                    seen.reserve(kMaxCandidates + 8);
                    for (std::size_t i = 0;
                         i < tail.size() &&
                         decodedCandidates.size() < kMaxCandidates;
                         ++i) {
                        std::string text = prefixText;
                        text += tail[i].toString();
                        if (!seen.insert(text).second) {
                            continue;
                        }
                        decodedCandidates.push_back(Candidate{
                            std::move(text),
                            prev.correction || hasCorrection(tail[i]),
                            prefixWords.size() + tail[i].size() > 1, "",
                            keys_, {}});
                    }
                    if (!decodedCandidates.empty()) {
                        current.keys = keys_;
                        current.text = prefixText + tail[0].toString();
                        current.score = 0.0;
                        current.correction =
                            prev.correction || hasCorrection(tail[0]);
                        current.words = prefixWords;
                        for (const auto *node : tail[0].sentence()) {
                            if (node == nullptr ||
                                current.words.size() >= kLongPathWordsCap) {
                                break;
                            }
                            const std::string &word = node->word();
                            if (word.empty()) {
                                continue;
                            }
                            const std::size_t end =
                                cut + (node->to() != nullptr
                                           ? node->to()->index()
                                           : 0);
                            current.words.push_back({end, word});
                        }
                        built = true;
                    }
                }
            }
        }
    }
    if (!built) {
        // 缓存不可用（退格/清空后第一键）时整串解一次，随后仍按增量走。
        libime::PinyinContext *ctx = longTailContext();
        if (ctx == nullptr) {
            return false;
        }
        ctx->clear();
        if (!ctx->type(keys_)) {
            return false;
        }
        const auto &tail = ctx->candidates();
        if (tail.empty()) {
            return false;
        }
        current.keys = keys_;
        current.text = tail[0].toString();
        current.score = static_cast<double>(tail[0].score());
        current.correction = hasCorrection(tail[0]);
        for (const auto *node : tail[0].sentence()) {
            if (node == nullptr || current.words.size() >= kLongPathWordsCap) {
                break;
            }
            const std::string &word = node->word();
            if (word.empty()) {
                continue;
            }
            const std::size_t end =
                node->to() != nullptr ? node->to()->index() : 0;
            current.words.push_back({end, word});
        }
        std::unordered_set<std::string> seen;
        seen.reserve(kMaxCandidates + 8);
        for (std::size_t i = 0;
             i < tail.size() && decodedCandidates.size() < kMaxCandidates;
             ++i) {
            std::string text = tail[i].toString();
            if (!seen.insert(text).second) {
                continue;
            }
            decodedCandidates.push_back(
                Candidate{std::move(text), hasCorrection(tail[i]),
                          tail[i].size() > 1, "", keys_, {}});
        }
    }
    if (!current.text.empty()) {
        storeLongEntry(std::move(current));
    }
    for (auto &candidate : decodedCandidates) {
        cache_.push_back(std::move(candidate));
        originIndex_.push_back(kCorrectionItem);
    }
    if (cache_.empty()) {
        cacheValid_ = true;
        return true;
    }
    std::unordered_set<std::string> seen;
    seen.reserve(cache_.size() + 8);
    for (const auto &candidate : cache_) {
        seen.insert(candidate.text);
    }
    if (globalTargets_ && !keys_.empty()) {
        std::vector<Candidate> learned;
        std::vector<std::size_t> learnedOrigin;
        for (const auto &target : globalTargets_(keys_)) {
            if (target.empty() || !seen.insert(target).second) {
                continue;
            }
            learned.push_back(Candidate{target, false, false, "", keys_, {}});
            learnedOrigin.push_back(kCorrectionItem);
        }
        if (!learned.empty()) {
            const std::size_t at = learnedInsertPosition(cache_.size());
            cache_.insert(cache_.begin() + static_cast<std::ptrdiff_t>(at),
                          learned.begin(), learned.end());
            originIndex_.insert(
                originIndex_.begin() + static_cast<std::ptrdiff_t>(at),
                learnedOrigin.begin(), learnedOrigin.end());
        }
    }
    if (learning_) {
        const auto assembled = assembledTargets_.find(keys_);
        if (assembled != assembledTargets_.end() &&
            !assembled->second.empty() &&
            seen.insert(assembled->second).second) {
            cache_.insert(cache_.begin(),
                          Candidate{assembled->second, false, false, "",
                                    keys_, {}});
            originIndex_.insert(originIndex_.begin(), kCorrectionItem);
        }
    }
    contextEligible_.clear();
    if (charPinyin_ != nullptr) {
        contextEligible_.assign(cache_.size(), false);
        for (std::size_t i = 0; i < cache_.size(); ++i) {
            const Candidate &candidate = cache_[i];
            const std::string_view shown =
                candidate.plainText.empty()
                    ? std::string_view(candidate.text)
                    : std::string_view(candidate.plainText);
            contextEligible_[i] =
                consumesKeysImpl(shown, keys_, *charPinyin_);
        }
    }
    base_ = cache_;
    rerank();
    injectTypoCorrections();
    injectTypoFix();
    cacheValid_ = true;
    return true;
}

/// 音节开头的辅音部分。零声母返回空。
std::string syllableInitial(std::string_view syllable) {
    std::string out;
    for (const char c : syllable) {
        if (c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u' ||
            c == 'v') {
            break;
        }
        out.push_back(c);
        if (out.size() == 2) {
            break;
        }
    }
    return out;
}

/// keys 是不是 pattern 的子序列：漏打一个字母后按键正好嵌在读音里。
/// `gdong` 之于 `gundong`、`yxji` 之于 `youxianji` 都是；同音误读
/// `binxing` 之于 `jinxing` 不是（开头就不对）。
bool containsAsSubsequence(std::string_view pattern, std::string_view keys) {
    if (keys.empty() || keys.size() >= pattern.size()) {
        return false;
    }
    std::size_t i = 0;
    for (const char c : pattern) {
        if (i < keys.size() && c == keys[i]) {
            ++i;
        }
    }
    return i == keys.size();
}

/// 少键形状判据：这条候选在权重表里学过，且按键是它某条学过读音的
/// 子序列（少打的字母插回去一一对上）。原串解码项用候选自己的整句
/// 读音；修正串来源的候选没有 origin，取不到读音，按文本回查权重表。
/// 只看文本、按键与权重表，不看键串与词形。
bool shortKeysLearnedAt(const Corrector &corrector,
                        const std::vector<Candidate> &cache,
                        std::size_t index, std::string_view decodeKeys,
                        const std::vector<std::size_t> &originIndex,
                        const std::vector<libime::SentenceResult> &results,
                        const libime::PinyinContext &context) {
    const Candidate &candidate = cache[index];
    if (candidate.fuzzy || utf8CharCount(candidate.text) < 2) {
        return false;
    }
    const std::size_t origin = originIndex[index];
    if (origin < results.size()) {
        const std::string pattern =
            stripKeySeparators(candidateFullPinyinAt(context, origin));
        if (pattern.empty() || !containsAsSubsequence(pattern, decodeKeys)) {
            return false;
        }
        const std::vector<std::string> own =
            corrector.learnedTargetsFor(pattern);
        return std::find(own.begin(), own.end(), candidate.text) != own.end();
    }
    return corrector.learnedKeysShortFor(candidate.text, decodeKeys);
}

/// to 是不是 from 插入一个字符得到的。
bool oneCharInserted(std::string_view from, std::string_view to) {
    if (to.size() != from.size() + 1) {
        return false;
    }
    std::size_t i = 0;
    std::size_t j = 0;
    bool skipped = false;
    while (j < to.size()) {
        if (i < from.size() && from[i] == to[j]) {
            ++i;
            ++j;
        } else if (!skipped) {
            skipped = true;
            ++j;
        } else {
            return false;
        }
    }
    return i == from.size() && skipped;
}

/// 首键是不是单字母声母。zh/ch/sh 两键起头的不算：那两键合起来才是声母，
/// 不属于「首段裸声母」。零声母也不在内。
bool isBareInitialLetter(char c) {
    return std::string_view("bpmfdtnlgkhjqxrzcsyw").find(c) !=
           std::string_view::npos;
}

bool isBareInitialLead(const std::string &keys) {
    if (keys.empty()) {
        return false;
    }
    if (keys.size() >= 2 && keys[1] == 'h' &&
        (keys[0] == 'z' || keys[0] == 'c' || keys[0] == 's')) {
        return false;
    }
    return isBareInitialLetter(keys.front());
}

/// 首段裸声母 + 末段差半个音节的串：`bdin` 的 b 是「绑」的声母，din 缺 g。
/// 整串按严格切分不合法，前缀也凑不出合法段，`completesTruncatedSyllable`
/// 只看整串会否掉；去掉首键再看一次才算得出来。
bool isBareInitialRepair(const std::string &keys) {
    return !Corrector::isValidPinyin(keys) &&
           !Corrector::completesTruncatedSyllable(keys) &&
           isBareInitialLead(keys) &&
           Corrector::completesTruncatedSyllable(keys.substr(1));
}

/// 首段裸声母的整词读法：解码器读出的候选正好两个完整音节，第一节以
/// 那颗声母开头，第二节逐字母等于插入后的末段。
/// `bding` 读 bang'ding（绑定）、bi'ding（必定）都符合；「地嗯」只有一节，
/// 逐字碎片对不上第二节，都不符合。
bool bareInitialSplit(const libime::PinyinContext &context, std::size_t index,
                      const std::string &candidate, SyllableSplit &out) {
    if (index >= context.candidates().size()) {
        return false;
    }
    const std::vector<std::string> syllables =
        splitPinyin(candidateFullPinyinAt(context, index));
    if (syllables.size() != 2 || syllables[0].size() < 2) {
        return false;
    }
    if (syllables[0].front() != candidate.front() ||
        syllables[1] != candidate.substr(1)) {
        return false;
    }
    if (!Corrector::isPinyinSyllable(syllables[0]) ||
        !Corrector::isPinyinSyllable(syllables[1])) {
        return false;
    }
    out.syllables = syllables;
    out.pinyin = syllables[0];
    out.pinyin.push_back(kKeySeparator);
    out.pinyin += syllables[1];
    return true;
}

/// 漏键只动一个音节：插入后音节数不变，且只有一个音节变了形状。
/// 声母也不许换（su → shu 是把声母 s 换成了 sh，不算漏键）。
bool keepsSyllableShape(const std::string &keys, const std::string &candidate,
                        std::size_t count) {
    SyllableSplit before;
    SyllableSplit after;
    if (!splitFullPinyin(keys, count, before) ||
        !splitFullPinyin(candidate, count, after)) {
        return false;
    }
    std::size_t changed = count;
    for (std::size_t i = 0; i < count; ++i) {
        if (before.syllables[i] == after.syllables[i]) {
            continue;
        }
        if (changed != count) {
            return false;
        }
        changed = i;
    }
    if (changed == count) {
        return false;
    }
    const auto &from = before.syllables[changed];
    const auto &to = after.syllables[changed];
    if (syllableInitial(from) != syllableInitial(to)) {
        return false;
    }
    return oneCharInserted(from, to);
}

std::vector<DecodedSentence>
PinyinSession::missingKeyTargets(const std::string &keys,
                                 double topScore) const {
    std::vector<DecodedSentence> out;
    if (!scratch_ || keys.size() < kMinMissingKeyKeys ||
        keys.size() > kMaxRepairableKeys) {
        return out;
    }
    // 合法全拼：插入一个字母后音节数不变，且只动一个音节的韵母。
    // 非法串只认「末尾差半个音节」：在最长合法前缀之后补成整音节。
    const bool fullValid = Corrector::isValidPinyin(keys);
    std::size_t syllables = 0;
    std::size_t startPos = 0;
    std::size_t prefixSyllables = 0;
    // 首段裸声母 + 末段差半个音节：`bdin` 的 b 是「绑」的声母，din 缺 g。
    // 整串按严格切分不合法，前缀也凑不出合法段，只能按缩写读法整词回捞。
    bool bareInitial = false;
    if (fullValid) {
        syllables = syllableCount(keys);
        if (syllables < 2) {
            return out;
        }
    } else {
        // 三键以内多半是简拼（yig、yge），补一个字母会读出别的词，
        // 门槛与容错切分同一口径。
        if (keys.size() < kMinSegmentKeys) {
            return out;
        }
        // 整串末尾差半个音节：`bdi` + `n`。首段是裸声母时前面切不开，
        // `completesTruncatedSyllable` 只看整串会否掉；去掉首键再看一次。
        const bool tailTruncated =
            Corrector::completesTruncatedSyllable(keys);
        bareInitial = !tailTruncated && isBareInitialRepair(keys);
        if (!tailTruncated && !bareInitial) {
            return out;
        }
        if (bareInitial) {
            // 只在串尾补一个字母，前缀不参与。
            startPos = keys.size();
        } else {
            // 最长合法前缀之后才是缺键的那一段，插入只许落在这里。
            for (std::size_t p = keys.size(); p-- > 0;) {
                if (p >= 2 && Corrector::isValidPinyin(keys.substr(0, p))) {
                    startPos = p;
                    break;
                }
            }
            prefixSyllables = syllableCount(keys.substr(0, startPos));
        }
    }
    // 整词读法要在词库里查得到整词，查不到就是逐字碎片，不收。
    const auto *dict = ime_ ? ime_->dict() : nullptr;
    const auto dictHasWord = [dict](const SyllableSplit &split) {
        if (dict == nullptr) {
            return true;
        }
        const auto encoded =
            libime::PinyinEncoder::encodeFullPinyin(split.pinyin);
        bool hasWord = false;
        dict->matchWords(
            encoded.data(), encoded.size(),
            [&hasWord](std::string_view, std::string_view, float) {
                hasWord = true;
                return false;
            });
        return hasWord;
    };
    {
        const DecodeCache &entry = decodeCacheEntry(stripKeySeparators(keys));
        if (entry.hasMissing) {
            return entry.missing;
        }
    }
    struct MissingGroup {
        std::vector<DecodedSentence> hits;
        double top = 0.0;
    };
    std::vector<MissingGroup> groups;
    // 末段裸声母展开：最长合法前缀之后只剩一颗声母（`shi` + `y`）。
    // 单字母插入最多补到 `shiyou`，够不到 `shi'yong`；这里把末段声母展开成
    // 整音节，按整词读法的首个合格音节回捞。判定依次过：前缀 == 按键、
    // 整拼接得开 prefixCount + 1 段、末段以这颗声母开头、词库里有整词。
    // 只有全过了的读法才解码；每个按键最多解一次。
    const bool tailBareInitial =
        !fullValid && !bareInitial && startPos > 0 &&
        keys.size() - startPos == 1 && isBareInitialLetter(keys.back());
    if (tailBareInitial) {
        const std::string prefix = keys.substr(0, startPos);
        const std::size_t prefixCount = syllableCount(prefix);
        // 原串自己已经解出来的文本不是新目标：让它们占掉展开组的名额，
        // 真正的缺口（`试用`）就会被挤到名额之外。判定与调用方按文本
        // 去重同一口径，只是提前一步，不减少任何名额。
        // 解析类召回已经收进本轮的候选，落位时同样会出现，一并让位。
        std::unordered_set<std::string> original;
        if (context_ != nullptr) {
            original.reserve(context_->candidates().size() + recall_.size());
            for (const auto &result : context_->candidates()) {
                original.insert(result.toString());
            }
        }
        for (const auto &candidate : recall_) {
            original.insert(candidate.text);
        }
        for (const auto &candidate : cache_) {
            original.insert(candidate.text);
        }
        // 展开读法不遍历整张音节表，也不逐候选解一遍：按原串候选自己的
        // 完整读音找，命中第一条合格读法就收。`shiy` 的首条 `使用` 读
        // shi'yong，目标读法已经在里面。整张音节表逐个查词库再解码
        // 会在每次按键上解十几遍，p99 顶到 12ms；这里每个按键最多解一次。
        std::unordered_set<std::string> readingSeen;
        const auto &results = context_->candidates();
        for (std::size_t r = 0; r < results.size(); ++r) {
            const std::string full =
                stripKeySeparators(candidateFullPinyinAt(*context_, r));
            if (full.size() <= keys.size() ||
                full.compare(0, prefix.size(), prefix) != 0) {
                continue;
            }
            SyllableSplit split;
            if (!splitFullPinyin(full, prefixCount + 1, split) ||
                split.syllables.back().front() != keys.back() ||
                !dictHasWord(split) || !readingSeen.insert(full).second) {
                continue;
            }
            if (scratch_ == nullptr) {
                continue;
            }
            scratch_->clear();
            if (!scratch_->type(full)) {
                continue;
            }
            const auto &hits = scratch_->candidates();
            if (hits.empty() ||
                static_cast<double>(hits.front().score()) <=
                    topScore + kMissingKeyLead) {
                continue;
            }
            MissingGroup group;
            group.top = static_cast<double>(hits.front().score());
            // 去重键是逐候选读法：同一个读法只收一条，不同读法各占一席，
            // 循环因此不是空的。原串已解出的文本先滤掉，缺口才轮得到。
            std::unordered_set<std::string> hitReadings;
            for (std::size_t i = 0;
                 i < hits.size() &&
                 group.hits.size() < kPerMissingKeyCandidate;
                 ++i) {
                const std::string text = hits[i].toString();
                if (text.empty() || original.contains(text)) {
                    continue;
                }
                if (!hitReadings
                         .insert(stripKeySeparators(
                             candidateFullPinyinAt(*scratch_, i)))
                         .second) {
                    continue;
                }
                group.hits.push_back({text, hits[i].score(), prefixCount + 1,
                                      true, false});
            }
            if (!group.hits.empty()) {
                groups.push_back(std::move(group));
            }
            break;
        }
    }
    std::unordered_set<std::string> tried;
    for (std::size_t pos = startPos; pos <= keys.size(); ++pos) {
        for (char c = 'a'; c <= 'z'; ++c) {
            std::string candidate = keys;
            candidate.insert(candidate.begin() + static_cast<long>(pos), c);
            if (!tried.insert(candidate).second) {
                continue;
            }
            // 首段裸声母只认串尾补一个字母：补完末段要成整音节，
            // 前段仍按那颗声母读整词。插在中间补出的是别的读法，不收。
            // 26 个字母里多数补不成音节，先用音节表挡一道，不白解一遍。
            if (bareInitial) {
                if (pos != keys.size() || scratch_ == nullptr ||
                    !Corrector::isPinyinSyllable(
                        keys.substr(1) + std::string(1, c))) {
                    continue;
                }
                scratch_->clear();
                if (!scratch_->type(candidate)) {
                    continue;
                }
                const auto &results = scratch_->candidates();
                if (results.empty()) {
                    continue;
                }
                MissingGroup group;
                group.top = static_cast<double>(results.front().score());
                std::unordered_set<std::string> readingSeen;
                for (std::size_t i = 0;
                     i < results.size() &&
                     group.hits.size() < kPerMissingKeyCandidate;
                     ++i) {
                    SyllableSplit reading;
                    if (!bareInitialSplit(*scratch_, i, candidate, reading) ||
                        !readingSeen.insert(reading.pinyin).second ||
                        !dictHasWord(reading)) {
                        continue;
                    }
                    std::string text = results[i].toString();
                    if (text.empty()) {
                        continue;
                    }
                    group.hits.push_back({std::move(text), results[i].score(),
                                          reading.syllables.size(), true,
                                          false});
                }
                if (!group.hits.empty() &&
                    group.top > topScore + kMissingKeyLead) {
                    groups.push_back(std::move(group));
                }
                continue;
            }
            if (!Corrector::isValidPinyin(candidate)) {
                continue;
            }
            if (fullValid &&
                !keepsSyllableShape(keys, candidate, syllables)) {
                continue;
            }
            // 末尾半音节补全后必须多出一个完整音节；只把一个音节补长
            // （yig → ying）是缩写串的读法，不在这里收。
            if (!fullValid &&
                syllableCount(candidate) <= prefixSyllables) {
                continue;
            }
            // 整串图解码贵。先按音节切开查一次词库：这个词库里没有整词，
            // 解码也只会给逐字碎片，不必解。
            SyllableSplit split;
            const std::size_t count =
                fullValid ? syllables : prefixSyllables + 1;
            if (!splitFullPinyin(candidate, count, split)) {
                continue;
            }
            if (!dictHasWord(split)) {
                continue;
            }
            // 整串读法收前几条，保持解码器自己的顺序；第一名的分数
            // 决定这个插入串值不值得收，后面各条只跟着进来。
            std::vector<Candidate> decoded;
            std::vector<float> scores;
            decodeInto(candidate, true, ruleName(CorrectionRule::Insert),
                       decoded, nullptr, true, &scores, kPerMissingKeyCandidate);
            if (decoded.empty() || scores.empty() ||
                static_cast<double>(scores.front()) <=
                    topScore + kMissingKeyLead) {
                continue;
            }
            MissingGroup group;
            group.top = scores.front();
            for (std::size_t i = 0;
                 i < decoded.size() && i < scores.size(); ++i) {
                if (decoded[i].text.empty()) {
                    continue;
                }
                group.hits.push_back({std::move(decoded[i].text), scores[i],
                                      syllableCount(candidate), true, false});
            }
            if (!group.hits.empty()) {
                groups.push_back(std::move(group));
            }
        }
    }
    // 插入串之间按首条分排序；串内保持解码器顺序，不按分重排。
    std::stable_sort(groups.begin(), groups.end(),
                     [](const MissingGroup &a, const MissingGroup &b) {
                         return a.top > b.top;
                     });
    std::unordered_set<std::string> textSeen;
    for (auto &group : groups) {
        for (auto &hit : group.hits) {
            if (out.size() >= kMaxMissingKeyTargets) {
                break;
            }
            if (!textSeen.insert(hit.text).second) {
                continue;
            }
            out.push_back(std::move(hit));
        }
        if (out.size() >= kMaxMissingKeyTargets) {
            break;
        }
    }
    DecodeCache &stored = decodeCacheEntry(stripKeySeparators(keys));
    stored.missing = out;
    stored.hasMissing = true;
    return out;
}

bool PinyinSession::decodeFuzzy(
    const std::vector<std::string> &variants, const std::string &decodeKeys,
    std::unordered_set<std::string> &textSeen,
    std::unordered_set<std::string> &keySeen, std::vector<Candidate> &out,
    bool annotate) const {
    if (!scratch_) {
        return false;
    }
    // 单音节精确候选放宽到 160 条后，模糊组也要能接在后面，
    // 上限与总上限同口径取较大者；其余串仍按 kMaxFuzzyCandidates。
    const bool singleSyllable =
        decodeKeys.find(kKeySeparator) == std::string::npos &&
        syllableCount(decodeKeys) == 1;
    const std::size_t fuzzyCap =
        singleSyllable
            ? std::max(kMaxSingleSyllableCandidates, kMaxFuzzyCandidates)
            : kMaxFuzzyCandidates;
    // 写法按展开顺序（改动最少的最前），每个写法按 libime 排序取第一条
    // 不与精确候选重复的；跨写法只留最先命中的这一条。
    for (const auto &variant : variants) {
        if (variant == decodeKeys || out.size() >= fuzzyCap ||
            !Corrector::isValidPinyin(variant)) {
            continue;
        }
        // 已学过的整串优先：这个模糊写法命中学习目标时直接给这一条，
        // 不让 libime 的常见词把它挤掉。
        if (globalTargets_) {
            for (const auto &target : globalTargets_(variant)) {
                if (target.empty() || textSeen.contains(target)) {
                    continue;
                }
                const std::string key =
                    target + "\x1f" +
                    std::to_string(syllableCount(variant));
                if (keySeen.contains(key)) {
                    continue;
                }
                keySeen.insert(key);
                textSeen.insert(target);
                Candidate candidate;
                candidate.correction = false;
                candidate.sentence = syllableCount(variant) > 1;
                candidate.rule = "fuzzy";
                candidate.source = keys_;
                candidate.badge = "模糊";
                candidate.fuzzy = true;
                if (annotate) {
                    std::string shown =
                        annotateFuzzy(target, decodeKeys, variant);
                    if (shown != target) {
                        candidate.plainText = target;
                        candidate.text = std::move(shown);
                    } else {
                        candidate.text = target;
                    }
                } else {
                    candidate.text = target;
                }
                out.push_back(std::move(candidate));
                return true;
            }
        }
        scratch_->clear();
        if (!scratch_->type(variant)) {
            continue;
        }
        const auto &results = scratch_->candidates();
        for (std::size_t i = 0;
             i < results.size() && i < kPerVariantCandidates; ++i) {
            std::string text = results[i].toString();
            if (text.empty()) {
                continue;
            }
            // 去重键是「文本 + 音节位置」：同一段拼音上第一次出现的那条留下。
            const std::string key =
                text + "\x1f" + std::to_string(sentenceEnd(results[i]));
            if (keySeen.contains(key) || textSeen.contains(text)) {
                continue;
            }
            keySeen.insert(key);
            textSeen.insert(text);
            Candidate candidate;
            candidate.correction = false;
            candidate.sentence = results[i].size() > 1;
            candidate.rule = "fuzzy";
            candidate.source = keys_;
            candidate.badge = "模糊";
            candidate.fuzzy = true;
            if (annotate) {
                std::string shown = annotateFuzzy(text, decodeKeys, variant);
                if (shown != text) {
                    candidate.plainText = text;
                    candidate.text = std::move(shown);
                } else {
                    candidate.text = std::move(text);
                }
            } else {
                candidate.text = std::move(text);
            }
            out.push_back(std::move(candidate));
            return true;
        }
    }
    return false;
}

const std::vector<Candidate> &PinyinSession::candidates() const {
    if (context_) {
        // 停顿满 2 秒放模糊候选；常错提示同样 2 秒，各按各的阈值。
        maybeRevealFuzzyOnPause();
        maybeRevealTypoFixOnPause();
    }
    if (!context_) {
        cache_.clear();
        base_.clear();
        originIndex_.clear();
        ranked_.clear();
        contextEligible_.clear();
        phraseCount_ = 0;
        recall_.clear();
        recallScore_.clear();
        recallRoute_.clear();
        cacheValid_ = true;
        return cache_;
    }
    if (!cacheValid_) {
        if (longIncrementActive() && longIncrementRebuild()) {
            return cache_;
        }
        cache_.clear();
        base_.clear();
        originIndex_.clear();
        ranked_.clear();
        variants_.clear();
        phraseCount_ = 0;
        recall_.clear();
        recallScore_.clear();
        // 单键缺失回捞里不进第 3 名的目标，整表排完接最末尾。
        std::vector<Candidate> missingTail;
        // 这里往下到 rerank() 之前都按新缓冲重建，见 cacheValid_ 的置位。

        // 双拼时原始键要还原成音节串再交给 libime；未配置双拼时
        // decodeKeys 就是 keys_，下面每一处都退化成旧行为。
        const std::string decodeKeys = converts() ? converted_ : keys_;

        // 合法串不修；只有不合法或命中敲错表才进修键。
        if (corrector_ && decodeKeys.size() <= kMaxRepairableKeys &&
            corrector_->shouldRepair(decodeKeys)) {
            for (const auto &variant : corrector_->variants(decodeKeys)) {
                variants_.push_back(variant);
                if (variants_.size() >= kMaxDecodedVariants) {
                    break;
                }
            }
        }
        std::unordered_set<std::string> seen;
        // 解析类召回解出同一条文本时，把它标成纠错候选，与尾部召回一致。
        // 混输条目本身就是直出文本，不补纠错标记，规则也不改。
        const auto markCorrection = [this](const std::string &text,
                                           const std::string &rule) {
            for (auto &existing : cache_) {
                if (existing.text != text) {
                    continue;
                }
                if (existing.rule == "mixed") {
                    break;
                }
                existing.correction = true;
                existing.rule = rule;
                break;
            }
        };
        double correctionTop = 0.0;
        bool hasCorrectionTop = false;
        // 修正串候选按名次轮转落位，不按串分块。
        // 分块时第二个修正串的头一条要排在首串五条之后，目标明明排在
        // 第二串第 1 条，名次却被压到第 6。轮转让各串的同名次并列，
        // 串内次序原样保留；不挑串、不看字，任何串走同一条。
        // 串与串之间按首条候选的句子分排先后：首条分高的串更贴原意，
        // 轮转时先给它名额。只比串的首条分，不看键、不看字。
        struct VariantBlock {
            std::vector<Candidate> candidates;
            double topScore = 0.0;
        };
        std::vector<VariantBlock> variantCands;
        variantCands.reserve(variants_.size());
        for (const auto &variant : variants_) {
            std::vector<Candidate> decoded;
            double topScore = 0.0;
            decodeInto(variant.keys, true, ruleName(variant.rule), decoded,
                       &topScore, true, nullptr, kPerVariantCandidates);
            if (decoded.empty()) {
                continue;
            }
            if (!hasCorrectionTop || topScore > correctionTop) {
                correctionTop = topScore;
                hasCorrectionTop = true;
            }
            variantCands.push_back({std::move(decoded), topScore});
        }
        std::stable_sort(variantCands.begin(), variantCands.end(),
                         [](const VariantBlock &a, const VariantBlock &b) {
                             return a.topScore > b.topScore;
                         });
        for (std::size_t rank = 0; rank < kPerVariantCandidates; ++rank) {
            for (auto &block : variantCands) {
                auto &decoded = block.candidates;
                if (rank >= decoded.size()) {
                    continue;
                }
                if (!seen.insert(decoded[rank].text).second) {
                    continue;
                }
                cache_.push_back(std::move(decoded[rank]));
                originIndex_.push_back(kCorrectionItem);
            }
        }

        // 原始串候选接在后面，按文本去重。
        const auto &results = context_->candidates();
        if (!results.empty()) {
            recordLongEntry(keys_, results.front());
        }
        // 换位补读：整个键串只差相邻两位的顺序（jiek→jike、
        // jdie→jide、laingji→liangji），换位后正好整串切得成音节。
        // 只认两种触发：原串不是合法全拼、且首条读音比按键多两个字母以上
        // （接口 jie'kou 之于 jiek）；或合法全拼但首条带着裸鼻音音节
        // （laingji 被切成 lai+ng+ji）。原串首条仍是第 1 条。
        // 插件与回放总是挂着全局权重钩子（学习器没开时回调返回 0，
        // 但 `hasGlobalLookup()` 仍为真），所以这段不能按钩子开关。
        // 末尾补全的读法另起一段，见下。
        std::vector<std::string> swapReadings;
        std::vector<std::string> swapKeys;
        if (!results.empty() &&
            decodeKeys.size() >= kMinSegmentKeys &&
            decodeKeys.size() <= kMaxRepairableKeys &&
            keys_.find(kKeySeparator) == std::string::npos &&
            !hasSystemAbbrev(abbrevIndex_, keys_)) {
            bool swapWorth = false;
            if (!Corrector::isValidPinyin(decodeKeys)) {
                swapWorth =
                    topSpellExcess(results[0], decodeKeys) >= kSwapMinExcess;
            } else {
                for (const auto &syllable :
                     splitPinyin(candidateFullPinyinAt(*context_, 0))) {
                    if (syllable == "ng") {
                        swapWorth = true;
                        break;
                    }
                }
            }
            if (swapWorth) {
                // 相邻换位：每串最多试 8 次，优先双字母韵母与 zh/ch/sh。
                swapKeys = Corrector::transpositions(
                    decodeKeys, kTransposeMaxAttempts);
                for (const auto &swapped : swapKeys) {
                    if (swapReadings.size() >= kSwapMaxReadings) {
                        break;
                    }
                    if (!Corrector::isValidPinyin(swapped)) {
                        continue;
                    }
                    if (std::find(swapReadings.begin(), swapReadings.end(),
                                  swapped) == swapReadings.end()) {
                        swapReadings.push_back(swapped);
                    }
                }
            }
        }
        // 末尾补全的换位读法：挂上全局权重钩子的会话里也要跑。插件与回放
        // 总是挂着钩子，钩子只是没数据时 `hasGlobalLookup()` 仍为真，
        // 把补全一起挡掉，真机上整段换位补读等于不存在。
        // 触发与原串门一致（不是合法全拼、且首条比按键多两个字母以上），
        // 只认「换位后严格切分不过、只差末尾半个音节」的读法。
        if (!results.empty() &&
            decodeKeys.size() >= kMinSegmentKeys &&
            decodeKeys.size() <= kMaxRepairableKeys &&
            keys_.find(kKeySeparator) == std::string::npos &&
            !hasSystemAbbrev(abbrevIndex_, keys_) &&
            !Corrector::isValidPinyin(decodeKeys) &&
            topSpellExcess(results[0], decodeKeys) >= kSwapMinExcess) {
            if (swapKeys.empty()) {
                swapKeys = Corrector::transpositions(
                    decodeKeys, kTransposeMaxAttempts);
            }
            for (const auto &swapped : swapKeys) {
                if (swapReadings.size() >= kSwapMaxReadings) {
                    break;
                }
                // 换位后整串严格切得开：插件口径下原落位不跑，这一条
                // 是唯一入口。换位读法要自己拿整句分说话——解出的首条
                // 必须高过原串首条，否则只是换个写法的噪声（`hello`
                // 换出的读法分更低）。落位交给落位段的单字碎片通道。
                if (Corrector::isValidPinyin(swapped)) {
                    std::vector<Candidate> probe;
                    double top = 0.0;
                    decodeInto(swapped, true, ruleName(CorrectionRule::Swap),
                               probe, &top, false, nullptr, 1);
                    if (probe.empty() ||
                        top <= static_cast<double>(results[0].score())) {
                        continue;
                    }
                    if (std::find(swapReadings.begin(), swapReadings.end(),
                                  swapped) == swapReadings.end()) {
                        swapReadings.push_back(swapped);
                    }
                    continue;
                }
                if (!Corrector::completesTruncatedSyllable(swapped)) {
                    continue;
                }
                std::vector<Candidate> probe;
                double top = 0.0;
                decodeInto(swapped, true, ruleName(CorrectionRule::Swap), probe,
                           &top, false, nullptr, 1);
                if (probe.empty() ||
                    top <= static_cast<double>(results[0].score()) +
                               kSwapCompleteAdmit) {
                    continue;
                }
                if (std::find(swapReadings.begin(), swapReadings.end(),
                              swapped) == swapReadings.end()) {
                    swapReadings.push_back(swapped);
                }
            }
        }
        // 规则修正只是猜测。原串自己的解码离修正结果不远时，按简拼处理，
        // 不拿修正候选把它挤下去；敲错表命中的显式修复不受此限。
        const bool explicitTypo =
            !variants_.empty() && variants_.front().rule == CorrectionRule::Typo;
        if (!explicitTypo && hasCorrectionTop && !results.empty() &&
            correctionTop < static_cast<double>(results[0].score()) +
                                kCorrectionMargin) {
            cache_.clear();
            originIndex_.clear();
            seen.clear();
            variants_.clear();
        }
        // 换位补全的规则首条：拼法严格切分不过、只差末尾半个音节，
        // 但整词分明显压过原串首条（`tognc` → `tongc` → 通常）。这条读法
        // 不是严格全拼，上面清表按修正串分判、碰不到它，要靠解码器自己的
        // 整词分裁决。落位只在这里给一次：先记下来，落位段里和普通换位
        // 读法一样按整句分排序，再补一次「顶到最前」，第 1 条就是它。
        // 原串首条是碎片（`tognc` 的同音逐字串）时，整词分就是证据。
        // 严格切分能过的换位串仍走原落位，不抢第 1。
        std::vector<Candidate> swapTop;
        if (!swapReadings.empty() && !results.empty() &&
            !Corrector::isValidPinyin(swapReadings.front())) {
            const std::string &reading = swapReadings.front();
            double top = 0.0;
            decodeInto(reading, true, ruleName(CorrectionRule::Swap), swapTop,
                       &top, false, nullptr, 1);
            if (swapTop.empty() ||
                top <= static_cast<double>(results[0].score()) +
                           kSwapCompleteAdmit ||
                !seen.insert(swapTop.front().text).second) {
                swapTop.clear();
            }
        }
        // 混输：整串切不出音节、且不是显式敲错表 / 简拼时，先算一次切分。
        // 纯拼音串在前面已经走完旧路径，这里不多一个分支。
        // 判定先于纠错：`vim`、`npm` 不许被`Corrector` 改成 `bim`、`nm` 抢走第 1。
        bool mixedHit = false;
        MixedSplit mixed;
        if (!Corrector::isValidPinyin(decodeKeys) &&
            keys_.find(kKeySeparator) == std::string::npos &&
            !(corrector_ != nullptr && corrector_->isExplicitTypo(keys_)) &&
            !hasSystemAbbrev(abbrevIndex_, keys_) &&
            mixedSplit(decodeKeys, mixed)) {
            mixedHit = true;
        }
        // 无效串且不是缩写：切分与宽松两路先落位，原串的逐字碎片退到后面。
        // 合法串、缩写串（abbrevIndex_ 命中）、带分隔符的串一个字节不变。
        // 混输命中不参与这条判定：让位与否只由 mixedHit 自己的落位决定，
        // 这里回到本来的条件。
        bool frontLoad =
            corrector_ != nullptr &&
            !Corrector::isValidPinyin(decodeKeys) &&
            decodeKeys.size() >= kMinSegmentKeys &&
            decodeKeys.size() <= kMaxRepairableKeys &&
            keys_.find(kKeySeparator) == std::string::npos &&
            !hasSystemAbbrev(abbrevIndex_, keys_);
        if (frontLoad) {
            // 先收切分组。切分给不出整句时（bbbvv 这类），两路都按旧法子
            // 接末尾，列表与关闭纠错时逐条一致。
            appendSegmentCandidates(decodeKeys, true);
            frontLoad = !recall_.empty();
        }
        if (frontLoad) {
            appendLooseCandidates(decodeKeys, true);
            ranked_.clear();
        }
        // 单音节合法全拼放宽原始串上限，其余串照旧。
        const bool singleSyllable =
            decodeKeys.find(kKeySeparator) == std::string::npos &&
            syllableCount(decodeKeys) == 1;
        const std::size_t originLimit =
            singleSyllable ? kMaxSingleSyllableCandidates : kMaxCandidates;
        // 原始串照旧占满 originLimit；修正串的名额是额外加的。
        // 前置时已经占掉的位置算在同一份名额里，总量仍是 originLimit。
        const std::size_t room =
            cache_.size() < originLimit ? originLimit - cache_.size() : 0;
        std::size_t added = 0;
        const std::size_t originBegin = cache_.size();
        for (std::size_t i = 0; i < results.size() && added < room; ++i) {
            std::string text = results[i].toString();
            if (!seen.insert(text).second) {
                continue;
            }
            cache_.push_back(Candidate{std::move(text),
                                       hasCorrection(results[i]),
                                       results[i].size() > 1, "", keys_, {}});
            originIndex_.push_back(i);
            ++added;
        }
        // 串尾漏 g：用补 g 的串再解一遍，只收首条。并入前先比句子分：
        // 低于门槛就整条不进，原串候选一条不动。能进时它的分数已高过
        // 原串首条（也就是原串最高分），所以排在原串候选段最前，
        // 位置由同一把尺子（libime 句子分）决定，之后 rerank() 对
        // 合并后的列表统一给位置分。
        if (hasCodaGap(decodeKeys) && !results.empty()) {
            std::string codaKeys;
            normalizeCodaG(std::string(decodeKeys), codaKeys);
            std::vector<Candidate> decoded;
            std::vector<float> decodedScores;
            decodeInto(codaKeys, true, "", decoded, nullptr, true,
                       &decodedScores);
            std::size_t pick = decoded.size();
            for (std::size_t i = 0;
                 i < decoded.size() && i < kCodaCandidates; ++i) {
                // 只查不登记：门槛不过时这条文本仍留给后面的
                // 学过目标与上下文补词。
                if (seen.count(decoded[i].text) == 0) {
                    pick = i;
                    break;
                }
            }
            if (pick < decoded.size()) {
                // 学习按用户实际敲的串记，不按补出来的串记。
                decoded[pick].source = keys_;
            }
            if (pick < decoded.size() &&
                results[0].score() < decodedScores[pick]) {
                // 原串首条读音比按键长（凑出来的），补 g 就是漏键补全，
                // 只要补后侧更好就并入；原串读音与按键等长的，要求补后侧
                // 明显领先才并入，免得把读得通的合法串首条顶掉。
                const bool leaky =
                    topPartiallyConsumes(results[0], decodeKeys);
                const bool single = utf8CharCount(decoded[pick].text) == 1;
                const bool ahead =
                    decodedScores[pick] >
                    results[0].score() +
                        static_cast<float>(single ? kCodaLeadSingle
                                                  : kCodaLead);
                if (leaky || ahead) {
                    seen.insert(decoded[pick].text);
                    cache_.insert(
                        cache_.begin() +
                            static_cast<std::ptrdiff_t>(originBegin),
                        std::move(decoded[pick]));
                    originIndex_.insert(
                        originIndex_.begin() +
                            static_cast<std::ptrdiff_t>(originBegin),
                        kCorrectionItem);
                }
            }
        }
        // 双拼还原成功、且原始键本身切不出音节时，另按全拼再解一遍：
        // 简拼 wj、bjdx 这类首字母串只有在全拼缓冲区里才有候选。
        // 原始键是合法全拼的不补，免得两套解读混在一起。
        if (decodeKeys != keys_ && !keys_.empty() &&
            !Corrector::isValidPinyin(keys_)) {
            // 单独解到临时表：decodeInto 的名额是给原始串的，原始串已经占满。
            std::vector<Candidate> decoded;
            decodeInto(keys_, false, "", decoded, nullptr, false);
            std::vector<Candidate> abbrev;
            std::vector<std::size_t> abbrevOrigin;
            for (auto &candidate : decoded) {
                if (!seen.insert(candidate.text).second) {
                    continue;
                }
                abbrev.push_back(std::move(candidate));
                abbrevOrigin.push_back(kCorrectionItem);
            }
            cache_.insert(cache_.end(), abbrev.begin(), abbrev.end());
            originIndex_.insert(originIndex_.end(), abbrevOrigin.begin(),
                                abbrevOrigin.end());
        }
        // 整串切不出音节时，把裸串原样垫在最后：用户打的可能就是英文或
        // 自造缩写，词库给不出这个串，硬解码只会给出同音汉字。
        // 尾部提升在 rerank() 里做，不在这里改基础顺序。
        // 带分隔符的串不垫：撇号只是音节边界，选中它会把它写进应用。
        if (!decodeKeys.empty() && !Corrector::isValidPinyin(decodeKeys) &&
            keys_.find(kKeySeparator) == std::string::npos &&
            seen.insert(keys_).second) {
            cache_.push_back(Candidate{keys_, false, false, "", keys_, {}});
            originIndex_.push_back(kCorrectionItem);
        }

        // 模糊音：对 decodeKeys 逐个展开等价写法，模糊组整组接在精确组之后。
        // 双拼时 decodeKeys 是还原串，模糊展开因此落在音节上。
        // 精确组已经占满原上限时也要让模糊组进来，上限按 1.5 倍放宽。
        std::unordered_set<std::string> positionSeen;
        for (std::size_t i = 0; i < cache_.size(); ++i) {
            const std::size_t origin = originIndex_[i];
            const std::size_t position =
                origin < results.size() ? sentenceEnd(results[origin])
                                        : decodeKeys.size();
            positionSeen.insert(cache_[i].text + "\x1f" +
                                std::to_string(position));
        }
        const bool fuzzyNow = fuzzyActiveNow();
        if (fuzzyNow) {
            const auto variants = expand(decodeKeys, fuzzy_);
            // 延迟模式触发的模糊候选带正确拼音标注；关掉延迟时保留
            // 旧的立即追加写法（纯文本）。只留一条最合适的。
            decodeFuzzy(variants, decodeKeys, seen, positionSeen, cache_,
                        fuzzyDelay_);
            originIndex_.resize(cache_.size(), kCorrectionItem);
        }

        // 权重表里学过、这一轮 libime 没给出的目标，补进候选头部。
        // 来源只认当前生效的权重表；没有钩子或表里没有就什么都不加。
        // 落位在首条之后：学过不等于默认，第 1 条留给解码原序；
        // 累计够次数的目标由全局提位再往前挪。
        if (globalTargets_ && !keys_.empty()) {
            std::vector<Candidate> learned;
            std::vector<std::size_t> learnedOrigin;
            for (const auto &target : globalTargets_(keys_)) {
                if (target.empty() || !seen.insert(target).second) {
                    continue;
                }
                learned.push_back(
                    Candidate{target, false, false, "", keys_, {}});
                learnedOrigin.push_back(kCorrectionItem);
            }
            if (!learned.empty()) {
                const std::size_t at = learnedInsertPosition(cache_.size());
                cache_.insert(cache_.begin() + static_cast<std::ptrdiff_t>(at),
                              learned.begin(), learned.end());
                originIndex_.insert(
                    originIndex_.begin() + static_cast<std::ptrdiff_t>(at),
                    learnedOrigin.begin(), learnedOrigin.end());
            }
        }
        // 上下文补词：简拼下语言模型常给不出目标，按上文预测补进来。
        injectContext(decodeKeys, seen);
        // 本会话刚拼出的整串：全局权重可能还没写回，同串输入先把整串补上。
        // 排序器已经给它打了置顶，候选在不在列表里决定第一条是不是它。
        if (learning_) {
            const auto assembled = assembledTargets_.find(keys_);
            if (assembled != assembledTargets_.end() &&
                !assembled->second.empty() &&
                seen.insert(assembled->second).second) {
                cache_.insert(cache_.begin(),
                              Candidate{assembled->second, false, false, "",
                                        keys_, {}});
                originIndex_.insert(originIndex_.begin(), kCorrectionItem);
            }
        }
        // 修正候选加上原始串可能超过总上限，截断。模糊候选真的进来时
        // 上限放宽 1.5 倍；单音节取放宽后的 160 与模糊上限的较大者。
        const std::size_t baseLimit =
            fuzzyNow ? kMaxFuzzyCandidates : kMaxTotalCandidates;
        const std::size_t limit =
            singleSyllable
                ? std::max(kMaxSingleSyllableCandidates, baseLimit)
                : baseLimit;
        if (cache_.size() > limit) {
            cache_.resize(limit);
            originIndex_.resize(limit);
        }
        // 解析类召回落到最前：无效串按原样解得的多是逐字碎片，
        // 切分与宽解给出的整句更可能是本意。两路各取前几名，
        // 名额分开算，一路的高分条目不会把另一路的整句挤掉。
        std::vector<Candidate> front;
        std::vector<std::size_t> frontOrigin;
        if (frontLoad && !recall_.empty()) {
            std::size_t segTaken = 0;
            std::size_t looseTaken = 0;
            std::size_t segScanned = 0;
            std::size_t looseScanned = 0;
            for (std::size_t i = 0; i < recall_.size(); ++i) {
                // 切法宽解组（route 2）只接末尾，不占前置名额。
                if (recallRoute_[i] == 2) {
                    continue;
                }
                const bool fromLoose = recallRoute_[i] != 0;
                // 前置只看每路前 kFrontScanPerRoute 条：收集放宽到整份
                // n-best 后，靠后的条目仍不参与前置，与 main 的落位一致。
                std::size_t &scanned = fromLoose ? looseScanned : segScanned;
                if (scanned >= kFrontScanPerRoute) {
                    continue;
                }
                ++scanned;
                const std::size_t taken = fromLoose ? looseTaken : segTaken;
                if (taken >= kFrontMaxPerRoute) {
                    continue;
                }
                if (recall_[i].text.empty()) {
                    continue;
                }
                if (!seen.insert(recall_[i].text).second) {
                    // 原串已经解出同一条文本：标成纠错，与尾部召回的写法一致。
                    markCorrection(recall_[i].text, recall_[i].rule);
                    continue;
                }
                if (fromLoose) {
                    ++looseTaken;
                } else {
                    ++segTaken;
                }
                front.push_back(std::move(recall_[i]));
                frontOrigin.push_back(kCorrectionItem);
            }
        }
        if (!front.empty()) {
            // 原串首条占第 1，召回条目排第 2 名起：碎片原样解码的首条
            // 常常就是逐字拼出来的那串，先让召回占住第 2、3 名。
            const std::size_t at = std::min(cache_.size(), originBegin + 1);
            cache_.insert(cache_.begin() + static_cast<std::ptrdiff_t>(at),
                          front.begin(), front.end());
            originIndex_.insert(
                originIndex_.begin() + static_cast<std::ptrdiff_t>(at),
                frontOrigin.begin(), frontOrigin.end());
        }
        // 换位补读落位：换位读法的候选只顶掉原串里的解码碎片。
        if (!swapReadings.empty()) {
            // 换位读法按自己的首条整句分排序：分高的读法先占名额。
            // 同一个键串常常能互换出好几条，越像整句的越可能是本意。
            struct SwapBlock {
                std::vector<Candidate> candidates;
                double top = 0.0;
            };
            std::vector<SwapBlock> blocks;
            blocks.reserve(swapReadings.size());
            for (const auto &reading : swapReadings) {
                SwapBlock block;
                decodeInto(reading, true, ruleName(CorrectionRule::Swap),
                           block.candidates, &block.top, true, nullptr,
                           kSwapPerReading);
                blocks.push_back(std::move(block));
            }
            std::stable_sort(blocks.begin(), blocks.end(),
                             [](const SwapBlock &a, const SwapBlock &b) {
                                 return a.top > b.top;
                             });
            std::vector<Candidate> fresh;
            for (auto &block : blocks) {
                for (auto &candidate : block.candidates) {
                    // 换位串是合法全拼，解出的读法能正常吃完它；空文本
                    // 与重复的跳过。
                    if (candidate.text.empty() ||
                        !seen.insert(candidate.text).second) {
                        continue;
                    }
                    fresh.push_back(std::move(candidate));
                }
            }
            // 换名额：只顶掉原串第 2 条起的解码碎片，列表长度不变，
            // 已有候选的名次也不变。碎片只指两种：
            //   1. 容错切分造出来的串（jiek 的「饥饿可」）；
            //   2. 原串自己逐字解码出的单字（laingji 的「来」「赖」）。
            // 原串解码出的多字词条一条不动，学习补进来的目标也不动：
            // 换位候选只能占碎片槽，原串已有的词不会因换位补读消失或降位。
            const bool ngTop = Corrector::isValidPinyin(decodeKeys);
            std::size_t placed = 0;
            const auto place = [&](bool singleChar) {
                for (std::size_t at = cache_.empty() ? 0 : 1;
                     at < cache_.size() && placed < fresh.size() &&
                     placed < kSwapMaxPlaced;
                     ++at) {
                    // 碎片槽必须是原串解码出来的：`ngTop` 只打开逐字碎片，
                    // 不能把原串解码出的整词格子一起让出去；学习补入的
                    // 目标（originIndex_ 为 kCorrectionItem）也不是碎片。
                    const bool decodedOrigin =
                        originIndex_[at] < results.size();
                    const bool fragment =
                        cache_[at].rule == ruleName(CorrectionRule::Segment) ||
                        (decodedOrigin && (ngTop || singleChar) &&
                         utf8CharCount(cache_[at].text) == 1);
                    if (!fragment) {
                        continue;
                    }
                    cache_[at] = std::move(fresh[placed]);
                    originIndex_[at] = kCorrectionItem;
                    ++placed;
                }
            };
            place(false);
            // 两种槽位都没有时（切分被首部缺键门挡空），退一步顶掉单字
            // 碎片，但只在换位读法的整句分高过原串首条时：换位是本意时
            // 它本来就该读得更顺，换位只是噪声时读法分反而更低。
            // 多字词条仍不动，换位候选只占单字格。
            if (placed == 0 && !blocks.empty() && !results.empty() &&
                blocks.front().top > static_cast<double>(results[0].score())) {
                place(true);
            }
        }
        // 换位补全的首条顶到第 1：只在上面已经判定「整词分压过原串首条」
        // 时才有 swapTop，候选只此一条。原串首条与其它候选各让一位，
        // 后面混输落位会把原串回声接走（让位）或补回第 1（不让位）。
        if (!swapTop.empty()) {
            cache_.insert(cache_.begin(), std::move(swapTop.front()));
            originIndex_.insert(originIndex_.begin(), kCorrectionItem);
        }
        // 简拼学习词形前置：该键下够格、且候选表里还没有的学习目标，
        // 补进解码段最前。落位在 rerank() 之前：重打置顶、撤销抑制与
        // 上下文都在排序器里统一调序，这里不硬钉第 1 条。
        // 键窗口与尾部补档同一口径。
        if (abbrevIndex_ != nullptr &&
            keys_.size() >= kMinAbbrevKeys &&
            keys_.size() <= kMaxLearnedAbbrevKeys &&
            keys_.find(kKeySeparator) == std::string::npos &&
            !Corrector::isValidPinyin(keys_)) {
            const auto forms = abbrevIndex_->find(keys_);
            if (forms != abbrevIndex_->end()) {
                // 前置落位：按 (来源档, 权重) 取第一条候选表里没有的。
                // 表里已有的词看得见（重打置顶 / 抑制 / 上下文已在排序器
                // 里给它排了位），不占插入名额；否则一条已解码的高权重词
                // 会把跨表示授过权的低频词一直挡住。
                const AbbrevForm *pick = nullptr;
                for (const auto &form : forms->second) {
                    if (!form.learned || !form.promote ||
                        seen.contains(form.text)) {
                        continue;
                    }
                    if (pick == nullptr || form.rank > pick->rank ||
                        (form.rank == pick->rank && form.prob > pick->prob)) {
                        pick = &form;
                    }
                }
                if (pick != nullptr) {
                    cache_.insert(cache_.begin(),
                                  Candidate{pick->text, false, false, "",
                                            keys_, {}});
                    originIndex_.insert(originIndex_.begin(), kCorrectionItem);
                    seen.insert(pick->text);
                }
            }
        }
        // 混输文本与已有候选同名时只留混合那条：裸串 / 解码碎片不再重复。
        // 默认配置学习关着，ranked_ 为空，剔除只按 cache_ / originIndex_，
        // 不依赖得分表长度。
        if (mixedHit) {
            // 混输让位：首条已是中文、且来自整串解码 / 换位补读 / 容错切分时，
            // 混合条目不占第 1，接在整表末尾。整串解码分太低的是硬凑的
            // 碎片（`hello` → 和来咯），纠错邻键（`vim` 的「避免」）也不是
            // 整串结果，这两类不让位，混合照旧第 1。
            bool yieldFirst = false;
            // 整串英文（`issue`、`antruly`）：整串就是用户要的英文，
            // 换位补读凑出的中文不让位，混合条目照旧第 1。
            const bool wholeEnglish =
                mixed.text.size() == keys_.size() && isAsciiWord(mixed.text);
            if (!cache_.empty() && !isAsciiWord(cache_.front().text)) {
                const std::size_t frontOrigin = originIndex_.front();
                if (frontOrigin < results.size()) {
                    // 整串解码给出的中文条目：句子分够高才算本意。
                    yieldFirst =
                        results[frontOrigin].score() > kMixedHoldScore;
                } else if (cache_.front().rule ==
                           ruleName(CorrectionRule::Swap)) {
                    // 换位补读换到整词（`jeiduan` → 阶段）。末尾补全的
                    // 换位串（`tognc` → 通常）严格切分不过：源串不是合法
                    // 全拼，说明它是靠整词分补出来的读法，用户要的不是
                    // 原样英文回声，照样让位。整串英文（`issue` → sisue）
                    // 源串是合法全拼，仍按整串英文处理，混合留第 1。
                    const bool completed =
                        !Corrector::isValidPinyin(cache_.front().source);
                    yieldFirst = !wholeEnglish || completed;
                } else if (cache_.front().rule ==
                           ruleName(CorrectionRule::Segment)) {
                    // 容错切分给出的整句（`zhidign` → 制定）。
                    yieldFirst = !wholeEnglish;
                }
            }
            std::vector<Candidate> kept;
            std::vector<std::size_t> keptOrigin;
            kept.reserve(cache_.size() + 1);
            keptOrigin.reserve(cache_.size() + 1);
            for (std::size_t i = 0; i < cache_.size(); ++i) {
                if (cache_[i].text == mixed.text) {
                    continue;
                }
                kept.push_back(std::move(cache_[i]));
                keptOrigin.push_back(originIndex_[i]);
            }
            // 混合条目默认第 1 条：纠错 / 模糊通道只排在它后面。
            // 让位时接在整表末尾：不改任何已有中文候选的名次；
            // rule 仍是 mixed，选中直接上屏。
            // 学习关着时 rerank() 直接返回，顺序就是这里排好的。
            Candidate entry{mixed.text, false, utf8CharCount(mixed.text) > 1,
                            "mixed", keys_, {}};
            if (yieldFirst) {
                kept.push_back(std::move(entry));
                keptOrigin.push_back(kCorrectionItem);
            } else {
                kept.insert(kept.begin(), std::move(entry));
                keptOrigin.insert(keptOrigin.begin(), kCorrectionItem);
            }
            cache_ = std::move(kept);
            originIndex_ = std::move(keptOrigin);
            seen.insert(mixed.text);
        }
        base_ = cache_;
        rerank();
        // 单键缺失回捞：漏掉一个键时，目标读音恰好比按键多一个字母
        // （su'ca → su'cai、qun'ju → quan'ju）。逐位插一个字母再解，
        // 只收整句分高过原串首条的目标；同一个串只找一次。
        // 首条落第 2 名，其余接列表末尾，合法切分自己的头部一条不动。
        if (corrector_ != nullptr && decodeKeys == keys_ &&
            decodeKeys.size() >= kMinMissingKeyKeys &&
            decodeKeys.size() <= kMaxRepairableKeys &&
            keys_.find(kKeySeparator) == std::string::npos &&
            !hasSystemAbbrev(abbrevIndex_, keys_) && !results.empty()) {
            const auto missing =
                missingKeyTargets(decodeKeys, results[0].score());
            if (!missing.empty()) {
                const bool scoresAligned = ranked_.size() == cache_.size();
                // 已经有学习数据通道（全局目标钩子）时，整批只接末尾，
                // 一条既有名次都不动；冷启动与探针的会话没有这个钩子，
                // 首条进第 2 名，用户第一眼能看见。
                // 首段裸声母的整词回捞例外：一个插入串会给出好几条读法，
                // 目标未必是解码首条（`bdin` 的首条是「必定」，「绑定」在
                // 第二条）。整组前 kPerMissingKeyCandidate 条一起放在插入
                // 位，否则目标会跟着其余各条落到列表末尾。条数仍受同一个
                // 上限与 kMaxMissingKeyTargets 约束。
                const bool bareInitial = isBareInitialRepair(decodeKeys);
                std::vector<Candidate> fresh;
                for (const auto &hit : missing) {
                    if (hit.text.empty() || !seen.insert(hit.text).second) {
                        continue;
                    }
                    fresh.push_back(
                        Candidate{hit.text, true, utf8CharCount(hit.text) > 1,
                                  ruleName(CorrectionRule::Insert), keys_, {}});
                }
                const std::size_t frontCount =
                    globalTargets_ ? 0
                    : bareInitial
                        ? std::min(kPerMissingKeyCandidate, fresh.size())
                        : 1;
                const std::size_t frontTake =
                    std::min<std::size_t>(frontCount, fresh.size());
                if (frontTake > 0) {
                    // 首条插在第 2 名；第 1 条不动。
                    const std::size_t at = std::min<std::size_t>(
                        kMissingKeyPosition, cache_.size());
                    cache_.insert(
                        cache_.begin() + static_cast<std::ptrdiff_t>(at),
                        std::make_move_iterator(fresh.begin()),
                        std::make_move_iterator(fresh.begin() +
                                                static_cast<std::ptrdiff_t>(
                                                    frontTake)));
                    originIndex_.insert(
                        originIndex_.begin() + static_cast<std::ptrdiff_t>(at),
                        frontTake, kCorrectionItem);
                    if (scoresAligned) {
                        RankedIndex score;
                        score.baseIndex = kCorrectionItem;
                        ranked_.insert(
                            ranked_.begin() + static_cast<std::ptrdiff_t>(at),
                            frontTake, score);
                    }
                }
                for (std::size_t i = frontTake; i < fresh.size(); ++i) {
                    missingTail.push_back(std::move(fresh[i]));
                }
            }
        }
        // 学习召回：当前串解不出、但学习表里与它只差一位（多打、漏打、
        // 敲错、相邻换位）的 pattern 学到过目标时，把这些目标补进头部。
        // 本串自己在表里有目标、或是合法全拼时整批落第 5 名，前 4 条不动；
        // 本串既没学过目标、又不是合法全拼时，召回是唯一的学习证据，
        // 权重最高的一条提前到第 3 名，第 1、2 条仍是解码原序。
        if (corrector_ && !decodeKeys.empty() &&
            keys_.find(kKeySeparator) == std::string::npos) {
            std::vector<Candidate> learnedNear;
            std::vector<std::size_t> learnedNearOrigin;
            std::vector<RankedIndex> learnedNearScores;
            for (const auto &target :
                 corrector_->learnedTargetsNear(decodeKeys,
                                                kMaxLearnedNearTargets)) {
                if (target.empty() ||
                    std::any_of(cache_.begin(), cache_.end(),
                                [&target](const Candidate &existing) {
                                    return existing.text == target;
                                })) {
                    continue;
                }
                learnedNear.push_back(
                    Candidate{target, false, false, "", keys_, {}});
                learnedNearOrigin.push_back(kCorrectionItem);
                // 占位分与简拼补档同一写法：不参与打分，只保持同序同长。
                RankedIndex score;
                score.baseIndex = kCorrectionItem;
                learnedNearScores.push_back(score);
            }
            if (!learnedNear.empty()) {
                // 学习关着时 rerank() 没跑，ranked_ 是空表；这时只补候选，
                // 不补得分占位，保持「ranked_ 要么为空、要么与列表同序同长」。
                const bool scoresAligned = ranked_.size() == cache_.size();
                // 本串在权重表里没有目标、且不是合法全拼时，召回里权重最高的
                // 那一条是唯一的学习证据，提前到第 3 名；同批其余目标仍是猜测，
                // 接在第 5 名。表里已有本串目标或是合法全拼时整批都接第 5 名，
                // 不越过解码器认出的头部。
                const bool unseen =
                    !corrector_->hasLearnedTargets(decodeKeys) &&
                    !Corrector::isValidPinyin(decodeKeys);
                const std::size_t firstPosition =
                    unseen ? kLearnedNearInsertPositionUnseen
                           : kLearnedNearInsertPosition;
                const std::size_t firstCount =
                    unseen ? 1 : learnedNear.size();
                const std::size_t at = std::min<std::size_t>(
                    firstPosition, cache_.size());
                cache_.insert(cache_.begin() + static_cast<std::ptrdiff_t>(at),
                              learnedNear.begin(),
                              learnedNear.begin() +
                                  static_cast<std::ptrdiff_t>(firstCount));
                originIndex_.insert(
                    originIndex_.begin() + static_cast<std::ptrdiff_t>(at),
                    learnedNearOrigin.begin(),
                    learnedNearOrigin.begin() +
                        static_cast<std::ptrdiff_t>(firstCount));
                if (scoresAligned) {
                    ranked_.insert(
                        ranked_.begin() + static_cast<std::ptrdiff_t>(at),
                        learnedNearScores.begin(),
                        learnedNearScores.begin() +
                            static_cast<std::ptrdiff_t>(firstCount));
                }
                const std::size_t rest = learnedNear.size() - firstCount;
                if (rest > 0) {
                    const std::size_t deep = std::min<std::size_t>(
                        kLearnedNearInsertPosition, cache_.size());
                    cache_.insert(
                        cache_.begin() + static_cast<std::ptrdiff_t>(deep),
                        learnedNear.begin() +
                            static_cast<std::ptrdiff_t>(firstCount),
                        learnedNear.end());
                    originIndex_.insert(
                        originIndex_.begin() + static_cast<std::ptrdiff_t>(deep),
                        learnedNearOrigin.begin() +
                            static_cast<std::ptrdiff_t>(firstCount),
                        learnedNearOrigin.end());
                    if (scoresAligned) {
                        ranked_.insert(
                            ranked_.begin() +
                                static_cast<std::ptrdiff_t>(deep),
                            learnedNearScores.begin() +
                                static_cast<std::ptrdiff_t>(firstCount),
                            learnedNearScores.end());
                    }
                }
            }
        }
        // 学习目标提位：与当前串只差一位的学习 pattern 学到过目标，
        // 而解码器把这条目标排在第四、五名时，把这一条挪进第 3 名。
        // 只挪一条、只往前挪：第 1、2 条仍是解码原序，被让位的往后各退一位。
        // 判据只有「权重表里这条目标在学习召回里」，不看键串与词形。
        // 只认邻近 pattern 的召回：本串自己学过的目标由解码器与学习
        // 排序负责，不在这一条通路里改它的名次。
        if (corrector_ && !decodeKeys.empty() &&
            keys_.find(kKeySeparator) == std::string::npos) {
            const std::vector<std::string> goals =
                corrector_->learnedTargetsNear(decodeKeys,
                                               kMaxLearnedNearTargets);
            if (!goals.empty()) {
                // 目标不在候选表里时 source 保持 cache_.size()，下面的
                // 越界判断必须显式排除这一格，不能只比大小。
                std::size_t source = cache_.size();
                for (std::size_t i = 0; i < cache_.size(); ++i) {
                    if (std::find(goals.begin(), goals.end(),
                                  cache_[i].text) != goals.end()) {
                        source = i;
                        break;
                    }
                }
                // 进前 3 会把第 3 名起、目标原位之前的候选各退一位。
                // 这一段里只要有本串自己的学习目标就不提：那是解码器与
                // 学习共同给的正解，不能为一条邻近猜测把它送出前 3。
                bool shield = false;
                if (source < cache_.size()) {
                    const std::vector<std::string> own =
                        corrector_->learnedTargetsFor(decodeKeys);
                    for (std::size_t i = kLearnedGoalPosition;
                         i < source && i < cache_.size(); ++i) {
                        if (std::find(own.begin(), own.end(),
                                      cache_[i].text) != own.end()) {
                            shield = true;
                            break;
                        }
                    }
                }
                if (!shield && source < cache_.size() &&
                    source > kLearnedGoalPosition &&
                    source <= kLearnedGoalMaxSource) {
                    const std::size_t at = std::min<std::size_t>(
                        kLearnedGoalPosition, cache_.size());
                    // 得分表与候选同序时一起挪，保住「同序同长」的约定；
                    // 学习关着时 ranked_ 为空，只挪候选。
                    const bool scoresAligned =
                        ranked_.size() == cache_.size();
                    Candidate moved = std::move(cache_[source]);
                    std::size_t movedOrigin = originIndex_[source];
                    RankedIndex movedScore;
                    if (scoresAligned) {
                        movedScore = ranked_[source];
                    }
                    cache_.erase(
                        cache_.begin() + static_cast<std::ptrdiff_t>(source));
                    originIndex_.erase(
                        originIndex_.begin() +
                        static_cast<std::ptrdiff_t>(source));
                    if (scoresAligned) {
                        ranked_.erase(
                            ranked_.begin() +
                            static_cast<std::ptrdiff_t>(source));
                    }
                    cache_.insert(
                        cache_.begin() + static_cast<std::ptrdiff_t>(at),
                        std::move(moved));
                    originIndex_.insert(
                        originIndex_.begin() + static_cast<std::ptrdiff_t>(at),
                        movedOrigin);
                    if (scoresAligned) {
                        ranked_.insert(
                            ranked_.begin() + static_cast<std::ptrdiff_t>(at),
                            movedScore);
                    }
                }
            }
        }
        // 解码器自己给出的学习词提位：整句串切不开音节时，原串解码的
        // 第 4–6 名若是「整句读音在权重表里就学了这条词」的候选
        // （`gundong → 滚动`、`liangduan → 两段`、`xiangxi → 详细`），
        // 挪进第 3 名。判据是候选自己的整句读音与权重表，不看键串与词形；
        // 只挪一条、只往前挪，前两名与解码原序第一条都不动。
        // 不走这条的三类：合法全拼（解码顺序本身可信）、系统缩写串
        // （`zheng`、`shru` 一类由简拼表负责）、单字（同音首字挨着，
        // 挪一条只是换一个同音字）。挂了权重通道的会话照走：插件的钩子
        // 是无条件挂的，挡住了等于这条通路在真机上不存在。越过谁要按
        // 排序器的权重判，见循环里的判断。
        // 三段式少键串（`lje` 的 `连接`）与四键以上同一条通路：深位扫描
        // 只认形状与权重表，与键数无关；第 4–6 名的浅位扫描仍按原来的
        // 四键门槛，三键串只走深位，不碰浅位。
        if (corrector_ && !decodeKeys.empty() &&
            decodeKeys.size() >= kMinMissingKeyKeys &&
            keys_.find(kKeySeparator) == std::string::npos &&
            !Corrector::isValidPinyin(decodeKeys) &&
            cache_.size() > kLearnedGoalPosition) {
            std::size_t source = cache_.size();
            // 少键串的目标常被先前垫进来的候选挤到第 6 名（0 起算 5）：
            // `gdong` 的 `滚动`、`yxji` 的 `优先级` 都是这种落点。
            // 第 4、5 名照旧按「读音在权重表里学过」判；第 6 名再多一道
            // 少键形状的门：候选读音必须比按键长，且按键是读音的子序列
            // （少打的字母插回去，剩下的键一一对上）。同音误读与多打一位
            // 的串在这道门上过不去，第 6 名不因它们提位，第 3 名起原有的
            // 候选一条不挪。学习召回插进来的目标（`zieng` 的 `智能`）不是
            // 原串解码项，本来就不在这一段的扫描范围里。
            const std::size_t maxSource = kLearnedGoalMaxSource + 1;
            const bool shallowScan =
                decodeKeys.size() >= kMinSegmentKeys &&
                !hasSystemAbbrev(abbrevIndex_, keys_);
            for (std::size_t i = kLearnedGoalPosition + 1;
                 shallowScan && i <= maxSource && i < cache_.size(); ++i) {
                const std::size_t origin = originIndex_[i];
                if (origin >= results.size() || cache_[i].fuzzy ||
                    utf8CharCount(cache_[i].text) < 2) {
                    continue;
                }
                // 候选的整句读音：撇号只断音节，查表用归一后的串。
                const std::string pattern = stripKeySeparators(
                    candidateFullPinyinAt(*context_, origin));
                if (pattern.empty()) {
                    continue;
                }
                if (i >= kMissingKeyGoalPosition &&
                    !containsAsSubsequence(pattern, decodeKeys)) {
                    continue;
                }
                const std::vector<std::string> own =
                    corrector_->learnedTargetsFor(pattern);
                if (std::find(own.begin(), own.end(), cache_[i].text) ==
                    own.end()) {
                    continue;
                }
                source = i;
                break;
            }
            // 第 7–10 名（0 起算 6–9）里的少键目标：解码器把目标压得更深
            // （`jianc` 的 `检测`、`lje` 的 `连接`），上面那一段够不着。
            // 深位只认「候选自己的整句读音在权重表里学过、且按键是这段
            // 读音的子序列」：少打的字母插回去一一对上，同音误读与多打
            // 一位的串都过不去。修正串来源的候选没有 origin，取不到整句
            // 读音，按文本回查权重表判同一个形状。
            // 原串候选自己已学过目标的串不跑这一段：那时「哪个候选学过」
            // 到处都是（`shengc` 的 `上传`），挪谁都是猜，交给解码器。
            // 越过第 3 名时只比全局权重，见下面的判断。
            const std::size_t firstOrigin =
                originIndex_.empty() ? results.size() : originIndex_.front();
            const std::string learnedHere =
                firstOrigin < results.size()
                    ? stripKeySeparators(
                          candidateFullPinyinAt(*context_, firstOrigin))
                    : std::string{};
            const std::vector<std::string> ownHere =
                learnedHere.empty()
                    ? std::vector<std::string>{}
                    : corrector_->learnedTargetsFor(learnedHere);
            const bool ownUnlearned = ownHere.empty();
            bool shielded = false;
            if (source == cache_.size() && ownUnlearned) {
                for (std::size_t i = kMissingKeyGoalPosition + 1;
                     i <= kMissingKeyGoalDeepPosition && i < cache_.size();
                     ++i) {
                    if (!shortKeysLearnedAt(*corrector_, cache_, i, decodeKeys,
                                            originIndex_, results,
                                            *context_)) {
                        continue;
                    }
                    for (std::size_t j = kLearnedGoalPosition; j < i; ++j) {
                        if (shortKeysLearnedAt(*corrector_, cache_, j,
                                               decodeKeys, originIndex_,
                                               results, *context_)) {
                            shielded = true;
                            break;
                        }
                    }
                    if (shielded) {
                        break;
                    }
                    source = i;
                    break;
                }
            }
            // 目标要越过的那一段里，只要有一条的全局权重比目标高，
            // 就留在原位：提位不能压过排序器按权重排好的候选。
            bool outranked = false;
            if (source < cache_.size() && ranker_.hasGlobalLookup() &&
                ranked_.size() == cache_.size()) {
                for (std::size_t i = kLearnedGoalPosition; i < source; ++i) {
                    if (ranked_[i].global > ranked_[source].global) {
                        outranked = true;
                        break;
                    }
                }
            }
            if (source < cache_.size() && !outranked && !shielded) {
                const std::size_t at = std::min<std::size_t>(
                    kLearnedGoalPosition, cache_.size());
                const bool scoresAligned = ranked_.size() == cache_.size();
                Candidate moved = std::move(cache_[source]);
                std::size_t movedOrigin = originIndex_[source];
                RankedIndex movedScore;
                if (scoresAligned) {
                    movedScore = ranked_[source];
                }
                cache_.erase(
                    cache_.begin() + static_cast<std::ptrdiff_t>(source));
                originIndex_.erase(
                    originIndex_.begin() +
                    static_cast<std::ptrdiff_t>(source));
                if (scoresAligned) {
                    ranked_.erase(
                        ranked_.begin() + static_cast<std::ptrdiff_t>(source));
                }
                cache_.insert(
                    cache_.begin() + static_cast<std::ptrdiff_t>(at),
                    std::move(moved));
                originIndex_.insert(
                    originIndex_.begin() + static_cast<std::ptrdiff_t>(at),
                    movedOrigin);
                if (scoresAligned) {
                    ranked_.insert(
                        ranked_.begin() + static_cast<std::ptrdiff_t>(at),
                        movedScore);
                }
            }
        }
        cacheValid_ = true;
        // 短语与表情/符号在重排之后插：拼音候选之间的相对顺序完全不受影响。
        // 两者同一层，短语在前、表情在后。
        std::vector<Candidate> whole;
        // 用户词库排在短语之前：同一串命中时用户手写的词优先。
        if (userdict_ && !keys_.empty()) {
            const auto words = userdict_->match(keys_);
            for (const auto &word : words) {
                if (whole.size() >= kMaxPhraseCandidates) {
                    break;
                }
                if (word.empty() ||
                    std::find_if(whole.begin(), whole.end(),
                                 [&word](const Candidate &candidate) {
                                     return candidate.text == word;
                                 }) != whole.end()) {
                    continue;
                }
                Candidate candidate;
                candidate.text = word;
                candidate.source = keys_;
                candidate.badge = "词";
                candidate.phrase = true;
                whole.push_back(std::move(candidate));
            }
        }
        // 专业词库包排在用户词库之后、短语之前：同一串命中时用户手写的词
        // 仍优先。三个开关全关时 match() 直接返回空，这一层一条都不插。
        if (profdict_ && !keys_.empty() && profmask_.any()) {
            const auto words = profdict_->match(keys_, profmask_);
            for (const auto &word : words) {
                if (whole.size() >= kMaxPhraseCandidates) {
                    break;
                }
                if (word.empty() ||
                    std::find_if(whole.begin(), whole.end(),
                                 [&word](const Candidate &candidate) {
                                     return candidate.text == word;
                                 }) != whole.end()) {
                    continue;
                }
                Candidate candidate;
                candidate.text = word;
                candidate.source = keys_;
                candidate.badge = "专";
                candidate.phrase = true;
                whole.push_back(std::move(candidate));
            }
        }
        if (phrases_ && !keys_.empty()) {
            const auto texts = phrases_->match(keys_);
            for (const auto &text : texts) {
                if (whole.size() >= kMaxPhraseCandidates) {
                    break;
                }
                if (text.empty() ||
                    std::find_if(whole.begin(), whole.end(),
                                 [&text](const Candidate &candidate) {
                                     return candidate.text == text;
                                 }) != whole.end()) {
                    continue;
                }
                Candidate candidate;
                candidate.text = text;
                candidate.source = keys_;
                candidate.badge = "短语";
                candidate.phrase = true;
                whole.push_back(std::move(candidate));
            }
        }
        if (emoji_ && keys_.size() > 1 && keys_[0] == 'v') {
            // 符号别名优先于表情别名；同一文本只留第一条。
            std::size_t emojiCount = 0;
            for (const bool symbolsOnly : {true, false}) {
                for (auto &candidate : emoji_->lookup(keys_, symbolsOnly)) {
                    if (emojiCount >= kMaxEmojiCandidates) {
                        break;
                    }
                    const bool duplicate =
                        std::find_if(whole.begin(), whole.end(),
                                     [&candidate](const Candidate &other) {
                                         return other.text == candidate.text;
                                     }) != whole.end();
                    if (!duplicate) {
                        whole.push_back(std::move(candidate));
                        ++emojiCount;
                    }
                }
            }
        }
        if (!whole.empty()) {
            insertWhole(whole);
        }
        // 解析类召回：整表排定之后再补，接在列表末尾，已有候选名次不动。
        // 前置时两路已并入原串候选段，这里不再重复补。
        if (!frontLoad) {
            appendSegmentCandidates(decodeKeys);
            appendLooseCandidates(decodeKeys);
        }
        // 前置时没进头部的那批，照旧接在列表末尾，已有名次不动。
        // 切法宽解组（route 2）不参加前置，全部从这里接；与已有候选重名
        // 的直接丢掉，不给已有候选补纠错标记。
        // 两趟：先接 0/1 两路，再接切法宽解，后者始终在最后。
        for (const bool wide : {false, true}) {
            for (std::size_t i = 0; i < recall_.size(); ++i) {
                auto &candidate = recall_[i];
                if ((recallRoute_[i] == 2) != wide) {
                    continue;
                }
                if (candidate.text.empty()) {
                    continue;
                }
                if (!seen.insert(candidate.text).second) {
                    if (!wide) {
                        markCorrection(candidate.text, candidate.rule);
                    }
                    continue;
                }
                cache_.push_back(std::move(candidate));
                originIndex_.push_back(kCorrectionItem);
            }
        }
        recall_.clear();
        recallScore_.clear();
        recallRoute_.clear();

        // 简拼补档：首字母串交给 libime 只出前若干条，同键低频词进不了表。
        // 在整表排定之后追加，低频词只补不退：不改已有候选的相对顺序，
        // 不插到任何已有候选之前，不参与 rerank() 加分，排序交给学习。
        // 补档项不进 base_，只在 cache_ 尾部，下一次重建就没了。
        // 学习词形只按权重排尾；前置已在 rerank() 之前做完，这里不再
        // 往第 1 条插，免得绕过重打置顶与撤销抑制。
        if (abbrevIndex_ != nullptr &&
            keys_.size() >= kMinAbbrevKeys &&
            keys_.size() <= kMaxLearnedAbbrevKeys &&
            keys_.find(kKeySeparator) == std::string::npos &&
            !Corrector::isValidPinyin(keys_)) {
            const auto forms = abbrevIndex_->find(keys_);
            if (forms != abbrevIndex_->end()) {
                // 学习关着时 rerank() 没跑，ranked_ 是空表；这时只补候选，
                // 不补得分占位，保持「ranked_ 要么为空、要么与列表同序同长」。
                const bool scoresAligned = ranked_.size() == cache_.size();
                std::unordered_set<std::string> present;
                present.reserve(cache_.size() + forms->second.size());
                for (const auto &candidate : cache_) {
                    present.insert(candidate.text);
                }
                std::size_t added = 0;
                std::size_t learnedAdded = 0;
                for (const auto &form : forms->second) {
                    if (added >= kMaxAbbrevSupplements) {
                        break;
                    }
                    if (form.learned &&
                        learnedAdded >= kMaxLearnedAbbrevSupplements) {
                        continue;
                    }
                    if (!present.insert(form.text).second) {
                        continue;
                    }
                    cache_.push_back(Candidate{form.text, false, false, "",
                                               keys_, {}});
                    originIndex_.push_back(kCorrectionItem);
                    if (form.learned) {
                        ++learnedAdded;
                    }
                    if (scoresAligned) {
                        // 补档项不参与打分，补零分占位；baseIndex 记修正项
                        // 标记，与短语、表情插入后的占位写法一致。
                        RankedIndex score;
                        score.baseIndex = kCorrectionItem;
                        ranked_.push_back(score);
                    }
                    ++added;
                }
            }
        }
        // 漏键回捞的其余目标整表排完再接：只加长度，不改任何既有名次。
        if (!missingTail.empty()) {
            const bool scoresAligned = ranked_.size() == cache_.size();
            for (auto &candidate : missingTail) {
                cache_.push_back(std::move(candidate));
                originIndex_.push_back(kCorrectionItem);
                if (scoresAligned) {
                    RankedIndex score;
                    score.baseIndex = kCorrectionItem;
                    ranked_.push_back(score);
                }
            }
            missingTail.clear();
        }
        // 冷启动少键串提位：没有会话证据、全局权重与上下文时，解码器把
        // 「同一串字母换一种读法」的目标压在列表后段。两种通道都在这里：
        // 换位读法（`jdie` 的 `jide`）与双读串的重切分（`tuan` 的 `tu'an`），
        // 它们的读法字母与按键一一对上，原串榜首却把按键硬拼成一个长读音，
        // 或只是逐字同音。冷启动没有权重能把这类目标拉回来，榜首与第 2 名
        // 又常常是解码原序，目标只能停在后面。落位只挪第一条符合条件的候选：
        // 前两名一条不动，目标进第 3 名，被让位的只是原第 3 名。
        // 形状判据只看通道与形状，不看键串与词形：
        //   - 换位读法：rule=swap，构造上就是按键相邻两位对调；
        //   - 重切分读法：rule=segment，且整串本身切得成一个合法音节
        //     （`tuan`、`xian`），即同一串字母有两种音节边界。
        // 两字以上的词才算目标，单字只是同音格换写法。
        // 没有权重证据的判据：排序器给出的会话 / 全局 / 上下文 / 撤销
        // 全部为零（`ranked_` 为空时也算）。任一候选有证据就整段不跑，
        // 不越过学习排好的名次。钩子挂没挂不影响这段：插件每键都挂钩子，
        // 学习关着时回调恒返回 0，按钩子开关判会把整段变成死代码。
        const bool coldRank =
            std::all_of(ranked_.begin(), ranked_.end(),
                        [](const RankedIndex &row) {
                            return row.session <= 0.0 && row.global <= 0.0 &&
                                   row.context <= 0.0 && row.suppress <= 0.0 &&
                                   !row.retop && !row.deleted;
                        });
        if (coldRank && corrector_ != nullptr && !decodeKeys.empty() &&
            keys_.find(kKeySeparator) == std::string::npos &&
            decodeKeys.size() >= kMinSegmentKeys &&
            decodeKeys.size() <= kMaxRepairableKeys) {
            const bool singleReading = syllableCount(decodeKeys) == 1;
            // 第 3 名这一格只在它是普通解码候选时让位。它已经带了修正
            // 规则（swap / segment / insert / delete）或学习目标、短语、
            // 表情、模糊项时，列表头部已经按修正通道排好，这是证据排序，
            // 不是冷启动的缺口，一条都不挪。
            bool occupied = false;
            if (kColdRepairPosition < cache_.size()) {
                const Candidate &front = cache_[kColdRepairPosition];
                if (front.phrase || front.emoji || front.fuzzy ||
                    !front.rule.empty()) {
                    occupied = true;
                } else {
                    const std::size_t origin = originIndex_[kColdRepairPosition];
                    if (origin < results.size()) {
                        const std::string pattern = stripKeySeparators(
                            candidateFullPinyinAt(*context_, origin));
                        const std::vector<std::string> own =
                            pattern.empty()
                                ? std::vector<std::string>{}
                                : corrector_->learnedTargetsFor(pattern);
                        occupied = std::find(own.begin(), own.end(),
                                             front.text) != own.end();
                    }
                }
            }
            std::size_t source = cache_.size();
            for (std::size_t i = 0; i < cache_.size(); ++i) {
                const Candidate &candidate = cache_[i];
                if (candidate.phrase || candidate.emoji || candidate.fuzzy ||
                    utf8CharCount(candidate.text) < kColdRepairMinChars) {
                    continue;
                }
                const bool swapped =
                    candidate.rule == ruleName(CorrectionRule::Swap);
                const bool resegmented =
                    singleReading &&
                    candidate.rule == ruleName(CorrectionRule::Segment);
                if (swapped || resegmented) {
                    source = i;
                    break;
                }
            }
            if (!occupied && source > kColdRepairPosition &&
                source < cache_.size()) {
                const std::size_t at = std::min<std::size_t>(
                    kColdRepairPosition, cache_.size() - 1);
                const bool scoresAligned = ranked_.size() == cache_.size();
                Candidate moved = std::move(cache_[source]);
                std::size_t movedOrigin = originIndex_[source];
                RankedIndex movedScore;
                if (scoresAligned) {
                    movedScore = ranked_[source];
                }
                cache_.erase(
                    cache_.begin() + static_cast<std::ptrdiff_t>(source));
                originIndex_.erase(
                    originIndex_.begin() +
                    static_cast<std::ptrdiff_t>(source));
                if (scoresAligned) {
                    ranked_.erase(
                        ranked_.begin() + static_cast<std::ptrdiff_t>(source));
                }
                cache_.insert(cache_.begin() + static_cast<std::ptrdiff_t>(at),
                              std::move(moved));
                originIndex_.insert(
                    originIndex_.begin() + static_cast<std::ptrdiff_t>(at),
                    movedOrigin);
                if (scoresAligned) {
                    ranked_.insert(
                        ranked_.begin() + static_cast<std::ptrdiff_t>(at),
                        movedScore);
                }
            }
        }
        // 常用打快错与学到的纠正对：命中就作为 correction=true 的附加候选。
        injectTypoCorrections();
        injectTypoFix();
        // 延迟模糊候选固定留第 2 或第 3 位（index 1/2）；后面补进来的
        // 常错 / 缺键候选可能把它挤到更后，这里再收一次。
        if (fuzzyDelay_ && fuzzyDelayedRevealed() && cache_.size() > 1) {
            std::size_t fuzzyIndex = cache_.size();
            for (std::size_t i = 0; i < cache_.size(); ++i) {
                if (cache_[i].fuzzy) {
                    fuzzyIndex = i;
                    break;
                }
            }
            const std::size_t target = std::min<std::size_t>(
                kFuzzyDelayExactLead, cache_.size() - 1);
            if (fuzzyIndex < cache_.size() && fuzzyIndex > target &&
                target >= 1) {
                Candidate moved = std::move(cache_[fuzzyIndex]);
                const std::size_t movedOrigin = originIndex_[fuzzyIndex];
                cache_.erase(cache_.begin() +
                             static_cast<std::ptrdiff_t>(fuzzyIndex));
                originIndex_.erase(
                    originIndex_.begin() +
                    static_cast<std::ptrdiff_t>(fuzzyIndex));
                cache_.insert(cache_.begin() +
                                  static_cast<std::ptrdiff_t>(target),
                              std::move(moved));
                originIndex_.insert(
                    originIndex_.begin() + static_cast<std::ptrdiff_t>(target),
                    movedOrigin);
                if (ranked_.size() == cache_.size()) {
                    // 移动后长度没变，插入前 aligned 为真；上面先删后插，
                    // 这里按原索引把得分行一起挪。
                    RankedIndex row =
                        std::move(ranked_[fuzzyIndex]);
                    ranked_.erase(ranked_.begin() +
                                  static_cast<std::ptrdiff_t>(fuzzyIndex));
                    ranked_.insert(
                        ranked_.begin() + static_cast<std::ptrdiff_t>(target),
                        std::move(row));
                }
            }
        }
    }
    return cache_;
}

void PinyinSession::injectTypoCorrections() const {
    if (!typoFixEnabled_ || !corrector_ || keys_.empty() ||
        keys_.find(kKeySeparator) != std::string::npos) {
        return;
    }
    struct Hit {
        std::string rightText;
        const char *rule = nullptr;
    };
    std::vector<Hit> hits;
    const auto addHit = [&hits](const std::string &rightText,
                                const char *rule) {
        if (rightText.empty()) {
            return;
        }
        for (const auto &existing : hits) {
            if (existing.rightText == rightText) {
                return;
            }
        }
        hits.push_back(Hit{rightText, rule});
    };
    for (const auto &rightText : corrector_->commonTypoRightTexts(keys_)) {
        addHit(rightText, "typo-common");
    }
    if (typoFix_ != nullptr && typoFixThreshold_ > 0) {
        for (const auto &entry :
             typoFix_->entriesFor(keys_, typoFixThreshold_)) {
            addHit(entry.rightText, "typo-learned");
        }
    }
    if (hits.empty()) {
        return;
    }
    const bool scoresAligned = ranked_.size() == cache_.size();
    // 原串本身解不出合法拼音时，纠正候选允许提前；能解出的串一律追加在后。
    const bool canAdvance = !Corrector::isValidPinyin(keys_);
    std::size_t frontInserted = 0;
    for (const auto &hit : hits) {
        Candidate *duplicate = nullptr;
        for (auto &existing : cache_) {
            const std::string_view shown =
                existing.plainText.empty()
                    ? std::string_view(existing.text)
                    : std::string_view(existing.plainText);
            if (existing.text == hit.rightText || shown == hit.rightText) {
                duplicate = &existing;
                break;
            }
        }
        if (duplicate != nullptr) {
            // 原本已是纠错候选（jius/jiush 解出的 就是）：补上规则名，
            // 位置不动；普通候选（ziti 的 字体）保持原样，不重复添加。
            if (duplicate->correction && duplicate->rule.empty()) {
                duplicate->rule = hit.rule;
            }
            continue;
        }
        Candidate candidate;
        candidate.text = hit.rightText;
        candidate.correction = true;
        candidate.sentence = utf8CharCount(hit.rightText) > 1;
        candidate.rule = hit.rule;
        candidate.source = keys_;
        const std::size_t pos =
            canAdvance ? frontInserted++ : cache_.size();
        const auto offset = static_cast<std::ptrdiff_t>(pos);
        cache_.insert(cache_.begin() + offset, std::move(candidate));
        originIndex_.insert(originIndex_.begin() + offset, kCorrectionItem);
        if (scoresAligned) {
            RankedIndex score;
            score.baseIndex = kCorrectionItem;
            ranked_.insert(ranked_.begin() + offset, score);
        }
    }
}

void PinyinSession::injectTypoFix() const {
    if (!typoFixDelayedRevealed() || !typoFix_ || keys_.empty() ||
        typoFixThreshold_ == 0) {
        return;
    }
    const auto entries = typoFix_->entriesFor(keys_, typoFixThreshold_);
    if (entries.empty()) {
        return;
    }
    const bool scoresAligned = ranked_.size() == cache_.size();
    std::size_t inserted = 0;
    for (const auto &entry : entries) {
        if (inserted >= kMaxTypoFixCandidates) {
            break;
        }
        if (entry.rightKeys.empty() || entry.rightText.empty()) {
            continue;
        }
        Candidate candidate;
        candidate.plainText = entry.rightText;
        std::string shown =
            annotateFuzzy(entry.rightText, keys_, entry.rightKeys);
        if (shown == entry.rightText) {
            shown = entry.rightText + "(" + entry.rightKeys + ")";
        }
        candidate.text = std::move(shown);
        const bool duplicate =
            std::any_of(cache_.begin(), cache_.end(),
                        [&candidate](const Candidate &existing) {
                            return existing.text == candidate.text;
                        });
        if (duplicate) {
            continue;
        }
        candidate.source = keys_;
        candidate.rule = "typo-fix";
        candidate.badge = "常错";
        candidate.typoFix = true;
        candidate.typoWrongKeys = keys_;
        candidate.typoRightKeys = entry.rightKeys;
        std::size_t pos = entry.count >= kTypoFixStrongCount
                              ? kTypoFixStrongLead
                              : kTypoFixLead;
        if (pos == 0 && !cache_.empty()) {
            pos = 1;
        }
        pos = std::min(pos, cache_.size());
        cache_.insert(cache_.begin() + static_cast<std::ptrdiff_t>(pos),
                      std::move(candidate));
        originIndex_.insert(
            originIndex_.begin() + static_cast<std::ptrdiff_t>(pos),
            kCorrectionItem);
        if (scoresAligned) {
            RankedIndex score;
            score.baseIndex = kCorrectionItem;
            ranked_.insert(
                ranked_.begin() + static_cast<std::ptrdiff_t>(pos), score);
        }
        ++inserted;
    }
}

void PinyinSession::appendSegmentCandidates(const std::string &decodeKeys,
                                            bool collect) const {
    // 整串是合法单音节时也允许进：双读串（`tuan` 的 `tu|an`）只有这一条
    // 通道给出切法。合法串的切法不参与前置，落位时按普通尾部召回处理。
    const bool readingSplit = Corrector::isValidPinyin(decodeKeys);
    if (!corrector_ || decodeKeys.size() < kMinSegmentKeys ||
        decodeKeys.size() > kMaxRepairableKeys) {
        return;
    }
    // 带分隔符的串不切分：切分只认纯字母，缓存键归一后会和原串撞在一起。
    if (decodeKeys.find(kKeySeparator) != std::string::npos) {
        return;
    }
    // 学习关着时 rerank() 没跑，ranked_ 是空表；这时只补候选，
    // 不补得分占位，保持「ranked_ 要么为空、要么与列表同序同长」。
    const bool scoresAligned = ranked_.size() == cache_.size();
    std::unordered_set<std::string> present;
    present.reserve(cache_.size() + kMaxSegmentCandidates);
    for (const auto &candidate : cache_) {
        present.insert(candidate.text);
    }
    struct Hit {
        Candidate candidate;
        double score = 0.0;
    };
    // 容错切分：一种串常切出好几种音节划分。切法之间按 libime 自己的
    // 句子分比，句子分是逐词累加的负对数，音节越多越吃亏，先除以音节数。
    // 每种切法取头几条再轮转合并，免得最省的那种把名额吃光。
    // 切法列表按串缓存：同一组候选里收集与落位两趟共用一份。
    std::vector<CorrectionVariant> segments;
    {
        DecodeCache &entry = decodeCacheEntry(stripKeySeparators(decodeKeys));
        if (!entry.hasSegments) {
            entry.segments =
                corrector_->segments(decodeKeys, kMaxSegmentVariants);
            entry.hasSegments = true;
        }
        // 先拷出来：下面 decodeInto 会往同一张缓存里插项。
        segments = entry.segments;
    }
    std::vector<std::vector<Hit>> perVariant;
    std::vector<double> perVariantTop;
    std::unordered_set<std::string> variantSeen;
    variantSeen.reserve(segments.size());
    for (const auto &variant : segments) {
        // 切法之间可能给出同一个串，同一个串只解一次。
        if (!variantSeen.insert(variant.keys).second) {
            continue;
        }
        std::vector<Candidate> decoded;
        std::vector<float> scores;
        // 切出来的串带撇号，音节合法性由切分本身保证，这里不再判定。
        // 双读串的切法不补纠错标记：原串读音本身没被改，候选只是多一种
        // 读法，标成纠错会让它按纠错来源降权，永远排在原串读音之后。
        const bool correction = !readingSplit;
        decodeInto(variant.keys, correction, ruleName(variant.rule), decoded,
                   nullptr, false, &scores,
                   readingSplit ? kReadingSplitCandidates
                                : kPerSegmentVariant);
        if (decoded.empty()) {
            continue;
        }
        const std::size_t syllables = 1 + static_cast<std::size_t>(std::count(
                                              variant.keys.begin(),
                                              variant.keys.end(),
                                              kKeySeparator));
        std::vector<Hit> hits;
        hits.reserve(decoded.size());
        for (std::size_t i = 0; i < decoded.size() && i < scores.size(); ++i) {
            hits.push_back({std::move(decoded[i]),
                            static_cast<double>(scores[i]) /
                                static_cast<double>(syllables)});
        }
        perVariantTop.push_back(static_cast<double>(scores.front()));
        perVariant.push_back(std::move(hits));
    }
    // 双读串的切法只看解码器自己的判断：切法首条分不比整串首条低出
    // kReadingSplitLead 才收。放行的是「两种读法差不多」的串
    // （`tuan`、`xian`），硬拆出来的读法差 2 分以上，不进候选。
    if (readingSplit && !perVariant.empty()) {
        std::vector<Candidate> whole;
        double wholeTop = 0.0;
        decodeInto(decodeKeys, false, "", whole, &wholeTop, true, nullptr, 1);
        if (perVariantTop.front() < wholeTop - kReadingSplitLead) {
            perVariant.clear();
        }
    }
    // 双读串只有一条切法，按解码顺序取，不按句子分轮转：整词（`图案`）
    // 在 `tu'an` 的第 0 条，轮转会让单字碎片把它的名额挤掉。
    if (!readingSplit) {
        std::stable_sort(
            perVariant.begin(), perVariant.end(),
            [](const std::vector<Hit> &a, const std::vector<Hit> &b) {
                return a.front().score > b.front().score;
            });
    }
    const std::size_t limit =
        readingSplit ? kReadingSplitCandidates
                     : (collect ? kMaxRecallCandidates : kMaxSegmentCandidates);
    std::vector<Candidate> kept;
    std::vector<double> keptScore;
    kept.reserve(limit);
    keptScore.reserve(limit);
    const std::size_t perVariantLimit =
        readingSplit ? kReadingSplitCandidates : kPerSegmentVariant;
    for (std::size_t rank = 0;
         rank < perVariantLimit && kept.size() < limit; ++rank) {
        for (auto &hits : perVariant) {
            if (rank >= hits.size() || kept.size() >= limit) {
                continue;
            }
            Hit &hit = hits[rank];
            if (!present.insert(hit.candidate.text).second) {
                // 原串已经解出同一条文本。它是切分后重解出的整句，
                // 补上纠错标记即可；文本去重，不再多插一条重复项。
                // 双读串的切法不动既有候选，连标记也不补。
                if (readingSplit) {
                    continue;
                }
                for (auto &existing : cache_) {
                    if (existing.text != hit.candidate.text) {
                        continue;
                    }
                    existing.correction = true;
                    existing.rule = hit.candidate.rule;
                    break;
                }
                continue;
            }
            // 学习按用户实际敲的串记，不按补出来的串记。
            hit.candidate.source = keys_;
            kept.push_back(std::move(hit.candidate));
            keptScore.push_back(hit.score);
        }
    }
    // 切法串补宽解：PinyinContext 对切出来的串只给前几条，靠后的整句
    // （四个角之于 si'ge'jiao）看不到。同一个串按 (串, n-best) 缓存，
    // 收集与落位两趟只解一次。命中不碰已有候选：不补纠错标记、不挪次序、
    // 不占前置名额，只按句子分接在后面。
    std::vector<Hit> wideHits;
    if (kMaxSegmentWideVariants > 0) {
        std::vector<Hit> wide;
        std::unordered_set<std::string> wideSeen = present;
        wideSeen.reserve(wideSeen.size() + kMaxSegmentWideCandidates);
        std::size_t wideCount = 0;
        std::size_t wideVariants = 0;
        for (const auto &variant : segments) {
            if (wideCount >= kMaxSegmentWideCandidates ||
                wideVariants >= kMaxSegmentWideVariants) {
                break;
            }
            ++wideVariants;
            const auto &hits =
                wideDecoded(variant.keys, kPerSegmentWideVariant);
            const std::size_t syllables =
                1 + static_cast<std::size_t>(std::count(
                        variant.keys.begin(), variant.keys.end(),
                        kKeySeparator));
            std::size_t taken = 0;
            for (const auto &hit : hits) {
                if (taken >= kPerSegmentWideVariant ||
                    wideCount >= kMaxSegmentWideCandidates) {
                    break;
                }
                ++taken;
                if (hit.text.empty() ||
                    !wideSeen.insert(hit.text).second) {
                    continue;
                }
                wide.push_back(
                    {Candidate{hit.text, true, utf8CharCount(hit.text) > 1,
                               ruleName(variant.rule), keys_, {}},
                     static_cast<double>(hit.score) /
                         static_cast<double>(syllables)});
                ++wideCount;
            }
        }
        std::stable_sort(wide.begin(), wide.end(),
                         [](const Hit &a, const Hit &b) {
                             return a.score > b.score;
                         });
        wideHits = std::move(wide);
    }
    if (collect) {
        // 只收集，不落位；调用方按句子分与原串候选并排比。
        recall_.insert(recall_.end(), std::make_move_iterator(kept.begin()),
                       std::make_move_iterator(kept.end()));
        recallScore_.insert(recallScore_.end(), keptScore.begin(),
                            keptScore.end());
        recallRoute_.insert(recallRoute_.end(), kept.size(), 0);
        // 切法宽解命中另记一路，只接末尾，不参与前置名额。
        for (auto &hit : wideHits) {
            recall_.push_back(std::move(hit.candidate));
            recallScore_.push_back(hit.score);
            recallRoute_.push_back(2);
        }
        return;
    }
    // 双读串的切法另起一批：首条插在第 4 名，其余接尾部。
    // 原串读音的第 1 条与前三名不动，切法读法（`图案`、`西安`）落在
    // 第 4 名，在候选页内看得见；后接条目不改已有候选的相对顺序。
    if (readingSplit) {
        std::size_t front = 0;
        if (!kept.empty()) {
            const std::size_t at = std::min<std::size_t>(
                kReadingSplitPosition, cache_.size());
            cache_.insert(cache_.begin() + static_cast<std::ptrdiff_t>(at),
                          std::move(kept.front()));
            originIndex_.insert(
                originIndex_.begin() + static_cast<std::ptrdiff_t>(at),
                kCorrectionItem);
            if (scoresAligned) {
                RankedIndex score;
                score.baseIndex = kCorrectionItem;
                ranked_.insert(
                    ranked_.begin() + static_cast<std::ptrdiff_t>(at), score);
            }
            front = 1;
        }
        cache_.insert(cache_.end(), kept.begin() + static_cast<long>(front),
                      kept.end());
        originIndex_.insert(originIndex_.end(), kept.size() - front,
                            kCorrectionItem);
        if (scoresAligned) {
            std::vector<RankedIndex> placeholder(kept.size() - front);
            for (auto &score : placeholder) {
                score.baseIndex = kCorrectionItem;
            }
            ranked_.insert(ranked_.end(), placeholder.begin(),
                           placeholder.end());
        }
        return;
    }
    // 接在列表末尾，已有候选的名次一条不动。切法之间的先后已经由句子分
    // 排定，这里不再改原串的位置。
    cache_.insert(cache_.end(), kept.begin(), kept.end());
    originIndex_.insert(originIndex_.end(), kept.size(), kCorrectionItem);
    // 切法串宽解命中：一律接在切法候选之后，不改任何已有候选。
    for (auto &hit : wideHits) {
        cache_.push_back(std::move(hit.candidate));
        originIndex_.push_back(kCorrectionItem);
    }
    if (!scoresAligned) {
        return;
    }
    // 补进来的条目参与重排，先补零分占位，长度与 cache_ 对齐。
    std::vector<RankedIndex> placeholder(kept.size() + wideHits.size());
    for (auto &score : placeholder) {
        score.baseIndex = kCorrectionItem;
    }
    ranked_.insert(ranked_.end(), placeholder.begin(), placeholder.end());
}

void PinyinSession::appendLooseCandidates(const std::string &decodeKeys,
                                           bool collect) const {
    // 三个字母以内是简拼，缩写通道本来就解得开，宽解只会多出噪声条目。
    if (!ime_ || decodeKeys.size() < kMinSegmentKeys ||
        decodeKeys.size() > kMaxRepairableKeys) {
        return;
    }
    // 学习关着时 rerank() 没跑，ranked_ 是空表；这时只补候选，
    // 不补得分占位，保持「ranked_ 要么为空、要么与列表同序同长」。
    const bool scoresAligned = ranked_.size() == cache_.size();
    // 合法串宽解只从末尾补，且要过分数门槛（docs/verification/b65.md §4.2）。
    // 前置收集会改已有名次判断，不接；学习关着没有重排分可判，保持旧行为。
    // 没接全局权重时首条分只有 base + 来源项，恒 ≤ 1.2，门槛退化成
    // 「每条合法串都宽解」——那正是 b65 判为 no-go 的路径。b65 的 1.55
    // 是在接了权重表的 full 口径下标定的，所以钩子没接就一律不宽解。
    if (Corrector::isValidPinyin(decodeKeys) &&
        (collect || !scoresAligned || ranked_.empty() ||
         !ranker_.hasGlobalLookup() ||
         ranked_.front().score >= kLegalLooseScoreGate)) {
        return;
    }
    std::unordered_set<std::string> present;
    present.reserve(cache_.size() + kMaxLooseCandidates);
    for (const auto &candidate : cache_) {
        present.insert(candidate.text);
    }
    std::size_t loose = 0;
    // 宽解结果按 (串, n-best) 缓存：同一组候选里收集与落位两趟只解一次。
    const std::vector<DecodedSentence> &hits =
        wideDecoded(decodeKeys, kWideNBest);
    for (const auto &hit : hits) {
        if (loose >= kMaxLooseCandidates) {
            break;
        }
        if (hit.text.empty() || !present.insert(hit.text).second) {
            continue;
        }
        Candidate candidate{hit.text, false, utf8CharCount(hit.text) > 1, "",
                            keys_, {}};
        if (collect) {
            recall_.push_back(std::move(candidate));
            recallScore_.push_back(static_cast<double>(hit.score) /
                                   static_cast<double>(hit.syllables));
            recallRoute_.push_back(1);
            ++loose;
            continue;
        }
        cache_.push_back(std::move(candidate));
        originIndex_.push_back(kCorrectionItem);
        if (scoresAligned) {
            RankedIndex ranked;
            ranked.baseIndex = kCorrectionItem;
            ranked_.push_back(ranked);
        }
        ++loose;
    }
}

void PinyinSession::rerank() const {
    if (!learning_ || base_.empty()) {
        return;
    }
    // 完整消费资格按当前 base_ 重算：后面的补词、召回会改列表，
    // 旧位置上的资格位不再对齐。没接读音表就判不了，保持旧行为。
    contextEligible_.clear();
    const std::string decodeKeys = converts() ? converted_ : keys_;
    if (charPinyin_ != nullptr) {
        contextEligible_.assign(base_.size(), false);
        for (std::size_t i = 0; i < base_.size(); ++i) {
            const Candidate &candidate = base_[i];
            const std::string_view shown =
                candidate.plainText.empty()
                    ? std::string_view(candidate.text)
                    : std::string_view(candidate.plainText);
            contextEligible_[i] =
                consumesKeysImpl(shown, decodeKeys, *charPinyin_);
        }
    }
    std::vector<RankItem> items;
    items.reserve(base_.size());
    for (const auto &candidate : base_) {
        const std::string_view text =
            candidate.plainText.empty()
                ? std::string_view(candidate.text)
                : std::string_view(candidate.plainText);
        items.push_back(RankItem{
            text,
            classifySource(candidate.source, utf8CharCount(text),
                           candidate.correction, candidate.sentence)});
    }
    ranked_ = ranker_.rank(items, keys_, tracker_.contextText(),
                            contextEligible_);
    if (ranked_.size() != base_.size()) {
        return;
    }
    std::vector<RankedIndex> scores(base_.size());
    for (const auto &row : ranked_) {
        scores[row.baseIndex] = row;
    }
    // 双轨只在同一 base 列表内调序：会话最优、通用最优、其余按基础顺序。
    // 两个最优相同或会话证据不够强时退回单轨。
    // 重打置顶的目标就是会话最优，双轨照常给它 ●、给通用最优 ○。
    const std::size_t sessionBest = ranked_.front().baseIndex;
    const bool dual = dualTrack_ && sessionBest != 0 &&
                      ranked_.front().session > kDualMinSession;
    std::vector<std::size_t> order;
    order.reserve(ranked_.size());
    if (dual) {
        order.push_back(sessionBest);
        order.push_back(0);
        for (std::size_t i = 1; i < base_.size(); ++i) {
            if (i != sessionBest) {
                order.push_back(i);
            }
        }
    } else {
        for (const auto &row : ranked_) {
            order.push_back(row.baseIndex);
        }
    }

    // 裸串原本垫在候选末尾，英文/缩写要翻几页才看得到。
    // 整串切不成音节、且这个串没有任何中文选择记录（全局项全为 0）时，
    // 把它提到第 4 位；前三名不动，头部顺序与名次都不受影响。
    // 双拼看还原后的音节串：原始的 vsgo 切不出音节，但还原的 zhongguo 能。
    // 没接全局钩子时全局项恒为 0，「没有记录」无从判断，不能提位，
    // 否则裸串一律上前，压掉别的候选。
    if (ranker_.hasGlobalLookup() &&
        !Corrector::isValidPinyin(converts() ? converted_ : keys_)) {
        bool anyGlobal = false;
        for (const auto &row : ranked_) {
            if (row.global > 0.0) {
                anyGlobal = true;
                break;
            }
        }
        if (!anyGlobal) {
            std::size_t literal = base_.size();
            for (std::size_t i = 0; i < base_.size(); ++i) {
                if (base_[i].text == keys_) {
                    literal = i;
                    break;
                }
            }
            const auto found = std::find(order.begin(), order.end(), literal);
            if (literal < base_.size() && found != order.end()) {
                const std::size_t at =
                    static_cast<std::size_t>(found - order.begin());
                if (at > kLiteralPosition) {
                    order.erase(found);
                    order.insert(order.begin() + kLiteralPosition, literal);
                }
            }
        }
    }

    // 完整匹配优先：整串吃完按键的候选排在只吃一部分的候选之前。
    // 重打置顶、删除短时记忆与拆字等强信号仍在最前；只在合法拼音串上
    // 生效，简拼 / 纠错 / 混输的既有排序规则不动。
    if (charPinyin_ != nullptr && contextEligible_.size() == base_.size() &&
        Corrector::isValidPinyin(decodeKeys)) {
        std::vector<std::size_t> strong;
        std::vector<std::size_t> full;
        std::vector<std::size_t> partial;
        strong.reserve(order.size());
        full.reserve(order.size());
        partial.reserve(order.size());
        for (const std::size_t index : order) {
            const RankedIndex &row = scores[index];
            if (row.retop || row.deleted || row.session > 0.0) {
                strong.push_back(index);
            } else if (contextEligible_[index]) {
                full.push_back(index);
            } else {
                partial.push_back(index);
            }
        }
        order.clear();
        order.reserve(strong.size() + full.size() + partial.size());
        order.insert(order.end(), strong.begin(), strong.end());
        order.insert(order.end(), full.begin(), full.end());
        order.insert(order.end(), partial.begin(), partial.end());
    }

    // 模糊组的位置。旧的立即追加模式整组排在精确组之后；延迟触发
    // 模式默认落在前几条精确候选之后（第 3 位起），模糊候选权重更高时
    // 可往前挪到第 2 位，但首条精确候选不动。
    if (fuzzyActiveNow()) {
        if (!fuzzyDelay_) {
            std::stable_partition(order.begin(), order.end(),
                                  [this](std::size_t index) {
                                      return !base_[index].fuzzy;
                                  });
        } else {
            std::vector<std::size_t> exactOrder;
            std::vector<std::size_t> fuzzyOrder;
            exactOrder.reserve(order.size());
            fuzzyOrder.reserve(order.size());
            for (const std::size_t index : order) {
                if (base_[index].fuzzy) {
                    fuzzyOrder.push_back(index);
                } else {
                    exactOrder.push_back(index);
                }
            }
            if (exactOrder.empty()) {
                order = std::move(fuzzyOrder);
            } else {
                const std::size_t lead = std::min<std::size_t>(
                    exactOrder.size(), kFuzzyDelayExactLead);
                std::size_t pos = lead;
                if (!fuzzyOrder.empty()) {
                    const double fuzzyTop = scores[fuzzyOrder.front()].score;
                    while (pos > 1 &&
                           fuzzyTop > scores[exactOrder[pos - 1]].score) {
                        --pos;
                    }
                }
                order.clear();
                order.reserve(exactOrder.size() + fuzzyOrder.size());
                order.insert(order.end(), exactOrder.begin(),
                             exactOrder.begin() +
                                 static_cast<std::ptrdiff_t>(pos));
                order.insert(order.end(), fuzzyOrder.begin(),
                             fuzzyOrder.end());
                order.insert(order.end(),
                             exactOrder.begin() +
                                 static_cast<std::ptrdiff_t>(pos),
                             exactOrder.end());
            }
        }
        // 置顶目标本身是模糊候选时，用户刚纠正的就是它，仍留在第一条。
        if (!ranked_.empty() &&
            (ranked_.front().retop || ranked_.front().deleted)) {
            const std::size_t target = ranked_.front().baseIndex;
            const auto found = std::find(order.begin(), order.end(), target);
            if (found != order.end() && found != order.begin()) {
                order.erase(found);
                order.insert(order.begin(), target);
            }
        }
    }

    // 标记只在这里定：单轨带标记的那条，双轨前两条。
    // 标记跟着候选本身走，模糊组被挪到后面也不会把标记贴错人。
    std::vector<std::string> badges(order.size());
    const auto mark = [&order, &badges](std::size_t index,
                                        const char *text) {
        const auto found = std::find(order.begin(), order.end(), index);
        if (found != order.end()) {
            badges[static_cast<std::size_t>(found - order.begin())] = text;
        }
    };
    if (dual) {
        mark(sessionBest, "●");
        mark(0, "○");
    } else if (!ranked_.empty() && ranked_.front().session > 0.0) {
        mark(ranked_.front().baseIndex, "●");
    }
    // 重打置顶与删除短时记忆的第一条同样带 ●，与双轨的单轨标记一致。
    if (!ranked_.empty() &&
        (ranked_.front().retop || ranked_.front().deleted)) {
        mark(ranked_.front().baseIndex, "●");
    }
    // 按 Delete 撤销过的候选：本次仍显示，但把已有标记换成撤销标记，
    // 让用户当场看到撤销生效。它不是屏蔽，重打同一个串就恢复。
    // 删除短时记忆命中的那条本次压过撤销标记，仍显示 ●。
    const std::size_t deletedBase =
        !ranked_.empty() && ranked_.front().deleted
            ? ranked_.front().baseIndex
            : base_.size();
    for (std::size_t i = 0; i < order.size(); ++i) {
        if (order[i] == deletedBase) {
            continue;
        }
        if (ranker_.suppressed(keys_, base_[order[i]].text)) {
            badges[i] = std::string(kUndoBadge);
        }
    }

    // ranked_ 跟着 cache_ 一起重排，rankScores() 保持与列表同序。
    std::vector<Candidate> reordered;
    std::vector<std::size_t> reorderedOrigin;
    std::vector<RankedIndex> reorderedScores;
    reordered.reserve(base_.size());
    reorderedOrigin.reserve(base_.size());
    reorderedScores.reserve(base_.size());
    for (std::size_t i = 0; i < order.size(); ++i) {
        const std::size_t index = order[i];
        Candidate candidate = base_[index];
        // 模糊候选的标记固定为「模糊」，不被轨道标记覆盖。
        if (!candidate.fuzzy) {
            candidate.badge = std::move(badges[i]);
        }
        reordered.push_back(std::move(candidate));
        reorderedOrigin.push_back(originIndex_[index]);
        reorderedScores.push_back(scores[index]);
    }
    cache_ = std::move(reordered);
    originIndex_ = std::move(reorderedOrigin);
    ranked_ = std::move(reorderedScores);
}

void PinyinSession::insertWhole(const std::vector<Candidate> &whole) const {
    // rerank() 会整体重建 cache_ / originIndex_ / ranked_，
    // 所以这里只做「重排后再插」的最后一步。学习关闭时 rerank() 直接返回，
    // 缓存还是基础顺序，这时同样安全：整段候选永远在最前。
    if (whole.empty()) {
        return;
    }

    // 先淘汰拼音里同文本的候选。ranked_ 与 cache_ 同序时一并保留得分；
    // 学习关闭时 rerank() 没跑，得分表为空，补零占位即可。
    std::vector<Candidate> kept;
    std::vector<std::size_t> keptOrigin;
    std::vector<RankedIndex> keptScores;
    kept.reserve(cache_.size());
    keptOrigin.reserve(cache_.size());
    keptScores.reserve(cache_.size());
    for (std::size_t i = 0; i < cache_.size(); ++i) {
        const bool duplicate =
            std::find_if(whole.begin(), whole.end(),
                         [this, i](const Candidate &candidate) {
                             return candidate.text == cache_[i].text;
                         }) != whole.end();
        if (duplicate) {
            continue;
        }
        kept.push_back(cache_[i]);
        keptOrigin.push_back(originIndex_[i]);
        keptScores.push_back(i < ranked_.size() ? ranked_[i] : RankedIndex{});
    }

    std::vector<Candidate> front = whole;
    std::vector<std::size_t> frontOrigin;
    std::vector<RankedIndex> frontScores;
    frontOrigin.reserve(front.size());
    frontScores.reserve(front.size());
    for (const auto &candidate : front) {
        frontOrigin.push_back(candidate.emoji ? kEmojiItem : kPhraseItem);

        RankedIndex score;
        score.baseIndex = frontOrigin.back();
        score.score = candidate.emoji ? kEmojiScore : kPhraseScore;
        score.base = score.score;
        frontScores.push_back(score);
    }

    phraseCount_ = static_cast<std::size_t>(
        std::count_if(front.begin(), front.end(),
                      [](const Candidate &candidate) {
                          return candidate.phrase;
                      }));
    front.insert(front.end(), kept.begin(), kept.end());
    frontOrigin.insert(frontOrigin.end(), keptOrigin.begin(),
                       keptOrigin.end());
    frontScores.insert(frontScores.end(), keptScores.begin(),
                       keptScores.end());
    cache_ = std::move(front);
    originIndex_ = std::move(frontOrigin);
    ranked_ = std::move(frontScores);
}

void PinyinSession::injectContext(
    const std::string &decodeKeys,
    std::unordered_set<std::string> &seen) const {
    // 密码框等场景学习关着，上下文也不参与候选组装。
    if (!learning_ || !contextPredict_ || charPinyin_ == nullptr ||
        decodeKeys.empty()) {
        return;
    }
    const std::string &previous = tracker_.lastCommittedText();
    // 上下文只在本输入框上次上屏之后有效；失焦时 tracker 会清掉。
    if (previous.empty()) {
        return;
    }
    // 全拼串交给语言模型，不在此处插队。简拼串才需要补。
    if (Corrector::isValidPinyin(decodeKeys) || decodeKeys.size() > 16) {
        return;
    }
    // 先按 (上文, 按键) 过滤再截断：上文的后词可能有几十个，
    // `打` 在真实数据里排第 25，先截断就永远拿不到。
    std::vector<std::string> picked;
    const auto push = [&picked, &seen](const std::string &word) {
        if (word.empty() || picked.size() >= kMaxContextCandidates) {
            return;
        }
        if (!seen.insert(word).second) {
            return;
        }
        picked.push_back(word);
    };
    // 一个前文之后的词：完整词直接过滤。不再把单字后词按词库展开成
    // 「首字相同的任意词」：那些词在 ngram 里没有搭配证据，补进来只会
    // 挤掉真正预测到的词（实测 `dl` 被「带了 / 带泪 / 带类」占满）。
    // 单字后词由下面的二阶链续接，仍走同一套按键匹配。
    const auto takeFrom = [&](const std::vector<NextWord> &rows,
                              std::string_view keys) {
        for (const auto &row : rows) {
            if (picked.size() >= kMaxContextCandidates) {
                break;
            }
            if (matchesKeys(row.word, keys, *charPinyin_, wordIndex_)) {
                push(row.word);
            }
        }
    };
    takeFrom(contextPredict_(previous), decodeKeys);
    // 真实数据里往往只有「然后→打」这样的单字后词，`dal` 的 `d`
    // 对应这个单字。用「打」续接再枚举下一词，剩余按键继续过滤。
    // 先按字过滤、再按按键匹配、最后才截断：`打` 在真实前文里排第 25，
    // 截断后边就永远取不到。
    if (picked.size() < kMaxContextCandidates && decodeKeys.size() > 1) {
        for (const auto &row : contextPredict_(previous)) {
            if (picked.size() >= kMaxContextCandidates) {
                break;
            }
            if (utf8Units(row.word).size() != 1) {
                continue;
            }
            // 有两种落法：整个按键留给这个单字（不会通过上面整词匹配
            // 的才会走到这里），或首键对应它、剩下的键找它的后词。
            for (const auto &next : contextPredict_(row.word)) {
                if (picked.size() >= kMaxContextCandidates) {
                    break;
                }
                const std::string joined = row.word + next.word;
                if (!matchesJoinedKeys(row.word, next.word, decodeKeys,
                                       *charPinyin_, wordIndex_)) {
                    continue;
                }
                push(joined);
            }
        }
    }
    if (picked.empty()) {
        return;
    }
    std::vector<Candidate> front;
    std::vector<std::size_t> origin;
    front.reserve(picked.size());
    origin.reserve(picked.size());
    for (auto &word : picked) {
        Candidate candidate;
        candidate.text = std::move(word);
        candidate.source = keys_;
        front.push_back(std::move(candidate));
        origin.push_back(kCorrectionItem);
    }
    cache_.insert(cache_.begin(), front.begin(), front.end());
    originIndex_.insert(originIndex_.begin(), origin.begin(), origin.end());
}

bool PinyinSession::decodesTarget(std::string_view target) const {
    if (!ime_) {
        return false;
    }
    // 不复用 context_：它只保留当前上限内的结果。
    auto decodeHas = [this, target](const std::string &keys) {
        libime::PinyinContext probe(ime_.get());
        probe.setMaxSentenceLength(35);
        if (!probe.type(keys)) {
            return false;
        }
        for (const auto &result : probe.candidates()) {
            if (result.toString() == target) {
                return true;
            }
        }
        return false;
    };
    if (decodeHas(converts() ? converted_ : keys_)) {
        return true;
    }
    if (converts()) {
        // 双拼原始键也当简拼试一遍，与候选列表的补充路径一致。
        if (decodeHas(keys_)) {
            return true;
        }
        return false;
    }
    if (corrector_ && corrector_->shouldRepair(keys_)) {
        for (const auto &variant : corrector_->variants(keys_)) {
            if (decodeHas(variant.keys)) {
                return true;
            }
        }
    }
    // 容错切分补出来的串与候选列表同一口径。
    if (corrector_ && !Corrector::isValidPinyin(keys_)) {
        for (const auto &variant : corrector_->segments(keys_, kMaxSegmentVariants)) {
            if (decodeHas(variant.keys)) {
                return true;
            }
        }
    }
    return false;
}

bool PinyinSession::select(std::size_t idx, std::string &text,
                           bool *complete) {
    if (complete) {
        *complete = false;
    }
    if (!context_ || idx >= candidates().size()) {
        return false;
    }
    if (learning_) {
        tracker_.noteOperation();
    }
    const std::size_t origin = originIndex_[idx];
    const bool typoFix = cache_[idx].typoFix;
    const std::string typoWrongKeys = cache_[idx].typoWrongKeys;
    const std::string typoRightKeys = cache_[idx].typoRightKeys;
    // 学习要判断「候选数 ≥2 且不是第 1 条」，上屏前先取下来。
    SelectionInfo selectionInfo;
    selectionInfo.count = candidates().size();
    selectionInfo.index = idx;
    // 选的是后面的条目：原第 1 名要记下来，简拼键据此给它降权。
    // 选第 1 条时不记，免得把别的串的第一名带进抑制。
    std::string leadingSource;
    if (!cache_.empty()) {
        leadingSource = cache_.front().plainText.empty()
                            ? cache_.front().text
                            : cache_.front().plainText;
    }
    if (idx >= 1 && idx < cache_.size() && !leadingSource.empty()) {
        selectionInfo.leading = std::move(leadingSource);
    }
    if (typoFix) {
        selectionInfo.source = "typo";
    } else if (cache_[idx].fuzzy) {
        selectionInfo.source = "fuzzy";
    }
    // 上屏前把这条候选的信息取下来，select 之后缓存会失效。
    const std::string chosenKeys =
        origin == kCorrectionItem ? cache_[idx].source : keys_;
    // 分次选词要把原始整串留到拼完，后面的 keys_ 会被截掉。
    const std::string fullKeys = keys_;
    const bool corrected = cache_[idx].correction;
    selectionInfo.corrected = corrected;
    const bool sentence = cache_[idx].sentence;
    const bool phrase = cache_[idx].phrase;
    const bool emoji = cache_[idx].emoji;
    bool done = true;
    if (origin == kPhraseItem || origin == kEmojiItem) {
        // 短语、表情、符号整段上屏，不改拼音缓冲；由调用方在整段结束后清掉。
        text = cache_[idx].text;
    } else if (origin != kCorrectionItem) {
        context_->select(origin);
        // 只选了一部分不是失败：先拿到已确定的前缀，剩下的留给下一轮。
        text = context_->selectedSentence();
        done = context_->selected();
        if (!done) {
            // 前缀交给调用方上屏，缓冲里只留没选掉的拼音。
            const std::size_t consumed = context_->selectedLength();
            if (consumed == 0) {
                // 一个音节都没吃掉，再选也是原地打转，按失败处理。
                text.clear();
                return false;
            }
            // 同一串分几次拼：记下原始整串与已拼出的部分。
            if (learning_ && !fullKeys.empty()) {
                if (assemblyKeys_.empty()) {
                    assemblyKeys_ = fullKeys;
                }
                assemblyText_ += text;
                tracker_.notePartial(text, assemblyKeys_);
            }
            context_->erase(0, consumed);
            // consumed 是已确定部分在还原串里的字节数。双拼要按音节
            // 边界折算回原始键，否则会多删或少删一个键。
            const std::size_t drop =
                converts() ? rawOffsetForConverted(consumed) : consumed;
            if (drop <= keys_.size()) {
                keys_.erase(0, drop);
                if (drop <= rawKeys_.size()) {
                    rawKeys_.erase(0, drop);
                } else {
                    rawKeys_.clear();
                }
            } else {
                keys_.clear();
                rawKeys_.clear();
            }
            // 剩下的键按当前方案重新还原，再灌回缓冲。
            if (shuangpin_ != Scheme::None && !refillContext(keys_)) {
                keys_.clear();
                context_->clear();
            }
            cacheValid_ = false;
        }
    } else {
        // 修正串的候选直接上屏，原始缓冲随后由调用方清掉。
        // 模糊候选的展示文本带 (pinyin) 标注，上屏取纯文本。
        text = cache_[idx].plainText.empty() ? cache_[idx].text
                                             : cache_[idx].plainText;
    }
    if (complete) {
        *complete = done;
    }
    // 整段上屏即组句结束：撤销额度复位，下一串可以重新撤 3 个。
    if (done) {
        resetUnlearnGuard();
        ranker_.armDeletedMemory();
    }
    // 部分上屏不算一次选词证据，只有整段选完才记。短语与表情不进学习，
    // 但上屏文本要并进上下文尾巴，后面的候选才看得到它们。
    if (learning_ && done && !text.empty() && !phrase && !emoji) {
        if (!assemblyKeys_.empty()) {
            // 整串拼完：这次上屏只记最终结果，中间步骤不进学习。
            const std::string assembled = assemblyText_ + text;
            tracker_.noteCommit(text, assemblyKeys_,
                                classifySource(assemblyKeys_,
                                               utf8CharCount(assembled),
                                               corrected, sentence),
                                nullptr, true);
            assembledTargets_[assemblyKeys_] = assembled;
            assemblyKeys_.clear();
            assemblyText_.clear();
        } else {
            tracker_.noteCommit(text, chosenKeys,
                                classifySource(chosenKeys,
                                               utf8CharCount(text),
                                               corrected, sentence),
                                &selectionInfo);
        }
    } else if (learning_ && done && !text.empty()) {
        // 短语、表情、符号：不进学习，只进上下文。
        tracker_.noteContext(text);
    }
    if (typoFix && learning_ && done && !text.empty()) {
        // 选中常错提示：再记一次纠正对，同样走 1 秒干净窗口。
        tracker_.noteTypoFix(typoWrongKeys, typoRightKeys, text);
    }
    return true;
}

void PinyinSession::deleteCommitted(std::size_t count) {
    if (!learning_) {
        return;
    }
    // 删刚上屏的字先统一作废本次学习，再记删除短时记忆：
    // noteDelete 里的作废会清掉 1 秒内刚记下的旧记忆，新的一条放在后面。
    const bool recent = count > 0 && tracker_.lastCommitWithinRetractWindow();
    std::string text;
    std::string keys;
    std::string jinpin;
    if (recent) {
        text = tracker_.lastCommittedText();
        keys = tracker_.lastCommittedKeys();
        jinpin = jianpinOfDeleted(keys, text);
    }
    const bool reset = tracker_.noteDelete(count);
    if (recent && !reset) {
        ranker_.noteDeleted(keys, text, jinpin, true);
    }
    cacheValid_ = false;
}

bool PinyinSession::unlearnAllowed() const {
    if (!learning_ || unlearnUsed_ >= kUnlearnMaxPerInput) {
        return false;
    }
    return !hasUnlearn_ || now() - lastUnlearnAt_ >= kUnlearnCooldown;
}

bool PinyinSession::unlearn(const std::string &pattern,
                            const std::string &text) {
    if (pattern.empty() || text.empty() || !learning_) {
        return false;
    }
    // 防误触：冷却中或本次输入已撤满，直接不理；不动状态也不刷新时间戳。
    if (unlearnUsed_ >= kUnlearnMaxPerInput) {
        return false;
    }
    if (hasUnlearn_ && now() - lastUnlearnAt_ < kUnlearnCooldown) {
        return false;
    }
    // 先撤会话：置顶、证据与重打门一起清。
    bool changed = ranker_.unlearn(pattern, text);
    // 再撤全局；没有正向权重时由学习器改记抑制，抑制同样会衰减。
    // 钩子只写内存队列，落盘走学习器自己的节流。
    if (unlearnHook_) {
        unlearnHook_(pattern, text);
    }
    // Delete 降权的词也记短时记忆：当前组合还没结束先不命中，
    // 等缓冲清空或下一串输入时再生效。
    ranker_.noteDeleted(pattern, text, jianpinOfDeleted(pattern, text),
                        false);
    // 只有过了门、真执行撤销的那次才算额度：冷却从这一刻起算。
    // 会话里没东西可清、但全局写了抑制，同样算一次。
    ++unlearnUsed_;
    hasUnlearn_ = true;
    lastUnlearnAt_ = now();
    cacheValid_ = false;
    return changed;
}

void PinyinSession::resetUnlearnGuard() {
    unlearnUsed_ = 0;
    hasUnlearn_ = false;
}

std::string PinyinSession::jianpinOfDeleted(std::string_view keys,
                                            std::string_view text) const {
    const std::string plain = stripKeySeparators(keys);
    if (plain.empty()) {
        return {};
    }
    // 全拼键串：按音节取首字母。带撇号时按撇号断音节。
    std::vector<std::string> syllables;
    if (keys.find(kKeySeparator) != std::string_view::npos) {
        std::size_t start = 0;
        while (start <= keys.size()) {
            const auto quote = keys.find(kKeySeparator, start);
            const auto end =
                quote == std::string_view::npos ? keys.size() : quote;
            if (end > start) {
                syllables.emplace_back(keys.substr(start, end - start));
            }
            if (quote == std::string_view::npos) {
                break;
            }
            start = quote + 1;
        }
    } else {
        syllables = parseSyllables(plain);
    }
    if (syllables.size() >= 2) {
        std::string out;
        out.reserve(syllables.size());
        for (const auto &syllable : syllables) {
            if (!syllable.empty()) {
                out.push_back(syllable.front());
            }
        }
        if (out.size() >= 2 && out.size() <= kMaxAbbrevKeyLength &&
            out != plain) {
            return out;
        }
    }
    // 按键串本身已是简拼或取不出音节：按目标文本逐字查读音表取声母。
    if (charPinyin_ != nullptr) {
        const auto units = utf8Units(text);
        if (units.size() >= 2 && units.size() <= kMaxAbbrevKeyLength) {
            std::string out;
            out.reserve(units.size());
            bool ok = true;
            for (const auto unit : units) {
                const auto iter = charPinyin_->find(std::string(unit));
                if (iter == charPinyin_->end() || iter->second.empty() ||
                    iter->second.front().empty()) {
                    ok = false;
                    break;
                }
                out.push_back(iter->second.front().front());
            }
            if (ok && out.size() >= 2 && out != plain) {
                return out;
            }
        }
    }
    if (isAbbreviatedKeys(plain)) {
        return plain;
    }
    return {};
}

std::string PinyinSession::assemblyJianpin(std::string_view keys,
                                            std::string_view text) const {
    const auto units = utf8Units(text);
    if (units.size() < 2 || units.size() > kAssemblyMaxChars) {
        return {};
    }
    const auto valid = [&units](const std::string &out) {
        if (out.size() != units.size()) {
            return false;
        }
        for (const char c : out) {
            if (c < 'a' || c > 'z') {
                return false;
            }
        }
        return true;
    };
    // 按键音节与字数一致时按键就是准绳：wo hui tui ge xue xi → whtgxx。
    const std::string plain = stripKeySeparators(keys);
    const auto syllables = parseSyllables(plain);
    if (syllables.size() == units.size()) {
        std::string out;
        out.reserve(syllables.size());
        for (const auto &syllable : syllables) {
            if (!syllable.empty()) {
                out.push_back(syllable.front());
            }
        }
        if (valid(out)) {
            return out;
        }
    }
    // 按键是简拼或切不开时，按文本逐字查读音表取声母。
    if (charPinyin_ != nullptr) {
        std::string out;
        out.reserve(units.size());
        bool ok = true;
        for (const auto unit : units) {
            const auto iter = charPinyin_->find(std::string(unit));
            if (iter == charPinyin_->end() || iter->second.empty() ||
                iter->second.front().empty()) {
                ok = false;
                break;
            }
            out.push_back(iter->second.front().front());
        }
        if (ok && valid(out)) {
            return out;
        }
    }
    return {};
}

std::string PinyinSession::jianpinFor(std::string_view keys,
                                       std::string_view text) const {
    return jianpinOfDeleted(keys, text);
}

bool PinyinSession::finishBacktrackCommit(
    BacktrackState &state, GlobalLearner *learner, const std::string &app,
    const std::string &keys, const std::string &text,
    std::chrono::steady_clock::time_point now, bool canLearn) {
    if (!canLearn || !learning_ || text.empty() || keys.empty()) {
        return false;
    }
    const std::string jianpin = jianpinFor(keys, text);
    const bool alive = state.pendingAlive(now);
    bool applied = false;
    if (alive && !state.oldText.empty() && state.oldText != text) {
        const std::string oldKeys =
            state.oldKeys.empty() ? state.recentKeys : state.oldKeys;
        std::string oldJianpin =
            state.oldJianpin.empty()
                ? jianpinFor(oldKeys, state.oldText)
                : state.oldJianpin;
        if (oldJianpin == oldKeys) {
            oldJianpin.clear();
        }
        BacktrackCorrection record;
        record.oldText = state.oldText;
        record.newText = text;
        record.keys = keys;
        record.jianpin = jianpin;
        record.app = app;
        record.at = now;
        // 会话 / 上下文层：旧词证据清掉，新词强信号 + 置顶（含简拼）。
        ranker_.noteBacktrack(oldKeys, oldJianpin, record.oldText, keys,
                              jianpin, text);
        // 应用 / 全局层：旧词按 Delete 降权，新词按强信号写入并带简拼。
        if (learner != nullptr && learner->enabled()) {
            if (!oldKeys.empty()) {
                learner->unlearn(oldKeys, record.oldText, app);
            }
            if (!oldJianpin.empty() && oldJianpin != oldKeys) {
                learner->unlearn(oldJianpin, record.oldText, app);
            }
            learner->noteCorrection(keys, text, record.oldText, app, jianpin);
        }
        state.lastCorrection = record;
        state.hasLastCorrection = true;
        state.correction = record;
        state.correctionActive = true;
        state.correctionAt = now;
        state.pending = false;
        state.cursorMoved = false;
        state.deletedChars = 0;
        applied = true;
    } else {
        // 这一笔不是回溯纠正：上一次纠正过了这一笔就定案，不再可撤。
        state.correctionActive = false;
        if (alive) {
            state.pending = false;
            state.cursorMoved = false;
            state.deletedChars = 0;
        }
    }
    state.noteRecentCommit(text, keys, jianpin, app, now);
    cacheValid_ = false;
    return applied;
}

bool PinyinSession::cancelBacktrackCorrection(
    BacktrackState &state, GlobalLearner *learner,
    std::chrono::steady_clock::time_point now) {
    if (!state.correctionActive) {
        return false;
    }
    if (now - state.correctionAt > kBacktrackWindow ||
        !state.hasRecentCommit ||
        state.recentText != state.correction.newText) {
        state.correctionActive = false;
        return false;
    }
    bool changed = ranker_.cancelBacktrack();
    if (learner != nullptr && learner->enabled()) {
        changed = learner->cancelLastCorrection() || changed;
    }
    state.correctionActive = false;
    cacheValid_ = false;
    return changed;
}

void PinyinSession::expireSession() {
    tracker_.expireIfIdle();
    cacheValid_ = false;
}

void PinyinSession::resetSession() {
    tracker_.reset();
    clearLongCache();
    if (contextStale_) {
        resyncContext();
    }
    assemblyKeys_.clear();
    assemblyText_.clear();
    assembledTargets_.clear();
    fuzzyAbandonedKeys_.clear();
    fuzzyDelayKeys_.clear();
    fuzzyRevealed_ = false;
    fuzzyPageTurns_ = 0;
    fuzzyInputAt_ = now();
    fuzzyBackspaceRun_ = false;
    typoFixKeys_.clear();
    typoFixRevealed_ = false;
    typoFixInputAt_ = now();
    resetUnlearnGuard();
    cacheValid_ = false;
}

void PinyinSession::noteApp(std::string_view app) {
    tracker_.setApp(app);
    cacheValid_ = false;
}

void PinyinSession::cancelCompose() {
    assemblyKeys_.clear();
    assemblyText_.clear();
    if (learning_) {
        tracker_.noteAbandon();
    }
    cacheValid_ = false;
}

std::string PinyinSession::preedit() const {
    if (!context_) {
        return {};
    }
    // 双拼默认显示用户敲的原始键；ShowFullPinyin 打开时显示还原后的音节。
    // 已选上的汉字始终在前。
    if (shuangpin_ != Scheme::None) {
        const std::string selected = context_->selectedSentence();
        const std::string rest =
            (showFullPinyin_ && converts()) ? converted_ : keys_;
        if (selected.empty()) {
            return rest;
        }
        return rest.empty() ? selected : selected + " " + rest;
    }
    // 全拼直接显示敲进去的串：撇号原位，libime 渲染会在撇号两边加空格。
    return keys_;
}

} // namespace huixin
