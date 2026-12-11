cmake_minimum_required(VERSION 3.16)

# 版本号唯一来源：仓库根目录的 VERSION 文件（见 docs/VERSIONING.md）
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" HUIXIN_VERSION_RAW)
string(STRIP "${HUIXIN_VERSION_RAW}" HUIXIN_VERSION)
project(huixin VERSION ${HUIXIN_VERSION} LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

include(GNUInstallDirs)

find_package(Fcitx5Core REQUIRED)
find_package(Fcitx5Config REQUIRED)
find_package(LibIMECore REQUIRED)
find_package(LibIMEPinyin REQUIRED)
find_package(Threads REQUIRED)
# 悬浮工具条用系统自带的 Qt5；缺了在 configure 阶段就报错，不静默跳过。
find_package(Qt5 5.15 REQUIRED COMPONENTS Widgets DBus)

# 本地前缀里没有 fcitx5 开发包时，libime 的头文件在
# <prefix>/include/LibIME，而导入目标写死成 /usr/include/LibIME。
# 这里自己找一遍，找到就覆盖掉那条不存在的路径。系统包下结果不变。
find_path(HUIXIN_LIBIME_INCLUDE_DIR
          NAMES libime/pinyin/pinyincontext.h
          HINTS ${CMAKE_PREFIX_PATH}
          PATH_SUFFIXES include/LibIME LibIME)
if(HUIXIN_LIBIME_INCLUDE_DIR)
  set_target_properties(LibIME::Core LibIME::Pinyin PROPERTIES
                        INTERFACE_INCLUDE_DIRECTORIES
                        "${HUIXIN_LIBIME_INCLUDE_DIR}")
endif()

# 引擎的编解码与修键部分，插件和 probe 共用。
add_library(huixin-core STATIC
  src/actions.cpp
  src/actions.h
  src/candidate.h
  src/config.cpp
  src/config.h
  src/correction.cpp
  src/correction.h
  src/emoji_table.cpp
  src/emoji_table.h
  src/fuzzy.cpp
  src/fuzzy.h
  src/global_learner.cpp
  src/global_learner.h
  src/phrase_table.cpp
  src/phrase_table.h
  src/pinyin_core.cpp
  src/pinyin_core.h
  src/punctuation.cpp
  src/punctuation.h
  src/session_rank.cpp
  src/session_rank.h
  src/shuangpin.cpp
  src/shuangpin.h
  src/smartset.cpp
  src/smartset.h
)
target_link_libraries(huixin-core PUBLIC LibIME::Pinyin Fcitx5::Config
                      Fcitx5::Core Threads::Threads)
target_compile_options(huixin-core PRIVATE -Wall -Wextra)
set_target_properties(huixin-core PROPERTIES POSITION_INDEPENDENT_CODE ON)
# 敲错表的安装路径与源码目录，供找不到安装文件时兜底。
target_compile_definitions(huixin-core PRIVATE
  HUIXIN_TYPO_DIR="${CMAKE_INSTALL_FULL_DATADIR}/huixin"
  HUIXIN_DATA_DIR="${CMAKE_INSTALL_FULL_DATADIR}/huixin"
  HUIXIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

add_library(huixin MODULE
  src/huixin.cpp
  src/huixin.h
  src/log.cpp
  src/log.h
  src/panel_notify.cpp
  src/panel_notify.h
)
target_link_libraries(huixin PRIVATE huixin-core Fcitx5::Core Fcitx5::Config
                      LibIME::Pinyin Threads::Threads)
target_compile_definitions(huixin PRIVATE HUIXIN_VERSION="${PROJECT_VERSION}")
target_compile_options(huixin PRIVATE -Wall -Wextra)

install(TARGETS huixin LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/fcitx5)

# 离线回放器：读 JSONL，base / session 模式要重新解码。
add_executable(huixin-replay tools/replay.cpp)
target_link_libraries(huixin-replay PRIVATE huixin-core LibIME::Pinyin)
target_compile_options(huixin-replay PRIVATE -Wall -Wextra)
target_compile_definitions(huixin-replay PRIVATE
  HUIXIN_TYPO_DIR="${CMAKE_INSTALL_FULL_DATADIR}/huixin"
  HUIXIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

install(TARGETS huixin-replay RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 冷启动迁移的解析与写入，huixin-import 与 huixin-settings 共用。
add_library(huixin-import-core STATIC
  tools/import_core.cpp
  tools/import_core.h
)
target_compile_options(huixin-import-core PRIVATE -Wall -Wextra)

# 冷启动迁移：只读现用输入法的选择史，产物写 --to 下的 learning/。
add_executable(huixin-import tools/import.cpp)
target_link_libraries(huixin-import PRIVATE huixin-import-core)
target_compile_options(huixin-import PRIVATE -Wall -Wextra)

install(TARGETS huixin-import RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 验收工具：--keys / --cases。
add_executable(huixin-probe tools/probe.cpp)
target_link_libraries(huixin-probe PRIVATE huixin-core LibIME::Pinyin)
target_compile_options(huixin-probe PRIVATE -Wall -Wextra)
# 构建树里直接跑 probe 时也能找到 data/typos.tsv，不依赖当前目录。
target_compile_definitions(huixin-probe PRIVATE
  HUIXIN_TYPO_DIR="${CMAKE_INSTALL_FULL_DATADIR}/huixin"
  HUIXIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

install(TARGETS huixin-probe RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 会话学习验收工具：--trace / --cases，虚拟时钟由脚本推进。
add_executable(huixin-session-probe tools/session_probe.cpp)
target_link_libraries(huixin-session-probe PRIVATE huixin-core LibIME::Pinyin)
target_compile_options(huixin-session-probe PRIVATE -Wall -Wextra)
target_compile_definitions(huixin-session-probe PRIVATE
  HUIXIN_TYPO_DIR="${CMAKE_INSTALL_FULL_DATADIR}/huixin"
  HUIXIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

install(TARGETS huixin-session-probe RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 备用候选集探针：虚拟时间驱动 SmartController，不建输入框、不睡真实时间。
add_executable(huixin-smartset-probe tools/smartset_probe.cpp)
target_link_libraries(huixin-smartset-probe PRIVATE huixin-core LibIME::Pinyin)
target_compile_options(huixin-smartset-probe PRIVATE -Wall -Wextra)
target_compile_definitions(huixin-smartset-probe PRIVATE
  HUIXIN_TYPO_DIR="${CMAKE_INSTALL_FULL_DATADIR}/huixin"
  HUIXIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

install(TARGETS huixin-smartset-probe RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 重打置顶探针：一次重打即置顶、过期回落、不跨串、关掉时的兜底。
add_executable(huixin-retop-probe tools/retop_probe.cpp)
target_link_libraries(huixin-retop-probe PRIVATE huixin-core LibIME::Pinyin)
target_compile_options(huixin-retop-probe PRIVATE -Wall -Wextra)

install(TARGETS huixin-retop-probe RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 撤销探针：候选上按 Delete 撤会话置顶与全局权重，没权重时改记抑制。
add_executable(huixin-unlearn-probe
  tools/unlearn_probe.cpp
  src/huixin.cpp
  src/log.cpp
  src/panel_notify.cpp
)
target_link_libraries(huixin-unlearn-probe PRIVATE huixin-core Fcitx5::Core
                      Fcitx5::Config LibIME::Pinyin Threads::Threads)
target_compile_definitions(huixin-unlearn-probe PRIVATE
  HUIXIN_VERSION="${PROJECT_VERSION}")
target_compile_options(huixin-unlearn-probe PRIVATE -Wall -Wextra)

install(TARGETS huixin-unlearn-probe RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 全局学习验收工具：--cases，带 --dir 与 --max-entries。
add_executable(huixin-learn-probe tools/learn_probe.cpp)
target_link_libraries(huixin-learn-probe PRIVATE huixin-core)
target_compile_options(huixin-learn-probe PRIVATE -Wall -Wextra)

install(TARGETS huixin-learn-probe RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 回滚探针：Ctrl+Shift+Z 一步一层回滚选择、拼装、结算与抑制。
add_executable(huixin-undo-probe tools/undo_probe.cpp)
target_link_libraries(huixin-undo-probe PRIVATE huixin-core)
target_compile_options(huixin-undo-probe PRIVATE -Wall -Wextra)

install(TARGETS huixin-undo-probe RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 共存探针：两个实例共用数据目录时，写盘合并保住外部新增、外部删除不复活。
add_executable(huixin-coexist-probe tools/coexist_probe.cpp)
target_link_libraries(huixin-coexist-probe PRIVATE huixin-core)
target_compile_options(huixin-coexist-probe PRIVATE -Wall -Wextra)

install(TARGETS huixin-coexist-probe RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 简拼候选夹具：--list 逐串取前两条并与基线比对；--weights 验学习通道。
add_executable(huixin-jianpin-probe tools/jianpin_probe.cpp)
target_link_libraries(huixin-jianpin-probe PRIVATE huixin-core)
target_compile_options(huixin-jianpin-probe PRIVATE -Wall -Wextra)

install(TARGETS huixin-jianpin-probe RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 全拼 ↔ 简拼权重传递探针：单向增强、简拼降权、全拼键不受影响、不串键。
add_executable(huixin-xrep-probe tools/xrep_probe.cpp)
target_link_libraries(huixin-xrep-probe PRIVATE huixin-core)
target_compile_options(huixin-xrep-probe PRIVATE -Wall -Wextra)

install(TARGETS huixin-xrep-probe RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 设置项验收工具：--conf / --set / --get / --cases，只写 build/ 下。
add_executable(huixin-config-probe tools/config_probe.cpp tools/config_keys.cpp)
target_link_libraries(huixin-config-probe PRIVATE huixin-core Fcitx5::Config)
target_compile_options(huixin-config-probe PRIVATE -Wall -Wextra)

install(TARGETS huixin-config-probe RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 设置命令行：list / get / set / reload / migrate / phrase / --selftest。
add_executable(huixin-settings tools/settings.cpp tools/config_keys.cpp)
target_link_libraries(huixin-settings PRIVATE huixin-core Fcitx5::Config
                      huixin-import-core)
target_compile_options(huixin-settings PRIVATE -Wall -Wextra)
# 自检要读仓库里的导入夹具。
target_compile_definitions(huixin-settings PRIVATE
  HUIXIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

install(TARGETS huixin-settings RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 性能探针：逐键 type + candidates 的耗时分布与首次出候选的键序号。
add_executable(huixin-perf-probe tools/perf_probe.cpp)
target_link_libraries(huixin-perf-probe PRIVATE huixin-core LibIME::Pinyin)
target_compile_options(huixin-perf-probe PRIVATE -Wall -Wextra)
target_compile_definitions(huixin-perf-probe PRIVATE
  HUIXIN_TYPO_DIR="${CMAKE_INSTALL_FULL_DATADIR}/huixin"
  HUIXIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

install(TARGETS huixin-perf-probe RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 模糊音探针：三条规则的开与关、合并顺序与展开耗时。
add_executable(huixin-fuzzy-probe tools/fuzzy_probe.cpp)
target_link_libraries(huixin-fuzzy-probe PRIVATE huixin-core LibIME::Pinyin)
target_compile_options(huixin-fuzzy-probe PRIVATE -Wall -Wextra)
target_compile_definitions(huixin-fuzzy-probe PRIVATE
  HUIXIN_TYPO_DIR="${CMAKE_INSTALL_FULL_DATADIR}/huixin"
  HUIXIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

install(TARGETS huixin-fuzzy-probe RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 翻页语义探针：自己构造 CommonCandidateList，断言页内下标与翻页行为。
add_executable(huixin-paging-probe tools/paging_probe.cpp)
target_link_libraries(huixin-paging-probe PRIVATE Fcitx5::Core)
target_compile_options(huixin-paging-probe PRIVATE -Wall -Wextra)

# 中文标点探针：逐键断言激活 / 未激活、缓冲空 / 非空、Shift 与修饰键。
add_executable(huixin-punct-probe tools/punct_probe.cpp)
target_link_libraries(huixin-punct-probe PRIVATE huixin-core LibIME::Pinyin)
target_compile_options(huixin-punct-probe PRIVATE -Wall -Wextra)

install(TARGETS huixin-punct-probe RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 情境标点探针：按上文尾巴断言数字、英文、URL 后的半角与退格还原。
add_executable(huixin-smartpunct-probe tools/smartpunct_probe.cpp)
target_link_libraries(huixin-smartpunct-probe PRIVATE huixin-core)
target_compile_options(huixin-smartpunct-probe PRIVATE -Wall -Wextra)

install(TARGETS huixin-smartpunct-probe RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 用户短语探针：--file，自造临时表，断言解析、命中、热重载与候选插入。
add_executable(huixin-phrase-probe tools/phrase_probe.cpp)
target_link_libraries(huixin-phrase-probe PRIVATE huixin-core LibIME::Pinyin)
target_compile_options(huixin-phrase-probe PRIVATE -Wall -Wextra)

install(TARGETS huixin-phrase-probe RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 联想探针：自造 build/ 下的临时 ngram，断言上屏后的下一词与链式查询。
add_executable(huixin-assoc-probe tools/assoc_probe.cpp)
target_link_libraries(huixin-assoc-probe PRIVATE huixin-core LibIME::Pinyin)
target_compile_options(huixin-assoc-probe PRIVATE -Wall -Wextra)

install(TARGETS huixin-assoc-probe RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 整串组装与多词上下文探针：分次选词、上下文长者优先与不污染。
add_executable(huixin-assemble-probe tools/assemble_probe.cpp)
target_link_libraries(huixin-assemble-probe PRIVATE huixin-core LibIME::Pinyin)
target_compile_options(huixin-assemble-probe PRIVATE -Wall -Wextra)

install(TARGETS huixin-assemble-probe RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 上文探针：自造临时 ngram，断言「然后 + dal / dl」的首条与无上文时的原序。
add_executable(huixin-context-probe tools/context_probe.cpp)
target_link_libraries(huixin-context-probe PRIVATE huixin-core LibIME::Pinyin)
target_compile_options(huixin-context-probe PRIVATE -Wall -Wextra)

install(TARGETS huixin-context-probe RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 表情/符号探针：读仓库 data/ 下的两张表，逐项断言命中、隔离与坏行。
add_executable(huixin-emoji-probe tools/emoji_probe.cpp)
target_link_libraries(huixin-emoji-probe PRIVATE huixin-core LibIME::Pinyin)
target_compile_options(huixin-emoji-probe PRIVATE -Wall -Wextra)
target_compile_definitions(huixin-emoji-probe PRIVATE
  HUIXIN_DATA_DIR="${CMAKE_INSTALL_FULL_DATADIR}/huixin"
  HUIXIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

install(TARGETS huixin-emoji-probe RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 双拼解码探针：三套方案各验 25 个音节，另验与简拼/纠错/模糊音/短语/v 的共存。
add_executable(huixin-shuangpin-probe tools/shuangpin_probe.cpp)
target_link_libraries(huixin-shuangpin-probe PRIVATE huixin-core LibIME::Pinyin)
target_compile_options(huixin-shuangpin-probe PRIVATE -Wall -Wextra)
target_compile_definitions(huixin-shuangpin-probe PRIVATE
  HUIXIN_TYPO_DIR="${CMAKE_INSTALL_FULL_DATADIR}/huixin"
  HUIXIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

install(TARGETS huixin-shuangpin-probe RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 状态栏动作探针：名字、快捷键、无 GUI 下的回调与密码框。
add_executable(huixin-actions-probe tools/actions_probe.cpp)
target_link_libraries(huixin-actions-probe PRIVATE huixin-core)
target_compile_options(huixin-actions-probe PRIVATE -Wall -Wextra)

install(TARGETS huixin-actions-probe RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 数字选择键探针：起真实 Engine，从 keyEvent 验证 6–9 选词与越界兜底。
add_executable(huixin-selection-probe
  tools/selection_probe.cpp
  src/huixin.cpp
  src/log.cpp
  src/panel_notify.cpp
)
target_link_libraries(huixin-selection-probe PRIVATE huixin-core Fcitx5::Core
                      Fcitx5::Config LibIME::Pinyin Threads::Threads)
target_compile_definitions(huixin-selection-probe PRIVATE
  HUIXIN_VERSION="${PROJECT_VERSION}")
target_compile_options(huixin-selection-probe PRIVATE -Wall -Wextra)

install(TARGETS huixin-selection-probe RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 翻页到头与标点还原探针：起真实 Engine，从 keyEvent 验证吞键与两档还原。
add_executable(huixin-key-probe
  tools/key_probe.cpp
  src/huixin.cpp
  src/log.cpp
  src/panel_notify.cpp
)
target_link_libraries(huixin-key-probe PRIVATE huixin-core Fcitx5::Core
                      Fcitx5::Config LibIME::Pinyin Threads::Threads)
target_compile_definitions(huixin-key-probe PRIVATE
  HUIXIN_VERSION="${PROJECT_VERSION}")
target_compile_options(huixin-key-probe PRIVATE -Wall -Wextra)

install(TARGETS huixin-key-probe RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 撇号分词与跨形态复用探针：起真实 Engine，验证学过 ji'an 后 jian 也能补上目标。
add_executable(huixin-split-probe
  tools/split_probe.cpp
  src/huixin.cpp
  src/log.cpp
  src/panel_notify.cpp
)
target_link_libraries(huixin-split-probe PRIVATE huixin-core Fcitx5::Core
                      Fcitx5::Config LibIME::Pinyin Threads::Threads)
target_compile_definitions(huixin-split-probe PRIVATE
  HUIXIN_VERSION="${PROJECT_VERSION}")
target_compile_options(huixin-split-probe PRIVATE -Wall -Wextra)

install(TARGETS huixin-split-probe RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 悬浮工具条：独立进程，只链 Qt5 Widgets / DBus。
# 主插件与各探针都不链 Qt，面板挂了不影响 fcitx5。
add_executable(huixin-panel
  tools/panel/main.cpp
  tools/panel/panel.cpp
  tools/panel/panel.h
)
set_target_properties(huixin-panel PROPERTIES AUTOMOC ON)
target_link_libraries(huixin-panel PRIVATE Qt5::Widgets Qt5::DBus)
target_compile_options(huixin-panel PRIVATE -Wall -Wextra)

install(TARGETS huixin-panel RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 开机自启。安装前缀是 /usr 时 GNUInstallDirs 把 SYSCONFDIR 落成 /etc。
install(FILES data/huixin-panel.desktop
        DESTINATION ${CMAKE_INSTALL_FULL_SYSCONFDIR}/xdg/autostart)

configure_file(data/huixin-addon.conf.in
               "${CMAKE_CURRENT_BINARY_DIR}/huixin-addon.conf" @ONLY)
# fcitx5 用文件名当插件 ID，必须叫 huixin.conf（不能是 huixin-addon.conf）
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/huixin-addon.conf"
        DESTINATION ${CMAKE_INSTALL_DATADIR}/fcitx5/addon
        RENAME huixin.conf)
install(FILES data/huixin.conf
        DESTINATION ${CMAKE_INSTALL_DATADIR}/fcitx5/inputmethod)
install(FILES data/typos.tsv
        DESTINATION ${CMAKE_INSTALL_DATADIR}/huixin)
install(FILES data/emoji.tsv data/symbols.tsv
        DESTINATION ${CMAKE_INSTALL_DATADIR}/huixin)

# 会心主题：fcitx5 从 share/fcitx5/themes/<名字>/theme.conf 读。
# 候选窗仍由 fcitx5 画，这里只给配色、边距和圆角背景图。
install(DIRECTORY data/themes/huixin
        DESTINATION ${CMAKE_INSTALL_DATADIR}/fcitx5/themes
        FILES_MATCHING PATTERN "*.conf" PATTERN "*.svg" PATTERN "*.png")

# 一键切换脚本。只改 ~/.config/fcitx5/conf/classicui.conf 的 Theme= 一行。
install(PROGRAMS tools/huixin-theme
        DESTINATION ${CMAKE_INSTALL_BINDIR})

foreach(size 16 22 24 48 128 256)
  install(FILES assets/icons/png/huixin-${size}.png
          DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${size}x${size}/apps
          RENAME huixin.png)
endforeach()

# Debian 要求版权文件在 /usr/share/doc/<包>/copyright。
# CPACK_RESOURCE_FILE_LICENSE 只给安装器用，不会进 deb，所以这里单独装一份。
install(FILES LICENSE
        DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/huixin-ime
        RENAME copyright)

# ---- 打包：只出 deb ----
execute_process(COMMAND dpkg --print-architecture
                OUTPUT_VARIABLE HUIXIN_DEB_ARCH
                OUTPUT_STRIP_TRAILING_WHITESPACE)

set(CPACK_PACKAGE_NAME "huixin-ime")
set(CPACK_PACKAGE_VENDOR "zhuweiye")
set(CPACK_PACKAGE_CONTACT "zhuweiye <61441059+Antruly@users.noreply.github.com>")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "会心输入法 — 会从你的退格里学习的 Fcitx5 拼音输入法")
set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
set(CPACK_PACKAGE_FILE_NAME "${CPACK_PACKAGE_NAME}_${PROJECT_VERSION}_${HUIXIN_DEB_ARCH}")
set(CPACK_GENERATOR "DEB")
set(CPACK_DEBIAN_PACKAGE_NAME "huixin-ime")
set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE "${HUIXIN_DEB_ARCH}")
set(CPACK_DEBIAN_PACKAGE_SECTION "utils")
set(CPACK_DEBIAN_PACKAGE_PRIORITY "optional")
set(CPACK_DEBIAN_PACKAGE_MAINTAINER "zhuweiye <61441059+Antruly@users.noreply.github.com>")
set(CPACK_DEBIAN_PACKAGE_DEPENDS
    "fcitx5 (>= 5.0.0), libfcitx5config6, libfcitx5core7, libimepinyin0, libimecore0, libime-data, libime-data-language-model, libqt5widgets5, libqt5dbus5")
set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "fcitx5-config-qt")
set(CPACK_DEBIAN_PACKAGE_HOMEPAGE "https://github.com/Antruly/huixin-ime")
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)

include(CPack)
