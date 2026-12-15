#!/usr/bin/env bash
# 交付自检：构建通过不等于改动真的进了构建。
# 查四件事：动了代码必须动 VERSION；新增的 C++ 源文件必须注册进 CMakeLists.txt；
# 新增的头文件不能被漏在 src/ 之外；必须交 docs/verification/ 下的验收文档。
# 用法：./scripts/check-delivery.sh [基线分支，默认 origin/main]
set -euo pipefail
cd "$(dirname "$0")/.."

base="${1:-origin/main}"
fail=0

code_paths=(src data assets/icons/png CMakeLists.txt)

# 1) 与 CI 的 version-bump 同口径：动代码就得升第三位。
touched=$(
  {
    git diff --name-only "$base" -- "${code_paths[@]}"
    git ls-files --others --exclude-standard -- "${code_paths[@]}"
  } | sed '/^$/d'
)
if [ -n "$touched" ] && git diff --quiet "$base" -- VERSION; then
  echo "VERSION 未变更：改动了代码但版本号没动" >&2
  fail=1
fi

# 2) 新文件没写进 CMakeLists 就不会被编译，链接时才报未定义符号。
while IFS= read -r f; do
  [ -n "$f" ] || continue
  name=$(basename "$f")
  if ! grep -qF -- "$name" CMakeLists.txt; then
    echo "新源文件未注册到 CMakeLists.txt：$f" >&2
    fail=1
  fi
done < <(git ls-files --others --exclude-standard -- src tools | grep -E '\.(cpp|cc|cxx)$' || true)

# 3) 新增头文件必须还在仓库目录里（写 /tmp 的不算交付）。
while IFS= read -r f; do
  [ -n "$f" ] || continue
  case "$f" in
    src/*|tools/*) ;;
    *) echo "新头文件不在 src/ 或 tools/ 下：$f" >&2; fail=1 ;;
  esac
done < <(git ls-files --others --exclude-standard | grep -E '\.(h|hpp)$' || true)

# 4) 每个任务都要交验收文档。缺文件的失败最贵：b7、b8、b16、b17、m9g 都是代码全过、
#    文档没落地被打回，一轮代理白跑。放在这里挡，早 40 分钟发现。
docs_touched=$(
  {
    git diff --name-only "$base" -- docs/verification
    git ls-files --others --exclude-standard -- docs/verification
  } | sed '/^$/d'
)
if [ -z "$docs_touched" ]; then
  echo "缺验收文档：docs/verification/ 下本轮没有任何改动。" >&2
  echo "每个任务都要写 docs/verification/<任务名去掉 task- 前缀>.md，原始输出放 ## 3. 原始输出，见 docs/DEVELOPMENT-PROCESS.md 8.4。" >&2
  fail=1
fi

# 5) 文档落地不等于证据落地。留着「（待填）」的骨架和缺文件一样贵：PR #744 就是
#    docs 有了、四节全是占位，审查侧只能整轮判退。只查「待填」还不够——
#    PR #752 用「本节要放什么：…」的写法绕过去了，五节一个字证据都没有。
#    所以两件事都查：占位句，以及文档里到底有没有一段围栏代码块。
placeholder_re='待填|本节要放什么|此处待补|待补原始输出'
while IFS= read -r f; do
  [ -n "$f" ] || continue
  [ -f "$f" ] || continue
  n=$(grep -cE "$placeholder_re" "$f" || true)
  if [ "$n" -gt 0 ]; then
    echo "验收文档还是骨架：$f 里有 $n 处占位（待填 / 本节要放什么），原始输出没贴。" >&2
    fail=1
  fi
  fences=$(grep -c '^```' "$f" || true)
  if [ "$fences" -lt 2 ]; then
    echo "验收文档没有围栏代码块：$f 里找不到一段贴出来的原始输出。" >&2
    fail=1
  fi
done <<<"$docs_touched"


exit "$fail"
