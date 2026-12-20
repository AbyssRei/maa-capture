# D02-2：PipeWire 完整停用与会话代次（2026-12-20）

基线 `b59c8976`，软件 3.0.0 / C ABI 4。实现提交 `eb80b5b4`，远端 CI 验证提交 `35ff0235`。本地与远端结果分列，不代表发布或真实 Portal 验收。未改历史断言。迁移见 [API_MIGRATION](API_MIGRATION.md#pipewire-停用仅隔离测试库)。

## 环境与复跑

WSL2 AlmaLinux 10.2 x64，GCC/G++ 14.3.1、CMake 3.31.8、Ninja 1.11.1、Python 3.12.13、PipeWire 1.4.11、WirePlumber 0.5.10、libdrm 2.4.128。Release，FramePool ON（Linux 不启用 Windows 后端），测试和隔离 PipeWire ON，正式 PipeWire、Wlr、桌面测试及样例 OFF。按 [D02-1B 第 8 节](D02_1B_SOURCE_VALIDATION.md#8-复跑与验收)新建隔离构建；状态 30 轮，协议一轮。原 68 项清单和断言保留，另用 `python3 -B tests/pipewire/regression.py --list-lifecycle` 列出 4 项，协议入口自动运行，CI 分别校验两份完成清单。

以下从仓库根目录用同一构建单独复跑。对照旧版时保留当前 Python 场景，指向未修改基线的 producer、库和绑定；旧助手没有新增的取消断开注入入口，基线只跑前三项。日志写入每个私有运行目录，断言失败须检查退出码和实际输出。

```bash
for i in 1 2 3; do
  for n in lifecycle lifecycle-cancel lifecycle-grant cancel-disconnect-error; do
    d=$(mktemp -d)
    printf '%s %s %s\n' "$i" "$n" "$d"
    XDG_RUNTIME_DIR=$d PIPEWIRE_RUNTIME_DIR=$d PIPEWIRE_REMOTE=pipewire-0 \
      XDG_STATE_HOME=$d/state XDG_CONFIG_HOME=$d/config XDG_CACHE_HOME=$d/cache \
      timeout 30 dbus-run-session -- python3 -Bu tests/pipewire/regression.py \
      "$build/maa_pipewire_producer" "$build/libmaa_pipewire_isolated.so" \
      "$PWD/bindings/python/src" "$n" "$d" > "$d/scenario.log" 2>&1 || exit 1
  done
done
```

## 基线与定位

- 原版隔离库，活动 Link 的 input-node-id 为 44。停用后约 150 ms、未销毁 Manager，3/3 `inactive receiver 44 idle clients {43}`；同源重连虽取得新像素和样本，3/3 `session 1 -> 1`。最小探针先打印两个现象再断言；扩展压力场景在首次代次错误处即失败。不是永久泄漏证明。
- 扩展对照各一次：普通停用仍有 `links [46]`，进程 FD/任务数 `(29, 3) -> (28, 3)`；等待中取消后约 1 秒仍 `idle clients {43} links [46]`；保留调用方 socket 原件，停用后约 150 ms 仍 `running clients {43} links [46]`。
- daemon 原路径只设非活动并延至重连才关闭，绕过公共会话失效。FD 原路径先停循环，原件保留时不能依靠关闭副本让服务端回收节点。另在中间版用测试可执行文件计数，析构后 `unbalanced PipeWire init references: 1`，`pipewire_fd_inactive` 失败 1/1；只说明初始化调用不配对，未量化内存泄漏。

## 实施与判据

Manager 既有路径在解绑后回滚候选或移出选中对象，清除暂存帧并通过 release 记录清理失败。后端让已有会话失效、淘汰缓存；在循环锁下置终止、清待交付数据并发信号，解除媒体和路由监听、断开并销毁流。循环仍可派发时用独立 Core 监听等待对应序号，使用固定 250 ms 绝对等待期限（并非整个停用耗时保证）；已知 Core 断开不再等待。锁外由调用线程停循环，再释放 Core、Context 和循环。保留来源 pin、丢失状态和一次性授权约束，不 shutdown 原件。后端析构配对全局初始化。Manager 操作仍串行，跨线程仅使用取消句柄，不引入并发销毁契约。

首次实现状态测试失败 3/28：`pipewire_commit_cancel`、`pipewire_commit_deadline` 的 `unit->stops == 1` 未满足；`pipewire_state` 第二次 `manager.connect()` 失败。恢复 daemon 的虚停用调用；模拟图像提供者在资源已释放后重新创建模拟会话，与原生惰性初始化一致。原断言未改，真实协议单独验证。初次清单命令漏设 `MWS_PW_REPORT`，设为新目录后通过；两次宿主路径转换导致未启动基线脚本，不计入复现次数。

## 最终结果

| 检查 | 本地结果 |
| --- | --- |
| Linux 常规、离线 CI、确定性状态 | 6/6、13/13、28 × 30 = 840/840；清单、JUnit、完成名单通过 |
| 真实私有协议 | 1/1，87.75 秒，原 68/68 加独立 4/4；含 FD 接管前后失败、FD 号复用、来源替换、错误路由、格式与迟到结果复验 |
| 额外三轮 lifecycle | 3/3，每轮 8 次停用重连，共 24/24；重复停用资源计数不变，未连接取图错误 2；交替消费与丢弃暂存帧，12 次新交付均为新像素、非 REUSED，代次按实际连接次数推进；旧独立帧跨循环逐字节一致 |
| 额外三轮 lifecycle-cancel | 3/3，已进入原生等待后取消，拒绝交付，未销毁 Manager 时节点、链接、客户端均消失 |
| 额外三轮 lifecycle-grant | 3/3，每轮两个新 socket / 新 Manager，6/6 节点及链接消失，旧授权不能重连，调用方原件仍连接；共享客户端存在符合预期 |
| 额外三轮 cancel-disconnect-error | 3/3，真实流转换时请求取消，注入断开 EIO；连接未提交，首错 CANCELLED，清理诊断一次，原 Manager 拒绝重连 |

```text
inactive receiver 44 None clients set() links []
session 1 -> 2 fd/tasks (29, 3) -> (4, 1)
session 2 -> 4 fd/tasks (30, 3) -> (5, 1)
inactive receiver 44 None clients {43} links []
event=manager_cleanup_failed action=release code=14 stage=4 method=64 native=5 domain=errno primary_preserved=1 message=Cannot disconnect PipeWire stream
```

前两条来自全量协议，后几条来自独立轮次；FD 绝对值随启动方式变化，比较同一进程每次停用后的稳定值。代次跳过的是未消费即停用的会话。

Windows 11 x64，MSVC 19.52.37029.0、CMake 4.4.3、Release。既有目录重建后 FramePool ON 9/9、OFF 8/8，各一轮（接手时仅枚举 7/6）；两套 DLL 的 25 个导出均与头一致。FramePool ON `maa_capture_desktop.exe --lease-only` 一轮双屏通过，含替换窗口租约的预期拒绝，末行 `Owned-window lifetime and shared lease checks passed on 2 display(s)`。未改 Windows 后端。

项目版本检查、FFI 生成一致性通过。C/C++、Python、Node.js、Go、Rust、Java、C# 沿用 ABI 4 停用入口及采样类型，不新增公开能力；正式库仍拒绝未实现策略。Windows Python 绑定两配置各 21/21；ON 安装消费者验证旧 ABI 3 调用方、旧配置、短采样输出均拒绝，同代正常。另从 `07f9222e` 构建 ABI 3 Release OFF，Python 拒绝旧 DLL。

## 远端 CI（2026-12-20）

`main` 的 `35ff0235` 触发 GitHub Actions #50601581827。[首次运行](https://github.com/AbyssRei/maa-capture/actions/runs/50601581827/attempts/1)失败：Linux x64 已通过原生回归和 ABI 切换检查，但在 [Binding syntax and type checks](https://github.com/AbyssRei/maa-capture/actions/runs/50601581827/job/156137529071) 获取 JNA 的 Maven 元数据时收到 `Your ip has exceeded rate limits`。Windows x64、macOS ARM64 和 PipeWire 专项均已通过；Windows 的六语言 ABI 4 绑定拒绝冻结 ABI 3 DLL 步骤成功。

[首次运行的 PipeWire 专项](https://github.com/AbyssRei/maa-capture/actions/runs/50601581827/job/156137528935)使用 PipeWire 1.6.2，确定性状态 28/28，协议入口 1/1（71.10 秒），原场景 68/68、生命周期 4/4。日志：`session 1 -> 2 fd/tasks (27, 3) -> (5, 1)`、`All PipeWire protocol scenarios passed`。远端只执行一轮，不与本地 1.4.11 的重复次数合并。

同一提交仅重跑失败任务及其下游，[第 2 次运行](https://github.com/AbyssRei/maa-capture/actions/runs/50601581827/attempts/2)最终 **14 项成功、0 项失败、2 项跳过**（含沿用的首轮成功项）。Linux 绑定检查、SDK 打包及安装消费通过；Python 绑定、三平台独立源码重建（3/3）和最终 wheel 安装验证（Python 3.12、3.x，6/6）均通过。`release` 和 `publish-pypi` 按分支规则跳过，未发布。

## 未验证与交接

本地仅复跑 Python 运行时错代拒绝，完整六语言结果来自远端 Windows。未跑 Debug、真实 Wayland/Portal 授权撤销、DMA-BUF、Wlr、macOS 交互桌面和 Windows FramePool OFF 的桌面恢复。私有 socket 不等同 Portal。未单独强制 Core 同步超时、未穷举旧回调竞争；断开故障注入不等同真实服务端故障。未开启正式 SDK 的 PipeWire。隔离库的有限回放仍保留，D01 须先确认默认行为变化。
