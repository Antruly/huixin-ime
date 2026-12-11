#!/usr/bin/env bash
# 把「检查全绿」的 PR 合掉；版本号撞车时自动抬到 main+1 再合。
# 用法: merge-pr.sh <pr 号>
set -uo pipefail
export GH_REPO="Antruly/huixin-ime"
REPO="${HUIXIN_REPO:-$HOME/dev/huixin-ime}"
PR="${1:?pr}"
cd "$REPO" || exit 0

# 过审标记：只有审查侧贴过结论并加上该标签的 PR 才允许合并。
# CI 绿不等于过审；打回的 PR 不带标签，这里一直跳过。
REVIEW_LABEL="${HUIXIN_REVIEW_LABEL:-review-passed}"
reviewed=$(gh pr view "$PR" --json labels \
  --jq "[.labels[].name] | index(\"$REVIEW_LABEL\") != null" 2>/dev/null || echo "")
if [ "$reviewed" != "true" ]; then
  echo "skip #$PR: 缺审查放行标签 $REVIEW_LABEL"
  exit 3
fi

for i in $(seq 1 12); do
  st=$(gh pr view "$PR" --json mergeStateStatus --jq .mergeStateStatus 2>/dev/null || echo "")
  [ "$st" = "MERGED" ] && exit 0
  [ -z "$st" ] && exit 0

  if [ "$st" = "BEHIND" ]; then
    gh pr update-branch "$PR" >/dev/null 2>&1 || true
    sleep 20; continue
  fi

  if [ "$st" = "BLOCKED" ]; then
    fail_line=$(gh pr checks "$PR" 2>/dev/null | grep -E "version-bump" | awk '{print $2}')
    if [ "$fail_line" = "fail" ]; then
      # 版本号撞车：把分支的 VERSION 抬到 main + 1
      head=$(gh pr view "$PR" --json headRefName --jq .headRefName)
      tmp=$(mktemp -d)
      git clone -q --depth 5 -b "$head" "https://github.com/Antruly/huixin-ime.git" "$tmp/r" 2>/dev/null || { sleep 20; continue; }
      git -C "$tmp/r" fetch -q origin main
      main_v=$(git -C "$tmp/r" show origin/main:VERSION 2>/dev/null || echo "0.0.0")
      new_v=$(python3 -c "v='$main_v'.split('.');print(f'{v[0]}.{v[1]}.{int(v[2])+1}')")
      echo "$new_v" > "$tmp/r/VERSION"
      git -C "$tmp/r" add VERSION
      git -C "$tmp/r" -c user.name=zhuweiye -c user.email=61441059+Antruly@users.noreply.github.com \
        commit -q -m "chore: VERSION → $new_v（与 main 撞号，抬到 main+1）"
      git -C "$tmp/r" push -q origin "HEAD:$head" 2>/dev/null || true
      rm -rf "$tmp"
      sleep 25; continue
    fi
    sleep 30; continue
  fi

  if [ "$st" = "CLEAN" ]; then
    gh pr merge "$PR" --squash --delete-branch >/dev/null 2>&1 && { echo "merged #$PR"; exit 0; }
    sleep 20; continue
  fi

  sleep 25
done
echo "give-up #$PR"
