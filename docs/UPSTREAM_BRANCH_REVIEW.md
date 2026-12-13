# 上游对照的函数与分支审阅记录

本记录是 [差异审计](UPSTREAM_DIFFERENCE_AUDIT.md) 和[文件索引](UPSTREAM_DIFF_COVERAGE.md) 的补充，用于标明已经检查的具体函数、证据及剩余验证。对照固定本库 `2c526e207b4787ac54dcccbe3f62bb8a2936df22` 与上游 `d8298517762d9c673dd0474864e01e619bb17eb0`；表中记录的源码分支不等于全部运行时行为或穷尽证明。当前 `86853d16` 的平台原生后端未变化，但 Linux Manager 的清理与重连路径已改变，见[主线复核 U01](UPSTREAM_CURRENT_BASELINE.md#逐项更新与影响)；此处保留历史实验原始范围。新增的 [Windows 同输入差分](UPSTREAM_WINDOWS_DIFFERENTIAL.md) 对照两边读回、失败资源配平及几何，未运行真实桌面。

## Wlr 截图单元

对照本库 [WlrScreencap.cpp](../source/Linux/WlrScreencap.cpp)（Git blob `da12de6a7424df4a8e1e796470735fc8a2c180e7`）和[上游对应文件](https://github.com/MaaXYZ/MaaFramework/blob/d8298517762d9c673dd0474864e01e619bb17eb0/source/MaaLinuxControlUnit/Screencap/WlrScreencap.cpp)（blob `12be788298c3f384e0b1fd7c20339d0ca22609a9`）。上游为已核验缓存，本库 blob 按当前工作树文件计算；外部库、生成协议与发布层须另核对。

| 范围 | 当前结论和证据 | 尚需验证 |
| --- | --- | --- |
| 构造与关闭 | 两边构造时保存客户端及代理的共享引用；本库按输出索引选择，上游取单个输出。L01 使用原始构造器、getter 和截图请求入口结合 registry 替身核对输出移除/新增；停用不销毁 Wlr，客户端提前关闭时的代理次序见 L09/L31。 | 实际 compositor 的输出重排、移除、重连及外部引用生命周期。 |
| 截图入口和帧代理 | 两边拒绝客户端未连接；本库还拒绝空输出。两边以 `overlay_cursor=0` 请求输出，不检查帧代理和监听器注册结果；L16/L32 的失败条件有替身验证。 | 真实 libwayland 的代理创建/监听器失败和错误传播；本库公共来源校验可能提前退出。 |
| buffer、ready、failed 事件 | 两边 buffer 不匹配时重建，失败时不清等待标志；ready 表示成功，failed 表示失败，分发错误返回失败。L12/L25/L32 有受控注入。 | 真实合成器事件顺序、缺失终结事件、并发与长等待；ready 的原生时间只作日志，未用于上层采样时间。 |
| flags、damage、buffer_done、linux_dmabuf | 本库记录并处理 Y_INVERT、拒绝未知 flags；上游只记录 flags。两边其余三种事件不改变截图状态；L03 验证了方向和未知 flags 的模拟输入。 | 协议版本、合成器支持的 flags/事件组合，及不提供可用 shm 时的真实终止行为。 |
| 格式、行距、像素复制 | 两边列出的六种 wl_shm 格式相同；本库包装协商 stride 并复制，上游构造 Mat 时未传 stride。L03 包含带填充、短行距与方向替身、六种格式紧密样本及有限 OpenCV 对照；短行距实验假设模拟缓冲已可复用，上游格式转换使用本库 Image 替身。 | 全格式、非法 stride/长度、不同字节序与真实合成器；不能从有限像素样本推断全面等价。 |
| `check_buffer` | 两边只有 buffer 对象和代理同时为空才拒绝，其余还比较格式、宽、高和 stride；L25 对失败重建后的不一致状态注入验证。 | 更多代理创建失败、并发重建与真实内存映射边界。 |
| `create_buffer` | 两边连接失败提前返回，旧缓冲关闭失败只记录后继续；创建 memfd、pool、buffer 后等待一次分发，未逐一验证 pool/buffer 非空。L16/L25 覆盖部分分配及空 shm；L25 注入关闭时单次或持续的分发失败，以及 pool、buffer 各自创建失败，均在替身中观察后续状态。 | 映射大小和算术溢出；真实 libwayland 对无效参数及断线的行为。 |
| `close_buffer` | 两边连接断开时只重置 memfd；连接存在时先释放 buffer/pool，再处理请求，成功才重置 memfd。L25 通过原始方法组合注入分发失败并观察后续创建。 | 断开时代理销毁次序和真实服务器资源回收。 |
| 连接中断与重试 | L18 中双边原始请求处理方法遇到 roundtrip 失败后均保留连接标志；双边 Manager 路径与请求处理方法组合替身后均未重新连接客户端；本库重连失败，上游重连返回成功但模拟截图仍失败。 | 真实 Linux compositor、libwayland、持久错误与恢复语义；组合中的 Wlr 截图和选项校验为替身。 |
| registry 协议版本 | 两边直接请求服务器广播版本；固定生成的 screencopy 描述为版本 3。L34 的 registry 替身在模拟广播版本 4 时观察到双方均请求版本 4。 | 真实服务器、客户端协议库和新版本事件组合；模拟广播不证明现实已有该版本或会发生错误。 |

本表没有声称这些路径在 Linux 上已端到端验证；替身故障注入的前提和可推导范围以各审计条目为准。

## Linux MemfdBuffer 资源所有权

对照本库 [MemfdBuffer.cpp](../source/Linux/MemfdBuffer.cpp)、[头文件](../include/maa-capture/Linux/MemfdBuffer.h) 与固定上游的 [实现](https://github.com/MaaXYZ/MaaFramework/blob/d8298517762d9c673dd0474864e01e619bb17eb0/source/MaaLinuxControlUnit/Base/MemfdBuffer.cpp)和[头文件](https://github.com/MaaXYZ/MaaFramework/blob/d8298517762d9c673dd0474864e01e619bb17eb0/source/MaaLinuxControlUnit/Base/MemfdBuffer.h)。

| 范围 | 当前结论和证据 | 尚需验证 |
| --- | --- | --- |
| 构造与尺寸 | 两边按 `height * stride` 的 int 结果创建映射，宽度只用于日志；缺乏完整算术和布局校验。L04 的原始构造函数及分配替身在有符号溢出检查下均报告 32768×65536 溢出；较小对照成功。 | 在 Linux 以隔离测试验证边界、尺寸转换、不同页大小和系统错误；替身未执行 memfd、mmap 或真实协议。 |
| 分配与析构 | 两边都按 memfd、truncate、mmap 顺序创建；上游析构将 FD 0 视为空而对 -1 继续调用 close，本库用负数判断。L04 使用提取函数及替身验证分支。 | 真实 Linux 的 FD 0、失败路径与资源计数；替身未执行系统调用。 |
| 复制与对象持有 | 上游类型允许编译器生成浅拷贝，本库显式删除复制；L04 模拟复制后析构的重复清理调用，两边现有 Wlr 均以 `unique_ptr` 持有。 | 传递依赖或其他调用者是否复制上游对象，不能由类型允许直接推断当前截图路径发生复制。 |

## PipeWire 截图单元

对照本库 [PipeWireScreencap.cpp](../source/Linux/PipeWireScreencap.cpp)（blob `bb24c3338026e4b1ee81f35ce145ce609d1c8fec`）与[固定上游对应文件](https://github.com/MaaXYZ/MaaFramework/blob/d8298517762d9c673dd0474864e01e619bb17eb0/source/MaaLinuxControlUnit/Screencap/PipeWireScreencap.cpp)（blob `c147ca4a1a16d60770527f7fb2ae77d1fa510e5f`）。两边大部分 PipeWire 帮助函数相同；截图结果还经过本库公共发布层，不能只比较后端 bool/图像。

| 范围 | 当前结论和证据 | 尚需验证 |
| --- | --- | --- |
| 构造、初始化、关闭 | 两边构造调用 PipeWire 全局初始化，关闭流、core、context 和 loop，但不在此配平全局反初始化；未移交 FD 和跨对象重复提交见 L08/L21。 | 真实 PipeWire 版本的全局所有权、部分初始化失败后的 FD 和句柄计数。 |
| 连接与 Portal FD | 两边区分 Portal FD 和 daemon；上游连接失败后保留 FD 数字，本库提前标记消费且拒绝重复移交。L13/L20 的连接替身验证失败与数字复用模型。 | 真实 Portal 撤权、socket 所有权转移、daemon 节点消失及重建。 |
| 格式声明与解析 | 两边声明带/不带 modifier 的候选，解析尺寸和像素格式；共同的 modifier 协商差异和 RGB 默认/候选问题见 L28/L29；L29 已用真实 PipeWire 1.4.11 SPA builder/filter 验证。L35/L36 用两边原始解析函数和回调及 SPA 替身，验证类型不符或标准解析报错时回退可接受输入，及无效再协商保留旧描述且不通知；L35/L37 又用真实 SPA builder/parser 验证非 video/raw 对象被接受和合法对象解析返回正数时进入回退；L36 将模拟不支持格式的后续缓冲接入双边复制和本库 Manager，观察旧描述解释及发布。 | 真实生产者协商、更多无效对象和截断长度、modifier 与多 plane；不得从源码对照推断实际协商一定失败或异常对象可真实到达。 |
| 初始化等待与流状态 | 两边按尺寸非零判断协商完成，错误状态不统一唤醒等待；L22–L24 使用时间、回调和调度替身验证相关交错。L38 以原始双边方法和同步字段替身观察到锁外日志读取可与回调写入重叠。 | 真实回调顺序、绝对超时、锁竞争和线程检测器结果；本库连接还要求首帧。 |
| 停用、重连与回放 | 停用均请求停流且不清上一帧；上游后端断开后直接失败，本库尝试重新初始化。停流/激活结果被忽略，L07 以替身验证失败后仍等待或回放；超时允许有限旧帧回放，见 L05/L11/L19。 | 真实停流重激活、持续超时、会话代次及已消费 Portal FD 的再授权。 |
| 错误和格式回调 | core EPIPE、流错误/断开均改连接标志但不唤醒帧等待；新格式更新描述而不清旧帧。L06/L23/L24 以回调、等待和缓存替身验证。 | 实际 PipeWire 事件与迟到帧次序、格式变化后是否还有可读取缓存。 |
| process 回调 | 两边排空队列只保留最后一个 buffer，无待取帧时归还；复制成功时清等待标志并通知。L23/L27 对部分回调与数据条件使用替身；L33 注入复制失败和异常，比较归还与通知。 | 实际队列、空 buffer、真实异常边界、线程安全和取消。 |
| 映射与复制 | 两边直接使用已有 data 指针，或按内存类型映射 FD；共同的同步、offset、stride、长度和 chunk flags 边界分别见 L06/L26/L27；L06 用有限数组验证短 stride 重叠及负 stride 转为大无符号长度，L39 用溢出检测器验证超限尺寸的行宽计算；L40 检查 FD 映射偏移并独立验证 Linux memfd 映射语义。 | 真实 DMA-BUF/SHM 驱动和多 plane、映射长度、同步所有权及不同缓冲元数据。 |
| 颜色与帧存储 | 七种格式分支对应；本库自写 YUY2 与上游 OpenCV 不同，同尺寸 BGR 的存储复用及本库可写别名见 L06/L10/L14。 | 固定上游 OpenCV 与真实生产者的格式、色彩范围、奇数宽、别名及整链路对照。 |

上表是函数和关键分支定位，不是分支覆盖率；仍需核对辅助解析函数、资源错误传播和本库 Manager 的所有组合。后续[PipeWire 补审](UPSTREAM_PIPEWIRE_REVIEW.md)增加了初始化回滚、FD 接管前后、空格式、归还失败和多数据段对照，并核对固定 PipeWire 依赖源码。

L35 的 Windows 受控探针可在配置 `docs/audit` 时指定 `MAA_CAPTURE_LIBRARY` 和固定上游的 `MAA_UPSTREAM_SCREENCAP_DIR`，再构建 `pipewire_parse_media` 目标并运行 Release 可执行文件。提取脚本先核验两边源码 blob；SPA 和流对象仍为替身，结果不代表 Linux 端到端验证。

## Windows PrintWindow 截图单元

对照本库 [PrintWindowScreencap.cpp](../source/Windows/PrintWindowScreencap.cpp)（blob `ce93fc4785c691e8e8a1d59f44a5b98661a521a4`）与[上游文件](https://github.com/MaaXYZ/MaaFramework/blob/d8298517762d9c673dd0474864e01e619bb17eb0/source/MaaWin32ControlUnit/Screencap/PrintWindowScreencap.cpp)（blob `21253f91f58134a05e66c2871d95e803fde99beb`），并另核对包装器和管理器；对象测试使用上游源码、真实 Windows API 及部分依赖替身。

| 范围 | 当前结论和证据 | 尚需验证 |
| --- | --- | --- |
| 目标及首图 | 两边均检查窗口、客户区和非零尺寸后同时使用 `PW_CLIENTONLY` 和 `PW_RENDERFULLCONTENT` 请求图像；本库管理器先验证目标身份，见 W21。 | 不同权限、窗口类型和渲染方式；真实 `PrintWindow` 成功是否意味着像素完整。 |
| 弹窗发现与合成 | 上游按根所有者查找最近活动 popup 并将客户区交集覆盖主图，本库未合成。W01/W22/W28 覆盖兄弟弹窗、色键与失败回退。 | 更多弹窗类型、层叠顺序、alpha、DPI 和跨进程窗口；不能以一个 popup 表示完整所有者组。 |
| GDI 对象及失败清理 | 两边创建 DC、位图并用作用域清理；本库读取前尝试解除位图选中但未检查其结果。W19/W27 用替身注入短读取和解除选中失败。 | 每个对象创建和清理失败、真实驱动返回值及句柄计数；失败时原生错误的准确性。 |
| 读取和颜色 | 两边请求自顶向下 32 位 DIB，再丢弃 alpha；上游只检查读取非零，本库要求全部行。W19 有原始方法替身对照。 | 实际驱动短读取、不同色深/颜色空间及渲染类型；替身未覆盖所有源图。 |
| 伪最小化包装器 | 上游在构造时启动 helper，`inactive` 恢复属性但不停止线程；本库在截图路径启动并在释放时停用，见 W09–W11/W25/W26。W10 对 PrintWindow 包装器的构造和停用状态有真实窗口实验。 | 未选中候选的线程开销、多管理器竞争、恢复失败及 FramePool 包装器对应运行时路径。 |
| 管理器调用 | 上游对候选预热、测速并选择；本库多候选取冷样本、清理再激活，见 C06/C16–C19。上游管理器可在测速前构造启动 helper 的候选。 | 多候选交错、候选失败/清理、目标变化及实际连接时延。 |

## Windows DXGI 桌面复制

对照本库 [DesktopDupScreencap.cpp](../source/Windows/DesktopDupScreencap.cpp)（blob `b8d417216ede95a5ee0a7a99d78e9d4d9e71d5a6`）与[上游文件](https://github.com/MaaXYZ/MaaFramework/blob/d8298517762d9c673dd0474864e01e619bb17eb0/source/MaaWin32ControlUnit/Screencap/DesktopDupScreencap.cpp)（blob `488fa9c11382479776dab52d50ab385d86ca6a96`）；窗口 ROI 和公共帧交付是额外层次。

| 范围 | 当前结论和证据 | 尚需验证 |
| --- | --- | --- |
| 创建与输出选择 | 上游创建默认 D3D 设备、找不到目标时回退首输出；本库在匹配输出的适配器上创建设备并拒绝无效来源/旋转。W15/W32 有模拟工厂和输出实验，C18 有真实同输出会话争用实验。 | 多 GPU、旋转、输出拔插、枚举与设备创建失败；回退不能当作原目标。 |
| 会话复用与布局变化 | 上游以目标监视器及已有 duplication 决定复用；本库还要求全局布局 token 相同。C15 分别用实际快照函数与输出选择替身验证其他显示器信息改变 token、相同目标 token 改变后重建。 | 真实多屏布局变化与设备代次，以及重建成本；不能从两个分离实验断言完整路径一定失败。 |
| 初始化后的首帧 | 上游检查首帧 alpha 后另取一帧，本库直接使用通过检查的首帧；前三次未通过后的第四次分支两边都不再检查。W16 用替身帧序列验证。 | 不同驱动的空白帧、静态画面及可靠有效性判断。 |
| 取帧等待和取消 | 上游单次最多等待 2 秒，本库最多以 20ms 参数轮询并检查操作状态。W38 用原始采帧方法与延迟/取消替身验证调用和资源释放。 | 真正驱动的等待/取消延迟及错误顺序；20ms 不是硬时限。 |
| 错误与资源状态 | ACCESS_LOST 时两边清理范围不同，本库超时还检查设备移除。W23/W32 有分支和资源替身实验。 | 实际设备移除、重连、目标消失和驱动错误。 |
| 帧信息和映射 | 两边未检查仅鼠标更新及保护内容标记；上游返回映射视图，本库在解除映射前复制。W16/W36/W37 有源码与替身证据。 | 真实驱动的映射生命周期、鼠标更新、受保护内容标志；不尝试绕过系统保护。 |
| 窗口范围及公开交付 | 两边窗口路径从桌面图裁剪 ROI，本库公共 C 接口及绑定会复制包含行间隙的跨度，见 W31；上游 Framework 还可能后处理，不能视为同层输出。 | 不同显示布局、尺寸变化和真实发布/绑定组合；确保交付不泄露窗口外像素。 |

## Windows GDI 和 ScreenDC 截图单元

对照本库 [GdiScreencap.cpp](../source/Windows/GdiScreencap.cpp)（blob `546e5abb538d7d0d61e115fb239f623c494d1379`）、[ScreenDCScreencap.cpp](../source/Windows/ScreenDCScreencap.cpp)（blob `b9e46370daf3314c08b8ffabbeea3339387d6c48`）及固定上游的 [GDI](https://github.com/MaaXYZ/MaaFramework/blob/d8298517762d9c673dd0474864e01e619bb17eb0/source/MaaWin32ControlUnit/Screencap/GdiScreencap.cpp)（blob `efafefbe0fea9c15239c7ac4c4cfaa315f0ea039`）、[ScreenDC](https://github.com/MaaXYZ/MaaFramework/blob/d8298517762d9c673dd0474864e01e619bb17eb0/source/MaaWin32ControlUnit/Screencap/ScreenDCScreencap.cpp)（blob `6f4da0f85c92c975912854fba66ce0e799f3de99`）。窗口和管理器前置层另行考虑。

| 范围 | 当前结论和证据 | 尚需验证 |
| --- | --- | --- |
| 来源与窗口状态 | GDI 使用窗口 DC，ScreenDC 使用屏幕 DC；本库对目标身份、逻辑最小化和屏幕几何有额外前置检查，上游 ScreenDC 还尝试调整窗口。见 W12–W14/W17/W21。 | 各窗口类型、权限、遮挡及跨屏条件；屏幕 DC 不保证目标像素不受覆盖。 |
| 复制操作 | 四条原始后端路径均使用 `SRCCOPY`，未加 `CAPTUREBLT`。W08 参数替身确认；独立屏幕 DC 单机实验两种标志都捕获了自建绿色 layered 窗口。 | 不同源 DC、窗口样式和 Windows 版本的图像，不据参数直接断言漏捕或完整性。 |
| 读回与格式 | 上游从设备相关 bitmap 按字节读取并接受非零短读；本库请求顶向下 32 位 DIB 并要求全部行。W08 的替身及独立 GDI 格式实验覆盖部分分支。 | 实际目标的设备相关 bitmap 色深、短读、行距及驱动行为。 |
| 选择关系与清理 | 本库尝试读前解除 bitmap 选中但未验证成功；失败注入的读取和删除行为见 W27。两边均依靠作用域清理 DC 和 bitmap。 | 真实选择、删除及 DC 失败和句柄计数；替身不能证明永久泄漏。 |

## Windows FramePool 截图单元

对照本库 [FramePoolScreencap.cpp](../source/Windows/FramePoolScreencap.cpp)（blob `eee8134306aba1ebdb326d9b201da016e1694cca`）与[固定上游](https://github.com/MaaXYZ/MaaFramework/blob/d8298517762d9c673dd0474864e01e619bb17eb0/source/MaaWin32ControlUnit/Screencap/FramePoolScreencap.cpp)（blob `ec4c2f0c2dc6b047351cf2be9d6d58b0239c0198`）。下列记录标记已经检查的路径与实验限制，不等同于所有分支的测试覆盖。

| 范围 | 当前结论和证据 | 尚需验证 |
| --- | --- | --- |
| 线程和资源创建 | 上游使用设备及 swap chain 和普通帧池，本库使用设备、专用工作线程及自由线程帧池，见 W07/W24。首次初始化和重建失败清理路径见 W30/W35。 | 旧系统、不同公寓和调度线程、每步失败时真实 COM 资源计数。 |
| 属性、授权和启动 | 两边尝试关闭边框及光标，本库排除辅助窗口，上游尝试包含，见 W02。C10 的双边提取实验确认授权等待传入 5 秒、模拟等待中断后初始化仍继续启动。 | 真实授权完成、拒绝、等待与取消、不同系统属性支持；替身未运行完整会话。 |
| 队列和新鲜度 | 上游无界清旧帧，本库限制次数并检查原生时间；可选缓存刷新还可能读取请求前入队的帧。见 W04/W05/W33。 | 真实高帧率单缓冲持续补帧、原生时间重复/回退、背景刷新和调用竞争。 |
| 无帧、会话关闭 | 上游默认回放缓存，本库可选回放且无帧时检查关闭和设备状态；普通已取帧交付与首帧复验的关闭检查不同。W29 使用无帧分支与替身注入关闭和设备丢失；见 W03/W18/W29/W34。 | 真实 Closed 事件、设备移除及已有帧的交错；人为标志注入不证明系统时序。 |
| 大小和裁剪 | 两边尺寸变化均重建，本库校验帧内容与纹理尺寸并拒绝越界，上游调整裁剪区域；见 W06/W18/W30。 | 重建后真实无帧、旧纹理、不同 DPI 与窗口边界，及每个尺寸查询失败。 |
| 读取和清理 | 两边映射 staging 纹理、按客户区转换；本库停用时清会话与设备，上游保留部分设备指针与缓存。见 W18/W24。 | 各个映射及异常出口、事件撤销、循环重建后的真实资源计数；非空指针本身不证明泄漏。 |

## Windows 显示器快照与 DPI

W39 在实际显示配置查询和双次快照路径中，仅对线程 DPI 切换注入进入或恢复失败。失败时快照仍报告成功；恢复失败后线程上下文被观察到改变。该实验没有证明真实切换会失败；本机首显示器几何不变，第二显示器从正常 `2560×1440` 变为 `1707×960`。截图入口和上游 Manager 的 DPI 行为另见 W20。

## macOS ScreenCaptureKit 截图单元

对照本库 [ScreenCaptureKitScreencap.mm](../source/MacOS/ScreenCaptureKitScreencap.mm)（blob `258181a381310d05219a12e48ef52dc9e3f006b4`）、[来源解析](../source/MacOS/MonitorSnapshot.mm)（blob `fa951ed6cfdb7afedaf5552ce3c335657af77cc7`）和[固定上游截图文件](https://github.com/MaaXYZ/MaaFramework/blob/d8298517762d9c673dd0474864e01e619bb17eb0/source/MaaMacOSControlUnit/Screencap/ScreenCaptureKitScreencap.mm)（blob `411ea98920c0cc33212be53546338cadbcf3cb97`）。本表为源码路径审阅，未运行 macOS 原生实现。

| 范围 | 当前结论和证据 | 尚需验证 |
| --- | --- | --- |
| 目标查找及身份 | 上游窗口按 ID 查找，显示器使用首项；本库显式选择显示器或窗口并核对拥有进程，镜像显示器身份被视为不明确。M01/M04/M06 描述差异及身份碰撞条件。 | 实际窗口 ID 复用、进程信息权限、镜像布局和切换。 |
| 滤镜及几何 | 上游窗口使用 frame 的 point 尺寸，本库使用 filter 的像素比例并比较来源尺寸；本库来源解析中尚有未检查 nil filter 和无效几何的条件路径；M08 的源码表达式探针覆盖非有限值、负数及超出 32 位的尺寸。见 M01/M08。 | Retina、跨屏、混合比例、窗口边框以及 nil filter 故障注入。 |
| 配置与内容 | 两边请求 BGRA、sRGB 且不显示光标；本库额外指定忽略单窗口阴影，见 M02。 | 各系统版本的实际阴影、颜色和像素结果；属性差异本身不证明每次输出都不同。 |
| 异步等待 | 上游共享内容与截图共同等待 5 秒；本库分别等待共享内容与截图，来源复验可能增加请求次数，回调持锁还影响等待。见 M03/M07。 | 真实系统调用次数、耗时、权限提示、超时与迟到回调交错；现有锁探针不是 macOS 端到端实验。 |
| 样本和像素缓冲 | 上游收到非空 sample 即标记成功，转换可产生空图；本库检查像素格式及锁定结果，空图最终失败。M05 使用上游原始转换函数及像素缓冲替身，验证锁定失败后仍读取和解锁、不同格式字段仍按 BGRA 转换，以及模拟转换异常时未解锁。 | 缺失缓冲、异常格式、锁定失败、行距及转换异常的系统级注入；替身没有运行真实 CoreVideo 或本库 macOS 回调。 |
| 完成与释放 | 本库回调只持共享状态并用作用域解除像素锁；上游在截图回调中释放 filter/config 并发信号。两边均依赖系统完成回调；仅凭路径不能断言超时后的系统资源何时释放。 | 回调永不执行、超时后到达及应用退出时的对象生命周期，需实际 macOS 仪器与故障注入。 |

这些条目没有覆盖 ScreenCaptureKit、CoreVideo 和 WindowServer 的所有版本或组合，也不能证明两边的完整发布路径等价。

## 上游异步动作队列

固定上游 [AsyncRunner.hpp](https://github.com/MaaXYZ/MaaFramework/blob/d8298517762d9c673dd0474864e01e619bb17eb0/source/MaaFramework/Base/AsyncRunner.hpp) 的工作循环与清队列路径经过 Git blob 校验。本库没有同层异步动作队列。

| 范围 | 当前结论和证据 | 尚需验证 |
| --- | --- | --- |
| 工作线程异常 | S16 原样提取工作循环，以替身回调验证异常逃逸线程；未运行完整 Controller 或其 OpenCV。 | 完整构建下可触发的异常、调用链与进程行为。 |
| 清队列与等待 | S17 原样提取 `post`、`clear`、`working` 和 `wait`；受控旧动作在清队列后完成时，完成标记从 2 回退到 1，等待被清除 ID 在观察期内未返回；另以完整上游队列类及提取的 Controller 截图、停止和等待方法复现；停止后等待运行中截图可返回 Invalid，而模拟截图尚未结束。Controller 的其余部分、动作分派及截图单元为替身。 | 完整 Controller 中停止、截图及等待交错；其他实例增加全局 ID、后续提交与多等待者的影响。 |


## 本库图像辅助接口

| 范围 | 当前结论和证据 | 尚需验证 |
| --- | --- | --- |
| 通道填充 | C30 直接运行本库 `Image::set_to`：四通道对照成功，五通道在独立 ASan 进程报告读取 `Scalar` 越界。当前源码搜索未发现截图路径调用该方法。 | 固定上游 OpenCV 的等价输入比较，以及调用方对五通道图像的实际需求；不能将辅助接口缺口当成当前截图已触发。 |
| 转换码分发 | C31 的实际头文件探针对枚举可表示范围内的未声明值观察到共享源图，与 `COLOR_NONE` 同一行为；合法 RGB 转换生成独立输出。当前截图调用采用已知表项。 | 固定上游 OpenCV 的错误比较、各绑定或外部 C++ 调用方是否传入无效值；不能据此认定现有截图路径触发。 |
