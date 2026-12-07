#include "pinyin_core.h"

#include <fcitx-utils/log.h>
#include <libime/core/languagemodel.h>
#include <libime/core/lattice.h>
#include <libime/core/userlanguagemodel.h>
#include <libime/pinyin/pinyincontext.h>
#include <libime/pinyin/pinyindecoder.h>
#include <libime/pinyin/pinyindictionary.h>
#include <libime/pinyin/pinyinencoder.h>
#include <libime/pinyin/pinyinime.h>

// 纠错档从 libime 1.1.7 才有；老的 1.0.x 上只用内置邻键表。
#if __has_include(<libime/pinyin/pinyincorrectionprofile.h>)
#define HUIXIN_HAS_PINYIN_CORRECTION 1
#include <libime/pinyin/pinyincorrectionprofile.h>
#endif

#include <exception>
#include <cstdlib>
#include <filesystem>
#include <fstream>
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
constexpr std::size_t kMaxCandidates = 40;

/// 解码 n-best。32 条足够把低频目标留在列表里，又不拖慢逐键解码。
constexpr std::size_t kDecodeNBest = 32;

/// 迁移来的用户词给一个略高于语言模型的词条代价，让它能进候选。
constexpr float kUserWordCost = -1.5F;

/// 每次按键最多解码几个修正串。再多就是白花时间。
constexpr std::size_t kMaxDecodedVariants = 2;

/// 每个修正串最多取几条候选。留一页，其余名额给原始串，
/// 免得修键把词库候选整个挤掉。
constexpr std::size_t kPerVariantCandidates = 5;

/// 规则修键只处理这么长的串。再长基本是乱敲，逐位试没有意义。
constexpr std::size_t kMaxRepairableKeys = 16;

/// originIndex_ 里表示「这条来自修正串，不对应原始缓冲的候选」。
constexpr std::size_t kCorrectionItem = static_cast<std::size_t>(-1);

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

/// 词条文件按 tab 分列。
std::vector<std::string> splitTabs(std::string_view line) {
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

/// 词条的拼音列用空格分音节，libime 的 addWord 收连写全拼。
std::string joinPinyin(std::string_view pinyin) {
    std::string out;
    for (const char c : pinyin) {
        if (c != ' ' && c != '\'' && c != '\t') {
            out.push_back(c);
        }
    }
    return out;
}

void addUserWords(libime::PinyinDictionary *dict,
                  const std::filesystem::path &path) {
    if (!dict) {
        return;
    }
    std::ifstream input(path);
    if (!input) {
        return;
    }
    std::string line;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty() || line.front() == '#') {
            continue;
        }
        const auto fields = splitTabs(line);
        if (fields.size() < 2 || fields[0].empty() || fields[1].empty()) {
            continue;
        }
        const std::string pinyin = joinPinyin(fields[1]);
        try {
            if (libime::PinyinEncoder::encodeFullPinyin(pinyin).empty()) {
                continue;
            }
        } catch (const std::exception &) {
            continue;
        }
        dict->addWord(libime::PinyinDictionary::UserDict, pinyin, fields[0],
                      kUserWordCost);
    }
}

} // namespace

PinyinCore::PinyinCore() : PinyinCore(std::string()) {}

PinyinCore::PinyinCore(std::string dataRoot) {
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
        if (!dataRoot.empty()) {
            addUserWords(dict.get(),
                         std::filesystem::path(dataRoot) / "learning" /
                             "words.tsv");
        }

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
        // 默认 n-best 偏小，低频目标进不了候选列表，miss 压不下去。
        ime_->setNBest(kDecodeNBest);
        FCITX_INFO() << "拼音词库: " << dictPath << " 语言模型: "
                     << (modelPath.empty() ? "libime 默认" : modelPath);
    } catch (const std::exception &e) {
        FCITX_WARN() << "拼音资源加载失败，退化为无候选: " << e.what();
        ime_.reset();
        return;
    }
    if (!dataRoot.empty()) {
        loadUserData(dataRoot);
    }
}

void PinyinCore::loadUserData(const std::string &dataRoot) {
    const std::filesystem::path learning =
        std::filesystem::path(dataRoot) / "learning";
    std::ifstream input(learning / "frequency.tsv");
    if (!input) {
        return;
    }
    std::string line;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty() || line.front() == '#') {
            continue;
        }
        const auto fields = splitTabs(line);
        if (fields.size() < 2 || fields[0].empty()) {
            continue;
        }
        char *end = nullptr;
        const double count = std::strtod(fields[1].c_str(), &end);
        if (end == nullptr || *end != '\0' || count <= 0.0) {
            continue;
        }
        userFrequency_[fields[0]] = count;
    }
}

double PinyinCore::userWordFrequency(std::string_view word) const {
    const auto iter = userFrequency_.find(std::string(word));
    if (iter == userFrequency_.end()) {
        return 0.0;
    }
    return iter->second;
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

void PinyinSession::setPageSize(int size) {
    pageSize_ = std::clamp(size, 3, 9);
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
                                results[i].size() > 1, rule, keys, {}});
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
        for (std::size_t i = 0;
             i < results.size() && cache_.size() < kMaxCandidates; ++i) {
            std::string text = results[i].toString();
            if (!seen.insert(text).second) {
                continue;
            }
            cache_.push_back(Candidate{std::move(text),
                                       hasCorrection(results[i]),
                                       results[i].size() > 1, "", keys_, {}});
            originIndex_.push_back(i);
        }
        // 修正候选本身也可能超过上限，截断。
        if (cache_.size() > kMaxCandidates) {
            cache_.resize(kMaxCandidates);
            originIndex_.resize(kMaxCandidates);
        }
        // 英文与「原样上屏」：键串本身也是候选，紧跟第一条。
        // 放在这里不改变中文候选的相对顺序；迁移来的英文词仍靠全局权重
        // 抬到首位。输入串切不成拼音时它就是唯一候选。
        if (!keys_.empty() && seen.insert(keys_).second) {
            Candidate literal{keys_, false, false, "", keys_, {}};
            const std::size_t at = cache_.empty() ? 0 : 1;
            cache_.insert(cache_.begin() + static_cast<long>(at),
                          std::move(literal));
            originIndex_.insert(originIndex_.begin() + static_cast<long>(at),
                                kCorrectionItem);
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
    ranked_ = ranker_.rank(items, keys_);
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

    // 标记只在这里定：单轨第 1 条，双轨前两条。
    std::vector<std::string> badges(order.size());
    if (dual) {
        badges[0] = "●";
        badges[1] = "○";
    } else if (!order.empty() && ranked_.front().session > 0.0) {
        badges[0] = "●";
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
        candidate.badge = std::move(badges[i]);
        reordered.push_back(std::move(candidate));
        reorderedOrigin.push_back(originIndex_[index]);
        reorderedScores.push_back(scores[index]);
    }
    cache_ = std::move(reordered);
    originIndex_ = std::move(reorderedOrigin);
    ranked_ = std::move(reorderedScores);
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
