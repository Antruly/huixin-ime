// huixin-coexist-probe：两个实例共用一个数据目录时的写盘合并断言。
// 虚拟时钟 + build/ 下临时数据根，逐条打印 coexist: <说明> ok=<0|1>，
// 末行 total=<n> pass=<n> fail=<n>。
// 覆盖：外部新增保留、外部删除不复活、外部抑制保留、同键本地改动胜、
// 无外部改动时两次刷盘字节不变。
// 退出码：0 全过，1 有失败，3 数据目录写不进去。

#include "../src/global_learner.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>

namespace {

int gTotal = 0;
int gFailures = 0;

bool report(const std::string &name, const std::string &detail, bool ok) {
    ++gTotal;
    if (!ok) {
        ++gFailures;
    }
    std::printf("coexist: %s %s ok=%d\n", name.c_str(), detail.c_str(),
                ok ? 1 : 0);
    return ok;
}

/// 虚拟时钟：起点固定，不读系统时间。
struct VirtualClock {
    std::chrono::system_clock::time_point now{
        std::chrono::system_clock::time_point(
            std::chrono::seconds(1799280000))};

    void tick() {
        now += std::chrono::hours(24);
    }
};

std::unique_ptr<huixin::GlobalLearner>
makeLearner(const std::filesystem::path &dir, VirtualClock &clock) {
    huixin::LearnConfig config;
    config.enabled = true;
    config.dir = dir.string();
    return std::make_unique<huixin::GlobalLearner>(
        config, [&clock] { return clock.now; });
}

void learn(huixin::GlobalLearner &learner, const std::string &pattern,
           const std::string &target, std::uint64_t session) {
    huixin::WeakSelection selection;
    selection.pattern = pattern;
    selection.target = target;
    selection.session = session;
    learner.noteSelection(selection);
}

bool has(huixin::GlobalLearner &learner, const std::string &pattern,
         const std::string &target) {
    return learner.find(pattern, target).has_value();
}

std::string readFile(const std::filesystem::path &path) {
    std::ifstream input(path, std::ios::in | std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(input)),
                       std::istreambuf_iterator<char>());
}

std::string sha256Of(const std::filesystem::path &path) {
    const std::string command = "sha256sum '" + path.string() + "' 2>/dev/null";
    std::FILE *pipe = ::popen(command.c_str(), "r");
    if (!pipe) {
        return {};
    }
    char buffer[256] = {};
    std::string out;
    while (std::fgets(buffer, sizeof(buffer), pipe)) {
        out += buffer;
    }
    ::pclose(pipe);
    const auto space = out.find(' ');
    return space == std::string::npos ? std::string() : out.substr(0, space);
}

/// 1：A、B 各学一条，先后刷盘，两条都在。
void runAddBoth(const std::filesystem::path &root, VirtualClock &clock) {
    const auto dir = root / "add-both";
    auto a = makeLearner(dir, clock);
    learn(*a, "cs", "测试", 1);
    a->flush();
    {
        auto b = makeLearner(dir, clock);
        learn(*b, "nihao", "你好", 1);
        b->flush();
    }
    a->flush();
    auto reader = makeLearner(dir, clock);
    const bool ok = has(*reader, "cs", "测试") &&
                    has(*reader, "nihao", "你好");
    report("add_both", "cs=1 nihao=1", ok);
}

/// 2：B 删掉 A 学的那条，A 再刷盘，被删的不复活、B 的还在。
void runExternalDelete(const std::filesystem::path &root,
                       VirtualClock &clock) {
    const auto dir = root / "external-delete";
    auto a = makeLearner(dir, clock);
    learn(*a, "cs", "测试", 1);
    a->flush();
    auto b = makeLearner(dir, clock);
    learn(*b, "nihao", "你好", 1);
    b->flush();
    b->dropEntry("cs", "测试", false);
    b->flush();
    a->flush();
    auto reader = makeLearner(dir, clock);
    const bool gone = !has(*reader, "cs", "测试");
    const bool kept = has(*reader, "nihao", "你好");
    report("external_delete",
           "cs=" + std::to_string(gone ? 0 : 1) +
               " nihao=" + std::to_string(kept ? 1 : 0),
           gone && kept);
}

/// 3：B 造抑制，A 学别的键后刷盘，抑制还在。
void runExternalSuppress(const std::filesystem::path &root,
                         VirtualClock &clock) {
    const auto dir = root / "external-suppress";
    auto a = makeLearner(dir, clock);
    learn(*a, "cs", "测试", 1);
    a->flush();
    auto b = makeLearner(dir, clock);
    b->unlearn("guo", "国");
    b->flush();
    learn(*a, "nihao", "你好", 1);
    a->flush();
    auto reader = makeLearner(dir, clock);
    const double weight = reader->suppression("guo", "国");
    char text[32];
    std::snprintf(text, sizeof(text), "%.4f", weight);
    const bool kept = std::abs(weight - 0.30) <= 1e-6;
    report("external_suppress", std::string("suppress=") + text,
           kept && has(*reader, "nihao", "你好"));
}

/// 4：同一个键两边都改，A 后刷盘，盘上该键等于 A 本地那一行。
void runLocalWins(const std::filesystem::path &root, VirtualClock &clock) {
    const auto dir = root / "local-wins";
    auto a = makeLearner(dir, clock);
    learn(*a, "cs", "测试", 1);
    a->flush();
    auto b = makeLearner(dir, clock);
    b->dropEntry("cs", "测试", false);
    learn(*b, "cs", "测试", 5);
    b->flush();
    learn(*a, "cs", "测试", 2);
    a->flush();
    const std::string disk = readFile(dir / "learning" / "weights.tsv");
    const std::string local = a->dump();
    const std::string key = "cs\t测试\t";
    const auto diskAt = disk.find(key);
    const auto localAt = local.find(key);
    const bool ok = !local.empty() && disk == local && localAt != std::string::npos &&
                    diskAt != std::string::npos;
    // 一行里只到行尾，用来把 w 与次数一起比。
    const auto lineTo = [](const std::string &text, std::size_t from) {
        const auto end = text.find('\n', from);
        return text.substr(from, end - from);
    };
    const bool sameRow =
        ok && lineTo(disk, diskAt) == lineTo(local, localAt);
    report("local_wins", ok && sameRow ? "disk=local" : "disk!=local",
           ok && sameRow);
}

/// 5：只有一个实例、没有外部改动，两次刷盘之间不改表，字节不变。
void runNoDrift(const std::filesystem::path &root, VirtualClock &clock) {
    const auto dir = root / "no-drift";
    auto a = makeLearner(dir, clock);
    learn(*a, "cs", "测试", 1);
    a->flush();
    const auto path = dir / "learning" / "weights.tsv";
    const std::string first = sha256Of(path);
    a->flush();
    const std::string second = sha256Of(path);
    const bool ok = !first.empty() && first == second;
    report("no_drift", "sha=" + first, ok);
}

} // namespace

int main() {
    // 夹具落在 build/ 下，不读也不写用户数据目录。
    const std::filesystem::path root("build/coexist-probe-fixture");
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    std::filesystem::create_directories(root, ec);
    if (ec) {
        std::fprintf(stderr, "夹具目录写不进去: %s\n", root.c_str());
        return 3;
    }

    VirtualClock clock;
    runAddBoth(root, clock);
    runExternalDelete(root, clock);
    runExternalSuppress(root, clock);
    runLocalWins(root, clock);
    runNoDrift(root, clock);

    std::filesystem::remove_all(root, ec);
    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
