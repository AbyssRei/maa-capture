# 语言绑定支持范围（ABI 4）

所有绑定均使用显式目标和独立帧；只接受 ABI 4，在调用新签名前拒绝其他代际。

| 绑定 | 声明的运行平台 | 已封装接口 |
|---|---|---|
| Python | Windows x64 / Linux x64 / macOS ARM64 | 全部公共查询、类型化目标、帧、错误、回调和生命周期 |
| C++ | 跟随原生 SDK | 快照、能力、目标、帧、继承接口、错误和 RAII |
| Node.js | Windows x64 | 目标、回调、帧复制、错误、close；koffi |
| C# | Windows x64 | 目标、回调、帧复制、错误、IDisposable |
| Java | Windows x64 | 目标、回调、帧复制、错误、AutoCloseable；JNA |
| Go | Windows x64 | 目标、帧复制、错误、Close；自定义回调要求 cgo |
| Rust | Windows x64 | 目标、帧复制、错误、自定义回调、Drop |

其余五语言不提供完整显示器快照/运行时辅助封装；语法检查不等于跨平台原生验收。
可从 C/Python 获取 monitor key 后传给这些绑定的显式 monitor 目标。
结构声明由 `scripts/generate-ffi.py` 从 C 头生成，修改契约后重新生成并检查。

创建 Manager 时只传一份 `CaptureOptions`。下表中的 `target` 为已构造的目标；省略方法和策略时使用自动选择和全零策略。缓存开关只属于 `policy`，顶层缓存参数会被拒绝。

| 绑定 | 默认配置 |
| --- | --- |
| Python | `Manager(CaptureOptions(target=target))` |
| Node.js / TypeScript | `new Manager({target})` |
| C# | `new Manager(new CaptureOptions(target))` |
| Java | `new MaaCapture.Manager(new MaaCapture.CaptureOptions(target))` |
| Rust | `Manager::new(CaptureOptions::new(target))?` |
| Go | `NewManager(CaptureOptions{Target: target})` |

六语言绑定统一通过 `MaaWSManagerCreate` 传递嵌入配置的策略，不提供其他创建入口或独立高级策略结构。FramePool/DXGI 帧保留原生时间；Windows DXGI 按帧报告整个输出的遮罩状态（0 未知、1 系统未报告遮罩、2 系统报告遮罩），窗口 ROI 不定位遮罩。其他后端、自定义来源、缺少能力位 8192 或未知编码均按未知处理。

库侧年龄与严格原生采样年龄是两个独立的纳秒上限，0 不限制；同时设置时必须同时满足。严格原生年龄要求运行库声明功能位 16384，并使用可信的 FramePool 或 DXGI 原生时间，不退回库侧时间。缺位时绑定拒绝非零请求。有能力位时，原生创建对自定义 provider 或授权方法均无可信时间的请求返回 `UNSUPPORTED_OPTION`（3）；显式指定未知、未编入（例如 FramePool OFF 时指定 FramePool）或超出目标范围的方法则返回 `METHOD_UNAVAILABLE`（4）。各绑定沿用已有的创建错误接口，可能在调用原生前拒绝配置。`fresh_only` 和缓存策略不放宽年龄检查。

Linux 正式 SDK 在编译期探测到 libpipewire-0.3 ≥ 1.1.0 与 libdrm 时编入 PipeWire 后端，报告 `MAA_WS_FEATURE_PIPEWIRE_CACHE`（4096）与 PipeWire 方法，支持默认严格等待及显式缓存；未编入时不报告并拒绝 PipeWire 目标与缓存。Python 可在编入 PipeWire 的 Linux 运行库上使用 `PipeWireTarget` 和 `pipewire_cache`；其余五种绑定的支持范围为 Windows x64，不提供 PipeWire 目标，不将策略字段视为 Linux 支持。参见[集成契约](../docs/INTEGRATION.md)。
取消句柄独立于 Manager，须按对应绑定的 close/Dispose/AutoCloseable/Drop 契约释放。

### 自定义 provider 的生命周期和错误

Manager 持有注册成功的回调直至关闭；注册失败不会替换已注册的 provider。
各 Manager 的回调像素缓冲互相独立，绑定从原生帧复制像素后再交付宿主。
同一个 Manager 必须串行使用，不得在回调内重入它的方法；需要取消时使用独立取消句柄。

原生 `last_error`／`LastError` 等接口报告原生错误。下列接口可另取本次操作的原始宿主异常或 panic 值（含阶段），捕获失败和随后的停用失败可同时报告：

| 绑定 | 回调诊断 |
|---|---|
| Python | `last_callback_errors()`；通常返回失败并记录日志。`KeyboardInterrupt`、`SystemExit` 等在原生调用及清理返回后重抛，析构不会重抛。可在取帧回调中以 `CaptureException(CaptureError(...))` 提供结构化原生错误。 |
| Node.js | `lastCallbackErrors()`；初次注销失败时继续尝试其余句柄，保留失败句柄供 `close()` 重试。注册抛出的原始异常不会被注销错误覆盖。 |
| C# | `LastCallbackErrors()`，保留 `Exception` 对象。 |
| Rust | `last_callback_errors()`，借用诊断列表，可用 `downcast_ref` 检查原始 panic payload；只适用于 panic unwind，不适用于 `panic=abort`。 |
| Java | `lastCallbackErrors()`，保留 `Throwable` 对象。 |
| Go | `CallbackErrors()`，保留 recover 得到的值；注册被原生拒绝时 `RegistrationError.Native` 提供原始错误结构。自定义回调需要 cgo。 |

诊断于下一次 connect、screencap、inactive 或第一次 close/Dispose 时重置；读取不会清除它，重复关闭不会清除第一次关闭的诊断。Node.js 注销失败会额外报告 `unregister` 阶段。记录停用回调异常不改变原生 `inactive` 或重连语义，不代表 provider 自己的清理成功。

最小运行样例：Node.js `test.js`、C# `test/`、Java `Sample.java`、
Go `test/`、Rust `examples/demo.rs`，全部测试自定义来源的创建/取帧/关闭。
先构建原生库并把 DLL 目录加入 PATH。Go/Node 支持 `MAA_WS_LIB`；
Rust 链接时把 import library 目录加入 LIB，Java 可通过 jna.library.path 指定目录。

ABI 查询必须先于任何新签名调用；调用方应检查 `MaaWSGetAbiVersion()==4`。
重新编译是强制要求；不提供跨结构布局兼容承诺。
