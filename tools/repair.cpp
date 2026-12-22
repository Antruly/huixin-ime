// 一键修复实现：纯 POSIX，不依赖 Qt，doctor CLI 与设置中心共用。

#include "repair.h"

#include "core/platform.h"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <system_error>
#include <vector>

namespace huixin::repair {

namespace {

bool isAbsolute(const std::string &path) {
    return !path.empty() && path.front() == '/';
}

std::string envValue(const char *name) {
    const char *value = std::getenv(name);
    return value != nullptr ? std::string(value) : std::string();
}

std::string trim(std::string_view text) {
    std::size_t begin = 0;
    while (begin < text.size() &&
           std::isspace(static_cast<unsigned char>(text[begin])) != 0) {
        ++begin;
    }
    std::size_t end = text.size();
    while (end > begin &&
           std::isspace(static_cast<unsigned char>(text[end - 1])) != 0) {
        --end;
    }
    return std::string(text.substr(begin, end - begin));
}

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return text;
}

std::string join(const std::vector<std::string> &parts,
                 std::string_view sep) {
    std::string out;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) {
            out += sep;
        }
        out += parts[i];
    }
    return out;
}

bool readAll(const std::string &path, std::string &out) {
    out.clear();
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        return false;
    }
    out.assign(std::istreambuf_iterator<char>(input),
               std::istreambuf_iterator<char>());
    return !input.bad();
}

bool existsPath(const std::string &path) {
    if (path.empty()) {
        return false;
    }
    std::error_code ec;
    return std::filesystem::exists(std::filesystem::path(path), ec) && !ec;
}

bool isDirectory(const std::string &path) {
    std::error_code ec;
    return std::filesystem::is_directory(std::filesystem::path(path), ec) &&
           !ec;
}

bool removePath(const std::string &path) {
    std::error_code ec;
    const bool removed = std::filesystem::remove(std::filesystem::path(path), ec);
    return removed && !ec;
}

std::string dataRootOf(const Environment &env) {
    if (!env.dataRoot.empty()) {
        return env.dataRoot;
    }
    if (env.dataBase.empty()) {
        return {};
    }
    return env.dataBase + "/huixin";
}

std::string panelConfPath(const Environment &env) {
    return env.configBase + "/huixin/panel.conf";
}

std::string panelLockPath(const Environment &env) {
    return env.cacheBase + "/huixin/panel.lock";
}

std::string panelSocketPath(const Environment &env) {
    return env.cacheBase + "/huixin/panel.sock";
}

std::string panelPickSocketPath(const Environment &env) {
    return env.cacheBase + "/huixin/panel-pick.sock";
}

std::string xdgValue(const char *name, const std::string &home,
                     const char *fallback) {
    const std::string value = envValue(name);
    if (isAbsolute(value)) {
        return value;
    }
    if (home.empty()) {
        return {};
    }
    return home + "/" + fallback;
}

bool executableAt(const std::string &path) {
    return !path.empty() && ::access(path.c_str(), X_OK) == 0;
}

std::string resolveExecutable(const std::string &name) {
    std::error_code ec;
    const std::filesystem::path self =
        std::filesystem::read_symlink("/proc/self/exe", ec);
    if (!ec && !self.empty()) {
        const std::string sibling =
            (self.parent_path() / name).string();
        if (executableAt(sibling)) {
            return sibling;
        }
    }
    const std::string pathEnv = envValue("PATH");
    std::size_t start = 0;
    while (start <= pathEnv.size()) {
        const std::size_t end = pathEnv.find(':', start);
        const std::string dir = end == std::string::npos
                                    ? pathEnv.substr(start)
                                    : pathEnv.substr(start, end - start);
        if (!dir.empty()) {
            const std::string candidate = dir + "/" + name;
            if (executableAt(candidate)) {
                return candidate;
            }
        }
        if (end == std::string::npos) {
            break;
        }
        start = end + 1;
    }
    return name;
}

std::string defaultLibPath() {
    std::vector<std::string> candidates;
#ifdef HUIXIN_LIB_PATH
    candidates.emplace_back(HUIXIN_LIB_PATH);
#endif
    candidates.emplace_back("/usr/lib/x86_64-linux-gnu/fcitx5/libhuixin.so");
    candidates.emplace_back("/usr/lib/fcitx5/libhuixin.so");
    for (const auto &candidate : candidates) {
        if (existsPath(candidate)) {
            return candidate;
        }
    }
    std::error_code ec;
    const std::filesystem::path libRoot("/usr/lib");
    for (std::filesystem::directory_iterator it(
             libRoot, std::filesystem::directory_options::skip_permission_denied,
             ec),
         end;
         !ec && it != end; it.increment(ec)) {
        const std::filesystem::path candidate =
            it->path() / "fcitx5" / "libhuixin.so";
        if (existsPath(candidate.string())) {
            return candidate.string();
        }
    }
    return candidates.empty()
               ? std::string("/usr/lib/x86_64-linux-gnu/fcitx5/libhuixin.so")
               : candidates.front();
}

CommandResult runProcess(const std::vector<std::string> &argv,
                         int timeoutMs) {
    CommandResult result;
    if (argv.empty() || argv.front().empty()) {
        return result;
    }
    int fds[2];
    if (::pipe(fds) != 0) {
        return result;
    }
    ::fcntl(fds[0], F_SETFD, FD_CLOEXEC);
    ::fcntl(fds[1], F_SETFD, FD_CLOEXEC);
    const pid_t pid = ::fork();
    if (pid < 0) {
        ::close(fds[0]);
        ::close(fds[1]);
        return result;
    }
    if (pid == 0) {
        ::close(fds[0]);
        if (::dup2(fds[1], STDOUT_FILENO) < 0) {
            ::_exit(127);
        }
        const int devNull = ::open("/dev/null", O_WRONLY);
        if (devNull >= 0) {
            ::dup2(devNull, STDERR_FILENO);
            ::close(devNull);
        }
        ::close(fds[1]);
        std::vector<char *> raw;
        raw.reserve(argv.size() + 1);
        for (const auto &arg : argv) {
            raw.push_back(const_cast<char *>(arg.c_str()));
        }
        raw.push_back(nullptr);
        ::execvp(raw[0], raw.data());
        ::_exit(127);
    }
    result.started = true;
    ::close(fds[1]);
    ::fcntl(fds[0], F_SETFL, O_NONBLOCK);
    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::milliseconds(timeoutMs > 0
                                                        ? timeoutMs
                                                        : 4000);
    bool timedOut = false;
    bool eof = false;
    char buffer[4096];
    while (!eof) {
        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) {
            timedOut = true;
            break;
        }
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
            deadline - now);
        pollfd waiter{fds[0], POLLIN, 0};
        const int ready = ::poll(&waiter, 1,
                                 static_cast<int>(remaining.count()));
        if (ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }
        if (ready == 0) {
            timedOut = true;
            break;
        }
        const ssize_t n = ::read(fds[0], buffer, sizeof(buffer));
        if (n > 0) {
            result.out.append(buffer, static_cast<std::size_t>(n));
            continue;
        }
        if (n == 0) {
            eof = true;
            continue;
        }
        if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
            continue;
        }
        break;
    }
    ::close(fds[0]);
    int status = 0;
    while (true) {
        const pid_t waited = ::waitpid(pid, &status, WNOHANG);
        if (waited == pid) {
            break;
        }
        if (waited < 0 && errno != EINTR) {
            status = 0;
            break;
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            timedOut = true;
            ::kill(pid, SIGTERM);
            while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
            }
            break;
        }
        struct timespec pause {
            0, 10 * 1000 * 1000
        };
        ::nanosleep(&pause, nullptr);
    }
    if (timedOut && WIFEXITED(status) == 0 && WIFSIGNALED(status) == 0) {
        result.exitCode = -1;
    } else if (WIFEXITED(status)) {
        result.exitCode = WEXITSTATUS(status);
    } else if (WIFSIGNALED(status)) {
        result.exitCode = 128 + WTERMSIG(status);
    } else {
        result.exitCode = -1;
    }
    return result;
}

void defaultSleepMs(int ms) {
    if (ms <= 0) {
        return;
    }
    struct timespec req {};
    req.tv_sec = ms / 1000;
    req.tv_nsec = static_cast<long>(ms % 1000) * 1000L * 1000L;
    while (::nanosleep(&req, &req) != 0 && errno == EINTR) {
    }
}

bool defaultSocketHasPeer(const std::string &path) {
    if (path.empty() ||
        path.size() >= sizeof(sockaddr_un::sun_path)) {
        return false;
    }
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        return false;
    }
    sockaddr_un addr {};
    addr.sun_family = AF_UNIX;
    std::memcpy(addr.sun_path, path.c_str(), path.size() + 1);
    const bool connected =
        ::connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) == 0;
    ::close(fd);
    return connected;
}

template <typename Predicate>
bool waitFor(const Environment &env, int attempts, int intervalMs,
             Predicate predicate) {
    if (predicate()) {
        return true;
    }
    for (int i = 0; i < attempts; ++i) {
        if (env.sleepMs) {
            env.sleepMs(intervalMs);
        }
        if (predicate()) {
            return true;
        }
    }
    return false;
}

CommandResult runCommand(const Environment &env,
                         const std::vector<std::string> &argv) {
    if (env.run) {
        return env.run(argv);
    }
    return runProcess(argv, env.commandTimeoutMs);
}

bool ranOk(const CommandResult &result) {
    return result.started && result.exitCode == 0;
}

std::string readProcFile(const Environment &env, long long pid,
                         const char *name) {
    std::string content;
    const std::string path = env.procRoot + "/" + std::to_string(pid) + "/" +
                             name;
    if (!readAll(path, content)) {
        return {};
    }
    return content;
}

std::string procComm(const Environment &env, long long pid) {
    return trim(readProcFile(env, pid, "comm"));
}

std::string procArgv0Base(const Environment &env, long long pid) {
    const std::string cmdline = readProcFile(env, pid, "cmdline");
    if (cmdline.empty()) {
        return {};
    }
    const std::size_t nul = cmdline.find('\0');
    const std::string first =
        nul == std::string::npos ? cmdline : cmdline.substr(0, nul);
    const std::size_t slash = first.find_last_of('/');
    return slash == std::string::npos ? first : first.substr(slash + 1);
}

bool pidAlive(const Environment &env, long long pid) {
    if (pid <= 0) {
        return false;
    }
    const std::string dir =
        env.procRoot + "/" + std::to_string(pid);
    if (!isDirectory(dir)) {
        return false;
    }
    const std::string stat = readProcFile(env, pid, "stat");
    if (!stat.empty()) {
        const std::size_t close = stat.rfind(')');
        if (close != std::string::npos) {
            std::size_t pos = close + 1;
            while (pos < stat.size() &&
                   std::isspace(static_cast<unsigned char>(stat[pos])) != 0) {
                ++pos;
            }
            if (pos < stat.size() &&
                (stat[pos] == 'Z' || stat[pos] == 'X')) {
                return false;
            }
        }
        return true;
    }
    return !procComm(env, pid).empty() || !procArgv0Base(env, pid).empty();
}

bool isPanelProcess(const Environment &env, long long pid) {
    return procComm(env, pid) == "huixin-panel" ||
           procArgv0Base(env, pid) == "huixin-panel";
}

bool isFcitx5Process(const Environment &env, long long pid) {
    return procComm(env, pid) == "fcitx5" ||
           procArgv0Base(env, pid) == "fcitx5";
}

std::vector<long long> findPids(const Environment &env,
                                bool (*predicate)(const Environment &, long long)) {
    std::vector<long long> pids;
    std::error_code ec;
    const std::filesystem::path root(env.procRoot);
    if (!isDirectory(env.procRoot)) {
        return pids;
    }
    for (std::filesystem::directory_iterator it(
             root, std::filesystem::directory_options::skip_permission_denied,
             ec),
         end;
         !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().filename().string();
        if (name.empty()) {
            continue;
        }
        bool digits = true;
        for (const char ch : name) {
            if (ch < '0' || ch > '9') {
                digits = false;
                break;
            }
        }
        if (!digits) {
            continue;
        }
        long long pid = 0;
        try {
            pid = std::stoll(name);
        } catch (...) {
            continue;
        }
        if (pid > 0 && predicate(env, pid)) {
            pids.push_back(pid);
        }
    }
    std::sort(pids.begin(), pids.end());
    return pids;
}

std::vector<long long> findFcitx5Pids(const Environment &env) {
    return findPids(env, isFcitx5Process);
}

bool parseRunningStatus(const std::string &out) {
    std::size_t pos = 0;
    while (pos < out.size()) {
        const std::size_t nl = out.find('\n', pos);
        const std::string line =
            trim(nl == std::string::npos ? out.substr(pos)
                                         : out.substr(pos, nl - pos));
        if (line.rfind("running=", 0) == 0) {
            return line.substr(8) == "1";
        }
        if (nl == std::string::npos) {
            break;
        }
        pos = nl + 1;
    }
    return false;
}

struct PanelInspect {
    bool lockPresent = false;
    bool lockAlivePanel = false;
    bool statusRunning = false;
    long long lockPid = 0;
    bool running = false;
    bool staleLock = false;
};

PanelInspect inspectPanel(const Environment &env) {
    PanelInspect info;
    const CommandResult status =
        runCommand(env, {env.panelBin, "--status"});
    info.statusRunning =
        status.started && status.exitCode == 0 && parseRunningStatus(status.out);

    const std::string lockPath = panelLockPath(env);
    info.lockPresent = existsPath(lockPath);
    if (info.lockPresent) {
        std::string content;
        if (readAll(lockPath, content) && panelLockPid(content, info.lockPid)) {
            info.lockAlivePanel =
                pidAlive(env, info.lockPid) &&
                isPanelProcess(env, info.lockPid);
        }
    }
    info.running = info.statusRunning || info.lockAlivePanel;
    info.staleLock = info.lockPresent && !info.lockAlivePanel && !info.running;
    return info;
}

bool socketHasPeer(const Environment &env, const std::string &path) {
    if (env.socketHasPeer) {
        return env.socketHasPeer(path);
    }
    return defaultSocketHasPeer(path);
}

bool parseVisibleFalseLine(const std::string &line, bool &hasVisible,
                           bool &visibleFalse, std::string &replacement) {
    const std::string trimmed = trim(line);
    if (trimmed.empty() || trimmed.front() == '#' || trimmed.front() == ';' ||
        trimmed.front() == '[') {
        return false;
    }
    const std::size_t eq = line.find('=');
    if (eq == std::string::npos) {
        return false;
    }
    const std::string key = trim(std::string_view(line).substr(0, eq));
    if (key != "visible") {
        return false;
    }
    hasVisible = true;
    std::string value = trim(std::string_view(line).substr(eq + 1));
    if (value.size() >= 2 && value.front() == '"' && value.back() == '"') {
        value = value.substr(1, value.size() - 2);
    }
    const std::string lowered = lower(value);
    visibleFalse = lowered == "false" || lowered == "0" ||
                   lowered == "no" || lowered == "off";
    std::size_t indent = 0;
    while (indent < line.size() && line[indent] != '[' &&
           std::isspace(static_cast<unsigned char>(line[indent])) != 0) {
        ++indent;
    }
    replacement = line.substr(0, indent) + "visible=true";
    return true;
}

std::string describePlugin(const PluginStatus &status) {
    const std::string pid = status.pid > 0
                                ? "fcitx5(" + std::to_string(status.pid) + ")"
                                : std::string("fcitx5");
    switch (status.state) {
        case PluginState::NoProcess:
            return "fcitx5 未运行";
        case PluginState::NotLoaded:
            return pid + " 未映射 libhuixin.so";
        case PluginState::Fresh:
            return pid + " libhuixin.so 已加载";
        case PluginState::Stale:
            return pid + " 映射旧版：" + status.detail;
    }
    return pid;
}

std::string queryCurrentIm(const Environment &env) {
    const CommandResult result =
        runCommand(env, {env.fcitx5RemoteBin, "-n"});
    if (!ranOk(result)) {
        return {};
    }
    const std::string out = result.out;
    const std::size_t nl = out.find('\n');
    return trim(nl == std::string::npos ? out : out.substr(0, nl));
}

std::string queryState(const Environment &env) {
    const CommandResult result = runCommand(env, {env.fcitx5RemoteBin});
    const std::string text = trim(result.out);
    if (!text.empty()) {
        return text;
    }
    if (result.started && result.exitCode >= 0 && result.exitCode <= 2) {
        return std::to_string(result.exitCode);
    }
    return {};
}

std::string readLinkTarget(const std::filesystem::path &path) {
    std::error_code ec;
    const std::filesystem::path target =
        std::filesystem::read_symlink(path, ec);
    if (ec) {
        return {};
    }
    return target.string();
}

std::string mapFilesDeletedDetail(const Environment &env, long long pid) {
    const std::filesystem::path dir =
        std::filesystem::path(env.procRoot) / std::to_string(pid) /
        "map_files";
    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec) || ec) {
        return {};
    }
    for (std::filesystem::directory_iterator it(
             dir, std::filesystem::directory_options::skip_permission_denied,
             ec),
         end;
         !ec && it != end; it.increment(ec)) {
        const std::string target = readLinkTarget(it->path());
        if (target.find("libhuixin.so") != std::string::npos &&
            target.find("(deleted)") != std::string::npos) {
            return "map_files 链接带 (deleted)";
        }
    }
    return {};
}

bool readInstalledLib(const Environment &env, unsigned long long &inode,
                      long long &mtimeSec) {
    if (env.libPath.empty()) {
        return false;
    }
    struct stat info {};
    if (::stat(env.libPath.c_str(), &info) != 0 ||
        !S_ISREG(info.st_mode)) {
        return false;
    }
    inode = static_cast<unsigned long long>(info.st_ino);
    mtimeSec = static_cast<long long>(info.st_mtim.tv_sec);
    return true;
}

bool readBootTime(const Environment &env, long long &btime) {
    std::string text;
    if (!readAll(env.procRoot + "/stat", text)) {
        return false;
    }
    std::size_t pos = 0;
    while (pos < text.size()) {
        const std::size_t nl = text.find('\n', pos);
        const std::string line =
            nl == std::string::npos ? text.substr(pos)
                                    : text.substr(pos, nl - pos);
        if (line.rfind("btime ", 0) == 0) {
            try {
                btime = std::stoll(trim(line.substr(6)));
                return true;
            } catch (...) {
                return false;
            }
        }
        if (nl == std::string::npos) {
            break;
        }
        pos = nl + 1;
    }
    return false;
}

bool processStartedBefore(const Environment &env, long long pid,
                          long long libMtimeSec) {
    long long btime = 0;
    if (!readBootTime(env, btime)) {
        return false;
    }
    const std::string stat = readProcFile(env, pid, "stat");
    const std::size_t close = stat.rfind(')');
    if (close == std::string::npos) {
        return false;
    }
    std::istringstream fields(stat.substr(close + 1));
    std::vector<std::string> tokens;
    std::string token;
    while (fields >> token) {
        tokens.push_back(token);
    }
    if (tokens.size() < 20) {
        return false;
    }
    long long startTicks = 0;
    try {
        startTicks = std::stoll(tokens[19]);
    } catch (...) {
        return false;
    }
    long ticks = ::sysconf(_SC_CLK_TCK);
    if (ticks <= 0) {
        ticks = 100;
    }
    const double startSec =
        static_cast<double>(btime) +
        static_cast<double>(startTicks) / static_cast<double>(ticks);
    return startSec < static_cast<double>(libMtimeSec);
}

PluginStatus inspectPluginOne(const Environment &env, long long pid,
                              bool compareInode, unsigned long long libInode,
                              bool haveLibMtime, long long libMtimeSec) {
    PluginStatus status;
    status.pid = pid;
    std::string maps;
    if (!readAll(env.procRoot + "/" + std::to_string(pid) + "/maps", maps)) {
        status.state = PluginState::NotLoaded;
        status.detail = "读不了 maps";
        return status;
    }
    bool found = false;
    std::string staleDetail;
    std::size_t pos = 0;
    while (pos < maps.size()) {
        const std::size_t nl = maps.find('\n', pos);
        std::string line =
            nl == std::string::npos ? maps.substr(pos)
                                    : maps.substr(pos, nl - pos);
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        pos = nl == std::string::npos ? maps.size() : nl + 1;
        if (line.empty()) {
            continue;
        }
        std::size_t scan = 0;
        std::vector<std::string> tokens;
        while (tokens.size() < 5 && scan < line.size()) {
            while (scan < line.size() &&
                   std::isspace(static_cast<unsigned char>(line[scan])) != 0) {
                ++scan;
            }
            if (scan >= line.size()) {
                break;
            }
            const std::size_t end = scan;
            while (scan < line.size() &&
                   std::isspace(static_cast<unsigned char>(line[scan])) == 0) {
                ++scan;
            }
            tokens.push_back(line.substr(end, scan - end));
        }
        if (tokens.size() < 5 || scan >= line.size()) {
            continue;
        }
        while (scan < line.size() &&
               std::isspace(static_cast<unsigned char>(line[scan])) != 0) {
            ++scan;
        }
        const std::string path = line.substr(scan);
        if (path.find("libhuixin.so") == std::string::npos) {
            continue;
        }
        found = true;
        if (path.find("(deleted)") != std::string::npos) {
            if (staleDetail.empty()) {
                staleDetail = "映射带 (deleted)";
            }
            continue;
        }
        if (compareInode) {
            unsigned long long mappedInode = 0;
            try {
                mappedInode = std::stoull(tokens[4]);
            } catch (...) {
                mappedInode = 0;
            }
            if (mappedInode != libInode) {
                if (staleDetail.empty()) {
                    staleDetail = "inode 不一致（映射 " +
                                  std::to_string(mappedInode) +
                                  "，安装 " + std::to_string(libInode) + "）";
                }
            }
        }
    }
    if (!found) {
        status.state = PluginState::NotLoaded;
        status.detail = "未映射 libhuixin.so";
        return status;
    }
    if (staleDetail.empty()) {
        staleDetail = mapFilesDeletedDetail(env, pid);
    }
    if (!staleDetail.empty()) {
        status.state = PluginState::Stale;
        status.detail = staleDetail;
        return status;
    }
    if (haveLibMtime && processStartedBefore(env, pid, libMtimeSec)) {
        status.state = PluginState::Stale;
        status.detail = "fcitx5 启动时间早于 libhuixin.so";
        return status;
    }
    status.state = PluginState::Fresh;
    status.detail = "inode 一致";
    return status;
}

std::string describeSocketsBefore(bool panelSock, bool pickSock) {
    std::vector<std::string> names;
    if (panelSock) {
        names.emplace_back("panel.sock");
    }
    if (pickSock) {
        names.emplace_back("panel-pick.sock");
    }
    if (names.empty()) {
        return "无残留 socket";
    }
    return "存在 " + join(names, "、");
}

void cleanSocketIfResidual(const Environment &env, const std::string &path,
                           const std::string &name,
                           std::vector<std::string> &actions,
                           std::vector<std::string> &errors,
                           bool &removed) {
    if (!existsPath(path)) {
        return;
    }
    if (socketHasPeer(env, path)) {
        return;
    }
    if (removePath(path)) {
        removed = true;
        actions.push_back("删除残留 " + name);
    } else {
        errors.push_back("删不掉 " + name);
    }
}

} // namespace

int Report::fixedCount() const {
    return static_cast<int>(
        std::count_if(items.begin(), items.end(), [](const Item &item) {
            return item.result == Result::Fixed;
        }));
}

int Report::failedCount() const {
    return static_cast<int>(
        std::count_if(items.begin(), items.end(), [](const Item &item) {
            return item.result == Result::Failed;
        }));
}

int Report::manualCount() const {
    int count = 0;
    for (const auto &item : items) {
        if (item.result == Result::Failed ||
            (item.result == Result::Skipped && item.manual)) {
            ++count;
        }
    }
    return count;
}

const char *Report::overallStatus() const {
    if (failedCount() > 0) {
        return "fail";
    }
    if (manualCount() > 0) {
        return "warn";
    }
    return "ok";
}

Environment defaultEnvironment() {
    Environment env;
    env.home = envValue("HOME");
    env.configBase = xdgValue("XDG_CONFIG_HOME", env.home, ".config");
    env.cacheBase = xdgValue("XDG_CACHE_HOME", env.home, ".cache");
    env.dataBase = xdgValue("XDG_DATA_HOME", env.home, ".local/share");
    if (!env.dataBase.empty()) {
        env.dataRoot = env.dataBase + "/huixin";
    }
    env.procRoot = "/proc";
    env.libPath = defaultLibPath();
    env.panelBin = resolveExecutable("huixin-panel");
    env.fcitx5Bin = resolveExecutable("fcitx5");
    env.fcitx5RemoteBin = resolveExecutable("fcitx5-remote");
    env.systemdRunBin = resolveExecutable("systemd-run");
    env.run = [timeoutMs = env.commandTimeoutMs](
                  const std::vector<std::string> &argv) {
        return runProcess(argv, timeoutMs);
    };
    env.launchDetached = [](const std::vector<std::string> &argv) {
        return platform::spawnDetached(argv);
    };
    env.sleepMs = defaultSleepMs;
    env.socketHasPeer = defaultSocketHasPeer;
    return env;
}

PluginStatus inspectPlugin(const Environment &env) {
    const std::vector<long long> pids = findFcitx5Pids(env);
    if (pids.empty()) {
        return {PluginState::NoProcess, 0, "fcitx5 未运行"};
    }
    unsigned long long libInode = 0;
    long long libMtimeSec = 0;
    const bool haveLib = readInstalledLib(env, libInode, libMtimeSec);
    PluginStatus firstProblem;
    bool haveProblem = false;
    for (const long long pid : pids) {
        const PluginStatus status =
            inspectPluginOne(env, pid, haveLib, libInode, haveLib, libMtimeSec);
        if (status.state == PluginState::Fresh) {
            continue;
        }
        if (!haveProblem) {
            firstProblem = status;
            haveProblem = true;
        }
    }
    if (haveProblem) {
        return firstProblem;
    }
    return {PluginState::Fresh, pids.front(), "inode 一致"};
}

bool panelLockPid(std::string_view content, long long &pid) {
    const std::size_t nl = content.find('\n');
    const std::string line =
        trim(nl == std::string_view::npos ? content : content.substr(0, nl));
    if (line.empty()) {
        return false;
    }
    for (const char ch : line) {
        if (ch < '0' || ch > '9') {
            return false;
        }
    }
    try {
        const long long value = std::stoll(line);
        if (value <= 0) {
            return false;
        }
        pid = value;
        return true;
    } catch (...) {
        return false;
    }
}

bool panelConfHidden(const std::string &path) {
    std::string text;
    if (!readAll(path, text)) {
        return false;
    }
    std::string section;
    bool hidden = false;
    std::size_t pos = 0;
    while (pos < text.size()) {
        const std::size_t nl = text.find('\n', pos);
        std::string line =
            nl == std::string::npos ? text.substr(pos)
                                    : text.substr(pos, nl - pos);
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        pos = nl == std::string::npos ? text.size() : nl + 1;
        const std::string trimmed = trim(line);
        if (trimmed.empty() || trimmed.front() == '#' ||
            trimmed.front() == ';') {
            continue;
        }
        if (trimmed.front() == '[' && trimmed.back() == ']') {
            section = lower(trim(trimmed.substr(1, trimmed.size() - 2)));
            continue;
        }
        if (!section.empty() && section != "general") {
            continue;
        }
        bool hasVisible = false;
        bool visibleFalse = false;
        std::string replacement;
        if (parseVisibleFalseLine(line, hasVisible, visibleFalse,
                                  replacement) &&
            visibleFalse) {
            hidden = true;
        }
    }
    return hidden;
}

bool ensurePanelConfVisible(const std::string &path, bool &changed) {
    changed = false;
    std::string text;
    if (!readAll(path, text)) {
        std::error_code ec;
        if (std::filesystem::exists(std::filesystem::path(path), ec)) {
            return false;
        }
        return true;
    }
    std::string out;
    std::string section;
    bool sawNewline = false;
    std::size_t pos = 0;
    while (pos < text.size()) {
        const std::size_t nl = text.find('\n', pos);
        const std::string raw =
            nl == std::string::npos ? text.substr(pos)
                                    : text.substr(pos, nl - pos);
        std::string line = raw;
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        const std::string lineEnding =
            nl == std::string::npos ? std::string()
                                    : (nl > pos && text[nl - 1] == '\r' ? "\r\n"
                                                                        : "\n");
        pos = nl == std::string::npos ? text.size() : nl + 1;
        sawNewline = sawNewline || nl != std::string::npos;
        const std::string trimmed = trim(line);
        if (!trimmed.empty() && trimmed.front() == '[' &&
            trimmed.back() == ']') {
            section = lower(trim(trimmed.substr(1, trimmed.size() - 2)));
            out += line + lineEnding;
            continue;
        }
        if (trimmed.empty() || trimmed.front() == '#' ||
            trimmed.front() == ';' ||
            (!section.empty() && section != "general")) {
            out += line + lineEnding;
            continue;
        }
        bool hasVisible = false;
        bool visibleFalse = false;
        std::string replacement;
        if (parseVisibleFalseLine(line, hasVisible, visibleFalse,
                                  replacement) &&
            visibleFalse) {
            out += replacement + lineEnding;
            changed = true;
            continue;
        }
        out += line + lineEnding;
    }
    if (!changed) {
        return true;
    }
    if (!out.empty() && out.back() != '\n') {
        out += "\n";
    }
    (void)sawNewline;
    return platform::writeTextFile(path, out, true);
}

std::vector<ManualHint> dependencyHints(
    const std::vector<std::pair<std::string, std::string>> &advice) {
    std::vector<ManualHint> hints;
    for (const auto &entry : advice) {
        const std::string lowered = lower(entry.second);
        if (entry.second.find("不用单独处理") != std::string::npos) {
            continue;
        }
        if (lowered.find("apt ") != std::string::npos ||
            lowered.find("apt-get") != std::string::npos ||
            lowered.find("sudo") != std::string::npos ||
            lowered.find("dpkg") != std::string::npos) {
            hints.push_back({entry.first, entry.second});
        }
    }
    return hints;
}

Report runFix(const Environment &env, const std::vector<ManualHint> &hints) {
    Report report;
    const std::string confPath = panelConfPath(env);
    const std::string lockPath = panelLockPath(env);
    const std::string sockPath = panelSocketPath(env);
    const std::string pickPath = panelPickSocketPath(env);

    // 修复前的输入法状态与 fcitx5 是否在跑，供后续恢复判断。
    const std::string beforeIm = queryCurrentIm(env);
    const bool fcitxWasRunning = !findFcitx5Pids(env).empty();

    // a. 悬浮栏：先清残留锁与 socket，再修 panel.conf，最后拉起或显示。
    {
        Item item;
        item.id = "panel";
        item.name = "悬浮栏";
        std::vector<std::string> beforeParts;
        std::vector<std::string> actions;
        std::vector<std::string> errors;

        PanelInspect panel = inspectPanel(env);
        if (!panel.running) {
            beforeParts.emplace_back("running=0");
        } else {
            beforeParts.emplace_back("running=1");
        }
        if (panel.staleLock) {
            beforeParts.emplace_back("panel.lock 残留 PID " +
                                     std::to_string(panel.lockPid));
            if (removePath(lockPath)) {
                actions.push_back("删除残留 panel.lock");
            } else {
                errors.push_back("删不掉 panel.lock");
            }
        }
        const bool hidden = panelConfHidden(confPath);
        if (hidden) {
            beforeParts.emplace_back("visible=false");
        }
        bool confChanged = false;
        if (hidden) {
            if (ensurePanelConfVisible(confPath, confChanged)) {
                if (confChanged) {
                    actions.push_back("panel.conf visible=false→true");
                }
            } else {
                errors.push_back("改不了 panel.conf");
            }
        }

        bool removedSock = false;
        if (!panel.running && existsPath(sockPath)) {
            cleanSocketIfResidual(env, sockPath, "panel.sock", actions,
                                  errors, removedSock);
        }
        // panel-pick.sock 是插件 socket：fcitx5 在跑时绝不能动。
        if (!fcitxWasRunning && existsPath(pickPath)) {
            beforeParts.emplace_back("panel-pick.sock 残留");
            cleanSocketIfResidual(env, pickPath, "panel-pick.sock", actions,
                                  errors, removedSock);
        }

        bool launched = false;
        bool shown = false;
        if (!panel.running) {
            bool launchedBySystemd = false;
            if (!env.systemdRunBin.empty()) {
                const CommandResult started = runCommand(
                    env, {env.systemdRunBin, "--user",
                          "--unit=huixin-panel-toolbar",
                          "--property=Restart=on-failure", env.panelBin,
                          "--autostart"});
                if (ranOk(started)) {
                    launchedBySystemd = true;
                    actions.push_back("systemd-run 拉起 huixin-panel --autostart");
                }
            }
            auto waitRunning = [&]() {
                return waitFor(env, env.pollAttempts, env.pollIntervalMs,
                               [&]() { return inspectPanel(env).running; });
            };
            if (launchedBySystemd && waitRunning()) {
                launched = true;
            } else {
                if (env.launchDetached &&
                    env.launchDetached({env.panelBin, "--autostart"})) {
                    actions.push_back("后台拉起 huixin-panel --autostart");
                    if (waitRunning()) {
                        launched = true;
                    }
                }
            }
            if (!launched) {
                if (actions.empty()) {
                    actions.emplace_back("拉起 huixin-panel --autostart");
                }
                errors.push_back("拉起后 running=0");
            }
        } else if (hidden) {
            const CommandResult shownResult =
                runCommand(env, {env.panelBin, "--show"});
            if (ranOk(shownResult)) {
                shown = true;
                actions.push_back("huixin-panel --show");
            } else {
                errors.push_back("huixin-panel --show 失败");
            }
        }
        (void)shown;
        (void)removedSock;

        item.before = join(beforeParts, "；");
        if (item.before.empty()) {
            item.before = "正常";
        }
        item.action = actions.empty() ? "无需处理" : join(actions, "；");
        if (!errors.empty()) {
            item.result = Result::Failed;
            item.note = join(errors, "；");
        } else if (!actions.empty()) {
            item.result = Result::Fixed;
            item.note = "running=1";
        } else {
            item.result = Result::Ok;
        }
        report.items.push_back(std::move(item));
    }

    // b. fcitx5 插件：没跑就拉起；没映射 / 旧库先软加载，不行再重启。
    bool restartedFcitx = false;
    bool launchedFcitx = false;
    bool selectedHuixin = false;
    {
        Item item;
        item.id = "plugin";
        item.name = "fcitx5 插件";
        std::vector<std::string> actions;
        std::string error;
        PluginStatus status = inspectPlugin(env);
        const std::string before = describePlugin(status);
        bool changed = false;

        bool haveLib = false;
        {
            unsigned long long inode = 0;
            long long mtime = 0;
            haveLib = readInstalledLib(env, inode, mtime);
        }
        if (status.state != PluginState::Fresh && !haveLib) {
            item.before = before;
            item.action = "检查安装文件";
            item.result = Result::Failed;
            item.note = "未找到 " + env.libPath + "，请重装 huixin-ime";
            report.items.push_back(std::move(item));
        } else {
            if (status.state == PluginState::NoProcess) {
                runCommand(env, {env.fcitx5Bin, "-d"});
                const bool started = waitFor(
                    env, env.pollAttempts, env.pollIntervalMs,
                    [&]() { return !findFcitx5Pids(env).empty(); });
                if (!started) {
                    error = "fcitx5 未运行，fcitx5 -d 启动失败";
                    actions.push_back("fcitx5 -d");
                } else {
                    launchedFcitx = true;
                    changed = true;
                    actions.push_back("fcitx5 -d 拉起");
                    status = inspectPlugin(env);
                    if (status.state == PluginState::Fresh) {
                        haveLib = true;
                    }
                }
            }
            if (error.empty() && status.state != PluginState::Fresh) {
                const CommandResult soft = runCommand(
                    env, {env.fcitx5RemoteBin, "-s", "huixin"});
                (void)soft;
                selectedHuixin = true;
                actions.push_back("fcitx5-remote -s huixin");
                const bool fresh = waitFor(
                    env, env.pollAttempts, env.pollIntervalMs, [&]() {
                        status = inspectPlugin(env);
                        return status.state == PluginState::Fresh;
                    });
                if (fresh) {
                    changed = true;
                } else {
                    // 软加载没生效，走 -e + fcitx5 -d 重启。
                    runCommand(env, {env.fcitx5RemoteBin, "-e"});
                    actions.push_back("fcitx5-remote -e");
                    const bool exited = waitFor(
                        env, env.exitPollAttempts, env.exitPollIntervalMs,
                        [&]() { return findFcitx5Pids(env).empty(); });
                    if (!exited) {
                        error = "fcitx5 旧进程未退出，无法重启";
                    } else {
                        runCommand(env, {env.fcitx5Bin, "-d"});
                        actions.push_back("fcitx5 -d");
                        const bool restartedUp = waitFor(
                            env, env.pollAttempts, env.pollIntervalMs,
                            [&]() { return !findFcitx5Pids(env).empty(); });
                        if (!restartedUp) {
                            error = "fcitx5 未运行，fcitx5 -d 启动失败";
                        } else {
                            restartedFcitx = true;
                            runCommand(
                                env, {env.fcitx5RemoteBin, "-s", "huixin"});
                            runCommand(env, {env.fcitx5RemoteBin, "-o"});
                            actions.push_back("fcitx5-remote -s huixin + -o");
                            selectedHuixin = true;
                            const bool freshAfterRestart = waitFor(
                                env, env.pollAttempts, env.pollIntervalMs,
                                [&]() {
                                    status = inspectPlugin(env);
                                    return status.state == PluginState::Fresh;
                                });
                            if (freshAfterRestart) {
                                changed = true;
                            } else {
                                if (status.state == PluginState::NoProcess) {
                                    error = "重启后 fcitx5 未运行，请重装 huixin-ime";
                                } else if (status.state == PluginState::Stale) {
                                    error = "重启后仍映射旧库（" +
                                            status.detail +
                                            "），请重装 huixin-ime";
                                } else {
                                    error = "重启后仍未加载，请重装 huixin-ime";
                                }
                            }
                        }
                    }
                }
            }
            if (error.empty() && status.state != PluginState::Fresh) {
                error = "重启后仍未加载，请重装 huixin-ime";
            }
            item.before = before;
            item.action = actions.empty() ? "无需处理" : join(actions, "；");
            if (!error.empty()) {
                item.result = Result::Failed;
                item.note = error;
            } else if (changed) {
                item.result = Result::Fixed;
                item.note = "libhuixin.so 已映射";
            } else {
                item.result = Result::Ok;
                item.note = status.state == PluginState::Fresh ? "无需处理"
                                                               : std::string();
            }
            report.items.push_back(std::move(item));
        }
    }

    // c. 输入法：只在本次动过 fcitx5，或修复前就是会心时恢复。
    {
        Item item;
        item.id = "input_method";
        item.name = "输入法状态";
        const bool shouldRestore = restartedFcitx || launchedFcitx ||
                                   beforeIm == "huixin" || selectedHuixin;
        if (!shouldRestore) {
            item.before = beforeIm.empty() ? "当前输入法未知"
                                           : "当前输入法 " + beforeIm;
            item.action = "无需处理";
            item.result = Result::Skipped;
            item.note = "本次未改动 fcitx5，保持用户当前输入法";
            report.items.push_back(std::move(item));
        } else {
            const std::string currentBefore = queryCurrentIm(env);
            const std::string stateBefore = queryState(env);
            std::string beforePart = "当前输入法 " +
                                     (currentBefore.empty()
                                          ? std::string("未知")
                                          : currentBefore);
            if (!stateBefore.empty()) {
                beforePart += stateBefore == "2" ? "（已激活）" : "（未激活）";
            }
            if (launchedFcitx || restartedFcitx) {
                beforePart += "；本次动过 fcitx5";
            }
            item.before = beforePart;
            std::vector<std::string> actions;
            std::string error;
            bool changed = currentBefore != "huixin" ||
                           stateBefore != "2" || launchedFcitx ||
                           restartedFcitx;
            const CommandResult selected = runCommand(
                env, {env.fcitx5RemoteBin, "-s", "huixin"});
            actions.push_back("fcitx5-remote -s huixin");
            if (!ranOk(selected)) {
                error = "fcitx5-remote -s huixin 失败";
            } else {
                const std::string stateAfter = queryState(env);
                if (stateAfter != "2") {
                    const CommandResult activated =
                        runCommand(env, {env.fcitx5RemoteBin, "-o"});
                    actions.push_back("fcitx5-remote -o");
                    if (!ranOk(activated)) {
                        error = "fcitx5-remote -o 失败";
                    }
                }
                if (error.empty()) {
                    const std::string finalIm = queryCurrentIm(env);
                    if (finalIm != "huixin") {
                        error = "切换后当前输入法为 " +
                                (finalIm.empty() ? std::string("未知")
                                                 : finalIm);
                    }
                }
            }
            if (!error.empty()) {
                item.result = Result::Failed;
                item.action = join(actions, "；");
                item.note = error;
            } else if (changed) {
                item.result = Result::Fixed;
                item.action = join(actions, "；");
                item.note = "会心已激活";
            } else {
                item.result = Result::Ok;
                item.action = "确认会心已激活";
                item.note = "";
            }
            report.items.push_back(std::move(item));
        }
    }

    // 残留状态：清理没对端的 socket。此时面板和 fcitx5 都已经尽量拉起。
    {
        Item item;
        item.id = "sockets";
        item.name = "残留状态";
        const bool panelStillRunning = inspectPanel(env).running;
        const bool fcitxRunning = !findFcitx5Pids(env).empty();
        std::vector<std::string> actions;
        std::vector<std::string> errors;
        std::vector<std::string> beforeParts;
        const bool panelSockExists = existsPath(sockPath);
        const bool pickSockExists = existsPath(pickPath);
        beforeParts.push_back(describeSocketsBefore(panelSockExists,
                                                    pickSockExists));
        if (panelSockExists && !panelStillRunning) {
            bool removed = false;
            cleanSocketIfResidual(env, sockPath, "panel.sock", actions, errors,
                                  removed);
        }
        if (pickSockExists && !fcitxRunning) {
            bool removed = false;
            cleanSocketIfResidual(env, pickPath, "panel-pick.sock", actions,
                                  errors, removed);
        }
        const bool leftovers =
            (panelSockExists && panelStillRunning && !socketHasPeer(env, sockPath)) ||
            (pickSockExists && fcitxRunning && !socketHasPeer(env, pickPath));
        item.before = join(beforeParts, "；");
        item.action = actions.empty() ? "无需处理" : join(actions, "；");
        if (!errors.empty()) {
            item.result = Result::Failed;
            item.note = join(errors, "；");
        } else if (!actions.empty()) {
            item.result = Result::Fixed;
            item.note = "已清理残留 socket";
        } else {
            item.result = Result::Ok;
            if (leftovers) {
                item.note = "有进程在跑，保留现有 socket";
            }
        }
        report.items.push_back(std::move(item));
    }

    // d. 基础目录：只建目录，不碰 weights.tsv 等内容。
    {
        Item item;
        item.id = "dirs";
        item.name = "基础目录";
        const std::string root = dataRootOf(env);
        const std::vector<std::string> targets = {
            root.empty() ? std::string() : root + "/learning",
            env.configBase.empty() ? std::string()
                                   : env.configBase + "/fcitx5/conf"};
        std::vector<std::string> missing;
        std::vector<std::string> created;
        std::vector<std::string> errors;
        for (const auto &target : targets) {
            if (target.empty()) {
                errors.emplace_back("拿不到用户目录");
                continue;
            }
            if (isDirectory(target)) {
                continue;
            }
            missing.push_back(target);
            std::error_code ec;
            std::filesystem::create_directories(std::filesystem::path(target),
                                                ec);
            if (ec || !isDirectory(target)) {
                errors.emplace_back("建不了 " + target);
            } else {
                created.push_back(target);
            }
        }
        if (!missing.empty()) {
            item.before = "缺失 " + join(missing, "、");
        } else {
            item.before = "基础目录齐全";
        }
        item.action = created.empty() ? "无需处理"
                                      : "创建 " + join(created, "、");
        if (!errors.empty()) {
            item.result = Result::Failed;
            item.note = join(errors, "；");
        } else if (!created.empty()) {
            item.result = Result::Fixed;
            item.note = "未改动学习数据内容";
        } else {
            item.result = Result::Ok;
        }
        report.items.push_back(std::move(item));
    }

    // e. 系统依赖类建议：只列原文，不自动执行 sudo/apt。
    int manualIndex = 0;
    for (const auto &hint : hints) {
        Item item;
        item.id = "manual_" + std::to_string(++manualIndex);
        item.name = hint.subject.empty() ? "系统依赖" : hint.subject;
        item.before = "诊断告警";
        item.action = "未自动安装（需手动处理）";
        item.result = Result::Skipped;
        item.note = hint.advice;
        item.manual = true;
        report.items.push_back(std::move(item));
    }
    return report;
}

namespace {

std::size_t displayWidth(std::string_view text) {
    std::size_t width = 0;
    for (std::size_t i = 0; i < text.size();) {
        const auto lead = static_cast<unsigned char>(text[i]);
        std::size_t length = 1;
        if ((lead & 0xE0) == 0xC0) {
            length = 2;
        } else if ((lead & 0xF0) == 0xE0) {
            length = 3;
        } else if ((lead & 0xF8) == 0xF0) {
            length = 4;
        }
        if (i + length > text.size()) {
            length = 1;
        }
        width += length >= 3 ? 2 : 1;
        i += length;
    }
    return width;
}

void padRight(std::ostream &out, const std::string &text, std::size_t width) {
    out << text;
    const std::size_t shown = displayWidth(text);
    if (shown < width) {
        out << std::string(width - shown, ' ');
    }
}

std::string escapeJson(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char ch : text) {
        const auto byte = static_cast<unsigned char>(ch);
        switch (ch) {
            case '"':
                out += "\\\"";
                break;
            case '\\':
                out += "\\\\";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            case '\t':
                out += "\\t";
                break;
            default:
                if (byte < 0x20) {
                    static const char kHex[] = "0123456789ABCDEF";
                    out += "\\u00";
                    out.push_back(kHex[byte >> 4]);
                    out.push_back(kHex[byte & 0x0F]);
                } else {
                    out.push_back(ch);
                }
                break;
        }
    }
    return out;
}

} // namespace

void writeText(const Report &report, std::ostream &out) {
    std::size_t nameWidth = displayWidth("项目");
    for (const auto &item : report.items) {
        nameWidth = std::max(nameWidth, displayWidth(item.name));
    }
    padRight(out, "状态", 8);
    padRight(out, "项目", nameWidth + 2);
    out << "说明\n";
    for (const auto &item : report.items) {
        padRight(out, resultName(item.result), 8);
        padRight(out, item.name, nameWidth + 2);
        out << "修复前：" << item.before;
        out << "；动作：" << item.action;
        if (!item.note.empty()) {
            out << "；说明：" << item.note;
        }
        out << '\n';
    }
    out << "已修复 " << report.fixedCount() << " 项 / 仍需手动处理项 "
        << report.manualCount() << " 项\n";
}

void writeJson(const Report &report, std::ostream &out) {
    int ok = 0;
    int fixed = 0;
    int failed = 0;
    int skipped = 0;
    for (const auto &item : report.items) {
        switch (item.result) {
            case Result::Ok:
                ++ok;
                break;
            case Result::Fixed:
                ++fixed;
                break;
            case Result::Failed:
                ++failed;
                break;
            case Result::Skipped:
                ++skipped;
                break;
        }
    }
    out << "{\"status\":\"" << report.overallStatus() << "\",\"ok\":" << ok
        << ",\"fixed\":" << fixed << ",\"failed\":" << failed
        << ",\"skipped\":" << skipped
        << ",\"manual\":" << report.manualCount() << ",\"items\":[";
    for (std::size_t i = 0; i < report.items.size(); ++i) {
        if (i > 0) {
            out << ',';
        }
        const auto &item = report.items[i];
        out << "{\"id\":\"" << escapeJson(item.id) << "\",\"name\":\""
            << escapeJson(item.name) << "\",\"before\":\""
            << escapeJson(item.before) << "\",\"action\":\""
            << escapeJson(item.action) << "\",\"result\":\""
            << resultName(item.result) << "\",\"note\":\""
            << escapeJson(item.note) << "\"}";
    }
    out << "]}\n";
}

} // namespace huixin::repair
