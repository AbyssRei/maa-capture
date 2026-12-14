# Linux / macOS 后端源码核对

核对基线：`c48e14566e0ae6a6930dcb1e5b705352795c3e94`，Windows 主机，第三组仅读原生源码。本文区分**当前源码可见行为**、**历史替身证据**和**待原生验证**；本组未编译或运行三个后端、未重跑历史探针，新增原生验证次数为 0。下述修改均为方案，未改生产代码、C ABI 2 或探针断言。

## PipeWire：P02、P04–P10（保留 P03）

历史参照：[P02–P10](UPSTREAM_PIPEWIRE_REVIEW.md#逐项结论)、[替身差分](UPSTREAM_PIPEWIRE_DIFFERENTIAL.md#逐场景对照)、[历史 Manager 组合实验](UPSTREAM_DIFFERENCE_AUDIT.md#五证据与未完成工作)。当前 PipeWire 实现 blob `bb24c3338026e4b1ee81f35ce145ce609d1c8fec` 与历史补审一致；公共 Manager/发布层则以当前源码重新追踪，历史探针的结果和次数不挪作本组实测。

| 项目 | 当前源码证据 | 修改方案与原生验收 |
| --- | --- | --- |
| **P02 / P03：Portal FD 与回滚** | [连接](../source/Linux/PipeWireScreencap.cpp#L494-L540)在调用 `pw_context_connect_fd` 前标记消费并清空字段；还没调用它的失败路径保留 FD。历史核对的 PipeWire 1.4.11 有接管前和接管后都可能返回空的路径，所以单凭空返回不能确定 FD 是否已关闭。当前对同一对象拒绝重传旧 FD；`portal_source_` 永不转成 daemon 分支，Manager 也只构造目标授权的后端。同一个 FD 数字交给另一个对象不受该对象内保护。[部分建连清理](../source/Linux/PipeWireScreencap.cpp#L323-L389)先停 loop，再逆序销毁原生对象。 | 明确公开 FD 借用/移交时点，分别记录未调用、已移交、终止/所有权不确定。按支持的 PipeWire 版本确认交接保证；仅复制 FD 也不会自动解决传入那一份在失败时的归属。未知归属时不能关闭或重复使用原数字；Portal 重连需要新的授权和 FD，**禁止静默降级到会话 daemon**。在隔离 Linux 会话对 loop/context、接管前分配、接管后错误及 stream 创建失败逐点注入，查 FD 计数和归属，覆盖数字复用、销毁、重复创建及真实 Portal 撤销。 |
| **P04：core listener** | [注册](../source/Linux/PipeWireScreencap.cpp#L531-L565)忽略 `pw_core_add_listener` 的返回值，但该接口可失败；`pw_stream_add_listener` 是 `void`，不是同一故障点。历史替身能使 hook 缺失而后续流程继续，未证明常见 native core 会触发。 | 原生失败要保存阶段、错误码并回滚，只移除已安装 hook；保持先停 loop 和逆序清理。用 Linux 故障注入覆盖失败与二次清理，并在真实 core 断开时确认回调可达。 |
| **P05：空格式、重协商、停流** | [`Format` 回调](../source/Linux/PipeWireScreencap.cpp#L644-L673)对空、未知格式或零尺寸直接返回，既不清旧尺寸/格式/图像，也不唤醒；有效格式覆盖描述但不清旧像素。`inactive()` 只停流、清超时计数，[不清缓存](../source/Linux/PipeWireScreencap.cpp#L406-L415)，启停返回码也未检查。即使真实 PipeWire 已经清空旧队列，进程内 `latest_frame_` 仍存在。同尺寸 BGR→RGB 且无新帧的历史替身展示了旧像素按新格式解释。 | 在 loop 锁下为会话/有效格式/本次请求建立代次；格式清除、无法支持的协商、有效格式变化、停用和终止都使旧缓存及暂存首帧失效。帧携带匹配的描述/代次，检查启停和等待错误，唤醒等待者。在真实 producer 上分别发送空格式、非法/不支持格式、同尺寸换格式、改尺寸，再静默/供帧；覆盖停用、恢复和首帧交付。 |
| **P06：队尾选择与归还错误** | [process](../source/Linux/PipeWireScreencap.cpp#L675-L709)先无条件保留队尾，再验证数据；队尾无有效数据会放弃前一个可能可用的候选。所有归还调用的返回值均忽略，复制成功会在最后一次归还前置完成状态。普通路径确实会尝试归还每个取出的缓冲；异常退出没有同样的兜底。历史替身的负返回不代表真实返回码或已观察到真实资源后果。 | 保留最新合法候选，用作用域守卫保证所有已取得缓冲在早退/异常时也有定义明确的一次归还尝试；复制成功与归还成功分开，归还失败转入错误/拆会话，不盲目二次提交。用有效→无效队尾、旧候选与最终缓冲各自归还失败、复制/分配失败的真实链路或受控注入，断言归还次数、诊断和不发布无效结果。 |
| **P07：回调工作上限** | [process](../source/Linux/PipeWireScreencap.cpp#L675-L701)即使没有帧请求也排到空才退出。历史替身只证明有限持续补队列时进行了重复工作，不证明真实调度饿死。 | 设定每次回调的批量/时间上限，设计剩余缓冲可继续处理的调度方式。真实高频 producer 下记录回调批大小、尾延迟、丢帧、归还、停用/关闭耗时，验证有界且不会把队列遗留到无人处理。 |
| **P08：MemFd / DMA-BUF 映射与布局** | [映射](../source/Linux/PipeWireScreencap.cpp#L192-L255)以 FD 偏移 0 自行 `mmap`，已有 `data.data` 则直接用；[复制](../source/Linux/PipeWireScreencap.cpp#L716-L750)不检查 `mapoffset`、`chunk.offset`、有效跨度，只读 `datas[0]`，没有验证 packed 格式的 plane 数。负 stride 转无符号；短 stride、`row_bytes` 和行跨度的算术都未核验。已有映射的 `data.data` 不应机械地再加 `mapoffset`；其基址语义需按支持版本核实。DMA-BUF 本地映射的成功 START 有配对 END 尝试，但 START 失败仍复制，预映射路径绕过本 helper 的同步。协商提出 linear modifier，却不验证收到的 modifier。当前正确正行距的逐行拷贝与本地映射 RAII 应保留。 | 分开验证底层映射区与有效 payload。对自行映射的非页对齐逻辑偏移向下页对齐并补指针偏移；按 SPA 语义解释 `chunk.offset`，明确拒绝未实现的回绕/负向布局。先证明完整跨度 `(height - 1) * stride + row_bytes` 位于已验证 chunk 和映射中，检查溢出、尺寸、stride 和 packed 单 plane，不拼接未知多 plane。确认预映射同步责任及 modifier，只接收可安全 CPU 读取的布局；必要同步失败不发布。真实 Linux 对 MemFd、线性 DMA-BUF 加不同 offset、padding、截断、负/短 stride、额外 plane 等对照；在有 DRM render node/GPU 的环境测 START/END 错误及内容一致性。 |
| **P09：明确节点与通配节点** | [目标校验](../source/CaptureTypes.cpp#L85-L101)仅拒绝 daemon 路径的 0；`UINT32_MAX` 可直传 [启用 AUTOCONNECT 的流](../source/Linux/PipeWireScreencap.cpp#L586-L604)，历史查证 PipeWire 1.4.11 将其定义为 `PW_ID_ANY`。实际连接哪个节点取决于会话管理与授权，不是本轮观察结果。 | 显式节点路径拒绝通配符，验证实际绑定端点或可用的会话标识；不要把重复使用的节点数字当作持久身份。若未来支持自动选择，应作为显式能力另议。在多节点真实 WirePlumber 会话中覆盖不存在的节点、通配值、节点重建/数字复用，分别验证 daemon 与 Portal。 |
| **P10：等待、断连与发布边界** | [格式握手](../source/Linux/PipeWireScreencap.cpp#L372-L393)只等非零宽高，解锁后无条件置已连接；[帧握手](../source/Linux/PipeWireScreencap.cpp#L429-L488)只等请求位清空，任意负 wait 返回与普通超时合流，`connected_` 仅在等待失败分支检测。[终止回调](../source/Linux/PipeWireScreencap.cpp#L615-L642)只清连接标志，不作废旧帧或唤醒，故待机可拖到名义超时；可排出“同批到帧与断开后仍走成功分支”的源码路径，真实事件顺序待验。公共层在后端返回后核对操作，但两个内部 3 秒等待没有消费 Manager 的绝对期限/取消信号。 | 协商和采帧同时等待目标谓词、终止、取消和同一绝对期限，区分无更新、wait 错误、会话终止；按支持版本选有界等待机制。定义锁内提交点、当次代次和 late-event 策略；把会话终止与格式失效传至公共首帧校验。真实 Linux 测断开发生在协商、帧等待、同一批事件内前后两序、复制后发布前及 connect 与首取之间，核对源状态、首帧丢弃、错误码、延迟和新授权流程。 |

### 已知线索：超时回放标为新取样

1. 当前 [PipeWire 取帧](../source/Linux/PipeWireScreencap.cpp#L422-L476)在等待失败、仍连接且有缓存时，最多在连续前 3 次失败中继续返回 `latest_frame_`（有效帧重置计数）；该路径没有把“回放”标记传给公共层。BGR 无转换路径直接返回浅拷贝，普通后续交付可能与内部缓存共享像素；连接暂存帧另有 Manager clone，不能据此认为所有交付都隔离。
2. 当前 [公共取样和发布](../source/ScreencapBase.cpp#L167-L209)在调用 `capture_image()` 前读库侧时间，并对非空图设置 `timestamp_ns`、`sampled_at_ns`、`NEW`，增加 `sample_id`。因此问题不是“超时返回的那一刻才盖章”，而是旧像素被标上**本轮后端调用开始时**的时间和新身份。[检查策略](../include/maa-capture/CaptureControl.hpp#L56-L67)接收的是这个新时间/标志：`fresh_only` 无法辨认回放；年龄限制判断的是本次等待/处理已用时间，而不是原始缓存年龄。很短的最大年龄仍可能拒绝这次返回，不能说任意预算都绕过。
3. [保留首帧检查](../source/ScreencapBase.cpp#L91-L117)对 PipeWire/Wlr 只比较公共 session 计数及静态 provider 描述；[Manager](../source/ScreencapMgr.cpp#L302-L335)可直接交付暂存帧。PipeWire 的失联、格式变化没有推进公共会话号，描述比较也不证明流仍存活。它和普通超时回放是两条不同的旧帧交付路径。

建议先让“无新帧”返回明确失败，不把旧帧送进新取样路径；如果产品决定继续允许回放，应复制隔离、标 `REUSED` 并保留原时间、样本和会话/格式代次，只允许仍有效且明确许可的同一来源。拿不到可信原生时间时应明确区分库侧观测与真正采样时间，不能用排队周期时间冒充合成时刻。[历史探针](audit/pipewire_manager.cpp)的替身证据不代替当前真实 Linux 验收。

**验证环境：**原生 Linux 图形会话，记录 PipeWire（至少历史参照 1.4.11 和目标发行版版本）、WirePlumber、xdg-desktop-portal 后端、compositor、内核/DRM 驱动和构建模式。先用受控 producer/故障点编排，再用真实 Portal 许可、拒绝、撤销和独立 daemon 节点；像素用已知色块，断言原始样本号/时间、会话代次、FD/映射/缓冲配平。Windows 原生测试及历史替身不作为放行依据。

## Wlr：协议对象、缓冲和断连生命周期

历史参照：[Linux 审计条目](UPSTREAM_DIFFERENCE_AUDIT.md#三linux-和-macos)、[覆盖缺口 G08/G14](UPSTREAM_COVERAGE_GAPS.md)。当前 Wlr 源码 blob `da12de6a7424df4a8e1e796470735fc8a2c180e7`。下表的不通过分支是源码事实；真实 compositor 是否恰好触发，以及触发时的 libwayland 行为，均待验证。

| 项目 | 当前源码证据 | 修改方案与原生验收 |
| --- | --- | --- |
| 全局对象与版本 | [注册表绑定](../source/Linux/Wayland/WaylandClient.cpp#L73-L125)直接使用服务端版本，未按客户端能力截断；未检查 registry listener 返回；空 output bind 也会入表；缺 SHM 与无 output 要**同时**发生才被该判断拒绝。缺 screencopy manager 已单独拒绝。 | 每个必要对象和 listener 分开检查，版本取 `min(服务端, 客户端)`，只记录成功绑定的 output。用受控 Wayland 服务端分别省掉 manager/SHM/output，注入个别 bind/listener 失败，覆盖服务端版本低于、等于、高于客户端支持上限。 |
| 选定 output 的生命周期 | [global_remove](../source/Linux/Wayland/WaylandClient.cpp#L108-L111)忽略移除；[Wlr 构造](../include/maa-capture/Linux/WlrScreencap.h#L35-L43)保存初始化时的 output/SHM/manager 引用，capture 拒绝空 output，但静态索引和公共 provider key 无法确认原 output 仍活着。产品本来未承诺热插拔时自动重绑。 | 记录 registry name、连接代次和选中对象，移除则使其失效并丢掉未交付帧；已交付的独立图不变。需要新选源时明示失败而不是以同一索引静默切到另一屏。在多输出真实 compositor 下移除、重加、改序及重启，验证不切源。 |
| frame 请求与 v3 协商 | [请求](../source/Linux/WlrScreencap.cpp#L21-L89)对 frame proxy 和 listener 安装不检查。收到 SHM `buffer` 就提交 `copy`，`linux_dmabuf` 与 `buffer_done` 是空操作；[捆绑协议说明](../include/maa-capture/Linux/Protocol/wlr-screencopy.h#L370-L397)的 v3 `buffer_done` 是类型公告结束时点。只收到不支持的类型时没有本地失败终结，不应据此断言真实 compositor 已卡死。 | 检查 frame/listener，旧协议与 v3 按各自公告顺序选 SHM；公告完仍无支持格式则明确失败，不假装支持 DMA-BUF。通过协议测试服务端覆盖正常 ready/failed、只给 DMA-BUF、没有终止事件、注册失败；实机记录真实事件顺序。 |
| 缓冲创建、复用和像素 | [分配/复用](../source/Linux/WlrScreencap.cpp#L149-L207)仅在 SHM 映射和 `wl_buffer` 都缺时拒绝复用；失败可能留下部分状态，元数据先于 pool/buffer 检查写入，旧缓冲关闭失败也继续创建。回调把无符号尺寸送入 `int`，而 [MemfdBuffer](../source/Linux/MemfdBuffer.cpp#L25-L34)计算有符号 `height * stride`；输入算术、范围及行最小长度须前置检查。准备失败只记日志，等待位不结束。已有保护：[frame RAII](../source/Linux/WlrScreencap.cpp#L21-L22)、[协议专用 deleter](../source/Linux/Wayland/WaylandHelper.cpp#L15-L22)、[像素按 stride 转换或 clone，支持 Y_INVERT 并拒绝未知方向位](../source/Linux/WlrScreencap.cpp#L123-L146)，[有效 FD 包括 0 都能关闭](../source/Linux/MemfdBuffer.cpp#L37-L47)。 | 临时持有映射/pool/buffer，检查尺寸、跨度、格式、返回值和旧回收结果，全部成功才提交；失败终结 frame 并保留原因。断言 ready/failed/超时提前退出后才能按协议规定复用或释放（包括 compositor 何时停止写入，不能只依赖本地等待位）。验证映射/截断/池/缓冲失败、A 成功→B 失败→A 重试、padding、边界尺寸、倒置和未知 flags，以及资源配平；只在隔离协议替身注入畸形输入。 |
| display 断连、关闭与重试 | [roundtrip](../source/Linux/Wayland/WaylandClient.cpp#L128-L135)失败不清 `connected_`/display；[open](../source/Linux/Wayland/WaylandClient.cpp#L18-L56)有 display 就直接报告旧状态。初次连不上时 [Manager](../source/ScreencapMgr.cpp#L181-L185)不缓存 unit，可重新建，但 [空列表错误](../source/ScreencapMgr.cpp#L228-L234)可能覆盖 socket 诊断；已经建立的 unit 被缓存，下一次 connect 不保证重建。正常单一 Wlr 析构成员顺序先于 display 释放，不等于显式提前 [client close](../source/Linux/Wayland/WaylandClient.cpp#L59-L68) 时没有外部 proxy 持有者。停用走基类默认路径，不是断连回收；公共 pending frame 只复核静态描述。 | 将 display、proxy、缓冲归入同一会话；终止时先标记失效、停止交付，再按连接是否有效进行规定的 teardown，避免旧 proxy 在已断开的 display 上继续操作。保留首要错误；任何新连接必须重新验证已授权输出。测试正常关闭、提前 close/换 socket、有外持代理、连不上后重试、成功后断连/重启、connect 暂存首帧期间断连，记录 FD、代理析构顺序及最终错误。 |
| 等待与期限 | [Wlr 循环](../source/Linux/WlrScreencap.cpp#L80-L94)反复阻塞 roundtrip，只依赖回调或派发失败；协议绑定也要 roundtrip，Manager 在绑定本次操作前已尝试连接。`create_buffer`/`close_buffer` 在帧回调路径还能再次调用 roundtrip。当前 Manager 边界拒绝超过期限的结果，不能把它当作等待本身可中断。 | 采用有界事件派发和帧状态机，避免在帧回调中嵌套同步 roundtrip；将本次截止时间/取消传播到连接、注册表、帧和退出路径，区分超时、取消、协议错误及断连。真实 Linux 在无终止事件、compositor 繁忙和分阶段取消下测延迟，不能从本文推断硬中断上限。 |

**验证环境：**真实支持 `zwlr_screencopy` 的 Linux/Wayland compositor（建议至少两种实现或版本），加可控的协议服务端用于事件/失败顺序，记录 libwayland、协议版本、显示器拓扑和构建模式。历史 Windows 替身不能替代真实对象生命周期、SHM 或输出热插拔验收。

## macOS：授权、来源复验及超时回调

历史参照：[覆盖缺口 G10/G15](UPSTREAM_COVERAGE_GAPS.md)、[超时锁替身](audit/mac_timeout_lock.cpp)。当前截图实现 blob `258181a381310d05219a12e48ef52dc9e3f006b4`。

| 项目 | 当前源码证据 | 修改方案与原生验收 |
| --- | --- | --- |
| 授权与提示 | [共享内容枚举](../source/MacOS/MonitorSnapshot.mm#L9-L35)及 [截图](../source/MacOS/ScreenCaptureKitScreencap.mm#L8-L33)直接调用 ScreenCaptureKit；代码没有显式预检、请求授权或提示控制策略。只有 `SCStreamErrorDomain` + `SCStreamErrorUserDeclined` 分类为权限拒绝，其余保留 native domain/code，通用失败。不能仅凭调用名断言某个系统版本一定弹窗、拒绝映射到哪个错误或撤销立即生效。 | 先决定枚举和捕获的提示/授权契约，再选择在支持系统上确证语义的 API；未知不擅自重分类。以交互式原生 macOS 会话、明确定义的宿主身份和 TCC 状态，分别验证清洁/未知、已允许、拒绝、撤销及恢复，并记录枚举/连接/取图是否提示及原生诊断。 |
| 已有来源复验与边界 | [显示器快照](../source/MonitorSnapshot.cpp#L6-L47)双采样并检测重复身份；[macOS 解析](../source/MacOS/MonitorSnapshot.mm#L37-L59)优先 UUID，镜像工作集标歧义。[源过滤](../source/MacOS/MonitorSnapshot.mm#L70-L77)按解析的 display ID 或窗口 ID + PID；[公共层](../source/ScreencapBase.cpp#L91-L117)重验连接首帧，并在[发布前](../source/ScreencapBase.cpp#L194-L207)重比来源、布局和像素尺寸。窗口取进程出生时间，但[持久锁定字段](../source/MacOS/MonitorSnapshot.mm#L98-L126)只记出生时间，未指定 PID 时在不同 PID 同出生值的条件下不够；同进程复用窗口 ID 也不由这一组字段区分。保护是抽样、非原子，不是已经观察到错误选窗。 | 会话绑定窗口 ID、PID 及出生信息，取得实际 filter 时重验对应候选；不能证实时保留非原子和同进程 ID 复用限制。实机测窗口关闭/重建、PID 不匹配、移动中/首帧暂存期间换布局；不可控的复用边界用隔离注入而非断言真实发生。 |
| 几何与有效位 | [显示器](../source/MacOS/MonitorSnapshot.mm#L51-L59)和[窗口](../source/MacOS/MonitorSnapshot.mm#L109-L126)在检查 filter 是否为空、数值有限/为正且可表示之前就读取几何、舍入和标有效。截图路径[检查 scale 与整数像素网格](../source/MacOS/ScreenCaptureKitScreencap.mm#L12-L24)，但不能代替构造元数据前完整数值检查。窗口原点来自 `w.frame`，尺寸来自 filter，不能仅凭相等尺寸证明原点、阴影及边界映射；现有混合 DPR 跨屏拒绝应保留。 | 在设置有效位、窄化数值和分配前验证 filter、有限正数、范围、source/filter 的实际映射；实际像素边界不能证明时拒绝或明确报告限制。不放大低分辨率结果冒充 native。实机测 Retina + 标准外接屏、镜像、旋转、主屏/热插拔、窗口跨屏/Spaces、边框和阴影；用已知图案检查像素、原点和尺寸，另注入空 filter/异常数值路径。 |
| 时限、晚到回调与停用 | [枚举等待](../source/MacOS/MonitorSnapshot.mm#L9-L30)每次名义 3 秒，[截图等待](../source/MacOS/ScreenCaptureKitScreencap.mm#L25-L50)名义 5 秒；它们不消费同一操作的绝对期限/取消。正常成功路径源码计数一次普通后端取图需 5 次共享内容请求（显示器）或 7 次（窗口），不含重试/首帧的额外复验。截图回调持与 waiter 相同的锁转换像素，获取/重新获取锁可使实际返回超过名义等待。现有保护：回调只捕获自己的共享状态，成功锁定的像素有作用域解锁；晚到不引用 Manager 或栈。但没有 abandoned 状态，超时后仍可转换旧结果，也没有证据表明系统截图请求被取消。`inactive` 清 Manager 暂存并走基类 no-op 后端钩子，不是并发中止。 | 对枚举、复验、提交截图和等待共用截止时间，主动查取消；缩小发布锁，把转换移出互斥区，以操作/会话代次和 abandoned 状态拒绝晚到提交。区分宿主停止等待与系统请求停止；具体取消能力先实测或查已支持系统的契约。补 buffer/格式/锁/转换错误保真。真实 macOS 在每阶段注入延迟、无回调、晚回调与慢转换，测取消、超时后停用/重连/销毁、CVPixelBuffer 锁配平，以及下一会话绝不收到旧结果。 |

**验证环境：**交互式 macOS 14+ 原生桌面，至少覆盖当前发行目标 ARM64、Retina 加标准外接屏，记录 SDK、OS、宿主签名和 TCC 配置。上述时长是源码中的预算，不是测得的总延迟；历史锁替身只支持条件性推导，不是 macOS 结果。

## 本轮状态

- 已完成源码核对及修复方案；未实施后端修复，暂无本轮新增原生实测或可宣称修复后的通过次数。
- 优先补齐 Linux 受控 producer/协议 harness 和 macOS 交互式环境，先复现再修。后续不要改写旧探针断言来冒充回归通过。
- Windows FramePool/DXGI 的采样时间表达和 DXGI 受保护内容三态仍为独立产品决策。
- 依赖 CDB 的旧取消探针及其启动脚本已移除；跨操作取消继续由[不依赖调试器的 CTest 回归](../tests/cancel_epoch.cpp)覆盖。
