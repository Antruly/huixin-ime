// huixin-doctor：安装与数据自助诊断的入口。
// 具体检查在 doctor.h；这里只把命令行转成参数并映射退出码。

#include "doctor.h"

#include <iostream>
#include <string>
#include <vector>

int main(int argc, char **argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--version") {
            std::cout << "huixin-doctor " << HUIXIN_VERSION << '\n';
            return 0;
        }
    }
    std::vector<std::string> args;
    args.reserve(static_cast<std::size_t>(argc > 0 ? argc - 1 : 0));
    for (int i = 1; i < argc; ++i) {
        args.emplace_back(argv[i]);
    }
    return huixin::doctor::run(args, std::cout, std::cerr);
}
