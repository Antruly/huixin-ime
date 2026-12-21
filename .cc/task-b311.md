# 任务：主题体检覆盖自定义/导入主题（b311，Closes #1321）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 六节不要增减。

## 背景

`huixin-theme list` 会同时扫系统主题目录与用户主题目录（导入、自定义主题都在用户目录），但 `huixin-theme check` 不带名字时只体检自带六套；用户从设置中心或 `import` 装进 `~/.local/share/fcitx5/themes/<名>` 的主题不会被无参数 `check` 覆盖。本单把无参数 `check` 的体检范围对齐 `list`：自带六套 + 两个主题目录里额外的主题，按名字去重、系统目录优先；单查模式不动。

## 已核实事实

- `tools/huixin-theme` 2271 行，bash 脚本，`VERSION` 当前 0.4.39。
- 第 78 行 `packaged_themes="huixin huixin-ink huixin-ivory huixin-contrast huixin-fresh huixin-neon"`。
- `cmd_list()` 第 433 行：遍历 `"${theme_root}"/*` 与 `"${user_theme_root}"/*`，只收可读 `${dir}/theme.conf` 的目录；用 `seen=" "` 按目录名去重，系统根先扫所以同名时系统优先；输出 `theme=<名> name=… path=… current=0|1`，末行 `count=N`。
- `check_theme_dir()` 第 861 行：每套主题 `chk_themes+1`，固定记 4 项（`theme.conf`、背景 png、高亮 png、`svg`），`chk_record` 汇总到 `chk_total_checks` / `chk_total_fail`。六套 + 配置项 1 = `themes=6 checks=25 fail=0`（selftest 第 1963 行断言）。
- `cmd_check()` 第 956 行：无参数分支只 `names=$packaged_themes`（约 978–984 行）逐套 `check_theme_dir`；有参数分支按 `resolve_theme` + `theme_dir`（目录不存在且不是目录路径时：自带名/含 `/` 退 3，其他未知名字退 2），或直接传目录；最后必记一项 `config`。
- `selftest()` 第 1471 行；沙箱里 `theme_root=${selftest_tmp}/themes`（六套自带），`user_theme_root=${data_home}/fcitx5/themes`。第 1961 行 `st_run 0 cmd_check`（此时用户目录为空）→ `themes=6 checks=25 fail=0`；第 2034 行后再没有无参数 `cmd_check` 断言。`import` 断言在第 2085 行以后，会把 `huixin`、`stimport` 复制进用户目录，所以新增用例必须放在 check 段末尾、并在块内 `rm -rf` 自己造的用户目录夹具，不能影响后面的 import 断言。
- `--selftest` 当前基线：`total=95 pass=95 fail=0`。
- `docs/THEME.md` 第 293–336 行是 check 说明，其中第 301–303 行写着「省略名字一次查六套自带主题并顺带检查当前 `classicui.conf` 引用的主题」。
- `scripts/check-cli-selftest.sh` 会逐个跑各 CLI 的 `--selftest`，当前 `total=67 pass=67 fail=0`；`check-deb.sh` 当前 `total=62 pass=62 fail=0`。

## 要做

1. `cmd_check()` 无参数分支：
   - 先按 `packaged_themes` 顺序查自带六套；
   - 再扫 `"${theme_root}"/*` 与 `"${user_theme_root}"/*`（顺序同 `cmd_list`），只收可读 `${dir}/theme.conf` 的目录，用与 `cmd_list` 相同的按目录名去重规则跳过已查过的名字（系统根先扫，同名系统优先），对多出来的主题调用 `check_theme_dir "<名>" "<dir>"`；
   - 输出格式、`--json` / `--quiet` 汇总、退出码（有失败项 1，否则 0）不变；`config` 项仍在最后。
   - 单查名字/目录的分支、错误文案与退出码 2/3 一律不动。
2. `usage()` 与脚本头注释里 check 的无参数说明改成「查自带六套 + 主题目录里额外的已装主题（含导入/自定义），按名字去重、系统目录优先」。
3. `docs/THEME.md` 的 check 一节同步改：说明无参数覆盖范围、去重与系统优先、退出码不变，并补一个无参数 `--quiet` 含自定义主题的示例行（如 `themes=7 checks=29 fail=0`）。
4. `selftest()` 在「check 不存在目录退 3」之后、「check json --quiet」之前新增断言（至少 4 条），全部用临时目录夹具：
   - 好夹具：`cp -R "${fixture_src}/huixin" "${user_theme_root}/custom-a"`，`st_run 0 cmd_check` 断言 rc=0、输出含 `theme=custom-a dir=${user_theme_root}/custom-a`、末行 `themes=7 checks=29 fail=0`；
   - 同名去重：再 `cp -R "${fixture_src}/huixin" "${user_theme_root}/huixin-ink"`，`st_run 0 cmd_check` 断言 `grep -c '^theme=huixin-ink '` 等于 1 且该行是 `dir=${theme_root}/huixin-ink`、末行仍是 `themes=7 checks=29 fail=0`，然后 `rm -rf "${user_theme_root}/huixin-ink"`；
   - 坏夹具：`cp -R "${fixture_src}/huixin" "${user_theme_root}/custom-bad"` 后删掉它的 `panel.png`，`st_run 0 cmd_check`（预期 rc=1）断言输出含 `theme=custom-bad`、`item=panel.png ok=0`、末行 `themes=8 checks=33 fail=1`，然后 `rm -rf "${user_theme_root}/custom-bad"`；
   - quiet 行：`st_run_quiet 0 cmd_check` 断言输出恰好 `themes=7 checks=29 fail=0`；
   - 块末尾 `rm -rf "${user_theme_root}/custom-a"`，确保后续 export/import 断言不受影响；
   - 原有断言判定与文案一条不改；新总数写进自检汇总（预计 `total=99 pass=99 fail=0`，以实跑为准）。
5. `VERSION` 第三位 +1（开工时 `cat VERSION` 现读再 +1，不写死；b310 尚未合入时是 0.4.39 → 0.4.40）。

## 不许

- 只改 `tools/huixin-theme`、`docs/THEME.md`、`docs/verification/b311.md`、`VERSION`；不动 `src/`、`data/`、`scripts/`、`tools/settings_ui/`、`CMakeLists.txt`。
- 不改 `check_theme_dir` 的单项检查口径、JSON 字段名与既有错误文案；不新增依赖或外部命令。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不执行 `fcitx5`、`fcitx5-remote`、`systemctl`、`dpkg`、`apt`；不读写真实 `~/.config/fcitx5/` 与 `~/.local/share/`（自检一律临时目录）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径（CI lint 会查）。
- 不为 `--json` 无参数输出另造字段；`ok`/`themes`/`summary` 结构与现状一致。

## 交付物

- `tools/huixin-theme`：`cmd_check` 无参数覆盖用户/系统目录里的额外主题（去重、系统优先）、`usage()`/头注释更新、`selftest()` 新增断言。
- `docs/THEME.md`：check 一节同步。
- `VERSION` 第三位 +1。
- `docs/verification/b311.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./scripts/build.sh` 末尾 8 行；
  - `bash tools/huixin-theme --selftest | tail -6`（含 `total=99 pass=99 fail=0`，数字以实跑为准）；
  - `bash tools/huixin-theme --selftest | grep -E 'check (无参数|自定义|去重|坏夹具|quiet)'` 原样（或等价的新断言 PASS 行）；
  - `./scripts/check-cli-selftest.sh | tail -3`；
  - `./scripts/build.sh --deb && ./scripts/check-deb.sh build/huixin-ime_<版本>_amd64.deb | tail -1`。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 30 轮，构建最多 3 次。第 1 次改 `tools/huixin-theme` 之前先建 `docs/verification/b311.md` 骨架（节标题 + 口径写满）；第 5 轮前改完 `cmd_check` 与 `usage()`；第 12 轮前跑通 `--selftest` 全部 PASS；余下时间补文档、CLI 冒烟与 deb 校验。

**第 10 分钟前先建 `docs/verification/b311.md` 骨架**，再动 `tools/huixin-theme`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
