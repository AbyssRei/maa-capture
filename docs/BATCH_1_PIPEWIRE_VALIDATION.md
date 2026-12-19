# 第 1 批验证：PipeWire 采样身份与失效

2026-12-18 至 19 日，基线 `d10d362e45a888921939b8c87db3ae24c89eaca4`，修复结果来自该基线上的第 1 批工作区，C ABI 4。对应[分批计划](D01_D06_IMPLEMENTATION.md)及[历史源码线索](NATIVE_BACKEND_SOURCE_REVIEW.md)。第 1–5 节记录本地实验，第 6 节记录本批提交的远端 CI，两者分别计数。

**结论：**在独立编入真实 PipeWire 后端的测试库中，超时回放保留原样本身份（F2），格式或来源失效后不再交付暂存首帧或旧缓存（F4）。同尺寸换格式后，旧像素不再按新格式解释。正常 SDK 仍不编入 PipeWire，不声明其缓存能力。第 2 批完整停用和第 3 批默认严格等待尚未实施，不能据此承诺真实桌面支持。

## 1. 证据范围和环境

| 层次 | 实际路径 | 能证明什么 |
| --- | --- | --- |
| 私有协议 | 合成视频节点 → PipeWire → 原生后端 → 公共发布层 → Manager → C ABI 4 | 真实协商、MemFd 帧传输、停供、重协商、节点移除、服务断开及恢复 |
| 确定性注入 | SPA POD、受控状态、解绑与最终复验时序 | 指定回调和竞争窗口的处理；不证明桌面一定产生该事件 |
| 常规 SDK | Windows 两套 Release、Linux 正常及最小构建 | 非桌面回归、导出和隔离；不证明原生桌面采集 |

- Linux x64：WSL2 AlmaLinux 10.2，内核 6.18.33.2-microsoft-standard-WSL2，GCC/G++ 14.3.1、CMake 3.31.8、Ninja 1.11.1、Python 3.12、PipeWire 1.4.11、WirePlumber 0.5.10（policy）、SPA 0.2、libdrm 2.4.128、wayland-client 1.24.0。原生 Release，不是此前的无后端交叉构建。
- Windows x64：Windows 11、MSVC 19.52、Windows SDK 10.0.28000.0、CMake 4.4.3，Release，FramePool 分别 ON/OFF，排除 `desktop` 标签。MSBuild 曾提示临时构建目录警告 MSB8029。
- 私有 D-Bus、每场景独立运行目录及媒体实例。只连接显式节点，`pipewire_fd=-1`，没有真实 Portal 授权。Python 仅使用生成的 ctypes 布局调用 C 接口，不绕改正式 Python 绑定的能力声明。无自定义 provider 替代真实协议路径，未使用调试器或进程附加。

前置实验：匿名 MemFd 经 `SCM_RIGHTS` 传递并映射 3/3；私有媒体图查询 3/3。仅声明 MemFd 曾得到 MemPtr，改为生产者显式分配 MemFd。独立协议探针共 13 轮、104/104 帧逐像素通过：停供 1.5 秒 10 轮、4.2 秒 3 轮；其中节点销毁 8 轮、服务断开 5 轮。节点销毁后接收端在 500 ms 窗口内观察到 `PAUSED` 和空格式，未自行进入 `UNCONNECTED`；服务断开则收到连接错误。正常重协商也经过 `PAUSED`，不能只凭暂停判定永久断连。以上不计入 SDK 回归次数。

## 2. 修复前基线

以 `git archive` 导出上述提交，独立修改临时构建清单以编入 PipeWire、关闭 Wlr；生产 `source` 和 `include` 与基线一致。`connect` 先取得序号 1，生产者停止发送；按场景在首次取图前或消费首帧后改变来源。使用像素内序号而非仅凭图像相同判断是否新采样，并用 `pw-dump` 核对目标与连接。每个场景独立执行 3 次，共 36 轮。下表次数是**基线观察次数**，不是修复后通过率。

| 场景 | 基线观察 | 次数 |
| --- | --- | ---: |
| B01 正常供帧 | 正确取得后续新图（对照） | 3/3 |
| B02 停供 | 约 3 秒后序号仍为 1，样本号变成 2，标为 `NEW` | 3/3 |
| B03 `FRESH_ONLY` | 暂存帧被拒后，相同旧图仍作为新样本交付 | 3/3 |
| B04 年龄上限 4 秒 | 首帧后等待 1.6 秒再取图，原样本超龄仍交付 | 3/3 |
| B05 年龄上限 1 秒 | 返回 `STALE_FRAME`（对照） | 3/3 |
| B06 暂存后移除节点 | 节点消失后仍交付首帧 | 3/3 |
| B07 暂存后切换 BGRA → RGBA | 同为 64×48，旧格式首帧仍交付 | 3/3 |
| B08 暂存后改为 96×54 | 仍交付 64×48 首帧 | 3/3 |
| B09 暂存后关闭私有服务 | 生产后端记录断连后仍交付首帧 | 3/3 |
| B10 消费后同尺寸换格式 | 未供新帧，旧图首像素从 `[1,91,0]` 变成 `[0,91,1]`，整帧红蓝交换 | 3/3 |
| B11 消费后改变尺寸 | 超时仍交付旧尺寸图像 | 3/3 |
| B12 消费后移除节点 | 超时仍交付旧来源图像 | 3/3 |

10 个异常场景合计 30/30 复现，2 个对照合计 6/6 符合预期；其中允许恢复供帧的 27 轮均取得新图，不另计轮数。B04 原始库侧年龄约 4.623、4.621、4.622 秒，重打时间后均约 3.000 秒。B09 日志先出现 `PipeWire stream disconnected`，随后仍有 `FIRST ... sample 1 session 1 flags 5`。

## 3. 修复契约与交付证据

- **R1、R3**：[PipeWire 后端](../source/Linux/PipeWireScreencap.cpp)把像素、格式与内部有效性代次一起保存。回调在 loop 锁内更新状态、唤醒等待者，不反向获取公共捕获锁。锁外转换后复验，不将格式代次冒充公开会话编号。等待区分超时、失效、终止、操作中断和读取失败。
- **R2**：[公共发布层](../source/ScreencapBase.cpp)持有可回放样本，后端超时不再返回旧图作为新采样。静态节点描述不提供实时宽高，由后端验证协商状态。隔离构建保留历史最多三次连续超时回放，第四次失败；不提前实施 D01。
- **R4、R05**：[Manager](../source/ScreencapMgr.cpp)在候选解绑及交付前复验。真实取消或超期进入停用路径，普通格式失效不强制断开。停用调用与原生资源已释放是两种不同结论，见 R07。

以下为两轮独立日志摘录，时间单位 ns，仅比较同一轮内的身份和时间。`flags=5` 是 `NEW | CONNECT_PENDING`，`2` 是 `REUSED`，`1` 是 `NEW`。PipeWire 没有可信原生时间，`native_sampled_at_ns` 和 `native_clock` 均为 0。

| 构建与动作 | 像素序号 | frame_id | sample_id | session_id | flags | sampled_at_ns | delivered_at_ns |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 基线首帧 | 1 | 1 | 1 | 1 | 5 | 517742542366 | 517764737739 |
| 基线停供 | 1 | 2 | 2 | 1 | 1 | 517765312377 | 520765590451 |
| 基线恢复 | 2 | 3 | 3 | 1 | 1 | 520766759164 | 520775785486 |
| R12 后首帧 | 1 | 1 | 1 | 1 | 5 | 119171555629 | 119191850783 |
| R12 后停供 | 1 | 2 | 1 | 1 | 2 | 119171555629 | 122192713707 |
| R12 后恢复 | 2 | 3 | 2 | 1 | 1 | 122193711456 | 122194798775 |

最终一轮 `fresh`、`age` 均返回 17（`STALE_FRAME`）；200 ms 期限约 201 ms 返回 16，取消约 261 ms 返回 15。取消请求在取图开始约 250 ms 后发出，记录的是整次调用耗时，不是取消响应时间或硬实时保证。

## 4. 回归组成与审查修复

[协议驱动](../tests/pipewire/regression.py)与[视频生产者](../tests/pipewire/producer.c)共有 22 个独立场景，对应 **一个** CTest `pipewire_protocol`：

| 分组 | 场景及判据 | 数量 |
| --- | --- | ---: |
| 停供与恢复 | 普通回放、`FRESH_ONLY`、4 秒和 1 秒年龄限制；检查恢复后的新身份 | 4 |
| 失效时机 | 换格式、改尺寸、移除节点、关闭服务，分别在消费首帧后、等待中、暂存首帧未交付时触发 | 12 |
| 格式与像素 | 错误通道负例、仅色彩范围变化、格式 A → B → A | 3 |
| 操作及缓存 | 期限、取消、连续三次回放及第四次失败后恢复 | 3 |

[状态测试](../tests/pipewire/state.cpp)覆盖确定性失效、缓存深拷贝、解绑窗口及以下专项。各阶段使用独立回归，未修改历史探针来换取通过。

- **R05**：最终复验取消注入 3/3 出现 `frame=0 error=15 connected=1 stops=0`；取消、超期两个新测试在修复前均未满足 `!manager.connected() && unit->stops == 1`。修复后还要求停用后取图失败、重连成功。
- **R06**：SPA 色彩范围从 1 变为 2 时，旧实现两次代次均为 2。修复后比较色彩、布局、modifier 有无和值，重复通知和仅帧率变化不推进代次。R05 两项与 R06 一项各重复 30 次，合计 90/90 通过。
- **R09**：原测试接受错误通道排列（`CONTROL wrong order accepted`）。改为按来源格式逐字节比较 BGR，回放另与首次完整像素比较。独立错误生产者 3/3 被拒（`PixelMismatch: BGRA -> BGR mismatch for frame 1`）；在偏移 0、4608、9215 分别损坏一字节均被拒。仓库负例另确认失败来自确切的红蓝互换。
- **R11**：注入未固定 Choice 时，旧回退可能保留尺寸却丢失色彩范围。新回归先失败，修复后 30/30 通过。固定值与 `Choice(None)` 等价；不明确的格式、尺寸、色彩范围、modifier 使旧样本失效。独立探针中宽度 `64 → 0 → 64`，有效代次 `3 → 4 → 5`，恢复后旧帧仍无效。未声称真实桌面曾发出歧义通知。
- **R12**：[公共文本复制](../include/maa-capture/CaptureTypes.hpp)的既有问题。默认空 `string_view` 在长度为零时也曾触发 `runtime error: null pointer passed as argument 2`。清零后仅复制非空内容。[独立回归](../tests/copy_text.cpp)覆盖空输入、UTF-8、容量、内嵌 NUL 和非法编码；GCC `-O1`、`-fsanitize=undefined -fno-sanitize-recover=undefined` 30/30 通过，重新编译的 5 条 PipeWire 状态路径均无 UBSan 诊断。Linux GCC 常规 `copy_text` 仅对该测试启用 nonnull 陷阱检查，不等同于完整 UBSan 构建。
- **维护项**：S01、S02、S04 已采用具名阶段、协议常量及格式名。S03 公共层仍有 PipeWire 专属复验判断，保留为维护建议。

## 5. 运行记录与复跑

各行是不同修订阶段的独立记录，不能把先前的重复次数算作最终版本的轮数。

| 阶段 | Linux Release CTest | 真实协议 | 耗时（秒） |
| --- | --- | --- | --- |
| R1–R4 | 7/7 × 3 | 20 × 3 | 50.41、50.85、49.94 |
| R05、R06 后 | 10/10 × 3 | 20 × 3 | 50.35、49.86、49.80 |
| R08 对照、R09 后 | 10/10 × 3 | 22 × 3 | 50.27、50.12、50.11 |
| R11 后 | 11/11 × 3 | 22 × 3 | 50.46、50.31、50.33 |
| R12 后最终工作区 | 12/12 × 1 | 22/22 | 50.30 |

最终 Release 非桌面结果：Windows FramePool ON 9/9、OFF 8/8，两套 Python 各 21/21、各 25 个 `MaaWS` 导出及[旧 C 调用方拒绝](../scripts/check-legacy-c-consumer.py)通过。Linux Wlr 开启、附加隔离测试时 Python 21/21；关闭 Wlr、PipeWire 和隔离测试的最小构建 6/6，安装库导出 25 个 `MaaWS` 符号。安装清单未包含隔离库、生产者或测试程序。项目及 FFI 一致性检查通过。

从仓库根目录以普通 Linux 用户运行。依赖见[构建说明](BUILDING.md#linux-隔离-pipewire-回归)。使用新的构建目录；脚本保留每场景临时目录和日志。

```sh
cmake -S . -B build-b1 -G Ninja -DCMAKE_BUILD_TYPE=Release -DMWS_BUILD_TESTS=ON -DMWS_BUILD_PIPEWIRE_TESTS=ON -DMWS_ENABLE_WLR=ON -DMWS_ENABLE_PIPEWIRE=OFF
cmake --build build-b1 --parallel 6
ctest --test-dir build-b1 -V --output-on-failure
ctest --test-dir build-b1 -R '^pipewire_commit_' --repeat until-fail:30 --output-on-failure
PYTHONPATH="$PWD/bindings/python/src" python3 -B bindings/python/tests/test_binding.py "$PWD/build-b1/libmaa-capture.so.4"
python3 -B scripts/check-project.py
python3 -B scripts/generate-ffi.py --check
```

`-L pipewire` 只运行 5 个状态入口和 1 个真实协议入口，不包含 `copy_text`。要复跑完整三轮，请将完整 `ctest` 命令执行三次并分别保存输出。Windows 按[构建说明](BUILDING.md)分别配置 FramePool ON/OFF。历史基线使用独立临时探针；上述命令复跑仓库中的修复后契约，不会自动重建历史实验。若从 Windows 检出目录在 WSL 构建，先核对 Git 行尾和权限差异；安装库以安装清单为准，AlmaLinux 本次为 `lib64`。

## 6. 三平台 CI（2026-12-19）

`main` 推送 [1d0b6fdf](https://github.com/AbyssRei/maa-capture/commit/1d0b6fdfd58195e025a76acbf89bafbd08266509) 触发 [GitHub Actions #50434463937](https://github.com/AbyssRei/maa-capture/actions/runs/50434463937)。首次运行成功，无重试：13 项成功、0 项失败，`release` 和 `publish-pypi` 按分支规则跳过。以下均为本次构建的候选产物，未发布。

| 构建任务 | 原生 CTest（无桌面） | Python 源码绑定（3.12 / 3.x） | 独立源码包重建后 CTest |
| --- | --- | --- | --- |
| [Windows x64](https://github.com/AbyssRei/maa-capture/actions/runs/50434463937/job/155615602068) | Release，FramePool ON 9/9、OFF 8/8 | ON 各 21/21 | 9/9 |
| [Linux x64](https://github.com/AbyssRei/maa-capture/actions/runs/50434463937/job/155615602127) | 6/6 | 各 21/21 | 6/6 |
| [macOS ARM64](https://github.com/AbyssRei/maa-capture/actions/runs/50434463937/job/155615601795) | 6/6 | 各 21/21 | 6/6 |

- **R12**：`copy_text` 在四套原生构建和三套独立源码重建中均通过。完整 UBSan 专项结果见第 4 节，不计作远端测试。
- **ABI 与 SDK**：三平台均验证 25 个 `MaaWS` 导出、同代调用、ABI 3 调用方拒绝新库、旧配置拒绝及短采样输出不写入。Windows 上六种新版绑定均拒绝真实 ABI 3 DLL（6/6）。三平台解包消费 SDK 通过；Linux SONAME 为 `libmaa-capture.so.4`，macOS install name 为 `@rpath/libmaa-capture.4.dylib`。
- **源码与 wheel**：独立源码包重建和安装消费者 3/3，重建后的 Python 测试各 21/21。最终聚合 wheel 在三平台 Python 3.12 和 3.x 上安装验证 6/6，每次 21/21。

**首次构建的覆盖边界：** [1d0b6fdf 当时的工作流](https://github.com/AbyssRei/maa-capture/blob/1d0b6fdfd58195e025a76acbf89bafbd08266509/.github/workflows/build.yml) 未启用 `MWS_BUILD_PIPEWIRE_TESTS`。Linux 的 6/6 仅为常规回归，未运行 5 个隔离状态入口和 `pipewire_protocol`。第 5 节的协议场景及各轮重复结果均来自本地 WSL。

### 远端首次运行隔离 PipeWire 回归

`main` 推送 [a54b54aa](https://github.com/AbyssRei/maa-capture/commit/a54b54aa039c2d0af512807c2af21dd6d8ee9fed) 后，[GitHub Actions #50458526820](https://github.com/AbyssRei/maa-capture/actions/runs/50458526820) 首次运行成功，无重试：14 项成功、0 项失败，`release` 和 `publish-pypi` 按分支规则跳过，未发布。

新增的 [pipewire-regression](https://github.com/AbyssRei/maa-capture/actions/runs/50458526820/job/155692491018) 在 Ubuntu 26.04 x64 上耗时 1 分 19 秒，安装 PipeWire `1.6.2-1ubuntu1.3` 和 WirePlumber `0.5.13-1ubuntu1.1`。使用 Ninja Release，`MWS_BUILD_PIPEWIRE_TESTS=ON`，`MWS_ENABLE_PIPEWIRE=OFF`、`MWS_ENABLE_WLR=OFF`，只构建隔离库、生产者和状态测试。复跑步骤见[构建说明](BUILDING.md#pipewire-ci-与失败诊断)。

| 检查 | 远端结果 |
| --- | --- |
| CI 离线控制回归 | 12/12，通过 JUnit、场景名单及诊断收集检查 |
| 确定性状态 CTest | 5/5，覆盖状态转换、取消、到期、格式变化和 SPA Choice |
| 真实协议 CTest | `pipewire_protocol` 1/1，耗时 47.63 秒；该入口内 22/22 个独立场景完成，日志末尾为 `All PipeWire protocol scenarios passed` |
| 三平台常规 Release CTest | Windows x64 FramePool ON 9/9、OFF 8/8；Linux x64 和 macOS ARM64 各 6/6 |
| 候选产物 | 独立源码包重建及安装消费者 3/3，重建后 Windows 9/9、Linux 和 macOS 各 6/6；最终 wheel 在三平台 Python 3.12 和 3.x 上安装验证 6/6 |

本地 WSL（PipeWire 1.4.11、WirePlumber 0.5.10）在推送前复跑同一套隔离检查：离线 12/12、状态 5/5、协议 22/22（49.12 秒）。两个版本均通过合成节点的真实 MemFd 协议回归，不代表正式 SDK 已启用 PipeWire，也不替代真实 Portal、DMA-BUF 或桌面授权验收。远端任务成功，未触发失败制品上传；本地故障注入只验证了诊断收集。

## 7. 未完成项与交接

- **R07 → 第 2 批 D02**：用活动 link 的 `input-node-id` 跟踪接收节点，正常捕获 → 取消完成约 150 ms 后 → 销毁 Manager 后，3/3 为 `running → idle → 不存在`。证明停流后节点仍在，不证明永久泄漏。下一批须在不销毁 Manager 时检查节点、连接、线程及 FD 释放、重复停用、失败回滚和新授权重连；不能仅统计 `inactive()` 次数。
- **R08 → 跨版本复验**：真实色彩范围重协商、生产者不二次提交缓冲参数各 3/3 正常；接收端均重新收到 4 次 `add_buffer`。仅改色彩并停供时 3/3 拒绝旧缓存，恢复后取得新帧。独立队列注入中强制保留旧标签，9/9 帧被拒，重新注册后 3/3 恢复。未在 1.4.11 真实会话复现持续丢帧，不能据此移除代次保护。
- **R10 → 独立颜色验证**：既有 YUY2 转换对 `[16,128,235,128]` 输出灰度 16 和 235；若明确按有限范围扩到全范围，预期为 0 和 255。仅做了转换函数实验，未验证真实 YUY2 流、BT.709 等颜色模型。本批识别格式变化，不修正颜色转换系数。
- **第 3 批 D01**：当前有限回放是隔离验证条件。严格默认超时、显式缓存许可及正式 SDK 能力恢复须另行实施和验收。
- **其他未验证项**：真实 Wayland 桌面及 Portal 撤权、compositor 停止共享、DMA-BUF、旧会话迟到回调的完整竞争矩阵、真实握手中断连、1.4.11 和 1.6.2 之外的 PipeWire 版本、macOS 交互桌面与 TCC、正式发布资产安装。第 6 节的候选产物验证不替代这些检查。参见[实机清单](NATIVE_ACCEPTANCE_CHECKLIST.md)。
