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

/// 候选条数上限。每页仍是 5。
constexpr std::size_t kMaxCandidates = 20;

/// 每次按键最多解码几个修正串。再多就是白花时间。
constexpr std::size_t kMaxDecodedVariants = 2;

/// 每个修正串最多取几条候选。留一页，其余名额给原始串，
/// 免得修键把词库候选整个挤掉。
constexpr std::size_t kPerVariantCandidates = 5;

/// 规则修键只处理这么长的串。再长基本是乱敲，逐位试没有意义。
constexpr std::size_t kMaxRepairableKeys = 16;

/// originIndex_ 里表示「这条来自修正串，不对应原始缓冲的候选」。
constexpr std::size_t kCorrectionItem = static_cast<std::size_t>(-1);

/// 候选标记。双轨打开且会话置信度超过它才出 ○。
constexpr double kDualSessionThreshold = 0.25;
constexpr const char *kSessionBadge = "●";
constexpr const char *kGeneralBadge = "○";

std::string firstExisting(const char *const *paths, std::size_t count) {
    std::error_code ec;
    for (std::size_t i = 0; i < count; ++i) {
        if (std::filesystem::is_regular_file(paths[i], ec)) {
            return paths[i];
        }
    }
    return {};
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

PinyinCore::PinyinCore() {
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
}

PinyinCore::~PinyinCore() = default;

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
    if (!context_ || !context_->backspace()) {
        return false;
    }
    const std::string before = keys_;
    if (!keys_.empty()) {
        keys_.pop_back();
    }
    if (learning_) {
        tracker_.noteBackspace(before, keys_);
    }
    cacheValid_ = false;
    return true;
}

void PinyinSession::clear() {
    keys_.clear();
    variants_.clear();
    if (!context_) {
        return;
    }
    context_->clear();
    cacheValid_ = false;
}

void PinyinSession::decodeInto(const std::string &keys, bool correction,
                               const std::string &rule,
                               std::vector<Candidate> &out) const {
    if (!scratch_) {
        return;
    }
    // 解码前先过一遍解析：整串切不成音节的串，解码只会给出逐字结果。
    if (!Corrector::isValidPinyin(keys)) {
        return;
    }
    scratch_->clear();
    if (!scratch_->type(keys)) {
        return;
    }
    const auto &results = scratch_->candidates();
    const std::size_t take = std::min<std::size_t>(
        {results.size(), kPerVariantCandidates, kMaxCandidates - out.size()});
    for (std::size_t i = 0; i < take; ++i) {
        out.push_back(Candidate{results[i].toString(),
                                correction || hasCorrection(results[i]),
                                results[i].size() > 1, rule, keys});
    }
}

const std::vector<Candidate> &PinyinSession::candidates() const {
    if (!context_) {
        cache_.clear();
        base_.clear();
        originIndex_.clear();
        ranked_.clear();
        cacheValid_ = true;
        return cache_;
    }
    if (!cacheValid_) {
        cache_.clear();
        base_.clear();
        originIndex_.clear();
        ranked_.clear();
        variants_.clear();

        // 合法串不修；只有不合法或命中敲错表才进修键。
        if (corrector_ && keys_.size() <= kMaxRepairableKeys &&
            corrector_->shouldRepair(keys_)) {
            for (const auto &variant : corrector_->variants(keys_)) {
                variants_.push_back(variant);
                if (variants_.size() >= kMaxDecodedVariants) {
                    break;
                }
            }
        }
        std::unordered_set<std::string> seen;
        for (const auto &variant : variants_) {
            const std::size_t before = cache_.size();
            decodeInto(variant.keys, true, ruleName(variant.rule), cache_);
            for (std::size_t i = before; i < cache_.size(); ++i) {
                originIndex_.push_back(kCorrectionItem);
                seen.insert(cache_[i].text);
            }
        }

        // 原始串候选接在后面，按文本去重。
        const auto &results = context_->candidates();
        const std::size_t room = kMaxCandidates - cache_.size();
        std::size_t added = 0;
        for (std::size_t i = 0; i < results.size() && added < room; ++i) {
            std::string text = results[i].toString();
            if (!seen.insert(text).second) {
                continue;
            }
            cache_.push_back(Candidate{std::move(text),
                                       hasCorrection(results[i]),
                                       results[i].size() > 1, "", keys_});
            originIndex_.push_back(i);
            ++added;
        }
        // 修正候选本身也可能超过 20 条，截断。
        if (cache_.size() > kMaxCandidates) {
            cache_.resize(kMaxCandidates);
            originIndex_.resize(kMaxCandidates);
        }
        base_ = cache_;
        rerank();
        cacheValid_ = true;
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
    ranked_ = ranker_.rank(items);
    if (ranked_.size() != base_.size()) {
        return;
    }

    // 会话最优是重排后第 1 条；通用最优是基础列表第 1 条。
    // 两者相同或置信度不够时退回单轨。
    const RankedIndex &sessionBest = ranked_.front();
    const bool dual = dualTrack_ && sessionBest.baseIndex != 0 &&
                      sessionBest.session > kDualSessionThreshold;

    // 每个 baseIndex 在 ranked_ 里的位置。
    std::vector<std::size_t> slotOfBase(ranked_.size());
    for (std::size_t i = 0; i < ranked_.size(); ++i) {
        slotOfBase[ranked_[i].baseIndex] = i;
    }
    const std::size_t generalSlot = slotOfBase[0];

    // 顺序用 ranked_ 的下标表示，保证同一候选只出现一次。
    std::vector<std::size_t> order;
    order.reserve(ranked_.size());
    if (dual) {
        order.push_back(0);
        order.push_back(generalSlot);
        // 其余按基础顺序；跳过已排的两条。
        for (std::size_t base = 0; base < ranked_.size(); ++base) {
            const std::size_t slot = slotOfBase[base];
            if (slot == 0 || slot == generalSlot) {
                continue;
            }
            order.push_back(slot);
        }
    } else {
        // 单轨：保持 rank() 的顺序，与 M4 一致。
        for (std::size_t i = 0; i < ranked_.size(); ++i) {
            order.push_back(i);
        }
    }

    std::vector<Candidate> reordered;
    std::vector<std::size_t> reorderedOrigin;
    std::vector<RankedIndex> reorderedRanked;
    reordered.reserve(base_.size());
    reorderedOrigin.reserve(base_.size());
    reorderedRanked.reserve(base_.size());
    for (std::size_t k = 0; k < order.size(); ++k) {
        const auto &row = ranked_[order[k]];
        Candidate candidate = base_[row.baseIndex];
        if (k == 0 && row.session > 0.0) {
            candidate.badge = kSessionBadge;
        }
        if (dual && k == 1) {
            candidate.badge = kGeneralBadge;
        }
        reordered.push_back(std::move(candidate));
        reorderedOrigin.push_back(originIndex_[row.baseIndex]);
        reorderedRanked.push_back(row);
    }
    cache_ = std::move(reordered);
    originIndex_ = std::move(reorderedOrigin);
    ranked_ = std::move(reorderedRanked);
}

void PinyinSession::setDualTrack(bool enabled) {
    if (dualTrack_ == enabled) {
        return;
    }
    dualTrack_ = enabled;
    cacheValid_ = false;
}

bool PinyinSession::select(std::size_t idx, std::string &text) {
    if (!context_ || idx >= candidates().size()) {
        return false;
    }
    const std::size_t origin = originIndex_[idx];
    // 上屏前把这条候选的信息取下来，select 之后缓存会失效。
    const std::string chosenKeys =
        origin == kCorrectionItem ? cache_[idx].source : keys_;
    const bool corrected = cache_[idx].correction;
    const bool sentence = cache_[idx].sentence;
    if (origin != kCorrectionItem) {
        context_->select(origin);
        if (!context_->selected()) {
            return false;
        }
        text = context_->selectedSentence();
    } else {
        // 修正串的候选直接上屏，原始缓冲随后由调用方清掉。
        text = cache_[idx].text;
    }
    if (learning_ && !text.empty()) {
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
    return context_ ? context_->preedit() : std::string();
}

} // namespace huixin
