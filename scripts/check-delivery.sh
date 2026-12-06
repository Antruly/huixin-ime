#!/usr/bin/env bash
# 交付自检：构建通过不等于改动真的进了构建。
# 查三件事：动了代码必须动 VERSION；新增的 C++ 源文件必须注册进 CMakeLists.txt；
# 新增的头文件不能被漏在 src/ 之外。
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

exit "$fail"
