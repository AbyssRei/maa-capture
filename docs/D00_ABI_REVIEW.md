# 第 0 批：D01–D06 接口评估与兼容性验证

2026-12-18，基线 `07f9222ea372d1813f08f2e1fe6ed23129722f03`，软件 3.0.0、C ABI 3。下方实测描述 ABI 3 历史基线。后续采用 **C ABI 4 / SOVERSION 4**，不向下兼容，不要求保留 27 个导出，不新增兼容用 V2 入口。开发库已切换至 ABI 4，见文末实测；[分批计划](D01_D06_IMPLEMENTATION.md)不包含发布授权。

## 实际验证

在 Windows 11 x64 用 `git archive` 导出基线并写入对应的 `SOURCE_COMMIT`，不含工作区改动；CMake 4.4.3、MSVC 19.52.37029.0、Windows SDK 10.0.28000.0，独立 Release 构建及安装，样例和桌面测试关闭。`af3b9b9b` 至本基线的 include、source、bindings 与根 CMake 配置无差异。历史 DLL 是保留的 R06 开发产物（`1c99b891…-dirty`，查询为 ABI 3），不是未修改的 ABI 2 基线，也不是正式发布包。

| 检查 | FramePool ON | FramePool OFF |
| --- | --- | --- |
| 原生 CTest（1 轮） | 8/8 | 7/7 |
| 运行时功能位 / 已编入方法 | `0xfff` / `0x3f` | `0xfef` / `0x3d` |
| 当前和历史 DLL 的 `MaaWS` 导出，对照 R06 头 | 各 27/27，无多余 | 各 27/27，无多余 |
| 新编译的基线探针 → 当前 / 历史 DLL | 各 3/3 | 各 3/3 |
| 历史 R06 native_smoke、sample_clock → 当前 DLL | 2/2 | 2/2 |
| ABI 2 C 调用程序版本拒绝及短结构不写入 | 2/2 | 2/2 |
| Python 3.13.15 / Node 24.21.0 回归（每套 1 轮） | 18/18、9/9 | 18/18、9/9 |
| 保留的 R06 C#、Java、Go cgo、Rust 示例（每套各 1 次） | 4/4 | 4/4 |
| D03/D04 离线模型（不是新 DLL） | 1/1 | 1/1 |

当前安装 DLL SHA-256：ON `5a78d9f7a01861ba2e8acd00bcdb5ec1e23794aa557635a4bbe37521ad40cd46`；OFF `e34158fd99b4ce91ff41a1b9bc01e84680a21367a6ef7f38ff5466984df9ad45`。MSBuild 提示临时目录增量构建警告 MSB8029，未见构建失败。两套均为新目录。六语言是现有路径烟测，不是新能力或六套新绑定验收；未运行 Linux/macOS、真实 Portal FD 或桌面采集。

复跑：分别安装对应基线的 SDK，再执行 `cmake -S tests/abi3-probe -B <新目录> -A x64 -DCMAKE_PREFIX_PATH=<安装根目录>`、`cmake --build <新目录> --config Release`。将指定安装的 bin 放在 PATH 最前，确认程序目录没有其他同名 DLL，运行 Release 下的 `abi3_baseline.exe` 和 `abi3_candidate.exe`。核对首行 commit、功能位与库哈希。探针只针对 R06，刻意不加入生产 CTest，后续不可修改历史判据来让新库通过。

## 布局与关键证据

- 两套实测 C 字节数：`MaaWSCaptureOptions` 832、`MaaWSFrameInfo` 1584（`limitations` 偏移 60）、高级策略 48、采样结构 56（原生时间/时钟/保留位偏移 40/48/52）。[C++ 布局探针](../tests/abi3-probe/layout.cpp)：CaptureOptions 864、CaptureFrame 1688、ScreencapMgr 3016、CaptureOperation 64，均对齐 8。仅适用于此工具链，不构成跨编译器保证。Manager 内嵌 options，直接追加 C++ 成员也有布局代价。
- [真实 C 调用](../tests/abi3-probe/probe.c)：高级策略声明 47 或 56 字节、非零保留位、未知策略位 32 均返回 `INVALID_ARGUMENT`；自定义来源请求库侧年龄上限返回 `UNSUPPORTED_OPTION`。56 字节存储只声明 48 时，旧库创建成功，尾部 1000 ns 未被识别。不能用伪装成旧尺寸的方式传递新保证。采样查询声明 40 或 64 字节均被拒绝，输出和哨兵不变；56 字节成功。重复停用并销毁后已交付帧仍可读。
- 自定义来源输入尚未分配的 `limitations=0x18`，输出为 `method=0 limitations=0x1c`。当前只是透传未知位，不是系统报告；今后若将这些位定义为遮罩证据，必须处理来源可信性。未声称旧库已实现 D03。
- [已弃用的 ABI 3 兼容方案模型](../tests/abi3-probe/candidate.c)验证了三态解码及扩展结构尺寸、功能位和符号组合。它不包含真实新入口、系统遮罩或年龄运算，不能证明未来库与绑定已双向兼容。

## ABI 4 接口与后续目标（D01–D04 后端行为待实施）

**一个创建入口。** 统一为 `MaaWSManagerCreate(options, error)`，由 `MaaWSCaptureOptions` 内嵌完整策略值；移除 `CreateWithPolicy`、`CreateAdvanced` 两条创建路径，不增加 `AdvancedV2` 或旧版适配。保留其余 25 个 C 导出；以新头与明确的导出名单为准，不为凑数量保留废弃函数。C++ 和六语言直接提供同一份具名配置及默认值。创建时验证并复制配置，之后不可变。

**布局。** 对外只使用固定宽度整数、稳定的 C 类型及明确的枚举数值。独立输入输出结构带 `struct_size`，精确校验后再读写；内嵌策略不单独传指针、不重复版本头。未知标志、非零保留位拒绝；输出失败不写入。ABI 3 与 4 不混用，先查 ABI 再配置其余签名；静态导入遇到缺失符号也不得回退。Windows 同名入口的尺寸防护不能替代版本检查。Linux/macOS 加载名、原生清单、SDK、绑定和 wheel 同步升代。软件版本与发布安排属于 D07。

| x64 接口布局 | 大小 | 内容 |
| --- | ---: | --- |
| 创建配置 | 880 B | `struct_size`、`reserved`、目标、方法掩码、偏移 832 的内嵌策略 |
| 策略 | 48 B | 6 个 u64：flags、库侧最大年龄、原生最大年龄、连接/取图/首帧超时。时长单位 ns，0 表示不设限。 |
| 采样元数据 | 64 B | 帧级 `protected_content_status` 为独立 u32，偏移 56；其后保留位为零。库侧、原生及交付时间分别表达。 |

**D01：严格等待是默认语义。** PipeWire 使用独立缓存开关（`0x20`），只在对应后端已编入且目标/方法匹配时允许。无需为旧库默认回放做分支。缓存只是许可，不强制选择方法；只能在同会话、同格式、有效来源、无更新超时且满足全部策略时复用，不能绕过 `FRESH_ONLY`。

**D02：从调用方借用 FD，库持有专用副本。** 不再要求调用方猜测[后端接管点](../source/Linux/PipeWireScreencap.cpp#L511-L531)。Portal 目标创建期间调用方保持原 FD 有效；库在创建返回前以 close-on-exec 方式复制，成功或失败均不关闭调用方原件。原件归调用方关闭，不用于再建第二条 PipeWire 连接。副本必须由唯一所有者管理，配置中的整数不能充当可重用凭据。复制失败立即报错，后续失败、未连接即销毁、移交前退出均须释放未移交的副本。调用 `pw_context_connect_fd` 后按所支持版本的所有权规则处理，包括失败分支，实施前核实并注入验证。停用结束会话、清缓存、废弃迟到结果；Portal 已消费后重连返回 `INVALID_STATE`，新授权建新 Manager。显式 daemon 目标独立重连，不允许从 Portal 降级。C++ 直接构造与绑定须采用相同所有权语义。

**D03：独立三态。** `0 UNKNOWN`、`1 NOT_REPORTED_MASKED`、`2 MASKED`，只从可信的内置 DXGI 帧报告生成。窗口 ROI 沿用所属输出报告；其他后端、无报告、自定义来源强制未知。未知编码按未知处理，不以黑像素推断。不再借用 `limitations` 或采样标志。回放、暂存保留原值，不因状态本身拒绝交付。

**D04：独立参数。** `max_native_sample_age_ns` 与 `max_sample_age_ns` 同时设置时取逻辑与。仅在同域可信时间下判断，优先支持 FramePool 和 DXGI。单帧无证据不得用库侧时间兜底，暂存、回放、解绑后实际交付前均复验。

[ABI 4 独立模型](../tests/abi3-probe/abi4_model.c)复用基线目标值类型，未链接任何截图 DLL。在上述两套 Windows x64 Release SDK 头配置下各 1/1 通过：检验候选布局及偏移、版本拒绝、错误尺寸/保留位/标志、双年龄值独立、缺能力拒绝和可信来源三态。复跑前述独立工程的 `abi4_model` 目标。它不是实际 ABI 4 库；模型不验证 FD 生命周期、真实年龄运算、系统遮罩、跨语言调用或其他平台布局。

候选错误映射：无效尺寸、保留位或未知标志用 `INVALID_ARGUMENT`，方法未编入用 `METHOD_UNAVAILABLE`，缺少必要策略能力用 `UNSUPPORTED_OPTION`；已选后端单帧原生时间未知、未来、域不匹配或超龄建议 `STALE_FRAME` 并区分诊断原因。取消和总期限错误不能被缓存或年龄错误覆盖。新策略不替换旧库侧年龄限制；两者均设置时都须满足。

## 能力矩阵与绑定迁移

| 目标 / 方法 | 当前证据 | D01–D06 实施要求 |
| --- | --- | --- |
| Windows x64 FramePool | 开关控制编入，窗口，QPC | D04 有有效原生时间才可通过；允许伪最小化不等于零副作用。 |
| Windows x64 DXGI 输出 / ROI | 两配置均编入，QPC，ROI 可能激活 | D03 同一输出报告；D04 仅指针更新无可信时间时拒绝；严格后台排除 ROI。 |
| GDI、PrintWindow、ScreenDC | 仅库侧时间 | 不满足 D04；严格后台排除 ScreenDC。 |
| Linux x64 PipeWire | 编译依赖 PipeWire/libdrm；本批只查源码 | D01/D02；无可信原生时钟时拒绝 D04。不得将可选回放当成强制选中。 |
| Linux x64 Wlr / macOS ARM64 ScreenCaptureKit | 依赖合成器协议 / TCC；本批未运行 | 保留各自授权边界，D03 未知、D04 无证据时拒绝。 |
| 自定义 provider | 本批回调实测 | 禁止伪造 D03；不支持 D04，也不得通过 provider 绕开来源验证。 |

D05/D06：创建校验与实际候选构造使用相同的必要能力过滤条件，在试用前排除不合规方法；编入、可请求、连接成功和实机验收四者分开。新功能位值在接口冻结时分配，不能仅凭 ABI 4 推断具体后端支持。

| 绑定 | 迁移检查点 |
| --- | --- |
| Python | ctypes 生成内嵌策略和采样类型，冻结对象暴露三态；明确 Portal 原件归调用方。 |
| Node.js | Koffi 单一创建签名，TypeScript 具名选项与三态；拒绝不安全的 Number 纳秒值。 |
| C# | P/Invoke 使用单一创建签名和固定宽度字段；校验布局与对齐。 |
| Java | JNA 按值嵌入策略，显式字段顺序；检查有符号 long 范围。 |
| Rust | `repr(C)` 生成类型，使用具名配置和默认值，移除旧创建符号解析。 |
| Go | 按现有平台范围更新符号与布局，验证 cgo 和非 cgo 路径。 |

生产验收以 ABI 4 同代调用成功、错代明确拒绝为准。旧 ABI 3 组合只作负例，历史探针保持原样并针对原基线运行。同步更换旧的符号相等门禁，不再以旧消费者可运行为目标。不得把本次模型验证当作生产 ABI 4 或六语言已交付。

## ABI 4 开发库本地验证（2026-12-18）

以下为基于 `07f9222e` 的首轮本地结果，早于审查修复和最终提交。先用旧头构建新契约测试，MSVC 报 C2039（配置没有 `policy`），再切换实现。上文独立探针只使用冻结的 ABI 3 SDK，不能用新头覆盖基线。

- Windows x64 Release，FramePool ON/OFF，各运行一次 `ctest -C Release -LE desktop --output-on-failure`，8/8、7/7。安装式组件消费者各通过一次。各运行一次 `python scripts/check-legacy-c-consumer.py --prefix <安装目录>`，实际 25 个 MaaWS 导出，旧版本、832 B 配置及 56 B 采样输出均拒绝，短输出未写入。
- 两套 DLL 分别通过 Python 19/19、Node 9/9、Go cgo 8/8、Rust 5/5（Debug 调用方）、Java 34 项检查和 C# 示例。Python 和 Node 另用真实 ABI 3 DLL 验证拒绝加载。TypeScript 严格检查通过。
- Zig 交叉编译 Linux x64 Release（PipeWire/Wlr 均关闭），SONAME `libmaa-capture.so.4`；WSL 运行五个原生测试 5/5、Python 19/19。发布资产离线回归 9/9。
- 首轮本地验证未执行真实桌面、macOS、远端 CI 或最终聚合 wheel 安装。PipeWire 暂不编入，遮罩状态未知，显式 PipeWire 缓存和非零原生年龄上限均拒绝。未发布。

## ABI 4 三平台 CI（2026-12-18）

`main` 推送 [1a9c5dd8](https://github.com/AbyssRei/maa-capture/commit/1a9c5dd8531c557f3273689990525fe028d029ae) 后，[GitHub Actions #50225788852](https://github.com/AbyssRei/maa-capture/actions/runs/50225788852) 首次运行即成功，无重试：13 项成功、0 项失败，`release` 和 `publish-pypi` 按分支规则跳过。以下为包含 R01–R04、S01 的提交结果，不替换前述历史数据。

| 构建任务 | 原生 CTest（无桌面） | Python 源码绑定（3.12 / 3.x） |
| --- | --- | --- |
| [Windows x64](https://github.com/AbyssRei/maa-capture/actions/runs/50225788852/job/154903855032) | Release，FramePool ON 8/8、OFF 7/7 | ON 各 21/21；OFF 未单独运行 Python |
| [Linux x64](https://github.com/AbyssRei/maa-capture/actions/runs/50225788852/job/154903854723) | 5/5 | 各 21/21 |
| [macOS ARM64](https://github.com/AbyssRei/maa-capture/actions/runs/50225788852/job/154903855037) | 5/5 | 各 21/21 |

- **C 接口与 SDK：** 三平台均核对 25 个 `MaaWS` 导出和同代调用，验证 ABI 3 调用方拒绝新库、旧配置拒绝及短采样输出不写入。三平台解包后消费 SDK 均成功；日志确认 Linux SONAME `libmaa-capture.so.4`、macOS install name `@rpath/libmaa-capture.4.dylib`。
- **反向错代：** Windows 同代绑定运行通过；另从 `07f9222e` 构建真实 ABI 3 Release DLL（FramePool OFF），Python、Node.js、C#、Java、Rust、Go 六种 ABI 4 绑定均明确拒绝（6/6）。复跑步骤见[构建说明](BUILDING.md)。
- **分发验证：** 三平台分别从独立源码包重建并运行安装消费者（3/3）。最终聚合 wheel 在三平台的 Python 3.12 和 3.x 上安装并运行（6/6），每次 21/21。

第 0 批接口切换验收通过。上述结果仅覆盖该提交的 CI 候选产物，不是正式发布或真实桌面验收。PipeWire 未编入，D03 系统遮罩报告和 D04 原生年龄限制仍待后端实施。
