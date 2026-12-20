# D03：DXGI 输出级遮罩报告（2026-12-20）

## 修改前对照

基线 `659490f4`，软件 3.0.0、C ABI 4。先只引入独立测试目标及共享 DXGI 调用替身，不改库。Windows x64 Release、FramePool ON 连跑三次，均成功读到两帧，但 `feature=0 TRUE=0 FALSE=0`，新测试退出 1（3/3）。这是预留字段未接入，不是像素读回失败。复现时可在基线副本仅应用 CMake 测试目标与 `windows_dxgi_fixture.hpp`、`windows_dxgi_mask.cpp`，先构建该目标并直接执行三次；首组检查即会失败。

接入后 `feature=1 TRUE=2 FALSE=1`。原 `capture_contracts` 第 564 行在 Windows 如预期拒绝新增能力；保留非 Windows 的原三位全关断言，Windows 独立要求三位中恰好只开 8192。历史 ABI 探针未改。旧 DXGI 错误测试的调用替身提到共享头，原断言不变。

### 授权的能力契约迁移与同代旧库对照

原 Windows 断言已获明确授权迁移，非 Windows 保留原断言。按[复验命令](BUILDING.md#windows-d03-同代旧库能力位对照)，在独立目录用 `git archive` 从 `659490f4ca557ed68fb66be091f9def897bae2b1` 构建两套真实 ABI 4 Release 基线。逐库在独立进程检查 ABI、三位掩码、FramePool 位及 DLL 与清单哈希，3 轮共 12/12。旧库三位全关，当前库只新增 8192；此处不以 ABI 3 或测试替身代替旧库。

| Windows x64 Release | 功能掩码 | DLL SHA-256 |
|---|---|---|
| 基线 ON | `0x0fdf` | `ddb7a0ecec732ecca22c49a485fbc67c33b53129554b765e9cdc454e993a16ad` |
| 基线 OFF | `0x0fcf` | `99708d5bdf0239c90785892ad3aca910da5afe34732f5149325b859577a74f3d` |
| 本批 ON | `0x2fdf` | `14535f4f73819b61a63ef34299c590e12dd8c515c0a0bdb9fe047b1e46a64857` |
| 本批 OFF | `0x2fcf` | `262f72bdc372f0fff3953ed888b993fb8667d3004783d8921510a11d50134e10` |

## 采样与独立注入

[DXGI](../source/Windows/DesktopDupScreencap.cpp) 在纹理读回并复制后取同一次 `AcquireNextFrame` 的 `ProtectedContentMaskedOut`。公共发布层每次读取前复位为未知，成功后将状态写入样本再缓存。暂存、裁剪和回放不重算；不根据像素或原生时间推断。窗口得到整个输出的报告，不能证明窗口内有无遮罩。没有新增拒绝策略。

[独立测试](../tests/windows_dxgi_mask.cpp) 替换原生调用和来源解析，使用生产读回、裁剪、公共发布、Manager 候选与暂存、C 样本读取。用真实隐藏 HWND 验证生命周期。首次预热丢弃与接受帧的布尔值相反；超时及无报告输入由测试后端提供，不模拟真实系统触发。检查暂存后回放保留身份、时间与状态，每轮 100 帧交替真/假，独立样本标记检查像素对应关系；无报告回到 0、重连不沿用旧样本、旧帧独立、Map 和裁剪失败后恢复、偏移 ROI 以及模拟输出切换。仅指针时间为零时仍检查报告。FramePool 替身另验首帧与后台刷新回放为 0；自定义来源由原生与绑定测试核对。

独立审查后复核：原测试在直接捕获对象析构前重置共享状态，源码可见资源计数会跨场景，修改前 ON/OFF Release 与 ON Debug 各 1 次仍通过，未复现崩溃或生产串帧。现按场景析构并核对计数后再重置；具名状态检查之外单独断言 ABI 数值。直接捕获、Manager、ROI 分别获取/释放 2/2、105/105、4/4 帧，设备与 duplication 各为 1/1、2/2、2/2；Manager 的 105 次 Map 仅 104 次 Unmap，对应 1 次受控 Map 失败。元数据手工复位仍有真→未知的独立覆盖；本批不做跨后端封装重构。

Windows 11 10.0.26300，VS 18 2026、MSVC 19.52.37029、SDK 10.0.28000.0、CMake 4.4.3，x64。最终轮次不累计开发中间运行：

| 配置 | 全套 CTest | 额外 windows_dxgi_mask |
|---|---:|---:|
| Release，FramePool ON | 10/10 | 30/30 |
| Release，FramePool OFF | 9/9 | 30/30 |
| Debug，FramePool ON | 未跑全套 | 3/3 |

```sh
for b in build-manager-cleanup build-manager-cleanup-no-framepool; do
  cmake --build "$b" --config Release --parallel 4
  ctest --test-dir "$b" -C Release --output-on-failure
  ctest --test-dir "$b" -C Release -R '^windows_dxgi_mask$' --repeat until-fail:30 --output-on-failure
done
cmake --build build-manager-cleanup --config Debug --target maa_capture_dxgi_mask
ctest --test-dir build-manager-cleanup -C Debug -R '^windows_dxgi_mask$' --repeat until-fail:3 --output-on-failure
```

## 实机（非注入的系统标志）

**第二轮更新：** 下方 S3 是首轮历史记录。第二轮新编译 ROI EXE 已在进程内核实实际加载模块，补齐分阶段耗时及库侧时间，并在运行前后校验源码输入、构建配置与产物。详见[窗口 ROI 专项](D03_ROI_RECHECK.md)。错误路径对照在取帧前退出；六进程实际 DLL 与清单匹配。受控回放 3/3；自然入口 3 轮共 12 次静态抓取均为 NEW，退出 77，未观测到自然回放。真实遮罩仍未触发。

### S3：实机复验基线（2026-12-20，UTC+08:00）

按[实机验收清单](NATIVE_ACCEPTANCE_CHECKLIST.md#怎么执行和判定)先采集环境，再使用已有 `build-windows-group-desktop.vTfxAXBI/Release`，不构建、不安装、不改配置。以下计数仅为 S3 本轮重跑（20:15–20:16），不累计此前实机结果。运行前：

- HEAD `659490f4ca557ed68fb66be091f9def897bae2b1`；**脏工作树**，不可视为该提交的干净产物。20:15:16 的 `git --no-optional-locks status --short` 为 29 个已修改跟踪文件、12 个未跟踪文件（展开目录）；跟踪内容 `git --no-optional-locks diff --binary HEAD | sha256sum` 为 `9ca764aec040b7d5f915dd19fc68ef4094ab3b7319a137bbccf89f6a01e51416`。运行后跟踪 diff 指纹相同。准备期间另有工作树变化，未冻结源码；指纹仅表征运行前的快照，不能据此宣称现有 DLL 是从该快照重建的。
- 清单 `maa-capture-build-Release.json` 声明软件 3.0.0、C ABI 4、`659490f4ca557ed68fb66be091f9def897bae2b1-dirty`、Windows AMD64、MSVC 19.52.37029.0、SDK 10.0.28000.0；VS 18 2026 x64、CMake 4.4.3、Release，FramePool=1、PipeWire/Wlr/ScreenCaptureKit=0（以有效构建清单为准）。
- DLL 的实际加载路径通过 Python 绑定的 `GetModuleFileNameW` 返回值核对，指向指定 Release DLL；文件 SHA-256 与构建清单声明相同，Python 每轮也再次核对。ROI EXE 从同一 Release 目录直接启动，旁置 DLL 已核对哈希；未对运行中的 ROI 进程做模块检查，不能单独证明其加载路径。下列三个文件在运行前后哈希相同：

| 文件（相对于上述构建目录） | SHA-256 |
|---|---|
| `Release/maa-capture.dll` | `875f191e0a1cc3b65c94fe65cbc953c401d6d69b96da2f8de318687716b28d70` |
| `Release/maa_capture_dxgi_window_roi.exe` | `96df12e667d9612a9573a747e02c2ad21f2eb9206a78c7b43c0a92038418d50c` |
| `maa-capture-build-Release.json` | `db5af952409cee203ef338cc3d98bae9e5d0951f6c03d5c89261a45399eb9530` |

运行前未跟踪文件指纹（包括采集入口及其他在途变更，非构建输入清单）：

```text
1a8cff84f07ae30d87801c4f54f40dffa87c67c3ee726b7b8eac31adf990bb97 bindings/rust/tests/binding_mask.rs
24f20eaa568f218181b76281dd29b9306f6bfeb012f1604ab65cf3926cd0cbf3 docs/D03_MASK_VALIDATION.md
1ba9797fea277b85001813b85d262d0a64cfdd215d958823669e8aad67ddbef8 scripts/collect-windows-display-environment.py
f2a2f5110196b22bcc898ecca3028544e8179540367e0cfe62b909ddecb047ad tests/binding_mask/CMakeLists.txt
93057ed2779bedb1b00d8ad077026c747b52d2bafd5194c4366114e0b7e9ca53 tests/binding_mask/MaskProbe.java
c3f01e2a6dfd793b047ac48c87952028dbbfe2e8b4697c59f1193be799510511 tests/binding_mask/fixture.cpp
0722a68fb7ef2673e7167e7c3232cd7dcb7e6cffd64408c0e7982c84d2b66f11 tests/binding_mask/probe.go
f863982f18ca82b84d3942d6c5d1a56c086d5d1151ae79ebe6b7de5c8a4ed31d tests/binding_mask/probe.js
85e50d8a4d3f5600ea5e8c36b777d3eced5b08b075ad7fc95180db5ff67af89e tests/binding_mask/probe.py
139e6930af89f1cf483be1016adb6103181ce4168b6fed1d77d1905a391f9282 tests/binding_mask/run.py
2ff4715ae587310a1fbc52314cd38d53847b3ef317afccad5e09ec4ad54bf25a tests/windows_dxgi_fixture.hpp
76828de70aaa9c4cbe10e6a04466b7c0ef9924fd66a22c39c9d7213895400e25 tests/windows_dxgi_mask.cpp
```

Windows 11 10.0.26300 x64，Python 3.13.15 x64。活动本地 console 会话，WTS client protocol=0、SM_REMOTESESSION=0、OpenInputDesktop（只读）成功；不记录会话 ID。`MaaWSGetRuntimeInfo` 与清单版本/ABI/dirty commit 一致，features=12255（含 8192）；`available_methods=63`，1/2/4/8/16/32 的 method capabilities 均 available=1。FramePool 编入且运行时 `GraphicsCaptureSession.IsSupported()`、`ApiInformation.IsTypePresent(Direct3D11CaptureFramePool)`、`IsMethodPresent(Direct3D11CaptureFramePool, CreateFreeThreaded)` 均为 True；这里只查能力，未启动 FramePool 会话。

本机 `Win32_VideoController` 的型号/驱动版本：NVIDIA GeForce RTX 4070 Laptop GPU `32.0.16.2147`，AMD Radeon(TM) 610M `32.0.21045.29003`，GameViewer Virtual Display Adapter `15.6.5.199`。设备清单不用于推断输出归属。以下为 `QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS)` 的真实 source/target LUID，以 `DisplayConfigGetDeviceInfo(GET_SOURCE_NAME)` 与每个 SDK HMONITOR 的 GDI 名称在内存中一一匹配；不输出设备路径、显示器名称、key 或句柄。LUID 为当前会话 `HighPart:LowPart`（十六进制），不是跨启动稳定标识。

| 输出别名（本轮 index） | 主屏 | 桌面物理矩形 x,y,w,h | UI 缩放 | 转向 / 刷新率 | source ID / target ID | source LUID / target LUID |
|---|---|---|---|---|---|---|
| A (0) | 是 | 0,0,1920,1080 | 100% | 0° / 165 Hz | 1 / 4352 | `00000000:00011939` / `00000000:00011939` |
| B (1) | 否 | -2560,0,2560,1440 | 150% | 0° / 240 Hz | 0 / 4357 | `00000000:00011939` / `00000000:00011939` |

两屏有效字段 15，像素尺寸与物理矩形一致；路径 technology 分别 10、11；运行后重复采集，以上拓扑、LUID、缩放、会话和能力均一致。两屏属于同一实际显示适配器 LUID，**不是跨 GPU 实机覆盖**。不将路径 ID 与设备硬件序列号混用。

可复用只读采集入口（仓库根目录，Git Bash；不抓帧、不写采集文件）：

```sh
b=build-windows-group-desktop.vTfxAXBI
git --no-optional-locks rev-parse HEAD
git --no-optional-locks status --short
git --no-optional-locks diff --binary HEAD | sha256sum
sha256sum "$b/Release/maa-capture.dll" "$b/Release/maa_capture_dxgi_window_roi.exe" "$b/maa-capture-build-Release.json"
python -I -B scripts/collect-windows-display-environment.py "$b/Release/maa-capture.dll"
powershell.exe -NoProfile -NonInteractive -Command 'Get-CimInstance Win32_VideoController | Select-Object Name,DriverVersion'
powershell.exe -NoProfile -NonInteractive -Command '[Windows.Graphics.Capture.GraphicsCaptureSession, Windows.Graphics.Capture, ContentType=WindowsRuntime]::IsSupported(); [Windows.Foundation.Metadata.ApiInformation, Windows.Foundation, ContentType=WindowsRuntime]::IsTypePresent("Windows.Graphics.Capture.Direct3D11CaptureFramePool"); [Windows.Foundation.Metadata.ApiInformation, Windows.Foundation, ContentType=WindowsRuntime]::IsMethodPresent("Windows.Graphics.Capture.Direct3D11CaptureFramePool", "CreateFreeThreaded")'
```

### S3：执行结果

每轮独立子进程，外层 watchdog 40 s，均未触发，不重试、不补计失败。只在内存中处理所需帧；不导出、显示、散列或持久化整屏像素，不记录个人信息。自有窗口夹具只比较自身色块，日志只保留元数据，不留图像。

**自有窗口 ROI（方法 8，主屏 A）**：`Release/maa_capture_dxgi_window_roi.exe` 无参数、工作目录为 EXE 所在目录，连续三轮全部退出 0。夹具检查选中方法、目标身份、ROI 尺寸、自有窗口重绘与旧帧寿命；每帧 100×80 BGR，step=300、bytes=24000。下表各项均 `status=1`（NOT_REPORTED_MASKED）、native_clock=1（QPC）；sample_id/session_id 在各 Manager 内解释，不跨进程或 Manager 比较。

| 轮次 | connect pending（flags=0x5）sample / session / native_ns | normal new（flags=0x1）sample / native_ns（同 session=2） | 受控回放 seed / replay（flags=0x1 / 0x2）sample / session / native_ns | 进程耗时 ms |
|---|---|---|---|---:|
| 1 | 1 / 2 / 287215852360300 | 2 / 287215870379000；3 / 287215878992900 | 1 / 2 / 287216290250800（两帧相同） | 1194.7 |
| 2 | 1 / 2 / 287216997742500 | 2 / 287217014548600 | 1 / 2 / 287217300575100（两帧相同） | 994.1 |
| 3 | 1 / 2 / 287217969992200 | 2 / 287217987017600；3 / 287217992631800；4 / 287217999724700 | 1 / 2 / 287218239634900（两帧相同） | 937.5 |

原生实机：暂存首帧 3/3、重绘 3/3（共 6 个正常新样本，包含重绘过渡帧）；另有真实 seed 3/3。原生进程＋受控故障注入：回放 3/3，夹具检查回放原样本号、时间、会话及遮罩状态不变，并在 inactive 后复验帧。该注入行不计为真实系统的新报告；默认入口没有运行 `--natural-replay`，没有自然超时观测分母。窗口阶段耗时仅有进程总时长（现有 EXE 不打印各操作耗时及库侧时间数值）。

**整屏（原生实机，方法 4）**：Python `-I -B`，源码绑定目录 `bindings/python/src` 显式入 `sys.path`，`set_lib_path` 指定上述 DLL 并检查实际加载路径及 SHA-256。每轮枚举 `monitors().items`，按 index 依次使用 `CaptureOptions(target=MonitorTarget(item.monitor_key), methods=4)`（默认策略，不启用缓存），`connect → screencap → inactive → close`；先关闭上一 Manager，再打开下一个。实际 `source.method=4`、`selected_unit_name=DXGI_DesktopDup`，请求与返回 key、矩形及大小在内存中比较相同。三轮独立进程编排，总耗时分别 846.1 / 845.5 / 860.8 ms，exit=0；每屏各 3/3，全计 6/6，失败 0。所有首帧 `flags=5 (NEW|CONNECT_PENDING)`, `sample_id=1`, `session_id=2`, `native_clock=1`, `status=1`，BGR 3 通道、A step=5760、B step=7680。

| 轮次 / 输出 | sampled_at_ns | delivered_at_ns | native_sampled_at_ns (QPC) | create / connect / 首帧 / inactive / destroy (ms) |
|---|---:|---:|---:|---|
| 1 / A | 287245118197100 | 287245379426600 | 287245367535100 | 0.07 / 261.20 / 1.47 / 17.01 / 0.05 |
| 1 / B | 287245398413600 | 287245623252800 | 287245604561200 | 0.07 / 224.72 / 2.48 / 25.79 / 0.05 |
| 2 / A | 287245950513600 | 287246221385300 | 287246211373300 | 0.05 / 270.80 / 1.44 / 17.22 / 0.05 |
| 2 / B | 287246240459200 | 287246462124000 | 287246441447000 | 0.07 / 221.57 / 2.46 / 21.86 / 0.09 |
| 3 / A | 287246800966500 | 287247083069800 | 287247067365900 | 0.06 / 281.91 / 1.67 / 17.74 / 0.06 |
| 3 / B | 287247103071100 | 287247319568800 | 287247303310100 | 0.08 / 216.71 / 2.19 / 21.53 / 0.07 |

`delivered_at_ns >= sampled_at_ns` 均成立；库侧时间与系统时钟未跨域相减。未对整屏像素做内容正确性判定，来源复核限于元数据。整屏帧在记录元数据后释放，不落盘；运行输出仅收集允许的元数据。

**结论与未验项：** 本轮实机 18 个样本（窗口暂存 3 + 正常新帧 6 + seed 3 + 整屏首帧 6）均报告 1；另 3 个受控回放仍为 1。真实 `MASKED=2` **未触发**，不能证明没有受保护内容或像素未被遮罩；也未观察到无可靠报告的实机 DXGI 样本（0）。未尝试触发、定位或绕过保护。自然无更新超时、真实跨屏窗口移动、跨 GPU、设备/会话失效、其他驱动与远程/虚拟显示会话、FramePool 实机捕获、关闭 FramePool 配置和长跑资源趋势均未执行；替身或其他配置测试见前文，不代替这些实机证据。S3 仅完成上述范围，不代表清单 P0/P1 整体通过。

## ABI、绑定与非 DXGI 路径

两套 Release 分别 `cmake --install <build> --config Release --prefix <独立目录>` 后运行 `python -I scripts/check-legacy-c-consumer.py --prefix <独立目录>`，2/2：`ABI 4 exports and current caller verified; ABI 3 version, options and short sample rejected`。25 个 MaaWS 导出、采样结构 64 字节、状态偏移 56、保留位为零；公开 C 头与版本未改。C++ 使用者应随 SDK 重编。

按 [CI 绑定入口](../.github/workflows/build.yml) 指向两套 Release DLL，各通过 Python 21/21、Node 9/9 和 TypeScript strict、C# Release、Java 36 项、Rust 离线测试 7/7（Debug 调用端）、Go 纯 Go 5/5。既有类型支持三态，不新增 ABI 字段。Python 与 Node 已有能力降级。Go 1.27.5 设置 `CGO_ENABLED=0`，另以 `MonitorTarget` 和方法 4 实测两套 DLL，均返回 1。

额外负对照只在临时源码副本构建：取消 Windows 8192 声明，并在 `MaaWSFrameGetSampleInfo` 复制样本后强制返回状态 2。这是不一致的测试库，非正式库缺陷。修改绑定前各跑一次：Python、Node 已返回 0；Java `custom protection unknown` 失败，C# 退出 5，Rust `left: 2 right: 0`，Go 独立整屏调用 `Go status 2`。补齐能力检查后同一对照库各通过一次，Go 另验 `Go status 0`。未把注入值当成系统证据。

### 固化六语言 Manager 正反对照

此前自定义来源为 0 和枚举转换测试不能证明 Manager 保留 1/2。现按[构建说明](BUILDING.md)运行 `python -BI tests/binding_mask/run.py <独立构建目录>`。独立 CMake 工程仅编译测试 DLL，不接入 SDK 构建和安装。先直接读取两库的 C ABI 原值，再为每个绑定和能力模式各开一个新进程，用合成显示器的公开 Manager 依次取四帧。对照库没有原生桌面捕获逻辑，不作为 DXGI 实机证据。首轮误用此前仅覆盖自定义来源的临时库，合成显示器连接报 `Monitor key is absent`，不计入正式矩阵。

| 样本 ID | 101 | 102 | 103 | 104 |
|---|---:|---:|---:|---:|
| 两库原始值 | 1 | 2 | 0 | 99 |
| 声明 8192，六语言返回 | 1 | 2 | 0 | 0 |
| 不声明 8192，六语言返回 | 0 | 0 | 0 | 0 |

最终 3 轮 × 6 种绑定 × 2 种模式，36/36 进程、144/144 个样本 ID/状态组合通过。另在两个独立临时源码副本中将各绑定交付层强制改为恒返回未知或忽略 8192，进程正常退出但输出不符合预期，矩阵分别检出 6/6、6/6。测试 DLL 不用于正常回归。两套当前 Release DLL 各复跑上述六语言常规回归通过；首轮 Rust 专项在常规测试跳过、在矩阵显式执行；第二轮已将探针移出绑定项目。另以真实 ABI 3 DLL 逐语言验证错代拒绝 6/6。Windows CI 已加入此矩阵，远端结果见文末。

### 第二轮审查：ABI 前置检查、绑定身份与 SDK 边界

- 修改前使用真实 ABI 3 DLL，在 Python FFI `setup` 入口设断言，3/3 在拒绝之前进入 ABI 4 配置；未继续执行错代创建。现在先查询 `MaaWSGetAbiVersion`，再配置后续签名。真实 ABI 3 被明确拒绝，3/3 未调用 `setup`；Windows CI 通过 `--abi3` 固化该检查。
- 原执行器先验证正确的 disabled DLL，随后强制六种旧探针加载同样本编号的全零 DLL，6/6 错误通过。此为人为替换，不代表之前的正常运行确有误载。现由每轮独立 CMake 配置将不同模式的身份写入测试 DLL 的 `session_id`；子进程不接收期望身份，只从 Manager 交付的样本读取。身份是夹具标记，不用于认证 DLL 文件。
- 最终运行三轮，正常两模式 36/36 进程、144/144 个样本的会话、编号和状态匹配。第三库的原始状态全零、样本编号相同，先确认它自身的输出正确，再送入同一个 disabled 判据；18/18 因身份不同而被拒绝，非进程异常。另将基线曾误通过的同一份旧全零 DLL 再交给六个最终探针，6/6 被 `WrongFixture` 拒绝（最后一轮期望会话 2113901540，实得 1，样本编号和状态均相同）。目标、方法和帧数由统一执行器传入，探针均在 [tests/binding_mask](../tests/binding_mask) 中；C# 单独编译绑定源码，Rust 由 `rustc` 链接原绑定的 Cargo 构建产物。原生 C ABI 未扩充。
- 两份仅供对照的临时源码副本分别强制六种绑定恒返回 0、忽略 8192。最终矩阵在子进程正常退出时，分别因 102 号样本错误为 0 或 2 检出 6/6、6/6。测试库新增的会话校验没有替代状态判据。

第二轮的 SDK 检查先用隔离 Git 索引和对象库重现了待提交归档会包含原 Rust 探针和 C# 专用入口（不是测试 DLL 泄漏）。[归档门禁](../scripts/verify-sdk.py) 拒绝上述两种路径及测试工程目录，[独立回归](../tests/test_sdk_archive.py) 检查三个负例和保留普通测试/文档的正例。移动后从工作树实际编译安装 Windows x64 库，按正式脚本的源码归档范围组装本地测试 7z；解包检查、ABI、库哈希、C 和 C++ 消费者构建运行均通过。正式打包脚本仍拒绝未提交工作树；本次不是发布包，不代表 Linux/macOS 发布包实测。两套 Release 常规绑定回归及六语言真实 ABI 3 拒绝另行复跑通过。

### Linux 对照

WSL2 AlmaLinux 10.2 x64，GCC 14.3.1、CMake 3.31.8、Ninja、PipeWire 1.4.11，Release。正式 Linux 库 PipeWire/Wlr OFF，`ctest --test-dir "$b" -LE pipewire --output-on-failure` 6/6。私有隔离库另跑下列两项 2/2，新帧和回放均要求状态和 reserved2 为零；`normal` 回放 `sample_id=1 flags=2`，`strict-consecutive` 仍为普通超时后新帧。没有在正式 SDK 启用 PipeWire。

```sh
dbus-run-session -- python3 -B tests/pipewire/regression.py "$b/maa_pipewire_producer" "$b/libmaa_pipewire_isolated.so" "$PWD/bindings/python/src" --only normal strict-consecutive
```

### 第二轮双输出测试设计

第一轮的单一可枚举输出只会更换标识，不能检验错误选择了另一个同时存在的输出。第二轮将 A、B 作为两个可同时枚举的替身输出，分别维护报告、图像标记、几何与资源计数。检查窗口 A→B→A，分别采用 A/B 与 B/A 枚举顺序、两种相反的输出报告组合。图像标记只用于验证归属，不作为遮罩判据。此处不代表真实跨屏或跨 GPU。

变异复验：仅在独立副本将 `find_output_by_monitor` 的 `output_desc.Monitor == monitor` 选择条件换为 `true`。旧 `windows_dxgi_errors` 和单输出 `windows_dxgi_mask` 均通过，说明未检出；替换为新夹具后同一错误令遮罩测试退出 1，四种组合均检出 `MAA_WS_SOURCE_MISMATCH`（7）。枚举 A/B 时在 A→B 检出，B/A 时首次取 A 即检出。正常实现每组 A 获取及释放 2 帧、B 各 1 帧。ON/OFF Release 各两项 DXGI 测试通过，额外遮罩重复各 30/30；ON Debug 3/3。未改生产选择逻辑。

### 第二轮工程检查

Windows 离线 `unittest discover -s tests` 共 52 项，51 通过，1 项仅适用于 Linux 私有 `/tmp` 会话而跳过；WSL `tests/test_pipewire_ci.py` 16/16（含该项）、`tests/test_sdk_archive.py` 2/2、普通 CTest 6/6。两套 Windows Release 的 25 个 `MaaWS` 导出分别与 `659490f4` 公开头逐名相符。项目检查、工作流 YAML 解析、生成 FFI 一致性和 `git diff --check` 通过。独立测试 DLL 在临时目录构建时 MSBuild 提示 MSB8029（增量构建目录），每轮重新生成会话标记并核对原始样本和子进程实际返回值，前两轮会话标记分别用于末轮 DLL 时均在样本 101 被拒绝。

本地未跑 macOS 原生、Go cgo、完整 PipeWire 协议矩阵或 Debug 全套。D04 不在本批范围。

## 远端 CI：构建与发布 #40（2026-12-21，UTC+08:00）

`main` 推送 `c90c490a968f240c23cbe473409c9113b1f2ad20` 触发[运行 50647230141](https://github.com/AbyssRei/maa-capture/actions/runs/50647230141)。首次运行成功，耗时 8 分 45 秒，14 项成功、0 项失败、2 项按条件跳过，生成 7 个产物。普通分支推送未执行 `release` 和 `publish-pypi`，不是正式发布。

| 任务 | 结果 |
|---|---|
| Windows x64、Linux x64、macOS arm64 构建 | 3/3，含 SDK 归档隔离检查、打包及解压消费 |
| PipeWire 独立回归 | 1/1，状态与协议明细见下文 |
| Python 绑定聚合 | 1/1 |
| 三平台源码包独立重建 | 3/3 |
| 最终 wheel 安装 | 6/6，三个平台各测 Python 3.12 和 3.x |

[Windows 任务](https://github.com/AbyssRei/maa-capture/actions/runs/50647230141/job/156280497729)通过 Go cgo 回归和六语言 Manager 矩阵。Python、Node.js、Java、C#、Go、Rust 均在启用组（会话 1144374665）交付 `1,2,0,0`，在缺位组（会话 2144374665）交付 `0,0,0,0`，均拒绝全零替身。日志确认 `ABI 3 rejected before ABI 4 setup`，六语言也分别拒绝真实 ABI 3 DLL。这些是绑定契约证据，不是实机遮罩报告。

[PipeWire 任务](https://github.com/AbyssRei/maa-capture/actions/runs/50647230141/job/156280498002)摘要：Ubuntu 26.04.1 LTS x86_64、GCC 15.2.0、CMake 4.5.1、Python 3.14.4，PipeWire 编译和链接版本均为 1.6.2。状态 CTest 29/29，协议 CTest 1/1；主场景 68/68、生命周期 4/4、策略 34/34，共 106 个唯一完成场景，摘要耗时 201 秒。仅隔离库执行该专项，未在正式 SDK 启用 PipeWire。

GitHub CLI 遇到 HTTP 403 限流，改用 BaoCode 浏览器核对 Actions 运行页、任务矩阵、Windows 关键日志和 PipeWire 摘要。页面 4 条 Notice 均为 macOS arm64 runner 容量提示；未下载全部原始日志做逐行告警统计。上述结果只适用于该次运行的提交，不覆盖后续文档提交，也不改变真实 MASKED 未触发、自然回放未观测及跨 GPU 未验的结论。
