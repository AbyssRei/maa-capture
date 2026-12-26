# ABI 4 集成契约（未发布）

C ABI 和 SOVERSION 为 4。绑定先通过 `MaaWSGetAbiVersion` 拒绝错代库，软件版本为 3.0.0。仅使用 `MaaWSManagerCreate`，不提供其他创建入口。

管理器创建时必须提交一个带标签的 CaptureTarget。monitor 使用设备 key，window 使用
平台和 HWND/CGWindowID，可附进程 ID；Wlr 使用会话配置，PipeWire 使用 Linux 目标与外部授权，
custom 使用 provider key 和范围声明。创建后目标与方法配置不可变，更换来源须重建。

methods=0 由目标范围和编译能力派生候选。显式选择先逐位验证；
未知、未编入或跨范围方法直接失败，不静默丢弃。
能力查询仅描述编译情况及范围，connect 和实际取帧决定运行时可用性。

C API 的结构均使用固定宽度字段，struct_size 必须等于本代 sizeof；
reserved 必须为零。固定容量字符串为 UTF-8，容量含结尾 NUL；
返回结构按值复制，管理器选中名称的 const char* 仅到 inactive/destroy 前有效。
任意外部地址的可读性由调用方保证；库验证 NULL、尺寸、声明长度、步长和溢出，
不声称能证明指针后真实分配的内存长度。

Snapshot 独立于管理器且不可变，读取条目不会再次查询操作系统。
其顺序为主屏优先，其余按设备 key 排序；index 只用于当前快照展示。
layout_token 覆盖身份、主屏、几何、缩放和旋转，不可作为持久硬件身份。

每次取帧核验当前目标、复制原生缓冲并再次核验相关身份与布局。
发现变化则丢弃像素。Windows 窗口核对 HWND、进程 ID/创建时间及客户区；
macOS 窗口核对 CGWindowID、拥有进程和过滤器几何。采样不能排除采样间的所有瞬态变化。

成功帧包含 BGR 像素、实际方法、来源 key、坐标约定、内容矩形、布局 token 和限制。
C FrameHandle 独立于管理器；必须单独 FrameDestroy。
Python 返回冻结值对象和 bytes，finally 释放原生帧。
C++ ScreencapBase::screencap 返回 optional<CaptureFrame>，last_error 提供失败详情。
自定义 C++ 单元只可注册到对应 custom 目标，并须返回同一来源声明。
自定义 C 取帧回调返回失败时可填充错误：结构大小须匹配，`code` 须为已定义的非零值，`reserved` 和 `method` 须为零，
`stage` 可为零、`CALLBACK` 或 `CAPTURE`，两个文本字段须为 NUL 结尾的 UTF-8。合法错误保留错误码、原生诊断和消息，
阶段统一为 `CALLBACK`；未提供或不合法的错误返回 `CAPTURE_FAILED/CALLBACK`。回调成功时忽略错误输出。

同一管理器须由宿主串行使用，不提供全局锁。inactive 释放资源/恢复临时窗口状态，
重新使用须 connect；Destroy/RAII/close 负责最终释放。
最后一次失败保留到下一次失败；读取 last_error 不清除它。同一次操作中，回滚失败不覆盖首要错误；
清理错误另记诊断。如果没有首要错误，清理失败本身可从 last_error 读取。清理失败后管理器断开，
不自动重试释放或启用其他候选；要继续使用，须销毁并重建管理器。
这里的清理失败指 Manager 的操作解绑或资源释放失败，不是任意原生 API 的失败。例如，DXGI 的 `ReleaseFrame`
失败后，后端不再次归还该帧，而是销毁当前 duplication 会话、使该会话的缓存及待交付样本失效；已交付的独立帧不受影响。
若无更早的首要错误，该次采样返回 `MAA_WS_CAPTURE_FAILED`，并保留 `CAPTURE` 阶段和原始 `HRESULT`。
Manager 清理成功且操作未取消或到期时，连接选型可继续考察其他授权候选；固定方式的连接尝试失败时不会换方法，仍可显式重连。
已连接时，若仅发生该采样错误，本次取图不交付帧、不改选；后续取图可由原方法对同一来源重建会话，不保证一定成功。
若 Manager 解绑或回滚另外失败，仍按上面的清理失败契约处理，保留首要错误并另记清理诊断。

Windows 的临时样式与最小化意图由同一进程、同一已加载库实例内的 HWND 租约协调。
不同 Manager 可以由各自宿主线程串行操作同一窗口；每个窗口独立保护状态转换。
首次实际修改时才记录 layered/alpha/色键/flags；最后一个修改持有者退出时恢复由本库修改的样式位，
保留其他样式位的外部变化。当前取消最小化意图的条件是：目标在前台，且本库还原后的前台快照不是目标，
或目标仍在前台且输入时间已变化。该判据结合前台快照与输入时间，不仅检查前台 HWND。
当前在取图、逻辑最小化查询或释放租约时观察，没有独立约 100ms 观察器；暂停库操作时恢复可能延后。
独立观察与对齐恢复判据是尚未实施的改进项，不作为当前已完成保证。
无法读取原 layered 属性时拒绝修改，外部属性所有权不明或恢复失败时保留结构化错误。
库使用私有窗口属性标记已观察的窗口生命周期，并核对 PID、线程及进程创建时间；
无法写入标记时拒绝声称身份已验证。窗口销毁后属性消失，旧租约禁止恢复到替换窗口。
这不协调其他进程或另一份独立加载的库，也不能排除两次采样间的全部外部竞争。

connect 成功后保留正式会话的独立首帧，首次 screencap 前复验身份、布局、几何和会话。
移动/缩放等变化会废弃首帧并重新采样；inactive/reconnect/destroy 清空暂存，已交付 FrameHandle 继续有效。
候选冷启动只有一个有效样本时按该次真实取样耗时排序；诊断记录样本数，不伪造稳定采样耗时。
固定方式不测速、不换方式。默认 auto 及前台候选仍可能激活目标。

### 显式 FramePool 缓存扩展

创建配置和采样信息须按本代大小初始化，保留字段为零。
先查询 MaaWSGetApiFeatures：MAA_WS_FEATURE_SAMPLE_INFO 表示有帧取样信息查询；
MAA_WS_FEATURE_FRAMEPOOL_CACHE 表示本构建支持显式 FramePool 缓存策略。
未编入 FramePool 或其他平台不报告缓存能力，拒绝策略，不能静默忽略。

```c
/* After checking ABI 4 and MAA_WS_FEATURE_FRAMEPOOL_CACHE, with a valid window target. */
options.policy.flags |= MAA_WS_POLICY_FRAMEPOOL_CACHE;
MaaWSManagerHandle manager = MaaWSManagerCreate(&options, &error);
MaaWSFrameSampleInfo sample = {0}; sample.struct_size = sizeof(sample);
/* frame has independent ownership, including after manager destruction. */
MaaWSFrameGetSampleInfo(frame, &sample);
```

策略创建后不可变。仅允许复用该后端/设备/捕获会话中已通过来源、布局、客户区及裁剪验证的完整帧，
仅无更新可回退；无有效首帧仍超时。权限、设备、来源、尺寸及会话失效不能以缓存掩盖。
FramePool 清除旧队列并有界等待。显式缓存会在到帧后于原工作线程重新采样并验证缓存；
请求与到帧交错时只接受同一已验证会话内的后续原生取样，防止延迟点击的更新被清队列丢失。
未启用策略时没有后台缓存刷新。

frame_id 是 Manager 的成功交付序号。sample_id 是后端成功取样序号，可在交付之间推进，
二者都不能证明像素变化。sampled_at_ns 与既有 timestamp_ns 是库侧开始取样的时间（在后端读取像素之前记录，
不含读回耗时，也不是系统或应用的合成时刻），复用时保持；delivered_at_ns 单独记录本次交付。时间来自单调时钟，不能当作 UTC 或游戏渲染时刻。
MAA_WS_SAMPLE_NEW/REUSED 标记当前交付路径，CONNECT_PENDING 可与其组合；
后台已取得的新样本随后通过无更新回退交付时标记 REUSED，其 sample_id 可以高于上次交付。
session_id 是后端内部的会话代次，不用于跨 Manager 比较。
自定义 provider 及尚未实现库侧取样信息的后端返回 UNKNOWN（取样序号/时间为零）；
CONNECT_PENDING 与交付时间仍可记录。元数据随独立帧保存。

ABI 4 的 `MaaWSFrameSampleInfo` 保留 `native_sampled_at_ns`（u64）、`native_clock`（u32，0 为未知、1 为 Windows QPC）和 `reserved`（u32，必须为零）。Windows FramePool 的 `SystemRelativeTime` 和 DXGI 的 `LastPresentTime` 归一化为单调 QPC 纳秒；零值、无效时间或仅指针更新时原生时间未知。其他后端及自定义来源的原生时间未知。缓存复用保留原样本的原生元数据。这不是应用渲染时间，也不证明内容发生变化；不能将它与库侧时间混为一谈。

采样结构 `protected_content_status` 为 0（未知）、1（系统未报告遮罩）或 2（系统报告遮罩），`reserved2` 必须为零。Windows 运行库声明 `MAA_WS_FEATURE_PROTECTED_CONTENT`（8192），表示 DXGI 支持报告，不表示每个后端都有报告。能力位缺失、未知编码、其他后端和自定义来源均按未知处理。

DXGI 只读取同一成功帧的 `ProtectedContentMaskedOut`。窗口 ROI 沿用整个输出的报告，不能定位遮罩。暂存和回放保留原值，新帧独立取值，原生时间未知不影响报告。0 和 1 都不能证明内容完整；2 不改变截图成败。不要根据像素颜色推断遮罩。

### 内嵌策略

`MaaWSCaptureOptions.policy` 是按值嵌入的 `MaaWSCapturePolicy`。清零即默认策略，无单独 `struct_size`。按 `DXGI_CACHE`、`STRICT_BACKGROUND`、
`FRAME_FRESHNESS`、`DEADLINES`、`CANCELLATION` 功能位判断能力。缺能力明确拒绝，不静默降级。

高级策略的 flags 为 `FRAMEPOOL_CACHE=1`、`DXGI_CACHE=2`、`STRICT_BACKGROUND=4`、
`FRESH_ONLY=8`、`DIAGNOSTICS=16`、`PIPEWIRE_CACHE=32`。Linux 正式构建在编入 PipeWire 后端（探测到 libpipewire-0.3 ≥ 1.1.0 与 libdrm 且未禁用）时报告 `MAA_WS_FEATURE_PIPEWIRE_CACHE`；未编入时不报告该能力位，请求 PipeWire 缓存返回 `UNSUPPORTED_OPTION`。新鲜度和时限字段单位为单调纳秒，零表示不设限。
所有配置创建后不可变。

- 编入 PipeWire 的 Linux 运行库报告 `MAA_WS_FEATURE_PIPEWIRE_CACHE`（4096），策略位 32 仅适用于 PipeWire 目标及匹配的方法。默认零策略既不留回放副本也不回放。连接无首帧时普通等待到期为 `TIMEOUT`；已连接后无更新同样返回 `TIMEOUT`，不因次数升级为失败。有效暂存首帧标为 `NEW | CONNECT_PENDING`，不是回放。
- 只有普通无更新到期才可考虑显式缓存；同会话、格式代次和来源路由必须仍然有效。回放标 `REUSED`，保留像素、`sample_id`、`session_id`、`timestamp_ns`、`sampled_at_ns`、原生时间及其时钟域（PipeWire 为 0/UNKNOWN），仅更新 `frame_id` 和 `delivered_at_ns`。候选违反新鲜度或年龄返回 `STALE_FRAME`；未启用缓存且没有新帧则为 `TIMEOUT`。取消、总期限、停用、断连、来源或格式失效均不回放。
- DXGI 缓存仅在 `DXGI_ERROR_WAIT_TIMEOUT` 的无更新路径复用；access lost、权限、设备、输出/布局/窗口裁剪变化均不能回退。全输出或窗口裁剪都保留原采样元数据及本会话来源。默认 DXGI 仍在无更新时超时。
- 严格后台在构造/试用之前过滤可能激活的 ScreenDC 与 DXGI 窗口方式，不通过“抢焦点再切回”实现。固定不合规方式明确失败；组合只在原授权集合中筛选。FramePool/PrintWindow 的最终最小化恢复使用不激活方式。同一输出的 DXGI 实例仍受系统 duplication 限制，不共享其他 Manager 的像素缓存。
- `MaaWSGetMethodBehavior` 独立报告 `NO_ACTIVATE`、`MAY_ACTIVATE`、`PSEUDO_MINIMIZE`、`COOPERATIVE_WAIT`、`UNCANCELLABLE_CALLS`。行为声明不代替编译可用性、来源范围或运行时连接验证；未知行为不是“不激活”承诺。当前严格后台只承诺本库不主动激活 Windows 目标，用户/目标自身的激活不在保证内。
- `fresh_only` 要求在当前调用开始后从后端重新取样，拒绝缓存重放及调用开始前的连接首帧。`max_sample_age_ns` 按原始库侧 `sampled_at_ns` 而非原生时间计算，过龄返回 `MAA_WS_STALE_FRAME`。自定义来源没有可认证的原生采样时间，创建时明确拒绝这些策略。新取样仍不证明像素变化；内容变化信息保持未知。
- `max_native_sample_age_ns` 非零时需要 `MAA_WS_FEATURE_NATIVE_SAMPLE_AGE`（16384）。该位是运行库能力，不保证每个方法和每个样本有证据。仅 Windows DXGI 整屏/窗口和已编入的 FramePool 可参与。合法混合方法集合只在授权范围内过滤；再与严格后台等约束求交，无合格方法返回 `UNSUPPORTED_OPTION`。显式指定未编译或范围不匹配的方法仍为 `METHOD_UNAVAILABLE`。自定义来源和其他平台不支持该策略。
- 原生年龄仅以同域 QPC 当前值和原始 `native_sampled_at_ns` 比较，等于上限仍有效。零值、未知域、未来时间、转换失败和超龄均不交付，候选不合格为 `STALE_FRAME`。暂存首帧若初检过期，或启用原生上限后在解绑期间过期，Manager 在同一操作、原期限和取消代次内最多重采一次。严格重采时，仅本次操作排除刚被拒绝的同一缓存样本（方法、会话和样本号均相同），不因尝试回放它而覆盖后端 `TIMEOUT`。其他合格缓存仍按授权判定，新样本仍过龄则返回 `STALE_FRAME`，不循环重试。只有已授权的缓存才能回放，后台更新及回放不得重置原生时间。有效重复的 FramePool 时间仍是无更新；DXGI 仅指针更新不能用鼠标时间兜底。
- 严格 FramePool 前台取图（含连接试用及前台接管的排队帧）遇到最多 5 ms 的 QPC 领先时，可在原操作内持有同一帧等待；后台缓存刷新不等待。每帧等待预算 5 ms，每次请求至多 1 ms，受剩余操作期限约束。可用预算不足一个 100 ns 定时器单位时只复查时钟，不再请求睡眠。前台新样本无论是否等待，都在读回前检查年龄；已到达的有效重复样本走无更新路径，若启用回放再按缓存原始时间检查年龄。严格前台与空闲刷新在同一把锁下完成发布校验后一起提交采样编号及去重水位，启用原生年龄上限时，空闲刷新不借用已绑定的前台期限或取消代次；原生上限为零时保留既有绑定操作的库侧年龄与新鲜度检查。空闲刷新走 FramePool 自身的发布路径，不从工作线程虚调用宿主派生类的 `screencap()`。后端采样成功不保证 Manager 最终交付，二者编号独立。定时器创建后及每轮主动等待前重新读取 QPC，不沿用创建或上次等待前的领先量。预算限制主动等待，不是调度延迟上界；唤醒或调度暂停后先检查中断和关闭；即使等待预算已用完，也只停止主动等待，仍须复查 QPC。此时样本时间仍未到则拒绝，已到达则按原上限判断。时间到达后按原时间戳核验上限，不能用等待结束时刻重新标记样本。超过 5 ms 的领先、时钟无效或倒退直接拒绝。
- 原生上限与库侧上限、`fresh_only` 分别判定并同时生效。在候选解绑及 Manager 交付提交点复验；不承诺返回后绑定复制、排队或展示时仍未过龄。取消和操作期限优先。原生时间也不等于应用渲染时间。
- `connect_timeout_ns`、`capture_timeout_ns` 及 `first_frame_timeout_ns` 从一次调用开始形成绝对截止时间。连接首帧期限覆盖全部试用与正式首帧验证，和总连接期限取更早者，不能每个候选重置。超过期限返回 `MAA_WS_DEADLINE_EXCEEDED`。

`MaaWSManagerGetCancellationHandle` 返回单独拥有的取消句柄。`MaaWSCancelRequest` 可在其他线程请求取消当前调用。
请求只针对首次观察到的活动调用：观察时空闲，或该调用在成功标记前已结束，均返回 false，不影响下一次操作。
返回 true 表示已标记该调用；如果交付已通过最后一次取消检查，仍可能成功。
操作被取消时返回 `MAA_WS_CANCELLED`，退出时清空待交付首帧、释放捕获资源并恢复租约；恢复失败仍保留其诊断。
已连接时，provider 自报 `MAA_WS_CANCELLED` 或 `MAA_WS_DEADLINE_EXCEEDED` 只表示当前帧失败，错误详情照常返回，不会仅凭错误码断开会话。实际取消或超过操作期限仍会停用会话。
管理器销毁后句柄仍可查询（返回 false），必须单独 `MaaWSCancelHandleDestroy`。
获取句柄/管理器调用由宿主串行执行，不得在活动调用期间并发销毁 Manager；原始 C 句柄销毁也不得和同句柄 request 并发。
绑定提供 `Cancellation` 的独立生命周期，Rust 可克隆并发送该信号到其他线程，Go/Python/C#/Java 同步句柄关闭与请求。
Node.js 同步 FFI 会占用事件循环，取消可从原生回调或支持的工作线程集成中请求，不承诺普通 JS 定时器能打断同步 FFI。

| 调用部分 | 取消/期限行为 |
| --- | --- |
| DXGI `AcquireNextFrame` | 最长 20ms 短轮询，共用该次总截止时间；默认原生无更新等待仍为 2 秒 |
| FramePool 新帧等待 | 2ms 轮询检查，总截止时间覆盖队列清理及重试 |
| 候选切换、首帧发布、缓存/首帧交付 | 在边界检查同一取消状态及截止时间，晚到结果拒绝交付 |
| 自定义 C provider：连接回调 → 取帧回调 | 启动取帧回调前检查取消和期限；若已取消或超时，跳过取帧与 `release_frame`，仍调用 `inactive` 回滚连接 |
| PrintWindow、GDI、Win32 身份/布局调用、设备初始化/映射、已进入的外部 provider 回调 | 不强制中断正在执行的调用；返回后拒绝晚到结果，再进行清理 |

这些是协作时限，不能宣称 PrintWindow 等调用具有硬中断上限；不终止线程，也不把测试父进程超时当作库取消能力。
退出与恢复可能需要额外时间，优先完成状态恢复。

DIAGNOSTICS 输出结构化文本事件：候选冷启动耗时/单样本/失败 stage 与原生码、策略拒绝原因、
缓存命中/失效原因、采样/会话/交付序号与库侧延迟。重复缓存和交付事件仅记录前 4 次及之后的 2 次幂计数；
日志接收器可关闭或接管日志。不记录图像或窗口标题。公开诊断查询 API 尚未实现。

```python
from maa_capture import CaptureOptions, CapturePolicy, Manager
manager = Manager(CaptureOptions(target=target, policy=CapturePolicy(
    framepool_cache=True, strict_background=True,
    max_sample_age_ns=5_000_000_000,
    connect_timeout_ns=5_000_000_000, capture_timeout_ns=500_000_000,
)))
signal = manager.cancellation_handle()  # 在宿主线程获取
# 另一个线程可 signal.request()；完成竞争以调用的实际返回结果为准。
signal.close()
manager.close()
```

六种绑定创建 Manager 时只传一个 `CaptureOptions`。目标必填，方法掩码默认 0，策略默认全零。FramePool 缓存只能在策略中开启。各语言写法见[绑定说明](../bindings/README.md)。

参考 [迁移表](API_MIGRATION.md)、[平台几何](SCREEN_CAPTURE.md) 和
[公开 C 头](../include/maa-capture/MaaWSCustomScreencap.h)。

## 头文件内联图像接口（C++ 辅助，非 C ABI）

`include/maa-capture/Image.hpp` 的 `mws::Image` 是随头文件内联的辅助接口，不属于公开 C ABI，
改动它不改变公开 C 导出名单。Windows FramePool 的裁剪证据随图像缓冲及配套头文件的 `clone()` 传播。
C++ 消费者须使用配套头文件和兼容的工具链、运行库及构建配置重新编译；与其他头文件混用的内联实现不保证传递证据。
跨模块使用时，在卸载参与创建、复制或持有图像的 DLL 前，先释放所有相关帧、图像和视图。
以下行为由 `tests/capture_contracts.cpp` 的回归约束：

- **所有权**：`Image::wrap`／`wrap_borrowed` 和 `roi` 视图不拥有外部内存，也不延长其寿命；
  调用方必须保证底层存储在最后一个视图销毁前一直有效。
- **可读范围**：`empty()` 按声明的行距和容量判断整幅图是否可读，不包括最后一行之后的填充。
  `rows`／`step` 等公开字段被改成超出实际存储时，`clone()`、`roi()` 等返回空图像而不是越界读取。
- **指针迭代**：`begin<T>()`／`end<T>()` 只在图像连续存储（`step == cols * channels`）且 `sizeof(T)`
  等于通道数时返回有效指针。带行距的 ROI 视图或类型不匹配时两者均返回 `nullptr`，
  必须改用 `at<T>(y, x)` 或按行指针访问。
- **填充**：`set_to` 只对不超过 4 通道的图像生效；通道数更多时不写入，图像保持原样。
- **复制**：`copy_to` 只复制双方行列和通道数的交集，不写入目标行内逻辑边界之外的字节；
  源和目标覆盖同一块存储时先对源做快照，结果与不重叠时相同。
- **颜色转换**：`cvt_color` 只对已声明的转换码和 `COLOR_NONE` 有定义。`COLOR_NONE` 表示无需转换，
  目标与源共享同一缓冲；其余未声明的取值把目标置为空图像，不会当作「无需转换」。

这些规则只覆盖通用 `Image` 接口，不代表各平台后端的采样路径已被逐一验证。
