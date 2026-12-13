# 语言绑定支持范围（ABI 2）

所有绑定均已改为显式目标和独立帧；没有 ABI 1 回退或旧签名路径。

| 绑定 | 声明的运行平台 | 已封装接口 |
|---|---|---|
| Python | Windows x64 / Linux x64 / macOS ARM64 | 全部公共查询、类型化目标、帧、错误、回调和生命周期 |
| C++ | 跟随原生 SDK | 快照、能力、目标、帧、继承接口、错误和 RAII |
| Node.js | Windows x64 | 目标、回调、帧复制、错误、close；koffi |
| C# | Windows x64 | 目标、回调、帧复制、错误、IDisposable |
| Java | Windows x64 | 目标、回调、帧复制、错误、AutoCloseable；JNA |
| Go | Windows x64 | 目标、帧复制、错误、Close；自定义回调要求 cgo |
| Rust | Windows x64 | 目标、帧复制、错误、自定义回调、Drop |

其余五语言的完整显示器快照/运行时辅助封装尚未补齐；不能把语法检查当作跨平台原生验收。
可从 C/Python 获取 monitor key 后传给这些绑定的显式 monitor 目标。
结构声明由 `scripts/generate-ffi.py` 从 C 头生成，修改契约后重新生成并检查。

未发布扩展：六语言绑定支持显式 FramePool 缓存策略及独立帧采样信息，先探测功能位再解析新符号。
旧 ABI 2 库的默认路径仍可用，采样信息为未知；请求缓存明确失败。开关与标记语义见
[集成契约](../docs/INTEGRATION.md)。C++ SDK 的类布局变化要求成套重编译，旧 C 结构布局不变。
六语言还提供独立高级策略、行为查询与取消句柄；旧库缺少这些功能时明确拒绝。
取消句柄独立于 Manager，须按对应绑定的 close/Dispose/AutoCloseable/Drop 契约释放。

### 自定义 provider 的生命周期和错误

Manager 持有注册成功的回调直至关闭；注册失败不会替换已注册的 provider。
各 Manager 的回调像素缓冲互相独立，绑定从原生帧复制像素后再交付宿主。
同一个 Manager 必须串行使用，不得在回调内重入它的方法；需要取消时使用独立取消句柄。

原生 `last_error`／`LastError` 等接口仍报告原生错误。下列接口可另取本次操作的原始宿主异常或 panic 值（含阶段），捕获失败和随后的停用失败可同时报告：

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

ABI 查询必须先于任何新签名调用。C++ 和 C 示例先检查 `MaaWSGetAbiVersion()==2`。
重新编译是强制要求；本轮没有历史结构布局兼容承诺。
