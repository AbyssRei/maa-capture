# Windows 后端同输入双边差分

本库固定 `2c526e207b4787ac54dcccbe3f62bb8a2936df22`，MaaFramework 固定 `86853d162fe581611432f63087b0a432898bb95b`；本轮查询 `main` 仍为该 SHA。沿用[函数与分支审阅](UPSTREAM_BRANCH_REVIEW.md)和[覆盖缺口](UPSTREAM_COVERAGE_GAPS.md)的证据分层；这次补 G05/G06 中的读回及失败出口，并重新执行若干既有的 Windows 对照，不改变运行时代码。

[新读回探针](audit/windows_readback_differential.cpp) 对每个输入分别构建两份状态，给上游与本库相同的像素、HRESULT、几何、时间戳和事件。断言两边各自的结果、像素、结构化错误、资源调用次序和是否一致。DXGI 执行两边原始 `screencap_impl` 与 `init_texture`；FramePool 执行两边从 `frame.Surface()` 到返回的原始代码段，不含 WinRT 会话初始化/排队。所有真实桌面/COM API、纹理和图像依赖按探针替换；上游 `cv::Mat`/转换使用审计替身。探针不获取实际桌面像素，也不改变窗口。

## 22 个读回差分场景

| 后端 / 相同输入 | 上游观察 | 本库观察 | 建议 |
| --- | --- | --- | --- |
| DXGI：`3×2` BGRA，16 字节原生行距 | 交付两行正确像素，解除映射及释放资源各一次。 | 相同。 | 保留按行距复制的对照。 |
| DXGI：模拟 `Unmap` 时覆盖 backing storage | 返回视图的首像素已成 `[222,222,222,222]`。 | 返回副本仍为 `[9,27,81,255]`。 | 保留解除映射前复制。这里只覆盖仍有效的合成数组，没有读取真实已解除映射的地址。 |
| DXGI：`AcquireNextFrame` 返回 `E_FAIL` | 取帧失败，未调用 `ReleaseFrame`。 | 同样失败，额外保留 `CAPTURE_FAILED` 和 `E_FAIL`。 | 保留原生错误。 |
| DXGI：`AcquireNextFrame` 返回 `ACCESS_LOST` | 不交付，清理 duplication／staging 的条件路径；无 `ReleaseFrame`。 | 不交付并调用完整 `uninit` 路径；无 `ReleaseFrame`，保留 `ACCESS_LOST` 原因。 | 保留会话失效；本轮 `uninit` 是替身，实际清理范围另见 W23 的既有双边探针。 |
| DXGI：取帧后 `QueryInterface` 返回 `E_NOINTERFACE` | 失败，释放 frame 和 desktop resource，未释放不存在的 texture。 | 同一资源顺序；此内层分支未设置结构化错误。 | 保留配平，补原生错误。 |
| DXGI：取帧后 `CreateTexture2D` 返回 `E_OUTOFMEMORY` | 失败，按 texture → frame → resource 释放，没有进入 Map。 | 相同；`init_texture` 只日志，不设置结构化错误。 | 保留配平，补首要错误；这次运行了真实 `init_texture` 分支。 |
| DXGI：Map 返回 `E_ACCESSDENIED` | 失败，按 texture → frame → resource 释放，不调用 Unmap。 | 同一释放顺序，额外保留 `CAPTURE_FAILED`／HRESULT。 | 保留诊断与顺序。 |
| DXGI：Acquire 成功后安排取消 | 该层无取消接口，仍执行 Map 并交付。 | 不 Map，不交付，`CANCELLED`，释放 frame 和 desktop resource。 | 保留协作取消，不把上游无同构取消字段当作上游回归。 |
| FramePool：带填充 BGRA 且 `Unmap` 覆盖 backing storage | 两行裁剪后的 BGR 正确，返回帧不受覆盖影响。 | 相同。 | 保留两个后端都在映射有效期内转换的对照。 |
| FramePool：原生时间戳等于上一帧 | 继续读回并交付。 | 在拿 texture 前报 `TIMEOUT`。 | 明确重复时间的退化策略，不据此假设真实系统必然重复。 |
| FramePool：内容为 `3×2`，纹理宽度为 2 | 仍交付与裁剪相符的 `2×2`；未核对纹理与内容的整体一致性。 | 报 `UNSUPPORTED_GEOMETRY`、请求拆除会话，拒绝 Map。 | 保留失效保护；并不证明真实系统会给出该组合。 |
| FramePool：空 surface | 两边无返回帧、未 Map、未取得 texture。 | 同样失败，内层未设置具体错误。 | 保留拒绝，补失败阶段。 |
| FramePool：surface 不可转成 DXGI access | 失败，未读回。 | 相同，内层无结构化原因。 | 补诊断。 |
| FramePool：GetInterface 返回 `E_NOINTERFACE` | 失败，未读回。 | 同样失败，保留 `CAPTURE_FAILED` 和 HRESULT。 | 保留原生错误。 |
| FramePool：staging 准备失败（`init_texture` 替身） | 释放原 texture，未 Map。 | 相同。 | 后续补真实 FramePool staging 创建和异常。 |
| FramePool：Map 返回 `E_ACCESSDENIED` | 释放 texture，不 Unmap。 | 同一资源顺序，保留 `CAPTURE_FAILED` 和 HRESULT。 | 保留本库诊断。 |
| FramePool：Map 成功后客户区查询失败 | 失败，先 Unmap 再释放 texture。 | 相同，未设置专用几何错误。 | 保留配平，补查询失败诊断。 |
| FramePool：Map 成功后 `ClientToScreen` 失败 | 失败，先 Unmap 再释放 texture。 | 相同。 | 保留配平。 |
| FramePool：DWM 边界查询失败、`GetWindowRect` 成功 | 用 fallback 矩形交付正确 BGR。 | 相同。 | 保留回退，但另验混合 DPI 与边框语义。 |
| FramePool：DWM 与 `GetWindowRect` 都失败 | 不交付，先 Unmap 后释放 texture。 | 相同；内层未保留两个查询原因。 | 保留拒绝，补错误因果。 |
| FramePool：裁剪左边界 `-1` | 把起点钳到 0 并交付。 | 报 `UNSUPPORTED_GEOMETRY`，仍正常清理。 | 默认保留严格拒绝；任何截断兼容模式应披露实际范围。 |
| FramePool：裁剪右侧越界 | 将起点从 2 左移到 1 并交付，首个 B 通道值为 10。 | 报几何错误并正常清理。 | 不得把移位后的像素当完整目标。 |

汇总：**11 项观测一致、11 项有差异**。其中包含纯错误诊断差异，不能将 11 项都叫做像素差异或回归。未在这一探针直接观察 C ABI 的 DXGI 窗口 ROI；其可读行间跨度仍是 [W31](UPSTREAM_DIFFERENCE_AUDIT.md#二windows-内容窗口状态与-dxgi) 的独立优先项。

## 重跑的其他关键分支

- [FramePool 清队列](audit/framepool_drain.cpp)：连续 0 或 15 次旧帧后出现新帧，两边成功；16/17 次时，本库关闭会话并失败，上游继续排空并成功。不是 16 帧同时驻留在真实池的验证。
- [FramePool 失效和回放](audit/framepool_resize_cache.cpp)：模拟 `100×80` 重建为 `120×90` 后无帧，上游仍回放 `100×80`，本库超时且旧代缓存失效；另对比普通无更新、关闭、设备丢失及两者同现。本库分流错误，原始上游无帧段直接回放其缓存；关闭/移除在本轮是注入状态。
- [GDI 与 ScreenDC](audit/gdi_partial.cpp)、[PrintWindow](audit/printwindow_partial.cpp)：零读两边失败、完整读两边成功；一行短读上游仍成功，本库拒绝。另重跑对本库解除位图选中失败的注入：仍读取并尝试删除选中的模拟对象。GDI/ScreenDC 的受控 24 位例子仍显示上游直读布局与本库 32-bit DIB 标准化不同；PrintWindow 上游的弹窗成功/回退由受控窗口/像素替身驱动。

## 位图解除选中修复（后续工作树）

上面的短读探针保留固定版本的历史结果。后续工作树已统一让 GDI、ScreenDC、PrintWindow 在解除选中失败时中止读回，不交付帧，并保留该步骤的结构化错误。清理会再次尝试恢复之前选中的对象；仍失败时先销毁内存 DC。若销毁也失败，不删除仍可能被选中的位图，且不覆盖首要错误。回归 `windows_bitmap_readback` 在正常 Windows 构建下执行三个后端，仅替换 Win32 调用，覆盖成功、短读、解除选中失败及清理失败，不读取桌面。

## DXGI 原生错误归因修复（后续工作树）

工作树在创建工厂／设备、枚举输出、读取输出描述、查询 COM 接口及创建 staging 纹理失败时，保留具体调用和原始 HRESULT。枚举正常结束且确认没有匹配输出才报目标缺失；读取描述失败时继续查找，若枚举正常结束仍没有匹配输出，则保留首个描述错误。预热只重试成功取得的空白图像，取帧或读回失败立即返回，不把原始故障误当作空白帧继续取帧。

窗口裁剪层也已补齐错误归因：直接传递底层取帧错误，保留 `GetClientRect`／`ClientToScreen` 提供的 Win32 错误，以及裁剪阶段 `IDXGIOutput1::GetDesc` 的 HRESULT。调用失败但没有提供原生错误时，不借用旧的 last-error。空矩形和越界裁剪报告 `UNSUPPORTED_GEOMETRY`；先用 64 位坐标检查边界，再转换成 ROI。正常的负坐标副屏仍按相对输出坐标裁剪；行距和所有权在下节单独修复。

[DXGI 回归](../tests/windows_dxgi_errors.cpp)执行实际后端取图入口，以替身提供 DXGI/D3D 和 Win32 返回值，不访问桌面。覆盖 16 个整屏场景和 12 个窗口场景，包括原生错误、几何错误、成功裁剪、取帧次数与资源归还。工作树 Windows 原生测试 4/4 通过；未验证真实驱动的设备移除或恢复。

## DXGI 窗口 ROI 行距修复（后续工作树）

[W31](UPSTREAM_DIFFERENCE_AUDIT.md#二windows-内容窗口状态与-dxgi) 修复前仍可复现：真实 DXGI 读回与窗口裁剪代码处理合成 `4×2` BGRA（GPU `RowPitch=20`），取负坐标输出上横向偏移一像素的 `2×2` 窗口。`MaaWSFrameGetImage` 报 `step=12`、`data_size=18`；多出的 6 字节匹配窗口第一行右侧及第二行左侧的两个像素，不是 GPU 填充。修复前，连接首帧和超时回放已经紧凑复制，问题在普通新帧；上游底层窗口 DXGI 同样返回共享整屏 `cv::Mat` 的 ROI，但不应与上游 Controller 的公开缓存路径混为一谈。

现在 DXGI 窗口后端返回独立的紧凑裁剪，C++、C ABI 和按视图跨度复制的绑定均从这一缓冲读图。未截短 `data_size`，也未改变通用 ROI 视图、C ABI、整屏 DXGI 或缓存策略。底层仍读回整屏，窗口矩形内若有遮挡仍是可见桌面内容；本修复只消除行间的窗口外像素。

[默认 DXGI 回归](../tests/windows_dxgi_errors.cpp)先确认旧代码报 `step=12`、`data_size=18` 并失败，再验证修复后 `step=6`、`data_size=12`、逐字节等于预期窗口像素。非桌面 Windows 回归 5/5 通过，DXGI 回归连续 5 次通过，固定历史差分 5/5 通过。这一阶段没读真实桌面，也未重跑六语言绑定。

后续[自建窗口回归](../tests/windows_dxgi_window_roi.cpp)使用真实 DXGI 和公开 C Manager API 检查连接首帧（`NEW|CONNECT_PENDING`）及重绘后的普通新帧（`NEW`）：`100×80`、`step=300`、`data_size=24000`，每个像素均为预计的目标色，没有邻接绿色窗口内容。实际源窗口静止后，整个输出仍不断提供更新；两次尝试（含每轮等待 500 ms）没有自然超时，未验证自然回放。另用真实 DXGI 窗口帧作缓存种子，只注入取图超时，执行生产回放并检查公开 C 视图：`REUSED` 与原帧采样 ID、会话 ID、采样时间相同，所有字节仍属于目标。该桌面回归连续 5 次通过；未保存截图。启用 `MWS_BUILD_DESKTOP_TESTS=ON` 并构建 `maa_capture_dxgi_window_roi` 后可单独运行 `ctest -C Release -R '^windows_dxgi_window_roi$' -V`；可执行文件的 `--natural-replay` 单独尝试真实超时，未观察到回放时退出 77。

六语言端到端复查：以[同一对自建窗口](audit/roi_dxgi_window.cpp)为输入，逐一启动 Python、Node.js、C#、Rust、Java、Go 消费进程，均加载同一修复后的 Windows x64 Release DLL（Go 无 cgo）。目标为纯红，邻窗为绿色；仅重绘邻窗的一小块来产生 DXGI 更新，避免污染全量像素断言。三轮共 18/18 通过。每次在 Manager 和原生帧释放后检查绑定持有的数据：连接首帧和后续 `NEW` 均是 `100×80×3`、`step=300`、24,000 字节，逐字节匹配红色目标；来源 HWND、PID、采样标记和同会话递增编号均正确。本轮没有保存截图，也未测试绑定的自然超时回放或跨平台安装包。

复跑可用 [run_roi_bindings.py](audit/run_roi_bindings.py) 启停 `--serve` 测试窗口并串行运行六种探针（`--repeat 3`）；用 `--help` 查看 DLL、fixture、Node 依赖、Java 类/JNA 和各已编译消费者的输入。编译命令见[历史审计的绑定复现说明](UPSTREAM_DIFFERENCE_AUDIT.md#复现-windows-审计实验)；当前绑定探针断言紧凑像素，不再要求复现旧的窗外字节。

## FramePool 错误归因修复（后续工作树）

初始化和读回失败分别标明具体调用，并保留系统返回的 HRESULT 或 Win32 错误；空 surface／texture 和无效映射不再走通用失败或空帧路径。初始化和尺寸变化后的重建若失败，会清理部分资源且不覆盖首要错误。裁剪和发布前校验共用 DWM 边界查询：`GetWindowRect` 回退成功时正常继续；两次都失败时，消息记录两次查询，结构化原生码优先保留实际的回退 Win32 错误，没有该错误时保留 DWM HRESULT。无效尺寸和越界报告 `UNSUPPORTED_GEOMETRY`，不回放缓存来掩盖故障。公开 C ABI 未变。

[FramePool 回归](../tests/windows_framepool_errors.cpp)编译工作树的实际取图和 staging 代码，用合成 WinRT/D3D/Win32 输入验证 20 个读回、几何、原生失败及成功对照，覆盖 `last_error()` 和 Map/Unmap 配平。该回归在启用 FramePool 且有 Python 3 时构建。启用 FramePool 的 Windows 原生测试 5/5 通过，禁用时 4/4；固定历史对照重跑 5/5 通过。

## FramePool 初始化与关闭回归（后续工作树）

同一回归加入 12 个初始化故障和 3 个生命周期场景。运行生产 worker 线程、初始化、清理和待交付校验逻辑，只替换系统 API 和基类的窗口／来源校验；不创建真实桌面会话，也不运行系统的授权或事件调度。

- 从 `RoInitialize`、DPI 和设备创建，到 capture item、`Closed`／`FrameArrived` 注册、session 和 `StartCapture` 的注入失败，均验证了错误归因、资源配平和下一次取图成功。注册失败不会撤销未成功注册的事件。`StartCapture` 和两处 `Close()` 同时失败时，主错误仍为 `StartCapture` 的 HRESULT。
- 验证了尺寸变化后重建失败再重试、旧 item 的迟到 `Closed` 不影响新 item、待交付帧收到 `Closed` 后被拒绝，以及析构时继续释放资源、恢复 DPI、结束 WinRT。关闭且没有帧时，返回 `TARGET_CHANGED`。
- **关闭后仍交付已修复。** 修复前，在轮询返回有效帧之前执行 `Closed` 回调，普通取图仍映射并交付该帧，而待交付校验会拒绝。现在轮询和发布前都会检查关闭状态：已出队的关闭帧不进入 Map；读回期间关闭时，先解除映射并释放帧，再清理会话；公共取图的最后检查还会丢弃关闭期间生成的结果并使缓存失效。返回 `TARGET_CHANGED`，不当作可触发回放的超时。
- 默认回归已纳入关闭与帧出队、映射、发布的交错，以及启用缓存时消费队列的路径。仍使用系统 API 替身，未验证真实 WinRT 事件何时送达，亦不保证系统关闭与交付具有原子性。

## FramePool 后台缓存与回放回归（后续工作树）

[回放回归](../tests/windows_framepool_errors.cpp)运行生产 worker 的空闲刷新、基础取图事务的缓存与回放代码，以及真实 `CaptureOperation` 的新鲜度判断。测试替换 WinRT/D3D/Win32、来源解析与比较；无帧时加速取帧计时，不测 2 秒实际延时。空闲刷新场景在发出 `FrameArrived` 后不调用前台取图，等 worker 消费事件后才请求回放，区分前台队列捷径。

- 后台新帧替换原缓存；随后空通知不改变缓存；前台无更新时回放刷新后的像素，保留原 sample ID、session ID 和采样时间，标记 `REUSED`。修改交付的图像不污染下一次回放。
- 后台遇到 `Closed`、Map 拒绝或设备移除时清除旧缓存，不覆盖前台上一次 `last_error()`；随后前台无更新，返回超时而不是旧帧。关闭和设备移除还拆除原会话。
- `FRESH_ONLY` 拒绝重放但不清除缓存；边界变化会拒绝并清缓存；在最后一次回放边界校验中注入 `Closed` 时不交付缓存帧，返回 `TARGET_CHANGED`。

六个场景进入默认回归。Windows Release 5/5 通过，FramePool 回归连续 10 次通过；固定历史差分 5/5 通过。此次只改测试和文档，不读取真实桌面、不验证实际 WinRT 回调调度。

## FramePool 自建窗口实测关闭（后续工作树）

[Windows 原生关闭测试](../tests/windows_framepool_close.cpp)使用实际库、WinRT、D3D 和自建的 `144×96` 色块窗口，分别开启和关闭超时缓存。确认关前捕获到色块，再由 HWND 所在线程调用 `DestroyWindow`。测试不保存截图，只读取自建窗口像素，并增加一个同一 capture item 的独立 `Closed` 订阅，用来区分后端与系统事件观察。

Windows Release 连跑 3 次，共销毁 6 个窗口（开启／关闭缓存各 3 次）。普通取图和首帧待交付校验均返回 `TARGET_NOT_FOUND`，直接调用后端取图均返回 `TARGET_CHANGED`，未交付新帧或回放帧；关闭前交付的图像仍可读取。每次等待约 3 秒，独立订阅和后端回调均未观察到 `Closed`。这次验证的是实际窗口销毁后拒绝交付，不是系统 `Closed` 与排队帧交错的实测；后者仍由故障注入覆盖。

Windows 上用 MSVC、启用 FramePool 及 `MWS_BUILD_DESKTOP_TESTS=ON` 后，构建 `maa_capture_framepool_close`，用 `ctest -C Release -R '^windows_framepool_close$' -V` 单独运行。消息泵修复后，CTest 默认传入 `--require-closed`：在任何关闭后取图调用之前，生产 worker 必须已收到 `Closed`。不带该参数直接运行时，仍可单独观察窗口销毁后的拒绝行为。

## FramePool `Closed` 未送达的原因（后续工作树）

本机 Windows 11 10.0.26300 上，决定投递的是**创建 `GraphicsCaptureItem` 的线程是否继续泵 Win32 消息**。修复前，生产 worker 初始化 MTA 后用条件变量等待任务；它创建捕获项，但不泵消息。窗口所有者或另一个订阅者所在的线程泵消息，不能替代项创建线程。`CreateFreeThreaded` 仍能给帧池提供帧；这不代表捕获项的 `Closed` 也独立于消息泵。

用[原生对照探针](../tests/windows_framepool_close.cpp)绕过库，保持 MTA、`CreateForWindow`、`CreateFreeThreaded` 和窗口相同。两组均在销毁前成功取帧，销毁后都不轮询帧池；每组重复三次：创建线程继续泵消息时，3/3 收到 `Closed`，且 `DispatcherQueue::GetForCurrentThread()` 在创建捕获项之前和启动会话之后均为空；暂停消息泵时，3/3 在 3 秒内未收到，恢复同一线程的消息泵后，3/3 在 1 秒内收到。显式创建 `DispatcherQueue` 但停泵仍会阻断投递；跨进程自建窗口在目标进程仍存活时也复现停泵／恢复的差异。改成普通顶层窗口不会阻止投递；持续轮询帧池也不能替代消息泵。

[微软一手资料](UPSTREAM_WGC_CLOSED_SOURCES.md)中，样例维护者建议在捕获项创建线程使用 `DispatcherQueue` 并泵消息；正式 API 文档未规定 `DestroyWindow` 到 `Closed` 的时限。本机结果不证明其他 Windows 版本都不需要显式 `DispatcherQueue`。生产 worker 现用 `MsgWaitForMultipleObjectsEx` 等待任务／停止唤醒事件和 Win32 消息；等待新帧及读回完成后也分批派发消息。仍使用 MTA 和 `CreateFreeThreaded`，保留 HWND 生命周期校验，不把 `Closed` 当作唯一关闭信号。当前实现没有显式创建 `DispatcherQueue`；跨 Windows 版本的投递行为仍需实测。

复现：运行 `maa_capture_framepool_close.exe --native --no-poll --require-closed`；再追加 `--no-pump` 对照。后者预期退出 `10`，并打印 `Closed=0 Closed_after_pump=1`（严格模式检查最初的等待期）。可追加 `--dispatcher` 或 `--cross-process`。生产库的严格关闭测试在修复前退出 `10`，修复后连续 8 次通过：缓存开启／关闭各 8 个真实窗口，均在发起下一次取图之前收到事件，且未交付新帧或回放。合成 worker 回归连续 10 次通过，包括唤醒事件创建失败后的重试和收到 `WM_QUIT` 后仍能处理任务、正常退出。

## 复现与剩余范围

将固定上游的 `DesktopDupScreencap.cpp`、`FramePoolScreencap.cpp`、`GdiScreencap.cpp`、`ScreenDCScreencap.cpp` 与 `PrintWindowScreencap.cpp` 导出到独立目录。从含修复的工作树运行时，也将本库固定 SHA `2c526e20` 的同名五个源文件另行导出，不用修复后的源码替换历史基线。用[独立 CMake 项目](audit/windows-differential/CMakeLists.txt)配置：`cmake -S docs/audit/windows-differential -B <build> -DMAA_UPSTREAM_SCREENCAP_DIR=<source> -DMAA_AUDIT_LOCAL_WINDOWS_SOURCE_DIR=<historical-local-source>`，构建 Release 并执行 `ctest --test-dir <build> -C Release --output-on-failure --no-tests=error`。提取器仍校验两个版本的 Git blob；DXGI 修复后按此方式重跑，5/5 通过。该项目不需要 maa-capture DLL，也不运行完整上游构建。

首次差分在 Windows x64 Release（MSVC 19.51、SDK 10.0.28000.0）下，5 个 CTest 各连续运行 3 次均通过；当时 `native_api` 和 `capture_contracts` 也 2/2 通过。历史差分通过只表示固定版本的观测符合断言。更大的审计项目使用当前上游快照配置时，在 Linux Manager 的历史 blob 校验处停止；四个 DXGI 历史提取脚本分别通过校验，但本轮未通过该入口重跑对应的可执行探针。仍缺真实 WinRT worker／权限／关闭交错、DXGI 跨 GPU／设备移除，以及伪最小化的事务/租约端到端验证（G05–G07、G16–G17）。
