# WGC `GraphicsCaptureItem.Closed`：微软一手资料

## 文档明确规定

- [`GraphicsCaptureItem.Closed`](https://learn.microsoft.com/en-us/uwp/api/windows.graphics.capture.graphicscaptureitem.closed?view=winrt-26100) 定义为捕获目标关闭时触发。文档特别说明：应用可能无缝替换目标窗口，导致捕获结束并触发事件，即使用户看起来窗口没有关闭。因此它表示**捕获项的目标生命周期**，不能简单等同于“应用退出”或“视觉上窗口消失”。
- [`DestroyWindow`](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-destroywindow) 销毁指定窗口，发送 `WM_DESTROY`、`WM_NCDESTROY`；只有创建该窗口的线程能调用它来销毁该窗口，成功返回非零。该页面和 `Closed` 页面均未规定两者的回调时序、同步性、超时或事件恰好一次等细节。**推断**：成功销毁被捕获的实际 HWND 符合目标关闭的描述，但不能仅凭这两页断言 `DestroyWindow` 返回前回调已送达，或所有线程配置下必然及时送达。
- [`IGraphicsCaptureItemInterop::CreateForWindow`](https://learn.microsoft.com/en-us/windows/win32/api/windows.graphics.capture.interop/nf-windows-graphics-capture-interop-igraphicscaptureiteminterop-createforwindow) 以 HWND 指定单个窗口，返回 `HRESULT` 和捕获项；最低客户端版本为 Windows 10 1903（18362），比 [`GraphicsCaptureItem` 本身](https://learn.microsoft.com/en-us/uwp/api/windows.graphics.capture.graphicscaptureitem?view=winrt-26100)的 1803 要晚。调用方应检查 `HRESULT`。该页没有保证任意 HWND 均可捕获，也没有给出子窗口、隐藏窗口、销毁竞争或具体错误码的完整规则；不要自行将这些情况一概判为支持或不支持。目标窗口被替换时，新 HWND 不会因旧项仍存在而自动成为该项的目标，这是上述单目标定义与 `Closed` 替换说明的**推断**。

## 两种事件的线程要求：不能混为一谈

- 官方 [`CreateFreeThreaded`](https://learn.microsoft.com/en-us/uwp/api/windows.graphics.capture.direct3d11captureframepool.createfreethreaded?view=winrt-22621) 文档明确：移除**帧池**对 `DispatcherQueue` 的依赖，`FrameArrived` 在帧池内部工作线程触发；该方法自 1809（17763）提供。这不是关于 `GraphicsCaptureItem.Closed` 的承诺。
- 微软成员 robmikh 在 [Win32CaptureSample issue #17](https://github.com/robmikh/Win32CaptureSample/issues/17) 中直接说明：创建 `GraphicsCaptureItem` 的线程需要 `DispatcherQueue` 并泵消息，才能收到 `Closed`，不需要创建窗口。报告者原本 `CreateFreeThreaded` 下能收到帧但收不到关闭事件；后来在专用线程创建队列、泵消息并在该线程创建项后报告两种事件均可收到。该 issue 是微软成员的具体技术说明及报告者观察，**不是 API 参考页中的正式时序保证**；其中没有给出成功调用 `DestroyWindow` 的具体代码，也不能证明所有系统版本及窗口类型都相同。
- 同一 issue 建议 `DispatcherQueueController::CreateOnDedicatedThread`，在其队列上创建捕获项，并用 `ShutdownQueueAsync` 关闭；跨线程回调需自行处理。Win32 官方 [`CreateDispatcherQueueController`](https://learn.microsoft.com/en-us/windows/win32/api/dispatcherqueue/nf-dispatcherqueue-createdispatcherqueuecontroller) 文档确认：当前线程队列须自行泵消息，关闭时继续泵直至异步关闭完成；专用线程队列自带事件循环，也须显式关闭。应使用 `Windows.System` 队列，勿与 Windows App SDK 的 `Microsoft.UI.Dispatching` 队列混淆（见 [DispatcherQueue 文档](https://learn.microsoft.com/en-us/windows/apps/develop/dispatcherqueue)）。
- [`GraphicsCaptureItem` 元数据](https://learn.microsoft.com/en-us/uwp/api/windows.graphics.capture.graphicscaptureitem?view=winrt-26100) 标注 `ThreadingModel.Both`、`MarshalingType.Agile`。这不是 `Closed` 无需 dispatcher 或在哪个线程回调的保证。上述 issue 强调的是**项创建线程的队列和消息泵**，不是证明仅 STA 可行、MTA 必然不可行，也不是证明切换 STA 本身即可解决；本次未找到针对 `Closed` 的正式 STA/MTA 对照保证。若需比较，应分别控制 apartment、队列、泵及项创建线程。

## 样例归属和证据边界

- [Win32CaptureSample README](https://github.com/robmikh/Win32CaptureSample/blob/main/README.md) 区分普通 `Create`（创建线程需有 dispatcher 并泵消息，帧回调在该线程）与 `CreateFreeThreaded`（帧回调在内部线程）。该仓库属于个人账号 `robmikh`，不应称作微软组织拥有的仓库；[微软组织仓库 issue #46](https://github.com/microsoft/Windows.UI.Composition-Win32-Samples/issues/46) 中微软成员引用了它。
- 微软组织自己的 [ScreenCaptureforHWND `SimpleCapture.cpp`](https://github.com/microsoft/Windows.UI.Composition-Win32-Samples/blob/master/cpp/ScreenCaptureforHWND/ScreenCaptureforHWND/SimpleCapture.cpp) 使用帧池 `Create` 和 `FrameArrived`，没有注册捕获项 `Closed`；它能佐证帧池用法，但不能证明 `Closed` 的投递方式。
- 微软组织仓库 [issue #138](https://github.com/microsoft/Windows.UI.Composition-Win32-Samples/issues/138) 的报告代码注册了 `Closed`，但讨论的是 `GraphicsCaptureSession::Close()` 偶发等待；微软成员分析了服务端和 COM 响应，未确认 `Closed` 导致问题或给出修复，不能当作销毁窗口后事件投递的证据。

以上仅为来源研究，未作运行时验证；`Closed` 未送达的具体原因仍需结合创建线程、消息泵、捕获项生命周期和实际销毁结果独立验证。
