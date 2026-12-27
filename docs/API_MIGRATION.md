# API 迁移

## 4.0.0：C ABI 3 → 4

4.0.0 按软件 MAJOR 发布，C ABI 4 为破坏性接口代际，不提供其他代际的兼容入口。原生库、SDK、六语言绑定须成套替换并重新编译。先查询 `MaaWSGetAbiVersion()`，仅接受 4；不能用软件版本判断布局。SOVERSION 为 4，CMake SDK 消费者使用 `find_package(maa-capture 4 CONFIG REQUIRED)`，C++ 消费者须成套重编译。

- 创建统一为 `MaaWSManagerCreate(&options, &error)`，不提供其他创建入口；公开 `MaaWS` 导出 25 个。配置清零，设置配置、目标及错误结构的 `struct_size`；`options.policy` 是按值嵌入的 48 字节策略，没有自己的尺寸头。C++ 使用 `options.policy.flags` 等同名字段。
- 六语言统一使用[单份 CaptureOptions](../bindings/README.md)；缓存开关位于策略内，Rust 将策略写入 `CaptureOptions.policy` 后调用 `Manager::new`。
- x64 配置 880 字节、采样结构 64 字节；其他尺寸必须拒绝。原生库、SDK 与绑定须成套升级，绑定在调用新签名前拒绝 ABI 不匹配的库。
- `MaaWSFrameSampleInfo` 尾部包含 `native_sampled_at_ns`（u64）、`native_clock`（u32：0 未知、1 Windows QPC）、`reserved`（u32，必须为零）、`protected_content_status`（独立三态）与 `reserved2`（必须为零）。Windows FramePool `SystemRelativeTime` 和 DXGI `LastPresentTime` 归一化为单调 QPC 纳秒；零、无效或仅指针更新时为未知。其他后端和自定义来源为未知，缓存保留原始元数据；PipeWire 没有时间戳变更。原生时间并非应用渲染或内容变化时间。库侧 `sampled_at_ns` / `timestamp_ns` 为后端读取前时间，`delivered_at_ns` 独立记录交付；`fresh_only` / `max_sample_age_ns` 按库侧时间语义工作。详见[集成契约](INTEGRATION.md)。
- `max_native_sample_age_ns` 与 `max_sample_age_ns` 分开，不得回退到库侧时间。非零值须先检查 `MAA_WS_FEATURE_NATIVE_SAMPLE_AGE`（16384）；没有该位的运行库不能使用该策略。Windows DXGI 整屏、窗口 ROI 和已编入的 FramePool 支持。若同时设置 `max_sample_age_ns` 或 `fresh_only`，必须分别满足；不要用交付时间重算原生年龄。

### Windows 原生年龄上限

严格 FramePool 前台请求可能因系统提供稍早可读的帧而额外等待，每帧预算 5 ms，不延长连接或取图期限。仅在原生时间到达后才允许交付；5 ms 不是年龄宽限。后台刷新与 DXGI 不等待。无需修改绑定配置。

`max_native_sample_age_ns=0` 不限制原生年龄。调用方应区分创建时没有合格方法的 `UNSUPPORTED_OPTION`、方法未编入的 `METHOD_UNAVAILABLE` 和取样证据不足或过龄的 `STALE_FRAME`。特别是 DXGI 仅指针更新可能没有桌面呈现时间；不能用鼠标时间补齐。`connect` 同样会验证首帧，过小的上限可能使连接失败。C++ 使用方须与新 SDK 一起重编。

### 受保护内容状态

`protected_content_status` 为独立三态：0 未知、1 系统未报告遮罩、2 系统报告遮罩。Windows DXGI 声明 `MAA_WS_FEATURE_PROTECTED_CONTENT`（8192），并按帧填充 `protected_content_status`。缺少能力位的运行库、其他后端及自定义来源按 UNKNOWN 处理。1 仅表示系统未报告遮罩，2 表示系统报告遮罩；窗口裁剪继承整个输出的报告，不表示窗口内一定有遮罩。不要把结构中有字段当作可用能力。详见[集成契约](INTEGRATION.md)。

### PipeWire（Linux 编入时）

Linux 正式 SDK 在探测到 libpipewire-0.3 ≥ 1.1.0 与 libdrm 时编入 PipeWire 后端；未编入的运行库请求 PipeWire 目标或 PipeWire 缓存会失败。

静态画面无新帧时返回 `MAA_WS_TIMEOUT`。调用方应处理超时并继续等待，或在可接受旧像素时先检查方法和 `MAA_WS_FEATURE_PIPEWIRE_CACHE`，再将 `MAA_WS_POLICY_PIPEWIRE_CACHE` 加到创建策略的 `flags`（Python：`CapturePolicy(pipewire_cache=True)`）。仅在运行时声明该能力位时开启，不要无条件打开。

显式缓存仍先等新帧，不限制连续回放次数。要限制旧帧年龄，请设置 `max_sample_age_ns`；`fresh_only` 禁止回放。`REUSED` 不代表新取样，不能用交付时间判断像素年龄。操作总期限先到或取消时仍应处理 `DEADLINE_EXCEEDED` 或 `CANCELLED`，而不是按普通静默重试。详见[集成契约](INTEGRATION.md)。

### PipeWire 停用（Linux 编入时）

C/C++ 与六语言绑定使用统一的停用接口和采样类型。停用结束当前会话；重复停用不重复释放，取图前必须重新连接。普通 daemon 同一 Manager 重连仍校验原来源，成功后 `session_id` 推进，不沿用上一会话的暂存帧或缓存。已交给调用方的独立帧仍可读。FD 授权是一次性的：停用后须用新授权创建新 Manager，原件由调用方管理，不应按进程级客户端是否消失判断流是否释放。Manager 操作仍须串行；跨线程中断使用取消句柄。清理失败后销毁并重建 Manager，不要重试旧授权。此停用行为独立于是否开启缓存。

## 3.0.0：SDK/绑定升级，C ABI 保持 2

3.0.0 按软件 MAJOR 发布；原 C ABI 2 的结构布局、旧入口与默认策略兼容。
CMake SDK 消费者改用 `find_package(maa-capture 3 CONFIG REQUIRED)`，C++ 全量重编译，
不要混用 2.x 头文件/对象与 3.x C++ 动态库。SONAME/install-name 仍为 2。

| 消费方 | 从 2.x 迁移 |
| --- | --- |
| C | 原入口继续可用；新功能先查 `MaaWSGetApiFeatures`，新增策略/采样结构零初始化并设置 `struct_size` |
| C++ | 基类/管理器/帧布局与可复制性改变，重编译 SDK 与扩展 provider；新增策略默认为关闭 |
| Rust | `CaptureFrame` 新增 `sample`；完整字面量需补字段，自定义 provider 优先使用 `CaptureFrame::provider` |
| Go | `CaptureFrame` 新增 `Sample`；更新无键字面量或改为具名字段，自定义 provider 可使用 `ProviderFrame` |
| C# | `Manager` 构造器新增可选参数，源代码默认调用继续可用，预编译消费者须重新编译 |
| Python/Node.js/Java | 默认构造路径继续可用；按需选择新增采样元数据、策略与取消句柄 |

六语言绑定可继续使用原始 ABI 2 库的默认路径；请求库不具备的新策略、行为查询或取消功能时明确拒绝。
采样信息在缺少能力位的运行库或自定义 provider 上可能未知，不得用交付序号或新样本标记推断内容变化。
独立取消信号可跨线程请求；Manager 及 provider 操作仍由单一宿主串行调用。
策略、期限与非协作系统调用限制见 [集成契约](INTEGRATION.md)。

伪最小化恢复在取图、逻辑最小化查询或释放租约时协调，没有独立约 100ms 轮询器；取消最小化意图的判据使用本库恢复后的前台快照与输入时间，不仅检查前台 HWND。暂停库操作期间，外部激活后的样式恢复可能延后；判据不要求必须有新输入。

## 2.0.0：ABI 1 → 2

2.0.0 是 ABI 1 → 2 的破坏性升级。ABI 代际固定为 2，不支持加载旧库后继续使用新签名。
Windows DLL、SDK、语言绑定必须成套升级，C/C++ 消费者必须重新编译。
CMake 使用 `find_package(maa-capture 2 CONFIG REQUIRED)`；
支持 SONAME/install-name 的平台使用库代际 2。

| ABI 1 入口/行为 | ABI 2 替代 |
|---|---|
| Manager(hwnd, methods) / 空 hwnd 推断整屏 | Manager(target=MonitorTarget/WindowTarget/...) |
| monitor_count/info 逐项系统枚举 | 独立不可变 MonitorSnapshot / monitors() |
| set_monitor_index | 从快照读取 monitor_key，创建 monitor 目标 |
| set_pipewire_target / set_wlr_socket | PipeWireTarget / WlrTarget，创建时一次配置 |
| set_builtin_methods / 默认 ALL | CaptureOptions.methods，0 表示范围内自动选择 |
| ImageBuffer.Info / 暂存像素指针 | CaptureFrame；C 用 FrameGetImage/GetInfo/Destroy |
| 旧自定义 ImageBuffer 回调 | FrameInput + 来源/几何/长度 + release_frame |
| 独立 CustomScreencap C 句柄 | CustomTarget 管理器并注册 provider |
| set_dll_path / dll_path | set_lib_path / lib_path |
| point 尺寸窗口默认输出 | 原生像素；无法表达的几何返回 UNSUPPORTED_GEOMETRY |
| 索引错误时主屏回退 | TARGET_NOT_FOUND / TARGET_AMBIGUOUS / SOURCE_MISMATCH |

C 新结构必须零初始化并设置 struct_size，reserved 必须为零。
字符串固定容量 UTF-8、含结尾 NUL；不能截断设备 key。
MaaWSManagerCreate 接收 CaptureOptions 指针及错误输出；
MaaWSManagerScreencap 输出独立帧句柄，失败会将输出置空。
每个成功帧都必须单独 Destroy，下一帧或 ManagerDestroy 不使旧帧失效。

回调表在注册时复制，注册后的函数地址和 context 由宿主持有至管理器销毁。
每次调用 screencap 后（包括失败）都会调用可选 release_frame；
数据必须保持可读直到该回调。管理器在此之前复制数据。
connect 可选；inactive 用于恢复临时状态。错误/来源不匹配的像素不会发布。

本库不管理 Qt 映射、窗口随程序选屏、应用配置或 Portal 授权。
布局核验是前后采样一致性检查，不是操作系统原子桌面事务。
