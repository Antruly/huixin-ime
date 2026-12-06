#include "huixin.h"

#include <fcitx/addonfactory.h>
#include <fcitx/addonmanager.h>
#include <fcitx/candidatelist.h>
#include <fcitx/inputcontext.h>
#include <fcitx/inputpanel.h>
#include <fcitx/text.h>
#include <fcitx-utils/key.h>
#include <fcitx-utils/keysym.h>
#include <fcitx-utils/log.h>

#include <algorithm>
#include <cstddef>
#include <memory>
#include <string>

namespace huixin {

namespace {

/// 每页 5 个，配置项留到 M6。
constexpr int kPageSize = 5;

const fcitx::KeyList &selectionKeys() {
    static const fcitx::KeyList keys = {
        fcitx::Key(FcitxKey_1), fcitx::Key(FcitxKey_2),
        fcitx::Key(FcitxKey_3), fcitx::Key(FcitxKey_4),
        fcitx::Key(FcitxKey_5),
    };
    return keys;
}

/// 数字 1–5 在本页内的下标；其他键返回 -1。
int selectionIndex(const fcitx::Key &key) {
    if (!key.isSimple()) {
        return -1;
    }
    const auto sym = key.sym();
    if (sym >= FcitxKey_1 && sym <= FcitxKey_5) {
        return static_cast<int>(sym - FcitxKey_1);
    }
    return -1;
}

/// 只认 a–z，别把数字、符号喂进拼音缓冲。
char letterOf(const fcitx::Key &key) {
    if (key.isLAZ()) {
        return static_cast<char>(key.sym());
    }
    if (key.isUAZ()) {
        return static_cast<char>(key.sym() - FcitxKey_A + FcitxKey_a);
    }
    return 0;
}

class HuixinCandidateWord final : public fcitx::CandidateWord {
public:
    HuixinCandidateWord(Engine *engine, State *state, std::size_t index,
                        fcitx::Text text, bool correction)
        : fcitx::CandidateWord(std::move(text)), engine_(engine),
          state_(state), index_(index), correction_(correction) {}

    void select(fcitx::InputContext *inputContext) const override {
        engine_->commitCandidate(inputContext, state_, index_);
    }

    /// 走了纠错解码的候选。M3 的排序会用。
    bool correction() const { return correction_; }

private:
    Engine *engine_;
    State *state_;
    std::size_t index_;
    bool correction_;
};

} // namespace

State::State(PinyinCore *core)
    : session_(std::make_unique<PinyinSession>(core->ime())) {}

Engine::Engine(fcitx::Instance *instance)
    : factory_([this](fcitx::InputContext &) {
          return new State(&core_);
      }) {
    instance->inputContextManager().registerProperty("huixinState",
                                                     &factory_);
    FCITX_INFO() << "huixin " << HUIXIN_VERSION << " loaded";
}

void Engine::reset(const fcitx::InputMethodEntry &,
                   fcitx::InputContextEvent &event) {
    auto *inputContext = event.inputContext();
    auto *state = inputContext->propertyFor(&factory_);
    state->session()->clear();
    inputContext->inputPanel().reset();
    inputContext->updatePreedit();
    inputContext->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
}

void Engine::commitCandidate(fcitx::InputContext *inputContext, State *state,
                             std::size_t index) {
    auto *session = state->session();
    session->select(index);
    if (session->selected()) {
        inputContext->commitString(session->selectedSentence());
    }
    session->clear();
    updateUI(inputContext);
}

void Engine::updateUI(fcitx::InputContext *inputContext) {
    auto *state = inputContext->propertyFor(&factory_);
    auto *session = state->session();
    auto &panel = inputContext->inputPanel();
    panel.reset();

    if (!session->empty()) {
        const auto preedit = session->preedit();
        if (!preedit.empty()) {
            const fcitx::Text text(preedit);
            panel.setPreedit(text);
            panel.setClientPreedit(text);
        }

        const auto &candidates = session->candidates();
        if (!candidates.empty()) {
            auto list = std::make_unique<fcitx::CommonCandidateList>();
            list->setPageSize(kPageSize);
            list->setSelectionKey(selectionKeys());
            for (std::size_t i = 0; i < candidates.size(); ++i) {
                list->append<HuixinCandidateWord>(
                    this, state, i, fcitx::Text(candidates[i].text),
                    candidates[i].correction);
            }
            list->setGlobalCursorIndex(0);
            panel.setCandidateList(std::move(list));
        }
    }

    inputContext->updatePreedit();
    inputContext->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
}

void Engine::keyEvent(const fcitx::InputMethodEntry &,
                      fcitx::KeyEvent &keyEvent) {
    if (keyEvent.isRelease()) {
        return;
    }
    auto *inputContext = keyEvent.inputContext();
    auto *state = inputContext->propertyFor(&factory_);
    auto *session = state->session();

    // 词库没加载上：不做任何拦截，按键照常交给应用。
    if (!session->available()) {
        return;
    }

    const auto &key = keyEvent.key();
    if (key.isModifier()) {
        return;
    }

    if (key.check(FcitxKey_Escape)) {
        if (session->empty()) {
            return;
        }
        session->clear();
        updateUI(inputContext);
        keyEvent.filterAndAccept();
        return;
    }

    if (key.check(FcitxKey_BackSpace)) {
        if (session->empty()) {
            return;
        }
        session->backspace();
        updateUI(inputContext);
        keyEvent.filterAndAccept();
        return;
    }

    const int index = selectionIndex(key);
    if (index >= 0) {
        auto candidateList = inputContext->inputPanel().candidateList();
        if (!candidateList || candidateList->empty() ||
            index >= candidateList->size()) {
            return; // 没候选就别吞数字键
        }
        candidateList->candidate(index).select(inputContext);
        keyEvent.filterAndAccept();
        return;
    }

    if (key.check(FcitxKey_space)) {
        if (session->empty()) {
            return;
        }
        auto candidateList = inputContext->inputPanel().candidateList();
        if (!candidateList || candidateList->empty()) {
            return;
        }
        const int cursor = std::max(candidateList->cursorIndex(), 0);
        candidateList->candidate(cursor).select(inputContext);
        keyEvent.filterAndAccept();
        return;
    }

    const char letter = letterOf(key);
    if (letter != 0) {
        if (!session->type(std::string(1, letter))) {
            return;
        }
        updateUI(inputContext);
        keyEvent.filterAndAccept();
    }
}

} // namespace huixin

class HuixinEngineFactory final : public fcitx::AddonFactory {
public:
    fcitx::AddonInstance *create(fcitx::AddonManager *manager) override {
        return new huixin::Engine(manager->instance());
    }
};

FCITX_ADDON_FACTORY(HuixinEngineFactory);
