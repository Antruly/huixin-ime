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

# 跨平台编译闸门：只构建 core + platform + 探针，不找 fcitx5 / Qt5。
option(HUIXIN_CORE_ONLY "只构建 core、平台层与探针，不构建 fcitx5 宿主" OFF)

include(GNUInstallDirs)

# 本机没有系统开发包时，回退到 ~/.local/opt/huixin-deps/usr 里的本地前缀。
# CI 上走系统包，不需要这个前缀；显式传过 CMAKE_PREFIX_PATH 时不动。
if(NOT CMAKE_PREFIX_PATH AND EXISTS
   "$ENV{HOME}/.local/opt/huixin-deps/usr/lib/x86_64-linux-gnu/cmake/LibIMECore")
  list(APPEND CMAKE_PREFIX_PATH "$ENV{HOME}/.local/opt/huixin-deps/usr")
endif()

find_package(LibIMECore REQUIRED)
find_package(LibIMEPinyin REQUIRED)
find_package(Threads REQUIRED)

if(NOT HUIXIN_CORE_ONLY)
  find_package(Fcitx5Core REQUIRED)
  find_package(Fcitx5Config REQUIRED)
  # 悬浮工具条用系统自带的 Qt5；缺了在 configure 阶段就报错，不静默跳过。
  find_package(Qt5 5.15 REQUIRED COMPONENTS Widgets DBus Network)
endif()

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

# 平台实现单独一个库：core 只依赖 platform.h / system_data.h 的声明。
# Linux 实现见 src/platform/posix/；Windows / macOS / Android 换同名的
# 实现目标，core 与探针一行不用改。这里不链接任何 Fcitx5 目标。
add_library(huixin_platform STATIC
  src/platform/posix/platform_posix.cpp
)
target_include_directories(huixin_platform PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_options(huixin_platform PRIVATE -Wall -Wextra)
set_target_properties(huixin_platform PROPERTIES POSITION_INDEPENDENT_CODE ON)

# 平台无关的引擎核心：编解码、排序、学习、短语、标点、双拼、备用集。
# 只依赖标准库与 libime；宿主（fcitx5 / Windows / macOS / Android）另接。
# 目录规则：src/core/ 下不许出现 fcitx 头文件，scripts/check-core-purity.sh 把关。
add_library(huixin_core STATIC
  src/core/actions.cpp
  src/core/actions.h
  src/core/backtrack.h
  src/core/candidate.h
  src/core/config.cpp
  src/core/config.h
  src/core/correction.cpp
  src/core/correction.h
  src/core/emoji_table.cpp
  src/core/emoji_table.h
  src/core/event_log.cpp
  src/core/event_log.h
  src/core/feedback.cpp
  src/core/feedback.h
  src/core/expr_eval.cpp
  src/core/expr_eval.h
  src/core/fuzzy.cpp
  src/core/fuzzy.h
  src/core/fullwidth.cpp
  src/core/fullwidth.h
  src/core/global_learner.cpp
  src/core/global_learner.h
  src/core/key.h
  src/core/money.cpp
  src/core/money.h
  src/core/paged_candidates.cpp
  src/core/paged_candidates.h
  src/core/phrase_table.cpp
  src/core/phrase_table.h
  src/core/pinyin_core.cpp
  src/core/pinyin_core.h
  src/core/platform.h
  src/core/prof_dict.cpp
  src/core/prof_dict.h
  src/core/punctuation.cpp
  src/core/punctuation.h
  src/core/session_rank.cpp
  src/core/session_rank.h
  src/core/shuangpin.cpp
  src/core/shuangpin.h
  src/core/smartset.cpp
  src/core/smartset.h
  src/core/system_data.h
  src/core/traditional.cpp
  src/core/traditional.h
  src/core/typo_fix.cpp
  src/core/typo_fix.h
  src/core/user_dict.cpp
  src/core/user_dict.h
  src/core/vmenu.cpp
  src/core/vmenu.h
)
# 头文件用 "core/xxx.h" 引用，工具与宿主都从 src/ 找。
target_include_directories(huixin_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
# core 的接口依赖平台实现；换平台时替换 huixin_platform 目标即可。
target_link_libraries(huixin_core PUBLIC huixin_platform LibIME::Pinyin
                      Threads::Threads)
target_compile_options(huixin_core PRIVATE -Wall -Wextra)
set_target_properties(huixin_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
# 敲错表的安装路径与源码目录，供找不到安装文件时兜底。
target_compile_definitions(huixin_core PRIVATE
  HUIXIN_TYPO_DIR="${CMAKE_INSTALL_FULL_DATADIR}/huixin"
  HUIXIN_DATA_DIR="${CMAKE_INSTALL_FULL_DATADIR}/huixin"
  HUIXIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

# ---- 探针：只依赖 huixin_core + huixin_platform ----
# 每个探针都显式写这两个依赖，不许链 huixin_host / huixin。

# 验收工具：--keys / --cases。
add_executable(huixin-probe tools/probe.cpp)
target_link_libraries(huixin-probe PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-probe PRIVATE -Wall -Wextra)
# 构建树里直接跑 probe 时也能找到 data/typos.tsv，不依赖当前目录。
target_compile_definitions(huixin-probe PRIVATE
  HUIXIN_VERSION="${PROJECT_VERSION}"
  HUIXIN_TYPO_DIR="${CMAKE_INSTALL_FULL_DATADIR}/huixin"
  HUIXIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

# 中英混输验收：ASCII 串里的拼音片段与英文片段各走各的通道。
add_executable(huixin-mixed-probe tools/mixed_probe.cpp)
target_link_libraries(huixin-mixed-probe PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-mixed-probe PRIVATE -Wall -Wextra)
target_compile_definitions(huixin-mixed-probe PRIVATE
  HUIXIN_TYPO_DIR="${CMAKE_INSTALL_FULL_DATADIR}/huixin"
  HUIXIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

# 数字金额大写探针：逐行断言换算口径与边界，纯标准库。
add_executable(huixin-money-probe tools/money_probe.cpp)
target_link_libraries(huixin-money-probe PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-money-probe PRIVATE -Wall -Wextra)

# 金额通道按键行为：验失败不进、退格、Esc 与组句不抢数字。
add_executable(huixin-money-key-probe tools/money_key_probe.cpp)
target_link_libraries(huixin-money-key-probe PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-money-key-probe PRIVATE -Wall -Wextra)

# 会话学习验收工具：--trace / --cases，虚拟时钟由脚本推进。
add_executable(huixin-session-probe tools/session_probe.cpp)
target_link_libraries(huixin-session-probe PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-session-probe PRIVATE -Wall -Wextra)
target_compile_definitions(huixin-session-probe PRIVATE
  HUIXIN_TYPO_DIR="${CMAKE_INSTALL_FULL_DATADIR}/huixin"
  HUIXIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

# 备用候选集探针：虚拟时间驱动 SmartController，不建输入框、不睡真实时间。
add_executable(huixin-smartset-probe tools/smartset_probe.cpp
  src/fcitx5/panel_notify.cpp)
target_link_libraries(huixin-smartset-probe PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-smartset-probe PRIVATE -Wall -Wextra)
target_compile_definitions(huixin-smartset-probe PRIVATE
  HUIXIN_TYPO_DIR="${CMAKE_INSTALL_FULL_DATADIR}/huixin"
  HUIXIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

# 重打置顶探针：一次重打即置顶、过期回落、不跨串、关掉时的兜底。
add_executable(huixin-retop-probe tools/retop_probe.cpp)
target_link_libraries(huixin-retop-probe PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-retop-probe PRIVATE -Wall -Wextra)

# 撤销探针：候选上按 Delete 撤会话置顶与全局权重，没权重时改记抑制。
add_executable(huixin-unlearn-probe tools/unlearn_probe.cpp)
target_link_libraries(huixin-unlearn-probe PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-unlearn-probe PRIVATE -Wall -Wextra)

# 删除 / 退格短时记忆：Delete、退格、TTL、简拼、一次消费。
add_executable(huixin-deleted-memory-probe tools/deleted_memory_probe.cpp)
target_link_libraries(huixin-deleted-memory-probe PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-deleted-memory-probe PRIVATE -Wall -Wextra)

# 全局学习验收工具：--cases，带 --dir 与 --max-entries。
add_executable(huixin-learn-probe tools/learn_probe.cpp)
target_link_libraries(huixin-learn-probe PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-learn-probe PRIVATE -Wall -Wextra)

# 回滚探针：Ctrl+Shift+Z 一步一层回滚选择、拼装、结算与抑制。
add_executable(huixin-undo-probe tools/undo_probe.cpp)
target_link_libraries(huixin-undo-probe PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-undo-probe PRIVATE -Wall -Wextra)

# 共存探针：两个实例共用数据目录时，写盘合并保住外部新增、外部删除不复活。
add_executable(huixin-coexist-probe tools/coexist_probe.cpp)
target_link_libraries(huixin-coexist-probe PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-coexist-probe PRIVATE -Wall -Wextra)

# 简拼候选夹具：--list 逐串取前两条并与基线比对；--weights 验学习通道。
add_executable(huixin-jianpin-probe tools/jianpin_probe.cpp)
target_link_libraries(huixin-jianpin-probe PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-jianpin-probe PRIVATE -Wall -Wextra)

# 全拼 ↔ 简拼权重传递探针：单向增强、简拼降权、全拼键不受影响、不串键。
add_executable(huixin-xrep-probe tools/xrep_probe.cpp)
target_link_libraries(huixin-xrep-probe PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-xrep-probe PRIVATE -Wall -Wextra)

# 设置项验收工具：--conf / --set / --get / --cases，只写 build/ 下。
add_executable(huixin-config-probe tools/config_probe.cpp tools/config_keys.cpp)
target_link_libraries(huixin-config-probe PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-config-probe PRIVATE -Wall -Wextra)

# 学习报告探针：夹具在 build/ 下，断言排序、限量、过滤、抑制与 TSV 列序。
add_executable(huixin-learn-report-probe tools/learn_report_probe.cpp)
target_link_libraries(huixin-learn-report-probe PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-learn-report-probe PRIVATE -Wall -Wextra)

# 诊断探针：夹具只落 build/，读前读后用 SHA-256 逐文件比对。
add_executable(huixin-doctor-probe tools/doctor_probe.cpp tools/doctor.h
               tools/repair.cpp tools/repair.h)
target_link_libraries(huixin-doctor-probe PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-doctor-probe PRIVATE -Wall -Wextra)
target_compile_definitions(huixin-doctor-probe PRIVATE
  HUIXIN_TYPO_DIR="${CMAKE_INSTALL_FULL_DATADIR}/huixin"
  HUIXIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

# 性能探针：逐键 type + candidates 的耗时分布与首次出候选的键序号。
add_executable(huixin-perf-probe tools/perf_probe.cpp)
target_link_libraries(huixin-perf-probe PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-perf-probe PRIVATE -Wall -Wextra)
target_compile_definitions(huixin-perf-probe PRIVATE
  HUIXIN_TYPO_DIR="${CMAKE_INSTALL_FULL_DATADIR}/huixin"
  HUIXIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

# 模糊音探针：三条规则的开与关、合并顺序与展开耗时。
add_executable(huixin-fuzzy-probe tools/fuzzy_probe.cpp)
target_link_libraries(huixin-fuzzy-probe PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-fuzzy-probe PRIVATE -Wall -Wextra)
target_compile_definitions(huixin-fuzzy-probe PRIVATE
  HUIXIN_TYPO_DIR="${CMAKE_INSTALL_FULL_DATADIR}/huixin"
  HUIXIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

# 翻页语义探针：自己构造 core PagedCandidates，断言页内下标与翻页行为。
add_executable(huixin-paging-probe tools/paging_probe.cpp)
target_link_libraries(huixin-paging-probe PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-paging-probe PRIVATE -Wall -Wextra)

# 中文标点探针：逐键断言激活 / 未激活、缓冲空 / 非空、Shift 与修饰键。
add_executable(huixin-punct-probe tools/punct_probe.cpp)
target_link_libraries(huixin-punct-probe PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-punct-probe PRIVATE -Wall -Wextra)

# 情境标点探针：按上文尾巴断言数字、英文、URL 后的半角与退格还原。
add_executable(huixin-smartpunct-probe tools/smartpunct_probe.cpp)
target_link_libraries(huixin-smartpunct-probe PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-smartpunct-probe PRIVATE -Wall -Wextra)

# 用户短语探针：--file，自造临时表，断言解析、命中、热重载与候选插入。
add_executable(huixin-phrase-probe tools/phrase_probe.cpp)
target_link_libraries(huixin-phrase-probe PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-phrase-probe PRIVATE -Wall -Wextra)

# 联想探针：自造 build/ 下的临时 ngram，断言上屏后的下一词与链式查询。
add_executable(huixin-assoc-probe tools/assoc_probe.cpp)
target_link_libraries(huixin-assoc-probe PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-assoc-probe PRIVATE -Wall -Wextra)

# 整串组装与多词上下文探针：分次选词、上下文长者优先与不污染。
add_executable(huixin-assemble-probe tools/assemble_probe.cpp)
target_link_libraries(huixin-assemble-probe PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-assemble-probe PRIVATE -Wall -Wextra)

# 上文探针：自造临时 ngram，断言「然后 + dal / dl」的首条与无上文时的原序。
add_executable(huixin-context-probe tools/context_probe.cpp)
target_link_libraries(huixin-context-probe PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-context-probe PRIVATE -Wall -Wextra)

# 表情/符号探针：读仓库 data/ 下的两张表，逐项断言命中、隔离与坏行。
add_executable(huixin-emoji-probe tools/emoji_probe.cpp)
target_link_libraries(huixin-emoji-probe PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-emoji-probe PRIVATE -Wall -Wextra)
target_compile_definitions(huixin-emoji-probe PRIVATE
  HUIXIN_DATA_DIR="${CMAKE_INSTALL_FULL_DATADIR}/huixin"
  HUIXIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

# 双拼解码探针：三套方案各验 25 个音节，另验与简拼/纠错/模糊音/短语/v 的共存。
add_executable(huixin-shuangpin-probe tools/shuangpin_probe.cpp)
target_link_libraries(huixin-shuangpin-probe PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-shuangpin-probe PRIVATE -Wall -Wextra)
target_compile_definitions(huixin-shuangpin-probe PRIVATE
  HUIXIN_TYPO_DIR="${CMAKE_INSTALL_FULL_DATADIR}/huixin"
  HUIXIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

# 状态栏动作探针：名字、快捷键、回调与密码框。
add_executable(huixin-actions-probe tools/actions_probe.cpp)
target_link_libraries(huixin-actions-probe PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-actions-probe PRIVATE -Wall -Wextra)

# 数字选择键探针：6–9 选词与越界兜底。
add_executable(huixin-selection-probe tools/selection_probe.cpp)
target_link_libraries(huixin-selection-probe PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-selection-probe PRIVATE -Wall -Wextra)

# 专业词库探针：读 data/prof-*.tsv，断言解析、开关隔离、候选落位与名额。
add_executable(huixin-profdict-probe tools/profdict_probe.cpp)
target_link_libraries(huixin-profdict-probe PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-profdict-probe PRIVATE -Wall -Wextra)

# 简繁探针：读 data/t2s.tsv，断言单字转换、原样透传与幂等。
add_executable(huixin-t2s-probe tools/t2s_probe.cpp)
target_link_libraries(huixin-t2s-probe PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-t2s-probe PRIVATE -Wall -Wextra)

# 翻页到头与标点还原探针：验证吞键与两档还原。
add_executable(huixin-key-probe tools/key_probe.cpp)
target_link_libraries(huixin-key-probe PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-key-probe PRIVATE -Wall -Wextra)
target_compile_definitions(huixin-key-probe PRIVATE
  HUIXIN_VERSION="${PROJECT_VERSION}")

# 反馈标记命令行：list / latest / export / selftest。
add_executable(huixin-feedback tools/feedback.cpp)
target_link_libraries(huixin-feedback PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-feedback PRIVATE -Wall -Wextra)
target_compile_definitions(huixin-feedback PRIVATE
  HUIXIN_VERSION="${PROJECT_VERSION}")

install(TARGETS huixin-feedback RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 撇号分词与跨形态复用探针：学过 ji'an 后 jian 也能补上目标。
add_executable(huixin-split-probe tools/split_probe.cpp)
target_link_libraries(huixin-split-probe PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-split-probe PRIVATE -Wall -Wextra)

# 探针一律装进 bin；core-only 构建也保留安装清单。
foreach(probe_target huixin-probe huixin-mixed-probe huixin-money-probe
                     huixin-money-key-probe huixin-session-probe
                     huixin-smartset-probe huixin-retop-probe
                     huixin-unlearn-probe huixin-deleted-memory-probe
                     huixin-learn-probe
                     huixin-undo-probe huixin-coexist-probe
                     huixin-jianpin-probe huixin-xrep-probe
                     huixin-config-probe huixin-learn-report-probe
                     huixin-doctor-probe huixin-perf-probe
                     huixin-fuzzy-probe huixin-paging-probe
                     huixin-punct-probe huixin-smartpunct-probe
                     huixin-phrase-probe huixin-assoc-probe
                     huixin-assemble-probe huixin-context-probe
                     huixin-emoji-probe huixin-shuangpin-probe
                     huixin-actions-probe huixin-selection-probe
                     huixin-profdict-probe huixin-t2s-probe
                     huixin-key-probe huixin-split-probe)
  install(TARGETS ${probe_target} RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endforeach()

if(HUIXIN_CORE_ONLY)
  return()
endif()

# ---- fcitx5 宿主与用户态工具（core-only 构建不进入） ----

# fcitx5 宿主公共件：配置读写、事件日志、状态栏动作、平台实现。
# 设置命令行与配置探针复用，不依赖插件入口。
add_library(huixin_host STATIC
  src/fcitx5/actions.cpp
  src/fcitx5/actions.h
  src/fcitx5/config.cpp
  src/fcitx5/config.h
  src/fcitx5/panel_notify.cpp
  src/fcitx5/panel_notify.h
)
target_include_directories(huixin_host PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(huixin_host PUBLIC huixin_core huixin_platform Fcitx5::Core
                      Fcitx5::Config LibIME::Pinyin Threads::Threads)
target_compile_options(huixin_host PRIVATE -Wall -Wextra)
# 插件是 SHARED，静态库里的目标文件必须按 PIC 编。
set_target_properties(huixin_host PROPERTIES POSITION_INDEPENDENT_CODE ON)

# fcitx5 插件入口：候选 Word 包装、addon 注册。链路层只放宿主适配。
add_library(huixin SHARED
  src/fcitx5/huixin.cpp
  src/fcitx5/huixin.h
  src/fcitx5/key_convert.h
)
target_link_libraries(huixin PRIVATE huixin_host Fcitx5::Core Fcitx5::Config
                      LibIME::Pinyin Threads::Threads)
target_compile_definitions(huixin PRIVATE HUIXIN_VERSION="${PROJECT_VERSION}")
target_compile_options(huixin PRIVATE -Wall -Wextra)

install(TARGETS huixin LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/fcitx5)

# 备用集浮层插件侧探针：真实 Engine + 假输入框，断言 alt / alt_pick 与 socket。
add_executable(huixin-smartset-panel-probe tools/smartset_panel_probe.cpp)
target_include_directories(huixin-smartset-panel-probe PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(huixin-smartset-panel-probe PRIVATE huixin Fcitx5::Core
                      Fcitx5::Config LibIME::Pinyin Threads::Threads)
target_compile_options(huixin-smartset-panel-probe PRIVATE -Wall -Wextra)
target_compile_definitions(huixin-smartset-panel-probe PRIVATE
  HUIXIN_VERSION="${PROJECT_VERSION}")

# 离线回放器：读 JSONL，base / session 模式要重新解码。
add_executable(huixin-replay tools/replay.cpp)
target_link_libraries(huixin-replay PRIVATE huixin_core LibIME::Pinyin)
target_compile_options(huixin-replay PRIVATE -Wall -Wextra)
target_compile_definitions(huixin-replay PRIVATE
  HUIXIN_VERSION="${PROJECT_VERSION}"
  HUIXIN_TYPO_DIR="${CMAKE_INSTALL_FULL_DATADIR}/huixin"
  HUIXIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

install(TARGETS huixin-replay RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 冷启动迁移的解析与写入，huixin-import 与 huixin-settings 共用。
add_library(huixin-import-core STATIC
  tools/import_core.cpp
  tools/import_core.h
)
target_include_directories(huixin-import-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_options(huixin-import-core PRIVATE -Wall -Wextra)

# 冷启动迁移：只读现用输入法的选择史，产物写 --to 下的 learning/。
add_executable(huixin-import tools/import.cpp)
target_link_libraries(huixin-import PRIVATE huixin-import-core)
target_compile_options(huixin-import PRIVATE -Wall -Wextra)
target_compile_definitions(huixin-import PRIVATE
  HUIXIN_VERSION="${PROJECT_VERSION}")

install(TARGETS huixin-import RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 设置命令行：list / get / set / reload / migrate / phrase / --selftest。
add_executable(huixin-settings tools/settings.cpp tools/config_keys.cpp)
target_link_libraries(huixin-settings PRIVATE huixin_host huixin-import-core)
target_compile_options(huixin-settings PRIVATE -Wall -Wextra)
# 自检要读仓库里的导入夹具。
target_compile_definitions(huixin-settings PRIVATE
  HUIXIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
  HUIXIN_VERSION="${PROJECT_VERSION}")

install(TARGETS huixin-settings RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 用户词库命令行：add / list / remove / import / export。
add_executable(huixin-dict tools/dict.cpp)
target_link_libraries(huixin-dict PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-dict PRIVATE -Wall -Wextra)
target_compile_definitions(huixin-dict PRIVATE
  HUIXIN_VERSION="${PROJECT_VERSION}")

install(TARGETS huixin-dict RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 用户敲错表命令行：list / add / remove。
add_executable(huixin-typos tools/typos.cpp)
target_link_libraries(huixin-typos PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-typos PRIVATE -Wall -Wextra)
target_compile_definitions(huixin-typos PRIVATE
  HUIXIN_VERSION="${PROJECT_VERSION}")

install(TARGETS huixin-typos RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 学习同步：读导出文件算配对码与 SHA-256，验码后合并进数据根；不碰网络。
add_executable(huixin-sync tools/sync.cpp)
target_link_libraries(huixin-sync PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-sync PRIVATE -Wall -Wextra)
target_compile_definitions(huixin-sync PRIVATE
  HUIXIN_VERSION="${PROJECT_VERSION}")

install(TARGETS huixin-sync RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 自定义用户表导出导入：三张表打成目录包，校验 manifest/sha256 后合并。
add_executable(huixin-custom tools/custom.cpp)
target_link_libraries(huixin-custom PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-custom PRIVATE -Wall -Wextra)
target_compile_definitions(huixin-custom PRIVATE
  HUIXIN_VERSION="${PROJECT_VERSION}")

install(TARGETS huixin-custom RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 学习报告：只读列出被提权的词，条目走 GlobalLearner 的列表接口。
add_executable(huixin-learn-report tools/learn_report.cpp)
target_link_libraries(huixin-learn-report PRIVATE huixin_core huixin_platform)
target_compile_options(huixin-learn-report PRIVATE -Wall -Wextra)
target_compile_definitions(huixin-learn-report PRIVATE
  HUIXIN_VERSION="${PROJECT_VERSION}")

install(TARGETS huixin-learn-report RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 自助诊断：只读查数据根、学习表、词典、模型、引擎与配置。
# 条数走 GlobalLearner 的列表接口，工具自己不解析权重文件。
add_executable(huixin-doctor tools/doctor.cpp tools/doctor.h
               tools/repair.cpp tools/repair.h)
target_link_libraries(huixin-doctor PRIVATE huixin_core LibIME::Pinyin)
target_compile_options(huixin-doctor PRIVATE -Wall -Wextra)
# 构建树里直接跑时也要能读仓库里的表，与其它工具同口径。
target_compile_definitions(huixin-doctor PRIVATE
  HUIXIN_TYPO_DIR="${CMAKE_INSTALL_FULL_DATADIR}/huixin"
  HUIXIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
  HUIXIN_LIB_PATH="${CMAKE_INSTALL_FULL_LIBDIR}/fcitx5/libhuixin.so"
  HUIXIN_VERSION="${PROJECT_VERSION}")

install(TARGETS huixin-doctor RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 悬浮工具条：独立进程，只链 Qt5 Widgets / DBus。
# 主插件与各探针都不链 Qt，面板挂了不影响 fcitx5。
add_executable(huixin-panel
  tools/panel/main.cpp
  tools/panel/panel.cpp
  tools/panel/panel.h
  tools/panel/panel.qrc
  tools/theme_palette.h
)
set_target_properties(huixin-panel PROPERTIES AUTOMOC ON AUTORCC ON)
target_link_libraries(huixin-panel PRIVATE Qt5::Widgets Qt5::DBus)
target_compile_options(huixin-panel PRIVATE -Wall -Wextra)
target_compile_definitions(huixin-panel PRIVATE
  HUIXIN_VERSION="${PROJECT_VERSION}"
  HUIXIN_DATA_DIR="${CMAKE_INSTALL_FULL_DATADIR}/huixin"
  HUIXIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

install(TARGETS huixin-panel RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# 短语编辑器：独立 Qt5 Widgets 进程，只读写短语文件，不碰输入法进程。
add_executable(huixin-phrases-gui tools/phrases_gui/main.cpp
               tools/theme_palette.h)
target_include_directories(huixin-phrases-gui PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/tools)
target_link_libraries(huixin-phrases-gui PRIVATE Qt5::Widgets Qt5::Network)
target_compile_options(huixin-phrases-gui PRIVATE -Wall -Wextra)
target_compile_definitions(huixin-phrases-gui PRIVATE
  HUIXIN_VERSION="${PROJECT_VERSION}"
  HUIXIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

install(TARGETS huixin-phrases-gui RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES data/huixin-phrases-gui.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)

# 自有设置中心：常规 / 短语 / 皮肤 / 词库导入 / 关于，独立 Qt5 Widgets 进程。
add_executable(huixin-settings-ui tools/settings_ui/main.cpp
               tools/config_keys.cpp tools/theme_palette.h
               tools/repair.cpp tools/repair.h)
target_include_directories(huixin-settings-ui PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/tools
  ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(huixin-settings-ui PRIVATE huixin_host Qt5::Widgets Qt5::Network)
target_compile_options(huixin-settings-ui PRIVATE -Wall -Wextra)
target_compile_definitions(huixin-settings-ui PRIVATE
  HUIXIN_VERSION="${PROJECT_VERSION}"
  HUIXIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
  HUIXIN_LIB_PATH="${CMAKE_INSTALL_FULL_LIBDIR}/fcitx5/libhuixin.so")

install(TARGETS huixin-settings-ui RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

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
install(FILES data/typos.tsv data/typo-common.tsv
        DESTINATION ${CMAKE_INSTALL_DATADIR}/huixin)
install(FILES data/emoji.tsv data/symbols.tsv data/kaomoji.tsv
        DESTINATION ${CMAKE_INSTALL_DATADIR}/huixin)
install(FILES data/t2s.tsv
        DESTINATION ${CMAKE_INSTALL_DATADIR}/huixin)
install(FILES data/prof-code.tsv data/prof-med.tsv data/prof-law.tsv
        DESTINATION ${CMAKE_INSTALL_DATADIR}/huixin)

# 会心主题：fcitx5 从 share/fcitx5/themes/<名字>/theme.conf 读。
# 候选窗仍由 fcitx5 画，这里只给配色、边距和圆角背景图。
install(DIRECTORY data/themes/huixin
                  data/themes/huixin-ink
                  data/themes/huixin-ivory
                  data/themes/huixin-contrast
                  data/themes/huixin-fresh
                  data/themes/huixin-neon
        DESTINATION ${CMAKE_INSTALL_DATADIR}/fcitx5/themes
        FILES_MATCHING PATTERN "*.conf" PATTERN "*.svg" PATTERN "*.png")

# 一键切换脚本。只改 ~/.config/fcitx5/conf/classicui.conf 的 Theme= 一行。
# 构建目录里生成一份，版本号由 configure_file 填进去。
configure_file(tools/huixin-theme "${CMAKE_CURRENT_BINARY_DIR}/huixin-theme" @ONLY)
install(PROGRAMS "${CMAKE_CURRENT_BINARY_DIR}/huixin-theme"
        DESTINATION ${CMAKE_INSTALL_BINDIR})

foreach(size 16 22 24 48 128 256)
  install(FILES assets/icons/png/huixin-${size}.png
          DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${size}x${size}/apps
          RENAME huixin.png)
endforeach()

# 深色主题用的亮色 logo；保留文件名，避免和 huixin.png 冲突。
foreach(size 16 22 24)
  install(FILES assets/icons/png/huixin-bright-${size}.png
          DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${size}x${size}/apps)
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
set(CPACK_DEBIAN_PACKAGE_CONTROL_EXTRA
    "${CMAKE_CURRENT_SOURCE_DIR}/data/debian/postinst")
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)

include(CPack)

# 候选窗评估原型（独立构建，不进入主构建）：tools/candwin-proto/main.cpp
