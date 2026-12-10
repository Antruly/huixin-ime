// huixin-jianpin-probe：简拼候选排序的离线断言。
// 自建会话，不读也不写用户数据；学习开关按场景单独设。
// 输出固定前缀，便于 grep：
//   jp: keys=<k> first=<词> ok=<0|1>
//   jp: keys=<k> contains=<词> ok=<0|1>
//   jp: keys=<k> learned=<词> first=<词> ok=<0|1>
//   jp: keys=<k> full_pinyin first=<词> ok=<0|1>
// 末行 total=<n> pass=<n> fail=<n>。
// 退出码：0 全过，1 有失败，3 词库或语言模型不可用。

#include "../src/pinyin_core.h"

#include <fcitx-utils/log.h>

#include <chrono>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace {

int gTotal = 0;
int gFailures = 0;

bool report(const std::string &line, bool ok) {
    ++gTotal;
    if (!ok) {
        ++gFailures;
    }
    std::printf("%s ok=%d\n", line.c_str(), ok ? 1 : 0);
    return ok;
}

/// 可推进的虚拟时钟，ranker 与 tracker 共用。
struct VirtualClock {
    std::chrono::steady_clock::time_point now{
        std::chrono::steady_clock::time_point{}};

    void advance(std::int64_t ms) { now += std::chrono::milliseconds(ms); }
};

huixin::SessionClock clockOf(const std::shared_ptr<VirtualClock> &clock) {
    return [clock]() { return clock->now; };
}

/// 候选列表里找文本的位置，找不到返回 -1。
long rankOf(const huixin::PinyinSession &session, const std::string &text) {
    const auto &candidates = session.candidates();
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        if (candidates[i].text == text) {
            return static_cast<long>(i);
        }
    }
    return -1;
}

std::string firstOf(const huixin::PinyinSession &session) {
    const auto &candidates = session.candidates();
    return candidates.empty() ? std::string() : candidates.front().text;
}

std::unique_ptr<huixin::PinyinSession> makeSession(huixin::PinyinCore &core) {
    auto clock = std::make_shared<VirtualClock>();
    auto session = std::make_unique<huixin::PinyinSession>(
        core.ime(), &core.corrector(), clockOf(clock));
    session->setLearningEnabled(true);
    session->setDualTrack(false);
    return session;
}

/// 一条简拼串的首选与入选检查。first / keep 都非空时两样都断言。
void checkKeys(huixin::PinyinCore &core, const std::string &keys,
               const std::string &first, const std::string &keep) {
    auto session = makeSession(core);
    if (!session->available() || !session->type(keys)) {
        report("jp: keys=" + keys + " first=-", false);
        return;
    }
    const std::string top = firstOf(*session);
    report("jp: keys=" + keys + " first=" + (top.empty() ? "-" : top),
           top == first);
    if (!keep.empty()) {
        report("jp: keys=" + keys + " contains=" + keep,
               rankOf(*session, keep) >= 0);
    }
}

/// 学过的词靠现有重打置顶机制爬回第一，不被静态顺序压住。
/// 打错删空再重打、上屏目标，与 retop / unlearn 探针是同一条路径。
void checkLearned(huixin::PinyinCore &core, const std::string &keys,
                  const std::string &target) {
    auto clock = std::make_shared<VirtualClock>();
    auto session = std::make_unique<huixin::PinyinSession>(
        core.ime(), &core.corrector(), clockOf(clock));
    session->setLearningEnabled(true);
    if (!session->available() || !session->type(keys)) {
        report("jp: keys=" + keys + " learned=" + target + " first=-", false);
        return;
    }
    if (rankOf(*session, target) < 0) {
        report("jp: keys=" + keys + " learned=" + target + " first=-", false);
        return;
    }
    // 打错再删空，重打同一串时选中目标：这是一次重打，排序器会置顶。
    while (!session->empty()) {
        if (!session->backspace()) {
            break;
        }
    }
    clock->advance(500);
    if (!session->type(keys)) {
        report("jp: keys=" + keys + " learned=" + target + " first=-", false);
        return;
    }
    std::string text;
    if (!session->select(static_cast<std::size_t>(rankOf(*session, target)),
                         text) ||
        text != target) {
        report("jp: keys=" + keys + " learned=" + target + " first=-", false);
        return;
    }
    clock->advance(200);
    session->type(keys);
    const std::string top = firstOf(*session);
    report("jp: keys=" + keys + " learned=" + target + " first=" + top,
           top == target);
}

/// 合法全拼不受简拼调序影响：读音和按键一样长，展开代价为 0。
void checkFullPinyinKept(huixin::PinyinCore &core, const std::string &keys,
                         const std::string &first) {
    auto session = makeSession(core);
    if (!session->available() || !session->type(keys)) {
        report("jp: keys=" + keys + " full_pinyin first=-", false);
        return;
    }
    const std::string top = firstOf(*session);
    report("jp: keys=" + keys + " full_pinyin first=" + top, top == first);
}

} // namespace

int main() {
    // 命令行输出要能直接比对，日志只留告警。
    fcitx::Log::setLogRule("default=3");

    huixin::PinyinCore core;
    if (!core.available()) {
        std::fprintf(stderr, "词库或语言模型不可用\n");
        return 3;
    }
    core.setupCorrection();

    // 简拼首选：二字简拼里「这个」要压过「中国」，「中国」仍在。
    checkKeys(core, "zg", "这个", "中国");
    // 简拼不是整体调序：这几个串原本的首选不能被改掉。
    checkKeys(core, "sm", "什么", "");
    checkKeys(core, "shihou", "时候", "");
    checkKeys(core, "yinwei", "因为", "");
    // 合法全拼原样不动。
    checkFullPinyinKept(core, "dale", "打了");
    // 用户手动选过的词照旧爬回第一。
    checkLearned(core, "zg", "中国");

    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
