#include "pinyin_core.h"

#include <fcitx-utils/log.h>
#include <libime/core/languagemodel.h>
#include <libime/core/lattice.h>
#include <libime/core/userlanguagemodel.h>
#include <libime/pinyin/pinyincontext.h>
#include <libime/pinyin/pinyindecoder.h>
#include <libime/pinyin/pinyindictionary.h>
#include <libime/pinyin/pinyinime.h>

// 纠错档从 libime 1.1.7 才有；老的 1.0.x 上只用内置邻键表。
#if __has_include(<libime/pinyin/pinyincorrectionprofile.h>)
#define HUIXIN_HAS_PINYIN_CORRECTION 1
#include <libime/pinyin/pinyincorrectionprofile.h>
#endif

#include <algorithm>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iterator>
#include <memory>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace huixin {

namespace {

/// 系统拼音词库的常见位置。前两条是仓库约定的顺序，后两条是
/// Ubuntu/Debian 实际安装名，兜底用。
const char *const kDictPaths[] = {
    "/usr/share/fcitx5/pinyin/dictionaries/pinyin.dict",
    "/usr/share/libime/pinyin.dict",
    "/usr/share/fcitx5/pinyin/dictionaries/sc.dict",
    "/usr/share/libime/sc.dict",
};

/// 语言模型的位置。最后一条是 Debian 系 libime-data 的实际目录。
const char *const kModelPaths[] = {
    "/usr/share/fcitx5/pinyin/dictionaries/zh_CN.lm",
    "/usr/share/libime/zh_CN.lm",
    "/usr/lib/x86_64-linux-gnu/libime/zh_CN.lm",
};

/// 原始串的候选条数上限。合法串就出这么多，与旧行为一致。
constexpr std::size_t kMaxCandidates = 20;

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

/// 每个修正串最多取几条候选。留一页，其余名额给原始串，
/// 免得修键把词库候选整个挤掉。
constexpr std::size_t kPerVariantCandidates = 5;

/// 整串切不出音节时，裸串（英文/缩写）在尾部时的目标位置。
/// 前三名不动，头部顺序不受影响。
constexpr std::size_t kLiteralPosition = 3;

/// 规则修键只处理这么长的串。再长基本是乱敲，逐位试没有意义。
constexpr std::size_t kMaxRepairableKeys = 16;

/// 解析类串的深度解码：n-best 放宽到这么多，让浅层漏掉的句子进来。
/// 直接调解码器，不动共享 IME 的 n-best 设置。
constexpr std::size_t kDeepNBest = 64;

/// 深度解码最多扫这么多条，按文本去重后再并入候选。
constexpr std::size_t kDeepScan = kDeepNBest;

/// 深度解码最多补这么多条新句子，留出名额给原有候选。
constexpr std::size_t kMaxDeepCandidates = 4;

/// 深度解码候选的规则名。与 typo / swap / delete / insert / neighbor
/// 并列，表示这条是放宽 n-best 后重新解码出来的句子。
const char *const kDeepRule = "deep";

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

std::string firstExisting(const char *const *paths, std::size_t count) {
    std::error_code ec;
    for (std::size_t i = 0; i < count; ++i) {
        if (std::filesystem::is_regular_file(paths[i], ec)) {
            return paths[i];
        }
    }
    return {};
}

/// 数据根目录，与 huixin-import 的 --to 缺省一致。
std::string dataHome() {
    if (const char *xdg = std::getenv("XDG_DATA_HOME"); xdg && *xdg) {
        return std::string(xdg) + "/huixin";
    }
    if (const char *home = std::getenv("HOME"); home && *home) {
        return std::string(home) + "/.local/share/huixin";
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

} // namespace

PinyinCore::PinyinCore(const std::string &dataRoot) : dataRoot_(dataRoot) {
    const auto dictPath =
        firstExisting(kDictPaths, std::size(kDictPaths));
    if (dictPath.empty()) {
        FCITX_WARN() << "找不到拼音词库，拼音输入退化为无候选";
        return;
    }

    const auto modelPath =
        firstExisting(kModelPaths, std::size(kModelPaths));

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
        FCITX_INFO() << "拼音词库: " << dictPath << " 语言模型: "
                     << (modelPath.empty() ? "libime 默认" : modelPath);
    } catch (const std::exception &e) {
        FCITX_WARN() << "拼音资源加载失败，退化为无候选: " << e.what();
        ime_.reset();
    }
    loadBigram();
    // 表情/符号表只在启动时读一次，按键路径上不碰文件。
    emoji_.load(defaultEmojiPath());
    emoji_.load(defaultSymbolsPath());
    if (emoji_.enabled()) {
        FCITX_INFO() << "huixin: 表情 " << emoji_.size() << " 条，符号 "
                     << emoji_.symbolCount() << " 条，坏行 "
                     << emoji_.badLines();
    }
}

PinyinCore::~PinyinCore() = default;

void PinyinCore::loadBigram() {
    const std::string root = dataRoot_.empty() ? dataHome() : dataRoot_;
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

void PinyinCore::setupCorrection() {
    // 敲错表启动时读一次，按键路径上只查内存。
    corrector_.load(defaultSystemTyposPath(), defaultUserTyposPath());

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
    FCITX_INFO() << "纠错档: libime Qwerty, 敲错表 " << corrector_.typoCount()
                 << " 条";
#else
    corrector_.setNeighborMap({});
    FCITX_INFO() << "纠错档: 内置邻键表, 敲错表 " << corrector_.typoCount()
                 << " 条";
#endif
}

PinyinSession::PinyinSession(std::shared_ptr<libime::PinyinIME> ime,
                             const Corrector *corrector,
                             SessionClock clock)
    : ime_(std::move(ime)), corrector_(corrector), ranker_(clock),
      tracker_(ranker_, std::move(clock)) {
    if (!ime_) {
        return;
    }
    context_ = std::make_unique<libime::PinyinContext>(ime_.get());
    context_->setMaxSentenceLength(35);
    scratch_ = std::make_unique<libime::PinyinContext>(ime_.get());
    scratch_->setMaxSentenceLength(35);
}

PinyinSession::~PinyinSession() = default;

bool PinyinSession::empty() const {
    return !context_ || context_->empty();
}

bool PinyinSession::type(std::string_view text) {
    if (!context_) {
        return false;
    }
    // 双拼：缓冲存原始键，context_ 里是还原过的音节串。
    // 还原不了就按全拼走，旧路径不变。
    if (shuangpin_ != Scheme::None) {
        const std::string before = keys_;
        keys_.append(text);
        if (refillContext(keys_)) {
            if (learning_) {
                tracker_.noteActivity();
            }
            cacheValid_ = false;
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
    if (!context_->type(text)) {
        return false;
    }
    keys_.append(text);
    if (learning_) {
        tracker_.noteActivity();
    }
    cacheValid_ = false;
    return true;
}

bool PinyinSession::backspace() {
    if (!context_) {
        return false;
    }
    const std::string before = keys_;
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
    }
    if (learning_) {
        tracker_.noteBackspace(before, keys_);
    }
    cacheValid_ = false;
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
    cacheValid_ = false;
}

void PinyinSession::clear() {
    keys_.clear();
    variants_.clear();
    converted_.clear();
    hasConverted_ = false;
    spans_.clear();
    if (!context_) {
        return;
    }
    context_->clear();
    cacheValid_ = false;
}

void PinyinSession::decodeInto(const std::string &keys, bool correction,
                               const std::string &rule,
                               std::vector<Candidate> &out,
                               double *topScore,
                               bool requireSyllables) const {
    if (!scratch_) {
        return;
    }
    // 解码前先过一遍解析：整串切不成音节的串，解码只会给出逐字结果。
    // 简拼补充候选不看这一条：wj 这类串本来就切不出音节。
    if (requireSyllables && !Corrector::isValidPinyin(keys)) {
        return;
    }
    scratch_->clear();
    if (!scratch_->type(keys)) {
        return;
    }
    const auto &results = scratch_->candidates();
    if (topScore && !results.empty()) {
        *topScore = static_cast<double>(results[0].score());
    }
    const std::size_t take = std::min<std::size_t>(
        {results.size(), kPerVariantCandidates, kMaxCandidates - out.size()});
    for (std::size_t i = 0; i < take; ++i) {
        out.push_back(Candidate{results[i].toString(),
                                correction || hasCorrection(results[i]),
                                results[i].size() > 1, rule, keys, {}});
    }
}

void PinyinSession::decodeFuzzy(const std::string &variant,
                                std::unordered_set<std::string> &textSeen,
                                std::unordered_set<std::string> &keySeen,
                                std::vector<Candidate> &out) const {
    if (!scratch_ || out.size() >= kMaxFuzzyCandidates ||
        !Corrector::isValidPinyin(variant)) {
        return;
    }
    scratch_->clear();
    if (!scratch_->type(variant)) {
        return;
    }
    const auto &results = scratch_->candidates();
    for (std::size_t i = 0; i < results.size(); ++i) {
        if (i >= kPerVariantCandidates || out.size() >= kMaxFuzzyCandidates) {
            break;
        }
        std::string text = results[i].toString();
        // 去重键是「文本 + 音节位置」：同一段拼音上第一次出现的那条留下。
        const std::string key =
            text + "\x1f" + std::to_string(sentenceEnd(results[i]));
        if (!keySeen.insert(key).second || !textSeen.insert(text).second) {
            continue;
        }
        Candidate candidate{std::move(text), false, results[i].size() > 1,
                            "fuzzy", "", "模糊"};
        candidate.fuzzy = true;
        // 学习按用户实际敲的串记，不按等价写法记。
        candidate.source = keys_;
        out.push_back(std::move(candidate));
    }
}

std::vector<DeepItem> PinyinSession::deepDecode(const std::string &decodeKeys) const {
    std::vector<DeepItem> out;
    if (!ime_ || !scratch_ || decodeKeys.empty() ||
        decodeKeys.size() > kMaxRepairableKeys) {
        return out;
    }
    // 直接走解码器，不改共享 IME 的 n-best 状态，免得作废所有缓冲。
#ifdef HUIXIN_HAS_PINYIN_CORRECTION
    auto graph = libime::PinyinEncoder::parseUserPinyin(
        decodeKeys, ime_->correctionProfile().get(), ime_->fuzzyFlags());
#else
    auto graph =
        libime::PinyinEncoder::parseUserPinyin(decodeKeys, ime_->fuzzyFlags());
#endif
    libime::Lattice lattice;
    if (!ime_->decoder()->decode(lattice, graph, kDeepNBest,
                                 ime_->model()->beginState())) {
        return out;
    }
    // 这里只截扫描范围；哪些是真正新增的由调用方按已有候选去重后再限量。
    const std::size_t scan = std::min(lattice.sentenceSize(), kDeepScan);
    for (std::size_t i = 0; i < scan; ++i) {
        const auto &sentence = lattice.sentence(i);
        std::string text = sentence.toString();
        if (text.empty()) {
            continue;
        }
        out.push_back(DeepItem{std::move(text),
                               static_cast<double>(sentence.score()),
                               sentence.size() > 1});
    }
    return out;
}

const std::vector<Candidate> &PinyinSession::candidates() const {
    if (!context_) {
        cache_.clear();
        base_.clear();
        originIndex_.clear();
        ranked_.clear();
        phraseCount_ = 0;
        cacheValid_ = true;
        return cache_;
    }
    if (!cacheValid_) {
        cache_.clear();
        base_.clear();
        originIndex_.clear();
        ranked_.clear();
        variants_.clear();
        phraseCount_ = 0;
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
        double correctionTop = 0.0;
        bool hasCorrectionTop = false;
        for (const auto &variant : variants_) {
            const std::size_t before = cache_.size();
            double topScore = 0.0;
            decodeInto(variant.keys, true, ruleName(variant.rule), cache_,
                       &topScore);
            if (cache_.size() > before) {
                if (!hasCorrectionTop || topScore > correctionTop) {
                    correctionTop = topScore;
                    hasCorrectionTop = true;
                }
                for (std::size_t i = before; i < cache_.size(); ++i) {
                    originIndex_.push_back(kCorrectionItem);
                    seen.insert(cache_[i].text);
                }
            }
        }

        // 原始串候选接在后面，按文本去重。
        const auto &results = context_->candidates();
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
        // 原始串照旧占满 kMaxCandidates；修正串的名额是额外加的。
        const std::size_t room = kMaxCandidates;
        std::size_t added = 0;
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
        if (!decodeKeys.empty() && !Corrector::isValidPinyin(decodeKeys) &&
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
        if (fuzzy_.any()) {
            const auto variants = expand(decodeKeys, fuzzy_);
            for (const auto &variant : variants) {
                if (variant == decodeKeys) {
                    continue;
                }
                decodeFuzzy(variant, seen, positionSeen, cache_);
            }
            originIndex_.resize(cache_.size(), kCorrectionItem);
        }

        // 权重表里学过、这一轮 libime 没给出的目标，补到最前面。
        // 来源只认当前生效的权重表；没有钩子或表里没有就什么都不加。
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
                cache_.insert(cache_.begin(), learned.begin(), learned.end());
                originIndex_.insert(originIndex_.begin(), learnedOrigin.begin(),
                                    learnedOrigin.end());
            }
        }
        // 解析类串：主路径照常解码，但浅层 n-best 只会给出近邻句子，
        // 目标句子常常落在 20 名之外。深度解码再取一遍 n-best 句子，
        // 按文本去重后插进原始候选段，一起进重排池；
        // 已有候选的相对顺序不变，救回的句子按深度名次落位。
        // 合法串不走这里，解码路径逐字节不变。
        std::size_t deepAdded = 0;
        if (corrector_ && !Corrector::isValidPinyin(decodeKeys) &&
            decodeKeys.size() <= kMaxRepairableKeys) {
            const auto deep = deepDecode(decodeKeys);
            if (!deep.empty()) {
                std::unordered_set<std::string> present;
                present.reserve(cache_.size());
                for (const auto &candidate : cache_) {
                    present.insert(candidate.text);
                }
                // 只在原始串候选段内找插位：修正/学习候选在前，模糊与裸串在后。
                std::size_t segBegin = 0;
                while (segBegin < cache_.size() &&
                       originIndex_[segBegin] >= results.size()) {
                    ++segBegin;
                }
                std::size_t segEnd = segBegin;
                while (segEnd < cache_.size() &&
                       originIndex_[segEnd] < results.size()) {
                    ++segEnd;
                }
                // 深度名次是解码器里的绝对名次；原始段只占前 20 条。
                // 落位一律限制在段内，越界就放段尾。
                const std::size_t segLen = segEnd - segBegin;
                std::size_t at = segBegin;
                for (std::size_t j = 0;
                     j < deep.size() && deepAdded < kMaxDeepCandidates; ++j) {
                    const auto &item = deep[j];
                    if (present.count(item.text) != 0 ||
                        !seen.insert(item.text).second) {
                        continue;
                    }
                    const std::size_t want =
                        segBegin +
                        std::min(j < segLen ? j : segLen - 1, segLen - 1);
                    while (at < want) {
                        ++at;
                    }
                    cache_.insert(
                        cache_.begin() + static_cast<std::ptrdiff_t>(at),
                        Candidate{item.text, true, item.sentence, kDeepRule,
                                  keys_, {}});
                    originIndex_.insert(
                        originIndex_.begin() + static_cast<std::ptrdiff_t>(at),
                        kCorrectionItem);
                    ++at;
                    ++segEnd;
                    ++deepAdded;
                }
            }
        }
        // 修正候选加上原始串可能超过总上限，截断。模糊音开着时上限放宽 1.5 倍；
        // 深度通道并入的句子不计入原有名额，另行放宽。
        const std::size_t limit =
            (fuzzy_.any() ? kMaxFuzzyCandidates : kMaxTotalCandidates) +
            deepAdded;
        if (cache_.size() > limit) {
            cache_.resize(limit);
            originIndex_.resize(limit);
        }
        base_ = cache_;
        rerank();
        cacheValid_ = true;
        // 短语与表情/符号在重排之后插：拼音候选之间的相对顺序完全不受影响。
        // 两者同一层，短语在前、表情在后。
        std::vector<Candidate> whole;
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
    }
    return cache_;
}

void PinyinSession::rerank() const {
    if (!learning_ || base_.empty()) {
        return;
    }
    std::vector<RankItem> items;
    items.reserve(base_.size());
    for (const auto &candidate : base_) {
        items.push_back(RankItem{
            candidate.text,
            classifySource(candidate.source, utf8CharCount(candidate.text),
                           candidate.correction, candidate.sentence)});
    }
    ranked_ = ranker_.rank(items, keys_, tracker_.lastCommittedText());
    if (ranked_.size() != base_.size()) {
        return;
    }
    // 双轨只在同一 base 列表内调序：会话最优、通用最优、其余按基础顺序。
    // 两个最优相同或会话证据不够强时退回单轨。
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

    // 模糊组整体排在精确组之后。精确组内部的相对顺序原样保留；
    // 全关时没有任何模糊候选，这一段不生效。
    if (fuzzy_.any()) {
        std::stable_partition(order.begin(), order.end(),
                              [this](std::size_t index) {
                                  return !base_[index].fuzzy;
                              });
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

    // ranked_ 跟着 cache_ 一起重排，rankScores() 保持与列表同序。
    std::vector<RankedIndex> scores(base_.size());
    for (const auto &row : ranked_) {
        scores[row.baseIndex] = row;
    }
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

bool PinyinSession::decodesTarget(std::string_view target) const {
    if (!ime_) {
        return false;
    }
    // 不复用 context_：它只保留当前上限内的结果。
    auto decodeHas = [this, target](const std::string &keys) {
        // 解析类串按候选通道同口径放宽 n-best 再解，救回的句子才算可解。
        // 直接走解码器，不改共享 IME 的 n-best，免得作废别的缓冲。
        if (!Corrector::isValidPinyin(keys)) {
#ifdef HUIXIN_HAS_PINYIN_CORRECTION
            auto graph = libime::PinyinEncoder::parseUserPinyin(
                keys, ime_->correctionProfile().get(), ime_->fuzzyFlags());
#else
            auto graph = libime::PinyinEncoder::parseUserPinyin(
                keys, ime_->fuzzyFlags());
#endif
            libime::Lattice lattice;
            if (!ime_->decoder()->decode(lattice, graph, kDeepScan,
                                         ime_->model()->beginState())) {
                return false;
            }
            for (std::size_t i = 0; i < lattice.sentenceSize(); ++i) {
                if (lattice.sentence(i).toString() == target) {
                    return true;
                }
            }
            return false;
        }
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
    const std::size_t origin = originIndex_[idx];
    // 上屏前把这条候选的信息取下来，select 之后缓存会失效。
    const std::string chosenKeys =
        origin == kCorrectionItem ? cache_[idx].source : keys_;
    const bool corrected = cache_[idx].correction;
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
            context_->erase(0, consumed);
            // consumed 是已确定部分在还原串里的字节数。双拼要按音节
            // 边界折算回原始键，否则会多删或少删一个键。
            const std::size_t drop =
                converts() ? rawOffsetForConverted(consumed) : consumed;
            if (drop <= keys_.size()) {
                keys_.erase(0, drop);
            } else {
                keys_.clear();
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
        text = cache_[idx].text;
    }
    if (complete) {
        *complete = done;
    }
    // 部分上屏不算一次选词证据，只有整段选完才记。短语与表情不进学习。
    // 深度解码候选不记证据：它来自放宽后的 n-best，记进去会抬高
    // Correction 来源占比，改动同一会话里其他候选的顺序。
    const bool deep = cache_[idx].rule == kDeepRule;
    if (learning_ && done && !text.empty() && !phrase && !emoji && !deep) {
        tracker_.noteCommit(text, chosenKeys,
                            classifySource(chosenKeys,
                                           utf8CharCount(text), corrected,
                                           sentence));
    }
    return true;
}

void PinyinSession::deleteCommitted(std::size_t count) {
    if (!learning_) {
        return;
    }
    tracker_.noteDelete(count);
    cacheValid_ = false;
}

void PinyinSession::expireSession() {
    tracker_.expireIfIdle();
    cacheValid_ = false;
}

void PinyinSession::resetSession() {
    tracker_.reset();
    cacheValid_ = false;
}

void PinyinSession::noteApp(std::string_view app) {
    tracker_.setApp(app);
    cacheValid_ = false;
}

void PinyinSession::cancelCompose() {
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
    return context_->preedit();
}

} // namespace huixin
