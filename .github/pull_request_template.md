## 改了什么

<!-- 一两句话说清楚，不要贴 diff -->

## 为什么

<!-- 关联 issue：Closes #123。没有 issue 就先开一个 -->

## 验证证据

> 不接受「应该可以」。至少给一项可复查的输出。

- [ ] 本地构建：`cmake -S . -B build && cmake --build build -j` 通过（贴最后一行）
- [ ] deb 打包：`cd build && cpack -G DEB`，`dpkg-deb -c` 文件清单符合预期
- [ ] 真机：`fcitx5 -rd` 后可在输入法列表看到「会心」，并能上屏（贴 `fcitx5-diagnose` 或日志行）
- [ ] 回放/单测（M2 之后）：贴 `top1 / p99` 数字

## 版本号

- [ ] 已按 `docs/VERSIONING.md` 递增 `VERSION`（开发改动递增第三位；阶段完成递增第二位）
- 本次：`0.1.0` → `0.1.__`

## 自审清单

- [ ] 没有把无关重构混进本 PR
- [ ] `keyEvent` 内没有文件 IO / 大分配
- [ ] 新增默认行为不联网、不上传数据
- [ ] 密码框（`CapabilityFlag::Password`）不会被记录
- [ ] 注释与文档用语中没有出现工具名
- [ ] 提交署名符合 `CONTRIBUTING.md`
