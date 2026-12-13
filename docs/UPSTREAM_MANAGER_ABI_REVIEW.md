# Manager 与 C ABI 补审

基线：本库 `2c526e20`，上游 MaaFramework `86853d16`。对应[覆盖缺口 G01–G03](UPSTREAM_COVERAGE_GAPS.md#1-尚未闭合的源码分支与调用组合)。本轮直接读固定上游 Git 对象，并运行两个本库 Windows x64 Release DLL 的受控探针（启用/禁用 FramePool）。原生后端没有为此轮探针打开桌面或授权；上游结果为静态对照，不声称运行了完整上游。

## 上游对照：比较语义，不比较结构体布局

- [Win32 管理器](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaWin32ControlUnit/Manager/Win32ControlUnitMgr.cpp#L43-L137) 重连先丢弃旧截图/输入对象，用临时候选表，`None` 可连而不取图；固定方法也预热/测速。非零掩码按已知位创建，并非本库那种要求所有请求位合法的模型。此轮推荐**保留**校验范围和先保留独立首帧，不照搬测速或静默过滤未知位。
- [Linux 管理器](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaLinuxControlUnit/Manager/LinuxControlUnitMgr.cpp#L22-L68) 连接失败时退出守卫按 input → screencap → Wayland client 回滚，也不需要截图第一帧；这与本库保留 `units_` 且普通 `inactive()` 清理失败后仍可能重用不同。**采用**上游连接事务和销毁顺序，不引入输入层或把会话仍有效与对象仍存在混为一谈。
- [macOS 管理器](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaMacOSControlUnit/Manager/MacOSControlUnitMgr.cpp#L20-L65) 以 ScreenCaptureKit 系统版本判断能否建单元，不要求首帧。`None` 或未知截图方法只记录日志，仍可能连成；本库拒绝不匹配方法并要求实取首帧。**保留**截图 SDK 的严格失败；另区分会话建立和可取图，不能把 `connected` 当实时健康证明。
- 上游 [CustomControlUnitMgr](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaCustomControlUnit/Manager/CustomControlUnitMgr.cpp#L9-L31) 存储回调表的指针，缺 `connect` 回调连接失败；[截图](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaCustomControlUnit/Manager/CustomControlUnitMgr.cpp#L93-L111) 通过 `MaaImageBuffer`，回调返回 true 时直接把其中图像赋给输出；[停用](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaCustomControlUnit/Manager/CustomControlUnitMgr.cpp#L254-L263) 能返回 bool。它不使用本库的 `FrameInput`、`release_frame`、结构化回调错误，故不存在同构的 C ABI 比较。**保留**本库复制回调表和可选 connect 的规则；宿主仍须持有回调代码和 `context`，兼容上游时独立桥接并采用可检查的清理结果。

## 逐路径结论

| 编号 | 证据与影响 | 建议 |
| --- | --- | --- |
| A01 | **DLL 实测**：[选项校验](../source/CaptureTypes.cpp#L49-L120) 执行 19 个 Windows 创建组合：按编译状态核对 FramePool 的 feature、方法与查询；验证窗口/屏幕范围、未知/跨范围 mask、严格后台与两个缓存开关、异平台目标。例：固定 ScreenDC+严格后台拒绝，GDI+ScreenDC+严格后台允许创建；窗口 DXGI+GDI 允许 DXGI 缓存，叠加严格后台则拒绝，因为唯一 DXGI 候选被过滤。验证未连接合成目标；创建成功不是后端或策略已运行，缓存许可也不保证测速选中可缓存者。 | **保留**能力/目标校验，**重新设计**必需策略和允许策略的区分；让创建和实际构造复用同一候选计划。 |
| A02 | **DLL 实测（扩展 C17/C29）**：[多候选清理](../source/ScreencapMgr.cpp#L168-L210) 向真实 Manager 注入两个替身，在第一个取样超时且释放失败时，已尝试者的释放被调用 **2 次**、未试用者 **1 次**，最终只留下释放的权限错误，未尝试下一个候选。无真实设备资源，不能据此断言双重释放或泄漏已经发生。 | **重新设计**按资源的状态机；失败分支只处理实际取得/有待恢复的资源，是否重试必须显式；并行保存主错误和清理错误，不重用未恢复对象。 |
| A03 | **DLL 实测／附静态分支（R05）**：[连接中的可覆写 `enable_diagnostics`](../source/ScreencapMgr.cpp#L146-L154) 在保护区外，注入“先标活跃再抛”后 `connect()` 抛异常，Manager 未连接但替身仍活跃，直到显式 `inactive()`；操作取消状态已归零。普通取图的 `set_operation` 也在 [`try` 之外](../source/ScreencapMgr.cpp#L213-L217)，但该入口的异常交错本轮未注入。C 公共回调无法直接覆写这些 C++ hook。 | **重新设计**准备、操作绑定与回滚，使其都处于同一事务；明确 C++ 扩展异常边界。 |
| A04 | **DLL 实测（R05）**：[操作退出](../source/ScreencapMgr.cpp#L61-L76) 会对全部已登记对象调用 `set_operation(nullptr)`，包括未试用候选。模拟清除抛出时，连接成功仍返回 true，同时 `last_error` 变成 `INTERNAL_ERROR/CAPTURE`；连接取样超时时，原 `TIMEOUT` 也会被同一错误覆盖。不是 C 回调直接抛出的案例。 | **重新设计**只解绑成功绑定过的对象，清理错误与主结果分开，记录正确阶段。 |
| A05 | **DLL 实测**：[C callback 错误校验](../source/CustomScreencap.cpp#L21-L26) 检查错误码范围、大小和两段字符串，但不检查 `stage`、`reserved` 或 `method`。模拟回调返回合法 `TIMEOUT`，附 `stage=999`、`reserved=7`、未知方法位时经 `MaaWSManagerGetLastError` 原样返回；尺寸不匹配的回调错误被替换成 `CAPTURE_FAILED`。同一生命周期中另验证 provider 自报 `CANCELLED`（没有请求取消）会经 [Manager](../source/ScreencapMgr.cpp#L228-L239) 停用会话。上游同层回调只有 bool，无同构字段。 | **重新设计**规范化回调错误、保留 provider 原始原因；把“操作已被取消”与“provider 主动停止/失败”分开，不能让未校验的错误字段驱动核心状态。 |
| A06 | **DLL 实测**：[C bridge](../source/CustomScreencap.cpp#L14-L27) 的可选 connect 回调可请求取消并返回成功；即便请求确认成功，bridge 仍调用截帧回调一次。Manager 正确拒绝发布，返回 `CANCELLED/CONNECT`，release 和 inactive 各一次；销毁后取消句柄仍可调用并返回 false。这里不是无法中断的回调已经在执行，而是下一个回调尚未进入，库没有检查中间边界。 | **重新设计**在 connect 成功和启动 capture 回调之间检查取消/期限，保留清理；不宣称能强制中断正在运行的回调。 |
| A07 | **DLL 实测，正常契约**：[三个创建入口](../source/CustomScreencap.cpp#L131-L157) 默认可建相同 custom target；旧 policy 拒绝 `DIAGNOSTICS` 和超尺寸结构，高级入口接受 diagnostics 但拒绝 custom 的 freshness 与非零 reserved。错误输出结构尺寸不符时保持原值；帧 info 输出尺寸不符保持原值，而失败取图把帧输出置空。修改注册后的原回调表不影响执行；connect 失败只调用 inactive、不触发 release，capture 回调触发后即使源错误或回调返回失败也调用一次 release，已交付帧在销毁 Manager 后仍可读。 | **保留**现有 C ABI 2 入口和所有权；未来用新结构/入口或明确已支持的前缀扩展，勿将主动拒绝错误尺寸称为缺陷。绑定仅在返回值成功时读取输出。 |
| A08 | **静态**：[取消 CAS](../include/maa-capture/CaptureControl.hpp#L14-L27) 的初次 epoch 在竞争失败后可更新为另一活动 epoch；所以若取消请求起于 A、A 结束且 B 开始后 CAS 才执行，可能标记 B，需明确定义请求线性化，而不是称“下一次一定被误取消”。同时最后一次 `accepts` 到 C 创建帧 handle 之间可发生正常完成竞争。没有执行 epoch 切换注入或精确发布竞态。 | **重新设计**优先采用操作令牌或同 epoch CAS；文档区分回调间取消检查、原生等待和已进入提交期的完成竞争。 |
| A09 | **静态**：[C 帧包装](../source/CustomScreencap.cpp#L175-L189) 在 [Manager](../source/ScreencapMgr.cpp#L218-L246) 已消费 pending、增加 `frame_id` 并记交付时间后才分配 opaque handle。如果该次分配失败，C 返回内部错误和空 handle，未交付任何帧但序号已推进；尚未注入分配失败。不等价于每次 C++ 成功都保证生成公开 C handle。 | **重新设计**把 handle 分配纳入发布事务，或明确 `frame_id` 是可能有间隙的序号；不要在无句柄时统计为成功交付。 |

## 后续工作树：Manager 清理回归

A02/A04 的修复由主项目的 [capture_contracts](../tests/capture_contracts.cpp) 验证。首个候选取帧超时且释放失败时，只有该候选解绑并释放一次，未进入的候选不受影响；公开错误保留取帧超时，清理错误另记诊断。成功的试用与正式会话各有自己的释放，不合并成一次，也不在最终停用时重复释放试用资源。解绑失败则不提交连接或交付帧；如果此前没有主错误，报告解绑失败。释放或解绑失败后不再复用这个 Manager。A03 的准备/绑定调用也移入各候选的保护区，准备调用抛出时回滚该候选；这不改变 A05/A06 的 C 回调行为。上表及独立审计探针仍描述固定基线，不应使用修复后的 DLL 运行旧断言。

## 后续工作树：回调之间的取消

A06 已修：桥接层在调用取帧回调前检查当前操作的取消和截止时间。[公开 C API 回归](../tests/native_smoke.cpp)验证了连接回调内取消时，返回 `CANCELLED/CONNECT`，取帧和 `release_frame` 均不调用，`inactive` 调用一次；作为对照，在取帧回调内取消时，已进入的回调照常返回、`release_frame` 仍调用一次，但帧不发布。两种情况均可随后重连，且取消句柄在空闲或管理器销毁后不再接受请求。

A05 的会话状态部分已修：已连接时，provider 自报 `CANCELLED` 或 `DEADLINE_EXCEEDED` 不再触发停用，`release_frame` 行为保持不变。公开 C API 回归验证下一次取帧无需重连；若同一回调实际请求了取消，则报告 Manager 的 `CANCELLED/CAPTURE` 并停用会话。

A05 的错误字段校验也已修：自定义回调失败时拒绝非零 `reserved`、非零 `method` 和不适用于取帧回调的 `stage`，并保留原有大小、错误码和 UTF-8 校验。合法来源错误保留错误码与原生诊断，对外归为 `CALLBACK`；不合法的错误统一为 `CAPTURE_FAILED/CALLBACK`。回调成功时忽略错误输出。跨操作 epoch 的 A08 仍未修。

## 验证方式与还缺的证据

- [探针](audit/manager_abi_paths.cpp) 由 `docs/audit` 的 `manager_abi_paths` 目标构建，链接固定本库的 Release import library，运行目录的 DLL 搜索路径分别指向启用／禁用 FramePool 的构建。MSVC 19.51/Windows SDK 10.0.28000.0。本轮两个 DLL 的探针都通过；两种构建的 `native_api`、`capture_contracts` 各 2/2 通过。这里“探针通过”是复现并断言当前结果，不表示问题已修复。
- G01 尚缺各平台实际工厂/会话及完整候选失败排列；G02 尚缺取消跨 epoch、最终发布和分配失败的确定性注入；G03 尚缺各平台/架构布局、完整 ABI 老库组合和逐绑定差分。未跑完整上游二进制、原生桌面、Linux 或 macOS。不为比较构造无效指针或读取非测试窗口像素。
