// huixin-panel：独立进程的悬浮工具条。
// 与 fcitx5 只通过本地 socket、D-Bus 和 fcitx5-remote 通信，
// 挂掉不影响输入法本体。

#include "panel.h"

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QLockFile>

#include <cstring>
#include <iostream>

namespace {

using huixin::panel::Mode;

constexpr int kExitOk = 0;
constexpr int kExitFail = 1;
constexpr int kExitUsage = 2;

void usage(std::ostream &out) {
    out << "用法: huixin-panel [选项]\n"
           "  --version          打版本号（配合 --json 输出单行 JSON {\"version\":\"…\"}）\n"
           "  --status           查询工具条是否在运行（running=1|0），不开窗、不需要 DISPLAY\n"
           "  --json             配合 --status 或 --version 输出单行 JSON\n"
           "  --show             显示工具条\n"
           "  --hide             隐藏工具条\n"
           "  --toggle           切换显隐；已在运行时只通知已有实例\n"
           "  --reset-position   回到默认右下角\n"
           "  --autostart        开机自启入口，按当前输入法决定显隐\n"
           "  --selftest         不建真窗，验证配置、锁、D-Bus、按钮映射、窗口标志、点击保护、备用集浮层、选择器与软键盘\n"
           "  -h, --help         显示本帮助\n"
           "退出码: 0 全过，1 运行或检查失败，2 用法错误\n";
}

/// 解析失败返回 false，mode 不动。
bool parseMode(const char *arg, Mode &mode) {
    if (std::strcmp(arg, "--show") == 0) {
        mode = Mode::Show;
    } else if (std::strcmp(arg, "--hide") == 0) {
        mode = Mode::Hide;
    } else if (std::strcmp(arg, "--toggle") == 0) {
        mode = Mode::Toggle;
    } else if (std::strcmp(arg, "--reset-position") == 0) {
        mode = Mode::ResetPosition;
    } else if (std::strcmp(arg, "--autostart") == 0) {
        mode = Mode::Autostart;
    } else {
        return false;
    }
    return true;
}

/// 第二个实例要转给主实例的命令；Autostart 没有。
/// 无参数重复启动按 show 处理，必须把已有窗口呼出来，不能直接退出。
QString commandForMode(Mode mode) {
    switch (mode) {
    case Mode::Run:
    case Mode::Show:
        return QStringLiteral("show");
    case Mode::Hide:
        return QStringLiteral("hide");
    case Mode::Toggle:
        return QStringLiteral("toggle");
    case Mode::ResetPosition:
        return QStringLiteral("reset-position");
    default:
        return {};
    }
}

} // namespace

int main(int argc, char **argv) {
    bool hasVersion = false;
    bool hasJson = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--version") == 0) {
            hasVersion = true;
        } else if (std::strcmp(argv[i], "--json") == 0) {
            hasJson = true;
        }
    }
    if (hasVersion) {
        if (hasJson) {
            std::cout << "{\"version\":\"" << HUIXIN_VERSION << "\"}\n";
        } else {
            std::cout << huixin::panel::versionText() << '\n';
        }
        return kExitOk;
    }
    huixin::panel::Options options;
    bool status = false;
    bool json = false;
    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        if (std::strcmp(arg, "-h") == 0 || std::strcmp(arg, "--help") == 0) {
            options.help = true;
            continue;
        }
        if (std::strcmp(arg, "--status") == 0) {
            status = true;
            continue;
        }
        if (std::strcmp(arg, "--json") == 0) {
            json = true;
            continue;
        }
        if (std::strcmp(arg, "--selftest") == 0) {
            if (options.mode != Mode::Run) {
                std::cout << "--selftest 不能和其它动作同时用\n";
                return kExitUsage;
            }
            options.mode = Mode::Selftest;
            continue;
        }
        Mode mode = Mode::Run;
        if (!parseMode(arg, mode) || options.mode != Mode::Run) {
            usage(std::cerr);
            return kExitUsage;
        }
        options.mode = mode;
    }

    if (json && !status) {
        usage(std::cerr);
        return kExitUsage;
    }
    if (status && options.mode != Mode::Run) {
        usage(std::cerr);
        return kExitUsage;
    }
    if (status) {
        if (options.help) {
            usage(std::cout);
            return kExitOk;
        }
        const bool running =
            huixin::panel::panelRunning(huixin::panel::panelLockPath());
        if (json) {
            std::cout << "{\"running\":" << (running ? 1 : 0) << "}\n";
        } else {
            std::cout << "running=" << (running ? '1' : '0') << '\n';
        }
        return kExitOk;
    }
    if (options.help) {
        usage(std::cout);
        return kExitOk;
    }
    if (options.mode == Mode::Selftest) {
        return huixin::panel::runSelftest();
    }

    const QString lockPath = huixin::panel::panelLockPath();
    QDir().mkpath(QFileInfo(lockPath).absolutePath());
    QLockFile lock(lockPath);
    // 进程真死了就让锁失效，别让崩溃后的僵尸锁挡住下一次启动。
    lock.setStaleLockTime(30 * 1000);
    if (!lock.tryLock(100)) {
        // 已有实例：把这次的动作转过去，自己退出。
        const QString command = commandForMode(options.mode);
        if (command.isEmpty()) {
            return kExitOk;
        }
        return huixin::panel::sendCommand(command) ? kExitOk : kExitFail;
    }

    // 强制 X11（XWayland）后端才能 move() 与置顶。必须在 QApplication 之前。
    if (qEnvironmentVariableIsEmpty("DISPLAY")) {
        std::cerr << "huixin-panel: DISPLAY 为空，无法用 xcb 后端\n";
        return kExitFail;
    }
    qputenv("QT_QPA_PLATFORM", "xcb");

    // 只把程序名交给 Qt，自己的参数已经解析完，不让 Qt 再解释一遍。
    int qtArgc = 1;
    char *qtArgv[] = {argv[0], nullptr};
    QApplication app(qtArgc, qtArgv);
    app.setApplicationName(QStringLiteral("huixin-panel"));
    app.setApplicationDisplayName(QStringLiteral("会心工具条"));
    app.setQuitOnLastWindowClosed(false);

    huixin::panel::Panel panel(huixin::panel::panelConfigPath());
    if (!panel.startServer()) {
        std::cerr << "huixin-panel: 无法监听本地 socket\n";
        return kExitFail;
    }
    panel.applyInitial(options.mode);
    return app.exec();
}
