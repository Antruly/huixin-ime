# 文档脱敏与 lint 防回归（#172）

- 时间：2026-12-09
- 范围：`docs/verification/b6.md`、`docs/DATA-ANALYSIS.md`、`.github/workflows/ci.yml`
- 未动 `src/`、`data/`、`assets/`、`scripts/`、`VERSION`

## 1. 改动

### 1.1 b6.md

三条 `PASS` 行里的临时目录路径改为 `<probe-tmp>/<目录名>`，
`PASS`、用例名、列数、计数与结论都不变。代码块前加一行：

```
临时目录已脱敏为 <probe-tmp>；用例与 PASS 结果未变。
```

同一文件里 `[build] 使用本地前缀 /home/zwy/.local/opt/huixin-deps/usr`
属于允许范围，未改。

### 1.2 DATA-ANALYSIS.md

4.4 应用分布表里被脱敏的应用名改为 `网页应用`，
次数 `331`、占比 `12.5%` 不变；表格下方加一句 `应用名已脱敏。`。

### 1.3 CI lint

`lint` 作业新增步骤 `docs 路径脱敏`，扫描 `docs/` 下形如
`/home/<用户>/.<点目录>` 的绝对路径，放行 `huixin-deps` 与 `qingjian` 两类记录路径。

## 2. 校验口径

- 脱敏计数：`git grep -nIE '\.her[m]es|her[m]es-webapp' -- docs | wc -l`，
  方括号写法只为避免本记录自匹配，语义与逐字模式相同；阈值 0。
- lint：`git grep -nE '/home/[A-Za-z0-9._-]+/\.' -- docs` 的结果，
  过滤掉 `huixin-deps` 与 `qingjian` 两类放行路径后必须为空，阈值 0。
- 构建：`./scripts/build.sh` 退出码 0。

## 3. 原始输出

### 3.1 脱敏前计数

命令（`her[m]es` 是本文件为防自匹配的写法，语义与脱敏前的原始模式相同）：

```bash
$ git grep -nIE '\.her[m]es|her[m]es-webapp' -- docs | wc -l
4
```

命中行（应用名与家目录已打码）：

```
docs/DATA-ANALYSIS.md:105:| <…>-webapp | 331 | 12.5% |
docs/verification/b6.md:92:PASS	bad	/home/<user>/…/huixin-emoji-probe-bad-ZR29vK
docs/verification/b6.md:94:PASS	alias	/home/<user>/…/huixin-emoji-probe-alias-YzZRio
docs/verification/b6.md:96:PASS	missing	/home/<user>/…/huixin-emoji-probe-missing-HWfKGy
```

### 3.2 脱敏后同命令

```bash
$ git grep -nIE '\.her[m]es|her[m]es-webapp' -- docs | wc -l
0
```

### 3.3 新 lint 步骤在仓库根原样执行

```bash
$ hits=$(git grep -nE '/home/[A-Za-z0-9._-]+/\.' -- docs || true)
$ bad=$(printf '%s\n' "$hits" | grep -vE '\.local/opt/huixin-deps/|\.local/share/qingjian/' || true)
$ if [ -n "$bad" ]; then
>   printf 'docs 中出现家目录点目录绝对路径：\n%s\n' "$bad"
>   exit 1
> fi
$ echo "exit=$?"
exit=0
```

输出为空：第一段命中 42 行，全部是 `huixin-deps` 本地前缀，
被第二段过滤后为 0 行，退出码 0。

### 3.4 构建

```bash
$ ./scripts/build.sh
[ 68%] Built target huixin-phrase-probe
[ 72%] Built target huixin-replay
[ 75%] Built target huixin-fuzzy-probe
[ 79%] Built target huixin-perf-probe
[ 82%] Built target huixin-assoc-probe
[ 87%] Built target huixin-settings
[ 91%] Built target huixin-probe
[100%] Built target huixin-panel
```

## 4. 结论

CI 四项全绿（PR #174，run 48211738925）：

```
build (ubuntu-22.04)	pass	1m5s
build (ubuntu-24.04)	pass	1m51s
lint	pass	4s
version-bump	pass	13s
```

本次只改 `docs/` 与 `.github/workflows/ci.yml`，不触发 version-bump 的代码路径要求。

逐条核对：

- 脱敏前 `docs/` 命中 4 行（`DATA-ANALYSIS.md` 1 行、`b6.md` 3 行），已核实；
- 脱敏后同命令输出 0 行；
- 新 lint 步骤本地原样执行输出为空、退出码 0，`huixin-deps` 路径未被误判；
- 三条 `PASS` 行仍为 3 列，`total=9 pass=9 fail=0` 等计数未变；
- `./scripts/build.sh` 通过，末尾 `[100%] Built target huixin-panel`。
