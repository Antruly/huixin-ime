// huixin-mixed-probe：中英混输的离线断言。
// ASCII 串里拼音片段走候选通道，英文片段原样上屏；纯拼音逐字节不回归。
// 末行 total=<n> pass=<n> fail=<n>。退出码：0 全过，1 有失败，3 词库不可用。

#include "core/pinyin_core.h"

#include "core/platform.h"

#include <cstdio>
#include <string>
#include <vector>

namespace {

int gTotal = 0;
int gFailures = 0;

void report(const std::string &tag, const std::string &keys,
            const std::string &first, const std::string &want) {
    const bool ok = first == want;
    ++gTotal;
    if (!ok) {
        ++gFailures;
    }
    std::printf("%s: keys=%s first=%s ok=%d\n", tag.c_str(), keys.c_str(),
                first.c_str(), ok ? 1 : 0);
}

/// 一个串的首条候选；打不进去或没候选时为空串。
/// 走 type()：大小写由会话层折进缓冲，原样串另存。
std::string firstOf(huixin::PinyinCore &core, const std::string &keys) {
    huixin::PinyinSession session(core.ime(), &core.corrector());
    if (!session.available() || !session.type(keys)) {
        return {};
    }
    session.setAbbrevIndex(&core.abbrevIndex());
    const auto &candidates = session.candidates();
    return candidates.empty() ? std::string() : candidates.front().text;
}

} // namespace

int main() {
    // 输出要能直接比对，日志只留告警。
    huixin::platform::setLogLevel(huixin::platform::LogLevel::Error);

    huixin::PinyinCore core;
    if (!core.available()) {
        std::fprintf(stderr, "词库或语言模型不可用\n");
        return 3;
    }
    core.setupCorrection();

    struct Case {
        const char *tag;
        const char *keys;
        const char *want;
    };
    const std::vector<Case> cases = {
        {"mixed", "vim", "vim"},
        {"mixed", "Vim", "Vim"},
        {"mixed", "npm", "npm"},
        {"mixed", "hello", "hello"},
        {"mixed", "nihaovim", "你好vim"},
        {"mixed", "vimnihao", "vim你好"},
        {"mixed", "hellozhongguo", "hello中国"},
        {"pure", "nihao", "你好"},
        {"pure", "zhongguo", "中国"},
        {"pure", "ji'an", "吉安"},
        // 敲错串与半拼音串不让混输抢首条：整串解码/纠错给出的中文占第 1。
        {"yield", "fabyu", "发表于"},
        {"yield", "fangjlai", "放进来"},
        {"yield", "yzbcha", "一字不差"},
        {"yield", "jeiduan", "阶段"},
        {"yield", "zuiyoi", "最易哦"},
    };
    for (const auto &test : cases) {
        // 用例全是 ASCII 串，缓冲对非 ASCII 抛异常是既有约定，这里不接。
        const std::string first = firstOf(core, test.keys);
        report(test.tag, test.keys, first, test.want);
    }

    const int passed = gTotal - gFailures;
    std::printf("total=%d pass=%d fail=%d\n", gTotal, passed, gFailures);
    return gFailures == 0 ? 0 : 1;
}
