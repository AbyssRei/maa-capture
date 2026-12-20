# 第 2 批 D02-1 验证：PipeWire FD 所有权

2026-12-19，基线 [04be79c7](https://github.com/AbyssRei/maa-capture/commit/04be79c76977f25218317dbbce9aef08df80d169)，实现 [5298e185](https://github.com/AbyssRei/maa-capture/commit/5298e185663d6563bbe5ff9cb6ac97bd7d5e6b5b)，软件 3.0.0、C ABI 4。参见[分批计划](D01_D06_IMPLEMENTATION.md)、[产品决策](REWRITE_PLAN.md#42-d01-与-d02已确定的产品行为)和[第 1 批验证](BATCH_1_PIPEWIRE_VALIDATION.md)。

**结论：隔离库的 FD 所有权通过本地及远端验证。** Manager 创建时复制借用的 FD，调用方关闭原件或复用原件号码不会改变库使用的连接。未移交的副本在放弃授权时释放；移交后即使连接失败也不重复关闭。首次连接尝试结束后，不再使用旧授权重连。正式 SDK 仍关闭 PipeWire；本记录不代表完整停用、来源身份、真实 Portal 授权或发布包已验收。

## 1. 验证范围与契约

| 证据 | 能证明什么 | 不能证明什么 |
| --- | --- | --- |
| 私有 daemon、WirePlumber、合成 MemFd 生产者、真实 C ABI Manager | 指定 socket 的连接、媒体链接及逐字节取帧，原件保留和号码复用 | 桌面 Portal 发放、撤权、DMA-BUF |
| Unix socket 对、进程自身 FD 及对象身份 | 副本释放、同号复用、已发送协议数据后的无应答超时 | 真实服务端必然按同一时序失败 |
| 独立原生测试程序的函数替身 | 在指定调用点注入错误，比较直接 C++ 后端与 C ABI Manager 的回滚和错误字段 | 真实设备或操作系统自然出现这些故障的概率 |
| 常规 SDK 及三平台 CI | 未启用后端时的方法拒绝、构建和候选产物回归 | 正式 SDK 已支持 PipeWire 或桌面捕获已实测 |

本地 Linux 为 WSL2 AlmaLinux 10.2 x64，GCC 14.3.1、CMake 3.31.8、Python 3.12.13、PipeWire 1.4.11、WirePlumber 0.5.10。Ninja Release，`MWS_BUILD_TESTS=ON`、`MWS_BUILD_PIPEWIRE_TESTS=ON`，正式 `MWS_ENABLE_PIPEWIRE=OFF`、`MWS_ENABLE_WLR=OFF`；FramePool 在 Linux 不适用。Windows x64 为 Release、FramePool ON/OFF 两套，排除 `desktop`。使用源码、日志、独立断言及测试进程自己的 FD 信息，不使用调试器或进程附加。

[Manager](../source/ScreencapMgr.cpp) 先校验平台、方法和配置，再建立一次性授权。[后端](../source/Linux/PipeWireScreencap.cpp) 用 `F_DUPFD_CLOEXEC` 取得不可继承的专用副本。`pipewire_fd = -1` 明确选择普通 daemon，非负值只在创建期间借用。原件始终由调用方关闭，建议创建返回后尽快关闭；复制不会产生第二份授权，不能并行操作共享的底层连接。

| 阶段 | 责任与验收条件 |
| --- | --- |
| 创建失败 | 不接管原件；复制失败保留创建阶段和原生错误。未编入该方法时先返回 `METHOD_UNAVAILABLE`。 |
| 尚未连接 | 显式停用、关闭或销毁释放副本；重复操作不得关闭随后复用该号码的新资源。 |
| 连接开始、尚未移交 | Manager 覆盖候选准备前的中断；后端覆盖原生初始化失败。失败放弃副本，不依赖最终析构。 |
| 调用 `pw_context_connect_fd` | 调用时即移交，包含立即返回空指针的路径。按 PipeWire 接口约定由其在错误或断开时关闭，库不得再次关闭。 |
| 授权已放弃或已消费 | 同一 Manager 再次连接返回 `INVALID_STATE`，不回退到普通 daemon；重新连接须使用新授权和新 Manager。 |

## 2. 基线复现与独立复验

在基线库创建指向私有 daemon 的已连接 Unix socket，以其 FD 创建 Manager。R01 保留原件；R02 在创建后关闭原件，建立另一连接并确认相同数字对应不同 socket inode。无生产者的对照环境使用 250 ms 连接期限。复验只切换被测库，不改历史探针断言。

| 问题 | 基线 | D02-1 修复后 |
| --- | --- | --- |
| D02-R01 原件误移交 | 创建后只有原件，超时后原件失效，3/3 | 原件和副本共 2 个，超时后原件仍有效，3/3 |
| D02-R02 同号复用误接管 | 另一条连接被关闭，3/3 | 同号新连接保持有效，3/3 |

原始日志摘录（两种场景都保留了操作超期错误 16）：

```text
original copies incl caller 1 connected 0 error (16, 'Capture operation deadline exceeded') caller still owns socket False
reuse copies incl caller 1 connected 0 error (16, 'Capture operation deadline exceeded') caller still owns socket False
original copies incl caller 2 connected 0 error (16, 'Capture operation deadline exceeded') caller still owns socket True
reuse copies incl caller 2 connected 0 error (16, 'Capture operation deadline exceeded') caller still owns socket True
```

[协议执行器](../tests/pipewire/regression.py) 新增的 7 个场景在旧库上全部失败：6 项首先发现缺少副本，另 1 项未得到预期复制失败。不能把这 7 项都算成单独复现了后续关闭故障。修复后 `fd-keep`、`fd-reuse` 还将库的默认 daemon 地址设为不可用，要求指定 FD 连接成功、活动链接匹配、完整像素正确。

| 场景 | 判据 |
| --- | --- |
| `fd-errors` | 将软限制设为 4 且占用 FD 3，触发 `EMFILE`；另用已关闭的原件触发 `EBADF`。限制为 3 会使复制下限非法而产生 `EINVAL`，不是耗尽。 |
| `fd-destroy`、`fd-inactive` | 未连接销毁、重复停用、拒绝重连，原件保持有效。 |
| `fd-rollback` | 1 ns 操作期限在候选准备前到期，释放副本；再次连接优先报告授权失效。 |
| `fd-timeout` | 静默 socket 对的另一端确实收到协议数据，随后操作超期并回收副本。不能用不存在的节点代替静默对端，见第 6 节。 |
| `fd-keep`、`fd-reuse` | 原件保留或关闭并复用号码时均能通过专用副本取帧，停用后拒绝旧授权。 |

另用独立探针各重复 30 次：未连接销毁、重复停用、提前超期、正式库拒绝、`EMFILE`、`EBADF`，共 180/180。按每轮前后实际 FD 集合及对象身份核对，未见增长；不假定宿主进程固定只有三个描述符。

## 3. 两轮审查及故障注入

以下“修复前”指 D02-1 各轮审查时的**中间工作区**，不是所有问题都在 `04be79c7` 上测得。临时探针用动态加载器确认新库路径，避免旧二进制内嵌的 RPATH 指向旧库。仓库内的 [FD 确定性回归](../tests/pipewire/fd.cpp) 单独编译，不替换真实协议进程的原生调用。

| 编号 | 复现 | 修复后独立证据 |
| --- | --- | --- |
| D02-R05 | C++ 后端未连接即 `inactive()` 后副本仍在，再次 `init()` 发送协议数据并超时，3/3。Manager 对照已有额外释放。 | 3/3 只剩原件，重试返回 2，未再移交。显式 `close()` 也有独立断言。 |
| D02-R06 | 接管函数模拟关闭副本、立即同号复用并返回 `ECONNREFUSED`，3/3 丢失原生错误。 | 3/3 保留 CONNECT、方法 64、`errno=111`；仅移交一次，原件和复用资源均有效。 |
| D02-R07 | FD 移交前，注入 Loop 创建失败和 Context 创建失败各 3 次。直接后端 6/6 保留副本并重试；Manager 6/6 已正常释放。 | 直接后端 6/6 释放副本并拒绝重试；Manager 6/6 保持正确。不是第 1 批普通 daemon 资源滞留 R07。 |
| D02-R08 | 同一组初始化故障中，直接后端错误为 OK，Manager 报 CAPTURE 阶段且没有 errno。 | 两条路径各 6/6 报 `CAPTURE_FAILED`、CONNECT、PIPEWIRE，分别保留 `EMFILE=24` 和 `ENOMEM=12`。 |

修复后的关键日志（`copies` 包含原件，`calls` 为对应注入函数调用次数）：

```text
after_inactive=1 init=0 code=2 peer_bytes=-1 after_destroy=1
C ok=0 first=13 native=111 again=0 code=2 calls=1 original_copies=1 reused_alive=1
direct first=13 stage=3 native=24 copies=1 second=2 calls=1 destroy=1
manager first=13 stage=3 native=12 copies=1 second=2 calls=1 destroy=1
```

T01 补齐接管立即失败和同号复用的长期对照：`pipewire_fd_reuse` 在修复前就正确通过，不算新修复。S04 将授权检查及错误构造集中到后端；S05、S06 同步设计状态和 CI 构建目标。首次失败后不能重试，但也不得在首次初始化前的内部清理中提前丢弃副本。

另两组临时注入各 3/3：原生函数不写 errno 时未沿用旧 `EINVAL`（`native=0 domain=''`）；初始化 `ENOMEM` 叠加回滚关闭 `EBADF` 时，主错误仍为 12，清理诊断为 `stage=3 method=64 native=9 domain=errno primary_preserved=1`，后续连接被拒绝。两组不计入下面的 8 个持久 FD 测试。

## 4. 本地与远端结果

本地最终修订先完成三轮协议回归，再将回滚关闭错误的诊断阶段修正为 CONNECT，重新构建并复跑一轮。下表不把中间版本的重复次数合并到最终版本。

| 检查 | 本地 Release | 远端 Release |
| --- | --- | --- |
| Linux 常规非桌面 CTest | 6/6 | 6/6 |
| Linux CI 离线控制检查 | 12/12 | 12/12 |
| 确定性 CTest | 13/13（5 个状态、8 个 FD） | 13/13 |
| FD 重复专项 | 8 项各 30 次，240/240 | 未重复 30 次 |
| 协议入口 `pipewire_protocol` | 最终 1/1，29/29，52.43 秒；诊断阶段修正前另 3 × 29/29，51.52、51.75、52.32 秒 | 1/1，29/29，48.66 秒 |

29 个场景由第 1 批 22 项和本次 7 项组成，不等于 29 个独立 CTest，也不是 29 次桌面授权。Linux 正式库核对 25 个 `MaaWS` 导出。Windows 本地上轮 Release FramePool ON 9/9、OFF 8/8，两个 DLL 各 25/25 导出；最后的 Linux 初始化修订未在本地重跑 Windows 原生构建，最终提交由远端覆盖。

[GitHub Actions #50478799432](https://github.com/AbyssRei/maa-capture/actions/runs/50478799432) 对应 `5298e185663d6563bbe5ff9cb6ac97bd7d5e6b5b`，首次运行成功，无重试，14 项成功、0 项失败，`release` 和 `publish-pypi` 按分支规则跳过。[隔离任务](https://github.com/AbyssRei/maa-capture/actions/runs/50478799432/job/155756147527) 耗时 1 分 16 秒，Ubuntu 26.04.1 LTS x64，PipeWire `1.6.2-1ubuntu1.3`、WirePlumber `0.5.13-1ubuntu1.1`。远端日志有 29 个不同的 `PASSED` 名称及 `All PipeWire protocol scenarios passed`。

| 常规构建 | 原生非桌面 CTest | 独立源码包重建后 CTest |
| --- | --- | --- |
| [Windows x64](https://github.com/AbyssRei/maa-capture/actions/runs/50478799432/job/155756147564) | FramePool ON 9/9、OFF 8/8 | 9/9 |
| [Linux x64](https://github.com/AbyssRei/maa-capture/actions/runs/50478799432/job/155756147153) | 6/6 | 6/6 |
| [macOS ARM64](https://github.com/AbyssRei/maa-capture/actions/runs/50478799432/job/155756147494) | 6/6 | 6/6 |

源码包重建及安装消费者 3/3，聚合 wheel 在三平台 Python 3.12、3.x 上安装验证 6/6。三平台构建的 6 次 Python 测试、3 次源码重建测试及 6 次 wheel 测试每次均运行 21 项。以上均为候选产物，未正式发布。

## 5. 复跑方法

在具备[隔离测试依赖](BUILDING.md#linux-隔离-pipewire-回归)的 Linux 普通用户会话中，从仓库根目录运行。以下命令复跑当前检出的实现；要复验本记录的版本，使用 `5298e185` 的独立检出。历史临时探针和中间构建不是仓库测试依赖。

```bash
set -euo pipefail
build=$(mktemp -d)
cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DMWS_BUILD_TESTS=ON -DMWS_BUILD_PIPEWIRE_TESTS=ON \
  -DMWS_ENABLE_PIPEWIRE=OFF -DMWS_ENABLE_WLR=OFF -DMWS_BUILD_SAMPLES=OFF
cmake --build "$build" --parallel 4
python3 -BI tests/test_pipewire_ci.py
ctest --test-dir "$build" -LE pipewire --no-tests=error --output-on-failure
ctest --test-dir "$build" -R '^pipewire_fd_' --repeat until-fail:30 --no-tests=error --output-on-failure
for round in 1 2 3; do
  MWS_PW_REPORT=$(mktemp -d)
  export MWS_PW_REPORT
  printf 'round=%s report=%s\n' "$round" "$MWS_PW_REPORT"
  python3 -BI scripts/pipewire-ci.py inventory "$build"
  ctest --test-dir "$build" -L pipewire -E '^pipewire_protocol$' --no-tests=error \
    --output-junit "$MWS_PW_REPORT/state.xml" --output-on-failure
  python3 -BI scripts/pipewire-ci.py state
  ctest --test-dir "$build" -R '^pipewire_protocol$' --no-tests=error \
    --output-junit "$MWS_PW_REPORT/protocol.xml" -V
  python3 -BI scripts/pipewire-ci.py protocol
  python3 -BI scripts/pipewire-ci.py summary
done
```

每轮使用独立报告目录。先核对退出码和原始 JUnit，再按当前检出版本的 `scripts/pipewire-ci.py` 独立验收名单核对唯一完成项（本记录的 `5298e185` 基线为 29 项）；失败时按[诊断说明](BUILDING.md#pipewire-ci-与失败诊断)定位场景。不要用延长等待或删除异常项目替代失败分析。

## 6. 未完成项与交接

- **D02-R04 → D02-1B 来源身份**：原版基线首次请求不存在的节点时，3/3 得到 `requested=98765 linked=41 reported=b'pipewire:node:98765'`。这是已复现的错误来源和错误标注，未在本次修复。FD 路径不回退到 daemon 与同一 daemon 内媒体策略选错节点是两个不同问题。
- **重连风险 → D02-1B**：仅将普通 daemon 的 `inactive()` 改成完整 `close()` 的临时实验库在同一 daemon 下 3/3 接受同号替代来源，服务重启后也 3/3 接受替代来源，其中 2/3 同时复用了 serial。原版同一 daemon 替换对照 3/3 拒绝，不能把实验改法的回归算作原版已有行为。后续须验证服务实例、节点身份、实际路由及发布前复验，不只比较数字 ID。
- **第 1 批 R07、D02-R03 → D02-2**：普通 daemon 停用后接收节点仍为 idle（3/3），同源重连后 `session_id` 仍为 1（3/3）。调用方保留原件时，原版 Manager 销毁后约 300 ms 仍有节点和 paused 链接（3/3）；临时实验中显式断开、销毁并有界同步可移除节点及链接（3/3），客户端仍可因共享连接保留。该协议清理方案尚未落地，不能通过关闭或 shutdown 调用方原件解决。
- **环境和后续批次**：真实 Portal 授权、撤权及新授权重连、DMA-BUF、Wlr 和其他平台原生停用仍需独立验收。D01 默认严格等待与显式缓存未实施；隔离库的旧回放条件不是正式 SDK 的能力承诺。
