# 跨平台实机验收清单

本清单用于执行和跟踪；通过范围以验证记录为准。R06 的 [ABI 3 三平台 CI](CAPTURE_SOURCE_VALIDATION.md#r06-abi-3-三平台-ci2026-12-14)为 13 个任务通过、0 失败、2 个发布任务跳过。Linux CI 编入了 PipeWire/Wlr，macOS CI 通过原生构建和 SDK/wheel 安装；两者都没有跑真实桌面，macOS 的 `sample_clock` 仍是确定性夹具。P0 实机和 P1 候选包的桌面烟测项保持未勾选。

Windows 首轮结果见[双屏实机复验](CAPTURE_SOURCE_VALIDATION.md#windows-双屏实机复验2026-12-14)，Linux/macOS 的失效路径见[源码核对报告](NATIVE_BACKEND_SOURCE_REVIEW.md)。[Linux 交叉构建与 WSL2 验证](CAPTURE_SOURCE_VALIDATION.md#r06-linux-abi-3-交叉构建与-wsl2-验证2026-12-14)另有公共接口、加载名、安装消费者和本地 wheel 的证据；该本地构建未编入 PipeWire/Wlr，不与无桌面 CI 或实机结果混算。

## 怎么执行和判定

- **先 P0，再 P1。** P0 检查能不能稳定取到正确来源、拒绝失效或未授权来源并退出；P1 扩展设备、降级矩阵和故障注入。先在当前基线复现已知问题，保留同环境日志；修复后按同对象、同输入、同配置重跑。每个 P0 场景建议至少重复 3 次，记录实际分母、通过次数和失败次数；不能安排相同事件时序的，按「未触发」记录。
- **状态分开记。** `通过`、`失败`、`未触发`、`阻塞（环境/权限）`、`未执行`、`不适用（写明合同或构建开关）`。每次注明证据是「原生实机」「原生进程＋受控故障注入」「替身」还是「CI」。缺失预期结果或产品语义未定时单独列为待决策，不当成通过；现存缺口的期望可作为修复后的验收标准，不反推基线已满足。
- **记录可复现基线。** 完整提交 SHA、构建清单/二进制哈希、Debug/Release、后端编译开关及实际选中方法、OS/架构、SDK/驱动、会话类型、拓扑与缩放。Linux 另加 PipeWire、WirePlumber、Portal 后端和 compositor 版本；macOS 另加实际宿主的签名/身份和 TCC 状态；Windows 另加实际 WinRT/FramePool 能力与目标输出所属适配器 LUID。不从 GPU 型号推断显示器确实跨卡。
- **使用自有目标。** 用可区分输出、带方向标记的高对比 BGR 色块和逐次变化的序号，屏幕目标用无敏感内容的专用测试桌面。不得把别的屏幕、窗口、账号内容写入附件；默认只记色块值/校验值、脱敏来源标识、错误和计时。权限拒绝、会话撤销和模拟错误均在隔离测试会话进行。只用源码断言、日志和独立回归验证；不附加调试器，不改历史探针断言。
- **设外层看门狗并记录边界。** 单独记录 connect、首帧、后续帧、停用/销毁及重连的耗时（长跑加 p50/p95/max）；进程被看门狗结束记作失败或环境阻塞并保留最后日志，不能算作库按时取消。不把像素相同或 `NEW` 单独当成新鲜度证据；用可控序号和 `sample_id`、`sampled_at_ns`、`delivered_at_ns`、`session_id`、flags 组合判断。库侧时间不是系统合成时间。

## P0：第一轮实机

Windows 桌面套件、跨输出补测和两套长跑已执行。两条 Windows 任务保留未勾选，避免把本轮覆盖当成整条通过：可见桌面遮挡对照未在本轮单独核对；主屏自然超时/回放未触发，停用后资源计数及非注入会话失效未验证。

- [ ] **通用 01｜来源、帧与生命周期。** 每个目标在干净会话中 `connect → 首帧 → 更新 → 取图 → inactive → reconnect → destroy`。记录请求与实际来源、像素尺寸、BGR 色块/方向、步长、坐标单位/范围、有效位和选中方法。更换来源须显式重建，失败不静默回退；已交付的帧在后续取图和 Manager 销毁后仍可读。让窗口或输出在 `connect` 成功与首次取图之间失效，核对旧暂存帧不会交付；稳定来源的首帧允许按契约交付。
- [ ] **Windows 01｜独立捕获与可见桌面。** Windows x64 本地交互桌面，双屏混合 DPI、不同原点。首跑用现有 `desktop` 标签，再按设备 key 验证 320×240 自有色块窗口，分别覆盖 GDI、PrintWindow、ScreenDC、FramePool、DXGI 整屏与窗口 ROI；按各自契约区分后台像素和可见桌面遮挡。DXGI ROI 跨输出应明确拒绝，不移动或缩放窗口；严格后台路径不主动抢焦点。至少各跑一套 FramePool 开/关配置，关闭时未编入的方法须明确不可用。
- [ ] **Windows 02｜错误、恢复和资源。** 自有窗口最小化、还原、关闭和 resize；确认样式/透明度与最小化意图恢复，DXGI/FramePool 会话失效后不会发布旧尺寸或旧会话帧。记录自然超时是否实际触发；静态桌面仍可能有鼠标/合成器更新。用新输出目录跑 120 秒 soak，记录失败、帧数、进程句柄/GDI 对象，以及停用后资源是否回稳，不能只看运行中某一采样点。
- [ ] **Linux 01｜PipeWire Portal 授权与隔离。** 在真实 Wayland 会话通过 Portal 同意、拒绝、取消选择、撤销/关闭会话，然后以新授权和新 FD 重建。记录授权对象、实际节点、FD 移交点、错误和进程 FD 数；回收后不重复使用旧数字，不向普通会话 daemon 静默回退。再独立测试明确指定的 daemon 节点作为对照，不混用两条路径。Portal FD 由授权客户端持有/移交，不能把另一个进程的 FD 数字当作可用句柄。
- [ ] **Linux 02｜PipeWire 回放、格式和断连。** 用可控真实 producer 送带序号的帧，停止送帧；分别检查普通、`FRESH_ONLY`、最大年龄，以及 `connect` 已成功但尚未取首帧。再做清空格式、同尺寸换格式、改尺寸、producer 断开、`inactive`/恢复。验收要求旧像素不得标 `NEW`、失效会话/格式的帧不得交付；若未来明确允许同会话回放，必须保留原样本号/时间并标 `REUSED`。记录当前基线能否复现[旧帧冒充新取样](NATIVE_BACKEND_SOURCE_REVIEW.md#已知线索超时回放标为新取样)，不要先假定已修复。
- [ ] **Linux 03｜Wlr 真实输出与断连。** 支持 `zwlr_screencopy` 的 Wayland compositor，多输出使用不同色块；按选定 output 验证 SHM 像素和方向。测试输出移除/重加、改序、连接断开/重建；不会按旧索引自动换屏。缺协议或无法派发时不要将挂起当成功，保留可定位的失败阶段。未提供协议的桌面可作为拒绝路径，不能用来通过正向采集。
- [ ] **macOS 01｜ScreenCaptureKit 授权与身份。** 原生 macOS 14+ ARM64 交互桌面，记录真正发起截图的应用/进程身份。分别测未知状态、允许、拒绝、授权撤销后取图、恢复后重建；枚举、连接、取图区分记录。保存系统提示是否出现、宿主有没有要求重启、结构化错误及原生域/码。拒绝后不得通过改用其他来源产生成功帧；提示时点和撤销生效行为只按实际所测版本记录。
- [ ] **macOS 02｜Retina、原生像素和来源变化。** 内建 Retina 加标准 DPI 外屏，测试整屏和自有窗口的色块、像素尺寸、point→pixel 比例、内容原点、边框/阴影；混合 DPI 跨屏且无法单一映射时应拒绝，而不是放大小图冒充原生。切换主屏、移动/缩放窗口或断开输出后核对布局与待交付首帧；关闭后用新目标重建，不把相同标题当成同一个窗口。

### 已有执行入口

Windows 可从仓库根目录新建桌面测试构建；勿复用已验收构建目录或在使用中的桌面运行：

```powershell
cmake -S . -B build-desktop-acceptance -A x64 -DMWS_BUILD_TESTS=ON -DMWS_BUILD_DESKTOP_TESTS=ON
cmake --build build-desktop-acceptance --config Release --parallel
ctest --test-dir build-desktop-acceptance -C Release -L desktop --output-on-failure
./build-desktop-acceptance/Release/maa_capture_desktop.exe --soak-seconds 120 --output build-desktop-acceptance/soak-new
```

按需在另一个新目录加 `-DMWS_ENABLE_FRAMEPOOL=OFF` 复跑。CTest 的 skip 不算通过；自然 DXGI 无更新、WinRT 项目关闭或焦点控制没触发时单独记录。焦点补测见[构建说明](BUILDING.md)。

Windows/macOS 的 monitor/window 和 Linux 的 Wlr 可用[子进程诊断脚本](../sample/diagnose_capture.py)做基础烟测；从源码使用时配置对应的 `PYTHONPATH`，从 wheel 验收时则确认没有加载源码树绑定。脚本支持 `--lib`、`--list-monitors`、`--target`、`--window-id`、`--output-index`、`--timeout`。脚本只记录 `frame.source`，**不记录 `frame.sample`**；采样/超时判定需用 Python `Manager` 或 C API 另采样本元数据。Portal P0 必须由真实授权客户端提供 FD 与节点，脚本本身不会请求 Portal 授权。协议故障、延迟回调等受控用例没有现成通用入口的，先标为待建夹具，不假装已覆盖。

## P1：扩展矩阵与打包

- [ ] **Windows 扩展。** 跨版本 WinRT/系统、不同驱动与真实跨 GPU 输出；125%+200%、旋转、镜像、虚拟/远程显示、热插拔。测试自然静态刷新与受控超时分开记录，复用只对明确允许且同会话的路径判定；检查 FramePool/DXGI 的 QPC 字段及回放时值是否保持不变。DXGI 遮罩三态仍待产品决定。
- [ ] **PipeWire 故障/缓冲。** 每个支持版本隔离验证 FD 接管前/后失败、core listener、stream 创建、归还失败和数字复用。MemFd 和线性 DMA-BUF 分开测 mapoffset、chunk offset、padding、截断、负/短 stride、plane 数、modifier、同步错误及配平。畸形布局只用受控 producer/测试夹具，普通桌面测试不故意注入。持续高频供帧时验证等待、停用及归还有界。
- [ ] **Wlr 协议异常。** 用隔离服务端覆盖 globals/版本协商、空 SHM、只声明 DMA-BUF、`buffer_done`、不返回终止事件、缓冲创建失败与对象释放顺序；换另一种支持的 compositor 或版本补对照。记录真实 compositor 没产生的事件为「未触发」，不能用协议注入结果替代实机。
- [ ] **macOS 晚回调与布局。** 在原生桌面配合受控延迟夹具测等待超时、旧调用的晚到回调、随后停用/重连/销毁、像素锁配平；不能用外层 watchdog 证明系统请求已取消。补混合 DPI、镜像、旋转、Spaces 和跨系统版本；复用标识只在能受控时判定，不假设实机会复用。
- [ ] **候选包干净安装。** 在三平台用候选 SDK 和最终 wheel 各自从干净环境安装，不加载源码构建树 DLL/so/dylib。比对候选包声明的 C ABI（R06 为 3）、资产/实际加载库的哈希、COMMIT、可用后端；C/C++ 普通和显式组件查找/编译/运行，Python 3.12 与当前支持版本分别对真实目标烟测。Node.js/C#/Java/Rust/Go 以仓库声明支持的平台为准。CI 产物验收与正式 Release 资产验收分别标记；本清单不授权发标签或发布。

## 单条记录模板

```text
编号／状态：
证据类型／通过次数／总次数：
提交／构建开关／资产和实际加载库 SHA-256：
OS／架构／组件版本／会话及显示拓扑：
目标和实际后端（脱敏）／触发步骤：
预期／实际／错误码与原生域：
帧序号与像素证据／操作耗时／资源前后计数：
日志路径／未触发项／下一步：
```
