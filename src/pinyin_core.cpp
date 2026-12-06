#include "pinyin_core.h"

#include <fcitx-utils/log.h>
#include <libime/core/languagemodel.h>
#include <libime/core/lattice.h>
#include <libime/core/userlanguagemodel.h>
#include <libime/pinyin/pinyincontext.h>
#include <libime/pinyin/pinyindecoder.h>
#include <libime/pinyin/pinyindictionary.h>
#include <libime/pinyin/pinyinime.h>

// 纠错标记从 libime 1.1.7 才有；老的 1.0.x 上候选一律不算纠错。
#if __has_include(<libime/pinyin/pinyincorrectionprofile.h>)
#define HUIXIN_HAS_PINYIN_CORRECTION 1
#endif

#include <exception>
#include <filesystem>
#include <iterator>
#include <memory>
#include <system_error>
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
        FCITX_INFO() << "拼音词库: " << dictPath
                     << " 语言模型: "
                     << (modelPath.empty() ? "libime 默认" : modelPath);
    } catch (const std::exception &e) {
        FCITX_WARN() << "拼音资源加载失败，退化为无候选: " << e.what();
        ime_.reset();
    }
}

PinyinCore::~PinyinCore() = default;

PinyinSession::PinyinSession(std::shared_ptr<libime::PinyinIME> ime)
    : ime_(std::move(ime)) {
    if (!ime_) {
        return;
    }
    context_ = std::make_unique<libime::PinyinContext>(ime_.get());
    context_->setMaxSentenceLength(35);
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
    cacheValid_ = false;
    return true;
}

bool PinyinSession::backspace() {
    if (!context_ || !context_->backspace()) {
        return false;
    }
    if (!keys_.empty()) {
        keys_.pop_back();
    }
    cacheValid_ = false;
    return true;
}

void PinyinSession::clear() {
    keys_.clear();
    if (!context_) {
        return;
    }
    context_->clear();
    cacheValid_ = false;
}

const std::vector<Candidate> &PinyinSession::candidates() const {
    if (!context_) {
        cache_.clear();
        cacheValid_ = true;
        return cache_;
    }
    if (!cacheValid_) {
        const auto &results = context_->candidates();
        cache_.clear();
        cache_.reserve(results.size());
        for (const auto &result : results) {
            cache_.push_back(Candidate{result.toString(),
                                       hasCorrection(result),
                                       result.size() > 1});
        }
        cacheValid_ = true;
    }
    return cache_;
}

void PinyinSession::select(std::size_t idx) {
    if (!context_ || idx >= context_->candidates().size()) {
        return;
    }
    context_->select(idx);
    cacheValid_ = false;
}

bool PinyinSession::selected() const {
    return context_ && context_->selected();
}

std::string PinyinSession::selectedSentence() const {
    return context_ ? context_->selectedSentence() : std::string();
}

std::string PinyinSession::preedit() const {
    return context_ ? context_->preedit() : std::string();
}

} // namespace huixin
