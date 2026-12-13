# 上游审计：尚未覆盖的路径

工作基线：本库 `2c526e20`、MaaFramework `86853d16`、MaaUtils `af3fce7`。本清单针对[差异审计](UPSTREAM_DIFFERENCE_AUDIT.md)、[函数审阅](UPSTREAM_BRANCH_REVIEW.md)、[主线复核](UPSTREAM_CURRENT_BASELINE.md)和[补充差异](UPSTREAM_SUPPLEMENT.md)中尚未找到完整覆盖证据的路径。**未覆盖**是指相应层次的证据未齐，并非整个文件未读，也不是已经发现新的差异。以下有的分支已有替身或单方实测；不重复将这些结果标成从未测试。本清单初次整理时未重跑测试。后续已对 G01–G03 完成部分补审和 Windows 受控验证，详见 [Manager 与 C ABI 补审](UPSTREAM_MANAGER_ABI_REVIEW.md)；这些项尚未全部关闭。G09 的建连失败、FD 和回调已有[PipeWire 补审](UPSTREAM_PIPEWIRE_REVIEW.md)；真实 Portal/producer 的 G12/G13 仍未验证。[Windows 同输入差分](UPSTREAM_WINDOWS_DIFFERENTIAL.md)部分补上了 G05/G06 的读回和失败清理；窗口租约与真实硬件、权限及并发仍未关闭。

## 1. 尚未闭合的源码分支与调用组合

| 编号 | 路径 | 现有证据／还缺什么 |
| --- | --- | --- |
| G01 | [ScreencapMgr](../source/ScreencapMgr.cpp#L102-L256) → [CaptureTypes](../source/CaptureTypes.cpp#L49-L120) | 单候选首帧/失败和部分类组合已有契约测试、探针；缺以各平台原生工厂为输入的完整“目标 × 方法位 × 策略”表，以及候选部分建立、全部失败、清理失败、重连分别如何保留原始错误。比较 Win32 管理器测速与 Linux/macOS 创建路径，不把架构不同的 API 硬作等价。 |
| G02 | [CaptureControl](../include/maa-capture/CaptureControl.hpp#L14-L61) → [Manager](../source/ScreencapMgr.cpp#L61-L76) → [公共发布](../source/ScreencapBase.cpp#L137-L207) | 已有阻塞回调后取消/超时与 DXGI 切片替身；缺 A 结束/B 开始与取消 CAS 的交错、候选构造失败与截止时间竞争、复制/末次校验前后的取消，以及源/会话变化、首帧、回放、年龄拒绝的组合。 |
| G03 | [C ABI 与 provider 桥](../source/CustomScreencap.cpp#L14-L62)、[导出](../source/CustomScreencap.cpp#L64-L193) | 存在基本结构大小、stride、生命周期、来源不符和部分异常实测；缺 3 个创建入口与 feature/结构尺寸的兼容表、各输出/错误字段的失败行为、回调成功→验证失败→release、C/C++ 清理失败与诊断覆盖，及回调提供的元数据在每个消费层保留/重写的完整测试。上游对照是自定义 Controller 的适配语义，不是二进制直接互换。 |
| G04 | [Windows 显示器快照](../source/Windows/MonitorSnapshot.cpp#L18-L65) → [归一化/身份](../source/MonitorSnapshot.cpp#L6-L61) | DPI 失败、token、部分非正常几何已有独立验证；缺 DisplayConfig 两次查询竞争、源/目标设备名和 HMONITOR 匹配失败、重复键/句柄直到帧发布的组合，以及远程/虚拟/克隆屏的身份分级和无效文字路径。 |
| G05 | [FramePool worker](../source/Windows/FramePoolScreencap.cpp#L55-L117)、[取图与关闭检查](../source/Windows/FramePoolScreencap.cpp#L191) | [生命周期回归](UPSTREAM_WINDOWS_DIFFERENTIAL.md#framepool-初始化与关闭回归后续工作树)用真实 worker 线程加 API 替身验证 12 个初始化失败、重试、重建及关闭清理，并覆盖 `Closed` 在已排队帧返回、读回或发布时到达的修复。另用[后台回放回归](UPSTREAM_WINDOWS_DIFFERENTIAL.md#framepool-后台缓存与回放回归后续工作树)覆盖空闲刷新、无更新回放和关闭／读回故障失效。[自建窗口实测](UPSTREAM_WINDOWS_DIFFERENTIAL.md#framepool-自建窗口实测关闭后续工作树)确认 HWND 销毁后拒绝取图及回放。[WinRT 原生对照](UPSTREAM_WINDOWS_DIFFERENTIAL.md#framepool-closed-未送达的原因后续工作树)确认本机 `Closed` 投递取决于创建捕获项的线程是否泵消息；生产 worker 增加消息泵后，严格本机实测已验证真实 `Closed` 投递及关后拒绝；仍缺跨 Windows 版本、真实权限变更与回调执行中撤销订阅或销毁的交错。 |
| G06 | [DXGI 输出与设备](../source/Windows/DesktopDupScreencap.cpp#L59-L230) → [取帧](../source/Windows/DesktopDupScreencap.cpp#L268) → [窗口裁剪](../source/Windows/DesktopDupWindowScreencap.cpp#L11-L64) | 有 factory、预热、部分错误与同输出竞争探针；缺逐支枚举/设备/纹理失败、取帧成功后查询或 Map 失败的释放路径、布局变化与窗口 ROI 复制/发布组合。[W31 修复](UPSTREAM_WINDOWS_DIFFERENTIAL.md#dxgi-窗口-roi-行距修复后续工作树)已通过合成 DXGI／C 视图回归、自建窗口首帧和后续帧实测、真实取帧后注入超时的回放，以及 Windows 上六语言首帧／后续帧端到端复查；仍缺自然超时回放和跨环境复查。 |
| G07 | [伪最小化 helper](../source/Windows/PseudoMinimizeHelper.cpp#L123-L226) 与 [事务](../source/WindowStateTransaction.hpp#L25-L70)，接 [PrintWindow 包装](../include/maa-capture/Windows/PrintWindowWithPseudoMinimizeScreencap.h)、[FramePool 包装](../include/maa-capture/Windows/FramePoolWithPseudoMinimizeScreencap.h) | 已注入部分样式/恢复失败，另有局部桌面验证；缺逐操作失败和二次恢复、多 Manager 交替释放、目标 HWND 重用或外部改样式时，从包装器直到 Manager `inactive`/析构的完整组合。 |
| G08 | [Wayland 绑定/派发](../source/Linux/Wayland/WaylandClient.cpp#L34-L150) → [代理 deleter](../source/Linux/Wayland/WaylandHelper.cpp#L5-L22) → [Wlr 缓冲](../source/Linux/WlrScreencap.cpp#L149-L210) → [Memfd](../source/Linux/MemfdBuffer.cpp) | 已做缺协议、部分创建、代理销毁顺序等替身；缺逐阶段连接失败与协议对象外部持有/重绑、帧终结事件之间的组合。补核当前上游 Manager 对断连重建的完整调用链；不把旧 Manager 的历史测试当成现版本证据。 |
| G09 | [PipeWire 初始化/关闭](../source/Linux/PipeWireScreencap.cpp#L308-L419)、[流创建/连接](../source/Linux/PipeWireScreencap.cpp#L494-L613)、[回调/映射](../source/Linux/PipeWireScreencap.cpp#L615-L750) | 已有多项解析、FD 和等待替身；缺 loop/context/core/stream 逐资源失败、FD 尚未/已经移交时的回滚，以及 null format、持续补队列、归还结果、已有映射/自行映射与多 plane 的时序组合。先补固定双边失败注入，再上真实 producer。 |
| G10 | [macOS 来源与共享内容](../source/MacOS/MonitorSnapshot.mm#L9-L110) → [截图完成回调](../source/MacOS/ScreenCaptureKitScreencap.mm#L8-L52) | 有关键源码对比和部分替身；缺把共享内容异常、filter `nil`、格式/锁定失败、转换退出和超时后回调整体串起来，并检查来源复验及锁与对象释放。 |
| G11 | [上游 Controller](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Controller/ControllerAgent.cpp) → [AsyncRunner](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Base/AsyncRunner.hpp) → 公开缓存截图 | 已检查默认缩放、局部等待/异常；缺当前完整上游构建下的选项组合、舍入/坐标、截图失败后缓存读取、清队列后的动作终态与多等待者。不属于本库原生 API；仅在要做 Framework 兼容时提高优先级。 |

## 2. 读过源码或做过替身，但缺真实双边验证

| 编号 | 路径 | 待跑环境及输入 |
| --- | --- | --- |
| G12 | [Linux Portal → PipeWire](UPSTREAM_CURRENT_BASELINE.md#逐项更新与影响) | 对同一桌面后端完成授权、拒绝/撤销、重复获取 FD、连接失败后重授权、daemon 节点消失及恢复；比较错误、实际 FD 数、会话终止与帧是否仍可交付。现有 Windows 替身不覆盖真实 Portal。 |
| G13 | [PipeWire 格式/缓冲](UPSTREAM_BRANCH_REVIEW.md#pipewire-截图单元) | 真实 producer 分别走 SHM 与 DMA-BUF、modifier/不同 stride 或 plane、格式撤销和重协商、停流/重激活；用同一组已知颜色检查 YUY2、颜色范围、旧帧、采样时间/年龄、资源计数；历史少量 SPA 实测不等于完整管线。 |
| G14 | [Wayland/Wlr](UPSTREAM_BRANCH_REVIEW.md#wlr-截图单元) | 在支持 screencopy 的实际 compositor 上测试多输出热插拔/改序/重连、缺协议或缺 SHM、Y_INVERT/有 padding、会话断连和等待中取消；覆盖本库要求首帧与上游不同的连接契约。 |
| G15 | [macOS ScreenCaptureKit](UPSTREAM_BRANCH_REVIEW.md#macos-screencapturekit-截图单元) | 尚无本轮 macOS 原生双边测试：权限准许/拒绝/撤销、Retina/混合 DPI、镜像、跨屏/Spaces、窗口关闭或 ID 复用、阴影边界、真实超时和回调生命周期。 |
| G16 | [Windows DXGI](UPSTREAM_BRANCH_REVIEW.md#windows-dxgi-桌面复制)／[显示快照](UPSTREAM_BRANCH_REVIEW.md#windows-显示器快照与-dpi) | 已有同机色块、同输出竞争和部分故障注入；未覆盖物理多 GPU、输出热插拔与旋转、镜像/远程/虚拟输出、驱动 `ACCESS_LOST`/设备移除、目标跨屏的真实行为。 |
| G17 | [Windows FramePool](UPSTREAM_BRANCH_REVIEW.md#windows-framepool-截图单元)、[GDI/ScreenDC](UPSTREAM_BRANCH_REVIEW.md#windows-gdi-和-screendc-截图单元)、[PrintWindow](UPSTREAM_BRANCH_REVIEW.md#windows-printwindow-截图单元) | 有自建窗口和局部上游源码实测；仍缺完整上游依赖构建在同一桌面的对照、老系统/不同 SDK、真实授权与窗口关闭竞态、低色深/遮挡/透明/多层弹窗、跨进程窗口副作用与句柄统计。首帧、普通帧、缓存回放分别核查。 |
| G18 | [六种绑定](UPSTREAM_SUPPLEMENT.md#c-abi-与六种语言) | Windows 有 Python 契约实测，工作流有其他五套 Windows 样例/运行门禁；未建立六语言统一验证矩阵。按各绑定实际声明支持的平台验证结构布局/调用约定、独立取消句柄、回调释放与异常、`Data` 行距、旧版 DLL/SO 特性回退、来源编码和错误保真；未声明平台不要计作应支持。 |
| G19 | [CMake 变体与安装](../CMakeLists.txt#L39-L89)、[CI](../.github/workflows/build.yml#L22-L32)、[包配置](../cmake/maa-capture-config.cmake.in) | 本轮 Windows 有默认/无 FramePool、普通安装及显式组件对照；缺 Linux Wlr/PipeWire 各开关及分别缺依赖、Debug/Release 和最低支持工具链/系统、已发行组合的 clean-install/load，对照 wheel 与 SDK 包内实际依赖、符号和许可证；未发行的架构单列为产品决策。 |

## 3. 暂未列入桌面逐分支审计的上游范围

- **设备及远程来源：** ADB/AndroidNative/ModAVD/PlayCover/iOS（含 XDeviceBridge）的设备发现、传输、解码、重试；Agent 远程截图、Record/Replay/Dbg 的消息与帧生命周期。已盘点入口/能力，未逐协议或设备验收。
- **框架消费者：** 截图之后的输入坐标、任务流水线、插件、OCR/识别，除已抽看的 Controller 默认缩放/缓存/动作路径外不视作已覆盖。它们不是桌面原始像素的同层 API。
- **直接及传递依赖的完整实现：** 固定构建实际使用的 OpenCV 与 MaaUtils 各函数、SPA/驱动/系统 API 的剩余实现、整套上游第三方依赖解析和许可证。已复核若干版本、链接和调用点，没有逐文件审查外部依赖的内部实现。

建议补审顺序：**G01–G03 与 G09 → G04–G08/G10 → G12–G17 → G18–G19**。已知的像素与所有权问题不必等所有缺口关闭才修复。逐项关闭时记录固定 SHA、失败点/真实场景及双边预期；仅有源码或替身证据时标明层级，不以单方通过代替双边结论。
