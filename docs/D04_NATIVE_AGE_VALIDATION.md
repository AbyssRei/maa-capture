# D04：独立原生采样年龄上限（2026-12-21）

## 行为与范围

ABI 4 的 `max_native_sample_age_ns` 非零时只接受 Windows DXGI 整屏、所属输出 ROI 和已编入的 FramePool 的可信 QPC 证据；零不查原生当前时间。Windows 功能位 16384 与方法可用性分开。创建验证和 Manager 构造候选都按原授权集合过滤，无合格方法为 `UNSUPPORTED_OPTION`，原本不可用的方法仍为 `METHOD_UNAVAILABLE`。无能力的后端不会先被试用。库侧上限、原生上限和 `fresh_only` 独立取交集；不换算或相减两个时钟域，不保证实际渲染时刻。

[操作策略](../include/maa-capture/CaptureControl.hpp)以同域当前值检查原始样本；等于上限允许，无效值、未知域、未来值或过龄返回 `STALE_FRAME`。FramePool 在更新去重时间及后台缓存前额外拒绝无效或未来时间，后台不持有前台取消句柄或年龄预算。有效重复时间沿用原无更新语义。公共层复制后、候选试用及正式选取解绑后、Manager 分配交付编号前复验。暂存过期先重采，缓存不刷新采样时间，取消与操作期限优先。详见[集成契约](INTEGRATION.md)。

## 远端 CI（2026-12-21）

`main` 推送 `9354cbf2d03b2ea67304906288047d7c05c3210f` 触发[构建与发布 #44](https://github.com/AbyssRei/maa-capture/actions/runs/50758827039)，结论 **Success**。耗时 10 分 58 秒，7 个产物；14 个任务通过、0 个失败，`release` 和 `publish-pypi` 按条件跳过，未发布。下文各轮“未运行远端 CI”指推送前的本地验证阶段。

- Windows x64、Linux x64、macOS arm64 构建均通过。[Windows 任务](https://github.com/AbyssRei/maa-capture/actions/runs/50758827039/job/156632860190)覆盖 FramePool 开关、原生年龄离线诊断、六语言策略矩阵、真实 D03 ABI 4 对照及 ABI 3 拒绝、SDK 解包消费。
- Python 绑定打包通过，最终 wheel 验证 6/6，三平台源码重建 3/3。
- [隔离 PipeWire 回归](https://github.com/AbyssRei/maa-capture/actions/runs/50758827039/job/156632860211)：Ubuntu 26.04.1、GCC 15.2.0、CMake 4.5.1、Python 3.14.4、PipeWire 1.6.2、WirePlumber 0.5.13。状态 CTest 29/29、协议 CTest 1/1；主场景 68/68、生命周期 4/4、策略 34/34，共 106/106，摘要计时 186 秒。正式 SDK 未启用 PipeWire。

GitHub API 限流后通过 Actions 网页核对提交、任务状态和回归摘要。页面列出 4 条 macOS arm64 运行器容量提示，相关任务均通过。CI 不替代[实机验收](D04_DESKTOP_VALIDATION.md)，也不改变专用整屏未测和 DXGI ROI 过龄回放未稳定触发的结论。

## R6 夹具修复后追加回归（2026-12-21）

仅调整测试窗口重绘处理，沿用下节三套二进制及工具链，两个 Release 哈希均与 R6 清单一致。[离线测试](../tests/test_native_age_diagnostic.py)验证只在冻结、自有 HWND、WM_PAINT 三条件同时满足时，才在默认消息派发之后恢复原位图；Windows 与 WSL 各 20/20。Windows Python 发现模式 71 通过、1 项平台跳过，项目与 FFI 一致性通过。

Windows Release ON 17/17、OFF 16/16、Debug ON 17/17，专项 120+90+12=222/222。两个新安装前缀的 SDK 兼容与导出、六语言普通消费、TypeScript 通过；单轮年龄矩阵 156/156，六种历史库错误输入均被拒绝。WSL 普通 CTest 11/11、Python 22/22；隔离 PipeWire 状态 870/870，协议 68+4+34（178.08 秒，`/tmp/tmp.ACkNjwLDLc`）。重绘对照及自然回放分组见[实机记录](D04_DESKTOP_VALIDATION.md)。未运行远端 CI。

## D04-R6：第五次独立审查整改

本节为最新结果。Windows 11 x64、MSVC 19.52、SDK 10.0.28000.0、CMake 4.4.3；既有三套构建，工具链及专项命令同下文。测试新增独立断言，未削弱既有门槛。

- [工作线程测试](../tests/windows_framepool_errors.cpp)：固定原生帧 12 ms、初始 QPC 10 ms、上限 1.5 ms。模拟定时器创建期间暂停 3 ms，修复前 3/3 `elapsed=4000000 waits=1 code=17`，修复后 3/3 `elapsed=3000000 waits=0 code=0`。暂停 1.8 ms 则由等待 1 ms 缩为剩余 0.2 ms。每轮先复查 QPC 再决定是否等待，保留预算耗尽、取消、期限、窗口关闭和过龄检查。
- 在夹具中按生产接口声明虚函数，使用真实工作线程和派生覆写计数。`git archive 7522dcc2` 独立 Release ON 历史副本零上限 3/3 `host=1 worker=0`。R5 零上限及严格模式各 3/3 `host=1 worker=1`；限定调用 FramePool 自身实现后各 3/3 恢复 `host=1 worker=0`，后台缓存仍更新到样本 2。前台错误快照统一由作用域对象报告，保留空闲线程隔离。Python、Node 探针区分运行模式和帧数，命令参数兼容。
- Release ON/OFF DLL SHA-256 分别为 `2c8420c339678a4e71953062f406208cad94a9c18a08717edc4f452ed904b81e`、`3b7cf1c63bd065971e1638954989d21ca67efa60eb6a01ecfea1532ead2cb5c3`，均与清单一致。Release ON 17/17、OFF 16/16、Debug ON 17/17，专项重复 120+90+12=222/222。双 SDK 兼容性与导出、普通六语言及 TypeScript 均通过；策略矩阵 156/156，六种不合格历史对照均拒绝。Windows Python 离线 70 通过、1 平台跳过；项目和 FFI 检查通过。
- WSL AlmaLinux 10.2：普通 CTest 11/11、Python 22/22；隔离 PipeWire 状态 870/870、协议 68+4+34（176.69 秒，`/tmp/tmp.blY6e0lFy7`）。正式 SDK 未开启 PipeWire，未运行远端 CI。创建误判、停用漏报及本轮实机未通过项单列在[实机记录](D04_DESKTOP_VALIDATION.md)。

## D04-R5：第四次独立审查整改

本节为 R5 历史结果。沿用 R4 工具链；历史记录不合并计数。

- [FramePool 边界](../tests/windows_framepool_errors.cpp)：帧时间 12 ms，初次 QPC 10 ms，定时器创建期间模拟暂停 5 ms。旧版上限 3 ms 等限、超出 1 ns 两组各 3/3 均 `code=17 waits=0 maps=0 FramePool native wait expired`。预算耗尽时只停止主动等待，复查 QPC。修复后各 3/3：等限 `code=0 waits=0 maps=1`；超限 `code=17 waits=0 maps=0 Native sample is too old`。原时钟停滞负例保留。最终读时注入取消、超期、窗口关闭均不映射。追加 Release ON 全套 17/17、FramePool 专项 30/30。
- 零原生上限兼容：从 `git archive 7522dcc2` 独立构建 Windows Release ON，在历史测试源码副本及当前夹具加入相同的 `check_bound_library_age`。先建立缓存，绑定仅库侧 1 ns 上限，再通知后台读回另一张。历史 3/3 `sample=1 marker=9`，整改前 3/3 `sample=2 marker=42`，整改后 3/3 恢复历史值。仅严格原生策略隔离绑定操作；严格样本仍为 `replay=2 new=3`。普通前台、前台接管和空闲刷新分别使用具名读取模式。
- [DXGI 序列](../tests/windows_dxgi_mask.cpp)：原混合 100 帧仅 50 帧无时间。恢复 `7522dcc2` 原 Manager 100 帧连续无时间场景，逐文本比对其原始主流程及资源断言一致；混合 100 帧另开 Manager 和独立资源计数，另保留严格年龄序列。未通过放宽历史断言解决问题。
- Windows Release ON 17/17、OFF 16/16、Debug ON 17/17，专项重复 120+90+12=222/222；两套正式 SDK 兼容、公开导出、六语言消费及 TypeScript 通过。年龄矩阵 156/156，六种历史库错误来源均拒绝。Release ON/OFF SHA-256 分别为 `30be3c5392dba72d21d07be1558618547d23e8c6d6736d8c5822779a381971db`、`e0df1de439e32a59537291b2591bd804676225cce8120db9bdcb6a826f2794d1`，均匹配清单。
- WSL Linux 普通 11/11、Python 22/22；隔离 PipeWire 状态 870/870，协议 68+4+34（179.59 秒，`/tmp/tmp.wzGoC6TZWB`）。正式 SDK 未开启 PipeWire。Windows 离线 68 通过、1 平台跳过；项目及 FFI 一致性通过。连接超时脚本误分类、实机结果和未触发项见[实机验收](D04_DESKTOP_VALIDATION.md)。未跑远端 CI。

## D04-R4：第三次独立审查整改

本节为 R4 历史结果。工具链同下文，Windows x64 MSVC 19.52、Windows SDK 10.0.28000.0、CMake 4.4.3。均为本地工作树，未运行远端 CI。

- [FramePool 工作线程回归](../tests/windows_framepool_errors.cpp)固定先绑定、再让后台消费通知、最后前台回放并接管新帧。初版夹具未清除模拟无更新状态，未取得下一帧，不计。修复前时间 11000 / 12000 ns 两张不同样本 3/3 `bound idle replay=2 new=2`；修复后 3/3 `replay=2 new=3`。空闲线程在采集锁内暂时移开已绑定操作，结束后恢复；前后台共用 FramePool 发布路径，公共层不再按方法推断谁提交编号。另验已过期的前台操作不阻碍后台刷新、刷新不覆盖前台错误、关闭时在工作线程直接清理。扩展后 Release 30/30、Debug 3/3。
- 同一正时间戳再次出现时已经超过上限 1 ns，禁缓存：修复前 3/3 `expired duplicate code=17 maps=1`，修复后 3/3 为 11，不增加映射。零值、无时钟、未来值不冒充正常重复帧，新样本仍在映射前查年龄。定时器替身模拟预算两次取时之间耗尽 5 ms，修复前 3/3 `preempted waits=1 expected=0`；两种期限共用一次单调时钟快照后不主动睡眠。该验证不保证系统调度时延。
- [Manager 公共缓存回归](../tests/native_age_manager.cpp)仅替代原生读图，真实公共层执行缓存填充和回放。暂存帧初检过龄、解绑后过龄两路各 2/2 复现 17 覆盖 11。现仅当次操作按方法、会话、样本号排除已拒帧，保留 `TIMEOUT` 原消息和 HRESULT；下一次普通回放仍报过龄，其他合格缓存与零上限不受影响。共用 Manager 夹具，独立 Release ON 三项各三次 9/9。
- 严格策略 + PipeWire 缓存 + 显式未编入的 FramePool，修复前两次真实 C 创建均为 3。现在 OFF 返回 4，ON 或零上限返回 3；未知标志、无效选项保留字段返回 1。[C 创建测试](../tests/native_age.cpp)在两配置均通过，Python 前置拒绝另见[绑定说明](../bindings/python/README.md)。
- Windows Release ON 17/17、OFF 16/16、Debug ON 17/17。按下文专项命令重复 120+90+12=222/222。两个正式安装 SDK 的 25 项导出与兼容性检查、六语言普通消费及 TypeScript 均通过；六语言策略矩阵单轮 156/156，真实 D03 两库和六种错误输入对照通过。Release ON/OFF DLL SHA-256 与清单相符，分别为 `b2b1cd619fbe9922b85ac0643f748d730a1b2c4581e32001f6833040b488f353`、`d87e723397901c44b89aeb835709901926ce68e529b1c0e48e96b973f534715c`。
- WSL AlmaLinux 10.2：普通 CTest 11/11、Python 22/22，隔离 PipeWire 状态 870/870、协议 68+4+34（178.64 秒，`/tmp/tmp.SniwkooBIE`），正式 SDK 关闭 PipeWire。Windows 离线测试编写中间版本有 7 个夹具错误（未定义 Error 和重试索引越界），完成后 67 通过、1 项平台跳过。项目校验、FFI 一致性通过。实机与未触发项见[独立验收](D04_DESKTOP_VALIDATION.md)。

## D04-R3：第二次独立审查整改

本节为本轮结果，以下 R2 及更早记录保留，不合并计数。沿用下文 Windows 11 x64、MSVC 19.52、CMake 4.4.3 和 WSL AlmaLinux 10.2 工具链。按授权收紧原拒帧恢复断言，不放宽历史成功条件。

- [FramePool 回归](../tests/windows_framepool_errors.cpp)：缓存样本编号 2、水位 120 ticks。候选 130 ticks，上限 1000 ns，当前 14001 ns，或先为 14000 ns、映射后升至 14001 ns。修复前分别 3/3 `maps=3 watermark=130 ids=2->4`。前台先核验年龄，映射后仍复验，等窗口存活检查通过才一起提交去重水位和样本编号。修复后分别 3/3 `maps=2/3 watermark=120 ids=2->3`，旧缓存内容未被拒帧替换。另复现关闭发生在公共发布期间时 `consumed sample=1`，现不消耗编号。这不要求 Manager 已成功取到、后来丢弃的样本回滚编号。
- 相对计时器旧换算在剩余 1、99、101、999999 ns 时请求 100、100、200、1000000 ns。目标向上取整，预算向下取整，剩余不足一个 tick 时仅复查。四个反例及 100、1000000 ns 整数边界均通过。前台接管排队帧和空闲刷新改用具名模式。十种等待场景表驱动，共用有效缓存种子夹具。
- [Manager 对照](../tests/native_age_manager.cpp)：实际取 `7522dcc2` 的 Manager 与整改前后版本分别运行零上限连接、取图用例，每组均为历史 3/3 通过、整改前 3/3 失败、整改后 3/3 通过。单候选失败保留原后端错误；取图解绑失败或已判中断时恢复基线优先级。非零上限保留严格检查。另验单独启用库侧上限时的暂存与回放。独立 Debug、Release Manager 各 10/10。
- [绑定说明](../bindings/README.md)区分无可信方法 3 与未编入方法 4。对照下文相同四库顺序，12/12；OFF `0x6fcf [0,0,4,3,3,3,0]`。两个安装 SDK 逐名导出及 ABI 消费检查 2/2、六语言普通测试与 TypeScript 通过。单轮六语言年龄矩阵 156/156，真实 D03 ON/OFF 对照及六种错误来源均按预期处理。
- Release ON/OFF 清单与 DLL SHA-256 一致，分别为 `2769c6e85d717bc35390ac30e4e0741e6361ae1eb6c360b81862b096953c5361`、`c7ed4572fedf6741909ba0befd227e2c8719cf6abd0ce622b29374b09fb345aa`。Windows 专项重复 ON 120、OFF 90、Debug ON 12，222/222。Linux 普通 CTest 11/11、Python 22/22；隔离 PipeWire 状态 870/870、协议 68+4+34（185.02 秒，`/tmp/tmp.QrCY1MM67o`）。正式 SDK 仍关闭 PipeWire，未运行远端 CI。

### 日志故障与实机复验

[独立进程](../tests/logger_exception.cpp)用 `set_terminate` 将异常终止映射为退出 86。旧版 Release 接收器抛异常、消息复制失败各 10/10 退出 86；插入、操纵器、分配错误也各 10/10 未通过。现记录器捕获可传播的构造、插入、输出及接收器异常，失败日志不交付，随后正常日志仍可用。不承诺处理进程内存耗尽、宿主直接终止或标准库内部 `noexcept` 终止。

首次 Debug 全套 16/17，`logger_exception_output` 单测 3/3 退出 86，外层命令退出码未反映 CTest 失败。定位为全局分配故障先击中 MSVC Debug 的 `noexcept` 迭代器代理。改为输出阶段仅注入实际字符缓冲区大小以上的分配，并断言故障确已触发；同一新测试配旧日志头，Debug、Release 各 3/3 仍退出 86。最终 Windows Release ON 17/17、OFF 16/16、Debug ON 17/17；三套各加 `ctest --test-dir <目录> -C <配置> -R '^logger_exception_' --repeat until-fail:10 --output-on-failure` 均 50/50，Linux 同组 50/50。逐套核对退出和通过数。另在 FramePool 工作线程替身上让宿主接收器仅遇到 `event=native_wait` 就抛异常，断言确实收到该事件、仍成功交付原样本；Release ON 30/30、Debug ON 3/3，两套全量复跑各 17/17。Windows 离线 Python 59 通过、1 项平台跳过。

[实机记录](D04_DESKTOP_VALIDATION.md)按关闭诊断的同策略对比，另组开诊断统计，不将耗时差异归因为单一改动。5 s 及 1 ns 两项在两组中均各 100/100 符合预期。两窗口方法各 3/3 验到连接暂存与自然回放。未触发实机过龄暂存重采或过龄回放拒绝。专用整屏只验证离线反例，不算实机完成。

## D04-R2：严格 FramePool 前台有界等待

本节为 R2 历史结果。仅严格前台允许在 QPC 领先不超过 5 ms 时等待同一帧；定时器相对等待，每次请求至多 1 ms，沿用原期限、取消和关闭检查。排队帧由前台接管时可等待，后台不等待。预算耗尽仍未来、领先过大、时间倒退或不可用拒绝；到达时先用共享年龄规则复验，再映射、更新水位和继续公共层及 Manager 验证。不改时间戳或放宽上限。详见[集成契约](INTEGRATION.md)。

[工作线程回归](../tests/windows_framepool_errors.cpp)沿用原生替身和生产代码提取，增加可控等待和时钟。旧实现领先 1 ns、5 ms 各 3/3 返回 `waits=0 maps=0 error=Invalid FramePool native sample time`；修复后两者分别等待 1、5 次并交付同一样本。首版等待后超龄虽报 17，仍 `maps=2`（含种子）；现拒绝前仅种子映射，下一张有效样本编号为 2。另覆盖 5 ms + 1 ns、停滞、倒退、读时失败、取消、期限、窗口关闭、前后台、缓存恢复和默认不等待。原先四种拒绝诊断断言失败，现按原因区分。测试工程接入期间目标名、提取签名及漏提取新函数导致的构建失败已更正，不计为行为证据。

[自有窗口](D04_DESKTOP_VALIDATION.md)修改前后各 100 轮。5 s 通过 76 → 100，1 ns 确证过龄 77 → 100，无提前交付。例：`event=native_wait outcome=ready lead_ns=457900 elapsed_ns=955700 stage=3`；`outcome=old lead_ns=1300900 elapsed_ns=1371700 stage=3`。未启用专用整屏。

沿用下文工具链及命令。Release ON/OFF DLL SHA-256 `027576100375a85bf61ee836f608d9c89c2b2f3c56a2ba4b937afeb20d568354` / `78f2ea8b33d61a6e9c510537d9546b874faa9a3a02967674d52cd7e2cdda3147`，与清单一致。Windows Release ON 12/12、OFF 11/11、Debug ON 12/12；专项 120+90+12 全通过。双正式 SDK ABI/导出检查和六语言普通消费测试、TypeScript 通过；未重复 R1 替身矩阵。项目和生成文件检查通过，Windows 离线 Python 55 通过、1 平台跳过。Linux CTest 6/6、Python 22/22；隔离 PipeWire 状态 870/870、协议 68+4+34（178.43 秒，`/tmp/tmp.9Hvj0qP4hh`），正式 SDK 仍关闭 PipeWire。未运行远端 CI。

## 第一轮审查整改

以下为本轮结果；后文基线、初版 D04 哈希和旧矩阵保留为历史，不代表整改后产物。工具链与下文一致。

- [Manager](../tests/native_age_manager.cpp)：修复前 3/3 复现暂存帧初检等于上限、解绑后超出 1 ns 时直接失败。经授权迁移原断言；现同一次调用交付样本 2、帧号 1，原期限与取消代次不变。最多重采一次，再次超龄返回 17，重采超时返回 11，失败不消耗帧号。普通新帧及回放不走该重试。
- 候选已被拒绝、解绑时取消或期限到达，原先 3/3 仍报 `17 stage=3`。补测取图解绑抛异常，两种中断各 3/3 得到 `17 stage=4`，中间 Debug 套件 11/12，外层命令退出 0 不能作为通过证据。两处均改为解绑后检查操作状态，分别保留 15/16，验证清理失败不改写首错。
- [策略与日志](../tests/native_age.cpp)：Release OFF 3/3 复现未编入 FramePool + 缓存 + 原生上限报 3，现报 4；零上限保留 3。创建和构造统一使用[候选集合](../source/CandidateMethods.hpp)，原重复实现是维护问题，不额外计作运行失败。库侧零时间恢复原文 `Native sample age is unknown`；时钟 0、999、1101 对样本 1000、上限 100 不再共用 `invalid or too old`，分别报告时钟不可用、未来、超龄。缓存拒绝日志从 `reason=stream` 改为 `reason=freshness`，中断单列。
- [FramePool](../tests/windows_framepool_errors.cpp)：严格模式在读取 SystemRelativeTime 时抛 E_UNEXPECTED，原 3/3 返回 CAPTURE_FAILED/CAPTURE，修复后 3/3 为 STALE_FRAME/CONNECT，专项 30/30。仅该取时异常改判，保留 HRESULT；权限、设备移除、表面异常及非严格路径不套用此规则。
- 旧矩阵误把 disabled 替身当成历史 DLL，Python、Node 均退出 0。新入口核对清单与实际模块，命令按[构建说明](BUILDING.md)传入干净 D03 ON/OFF 两份库。三轮六语言矩阵均通过，真实历史对照 2 个绑定 × 2 配置 × 3 轮；两绑定均拒绝替身。缺清单、错提交、错哈希、替身配真清单、替身重算哈希、错报 FramePool 能力均被拒绝。

最终 Release DLL SHA-256（与清单一致）：ON `d445990b273c5ca9c2a3d46a034d32d251645ef4abd8a2637168c2a95530b598`，OFF `ffc0b3f33a3db369ec786ef1170b1bac4e0747f9de4afec76e9e684f53a5f634`。按下表相同顺序重跑四库 12/12，能力及创建结果不变。双安装 SDK 的公开导出和旧调用方检查 2/2，双配置六语言普通回归及 TypeScript 均通过。Windows CTest Release ON 12/12、OFF 11/11、Debug ON 12/12；下文专项重复分别 120、90、12，合计 222/222。Windows 离线 Python 56 项中 55 通过、1 项平台跳过，含新增诊断 4/4。

[自有窗口实测](D04_DESKTOP_VALIDATION.md)总退出 77：最终 1 ns 两方法均 3/3 确证超龄，5 s ROI 3/3，FramePool 2/3，另一次原生时间无效、未交付。不把旧共享消息或本次无效时间算作超龄；专用整屏未验。

最后一次解绑调整后，WSL 同环境重建：普通 CTest 6/6、Python 22/22，隔离 PipeWire 状态 870/870、协议 68+4+34 全部通过（176.44 秒，`/tmp/tmp.yB5CbJWdDa`）。正式 SDK 未开启 PipeWire。远端 CI 未运行。

## 基线与 ABI（审查前）

工作树起点 `7522dcc261a91f5482659a4f8ca00549080b5e9a`，软件 3.0.0、C ABI 4。首次改动前保存已有两套 D03 DLL，整屏、ROI、FramePool 分别三次，18/18 在创建时返回 code=3 stage=1 `Requested ABI 4 policy is not implemented`（含未编入 FramePool 的配置）。独立新测试初始失败：`native age: feature=0 create=0 error=3 stage=1`。这是旧版未实现，不是旧版错误交付。随后独立 `git archive` 构建干净 D03 对照，避免混淆本地旧 DLL 的 dirty 标记。

Windows 11 build 26300 x64，VS 18 2026，MSVC 19.52.37029.0，SDK 10.0.28000.0，CMake 4.4.3。四个 Release DLL 各用独立 Python 进程三次检查 ABI、能力与 C 创建结果。按整屏 4、ROI 8、FramePool 2、GDI 1、PrintWindow 16、ScreenDC 32、GDI+ROI 9 顺序，0 表示创建成功。初次历史比较脚本误填 D03 之前的 `0x0fdf` 预期，在读能力处停止；下表使用 D03 实际合同，未计入那次设置错误。

| Release | 功能掩码 | 1 s 原生上限创建结果（各 3/3） | DLL SHA-256 |
|---|---|---|---|
| D03 ON | `0x2fdf` | 3,3,3,3,3,3,3 | `cfd35e07a0b5ccc8013cb5866b1172498e19ab2e164fd4481407a339e354262a` |
| D03 OFF | `0x2fcf` | 3,3,3,3,3,3,3 | `1ceb2e33da6927fa6cef0509ed8e13c165ed5f8130b8e23f699b214cc511fab7` |
| D04 ON | `0x6fdf` | 0,0,0,3,3,3,0 | `9781e2d7b63fbe88b11da5ea850f831e8553b6b9ec7a53bce0e8557dd40b5815` |
| D04 OFF | `0x6fcf` | 0,0,4,3,3,3,0 | `7d12c3574257b8433848facdf0cae7b84598503905083e7fc1ff08913188a9a7` |

哈希均匹配清单。D04 两套 Release 各独立安装后运行 `python -I scripts/check-legacy-c-consumer.py --prefix <安装目录>`，2/2：25 个公开 MaaWS 导出逐名相符、当前调用方通过，ABI 3 版本、配置、过短采样结构均被拒绝。公开 C 头未变，策略 48 字节、原生上限偏移 16、配置 880、样本 64；C++ 操作和后端类型需重编，不声称 C++ 二进制兼容。

## 分阶段失败对照及修复

以下是已逐步启用 D04 的中间实现，对照不代表 D03 可以接受非零上限。先确认错误，再补对应检查。

| 检查 | 缺失检查时的结果 | 最终判据 |
|---|---|---|
| 混合候选 | 仅过滤创建，实际 Manager 仍含弱候选，3/3 | 构造前过滤；另验自动、严格后台及双合格方法 |
| 公共发布 | 第一次等于上限，发布时 +1 ns，3/3 仍返回 | 新图、缓存副本、回放复制后都不能发布过龄结果 |
| 解绑 | 时钟推进 1 ns 后单候选、试用、新帧和清理首错断言连续 3 次失败 | 连接及交付都复验；新图、暂存和回放晚到均无交付编号，后续可恢复 |
| FramePool 无效帧 | 有效缓存仅老 1 ns，0 和 -1 ticks 各 3/3 `frame=1 code=0` | 严格请求失败而非超时回放；正值重复仍按无更新处理 |
| FramePool 未来帧 | 前台拒绝后下一有效帧 3/3 报 11；模拟无绑定后台刷新 3/3 接受 20000 ns 而当前仅 10000 ns | 不推进去重时间，不把未来帧放进缓存，后续有效帧可恢复 |

最后一项修复曾使旧的后台刷新测试失败：它注入 12000 ns 时仍把当前时钟固定在 11001 ns。独立未来值负例保留；正例将刷新时刻推进到该帧时间，随后再验证等于上限和超出 1 ns。测试接入期间还遇到一次时钟替身声明作用域导致的 LNK2019，改为命名空间声明后才开始计入时序结果。

## 可重复回归

```sh
for b in build-manager-cleanup build-manager-cleanup-no-framepool; do
  cmake --build "$b" --config Release --parallel 5
  ctest --test-dir "$b" -C Release --output-on-failure
  ctest --test-dir "$b" -C Release -R '^windows_(native_age.*|dxgi_mask|framepool_errors)$' --repeat until-fail:30 --output-on-failure
done
cmake --build build-manager-cleanup --config Debug --parallel 5
ctest --test-dir build-manager-cleanup -C Debug --output-on-failure
ctest --test-dir build-manager-cleanup -C Debug -R '^windows_(native_age.*|dxgi_mask|framepool_errors)$' --repeat until-fail:3 --output-on-failure
```

| Windows 配置 | 全套 | 专项重复 |
|---|---:|---:|
| Release ON | 12/12 | 120/120 |
| Release OFF | 11/11 | 90/90 |
| Debug ON | 12/12 | 12/12 |

[固定时钟](../tests/native_age.cpp)覆盖 0、未来、未知域和未来编码、无效频率与转换溢出、当前时间不可得、接近 UINT64_MAX、八种策略组合、候选集合、复制后超限。[Manager 夹具](../tests/native_age_manager.cpp)替换候选输入及当前时间，使用生产 Manager 的候选和解绑逻辑，不是桌面采集。注入取消、过期、释放失败及帧号恢复。DXGI 每轮各 100 个默认和严格样本，交叉原生时间与遮罩状态；FramePool 另验真实工作线程替身的后台刷新与缓存原始时间。[实机结果](D04_DESKTOP_VALIDATION.md)单列，以最终 DLL 一节为准。1 ns 实机拒绝不代替固定时钟纳秒边界证明。

变异验证仅在独立临时副本执行，用 MSVC `/std:c++20 /MD /DNDEBUG` 与 Release ON 导入库编译对应测试及被改动的翻译单元。三个未变异对照通过。最终检出九种错误：`>` 改为 `>=`、跳过原生上限、跨域相减、缺失时间改用库侧值、跳过解绑后复验、跳过暂存初筛、回放重写原生时间、鼠标时间冒充呈现时间、构造弱候选。第一次库侧兜底变异未检出（两时间均为零）；改为库侧值恰能满足上限、原生时间仍为零后，同一变异失败；无变异版本通过。未将人为错误当作已发布代码缺陷。

## 六语言策略传递与缺位拒绝

[矩阵入口](../tests/binding_mask/run.py)沿用独立构建、进程与会话身份校验。配置目标为合成显示器；测试库把收到的两种上限与标志按原值回显，故意让缺位的 ABI 4 替身也能接收非零值，以检出绑定漏检。先从 C ABI 核实原始输入、原生自定义来源拒绝码和阶段。覆盖两个不同数值、分别为零、同时启用、`fresh_only`、DXGI 缓存、两标志组合、超 JavaScript 安全整数、各语言可表达范围边界和非法输入。未要求所有绑定都公开数字错误码；按各自既有异常类型或消息区分旧库缺位与原生拒绝。

旧 D03 替身不能满足新矩阵，原 Python 和 Node 的 Windows 缺位预期经授权迁移到旧库对照，新库明确拒绝自定义来源。每轮能力开、关各 78 项，3 轮共 468/468；另以保留的两套 D03 DLL 及干净 ON 基线运行 Python、Node 缺位对照，每轮 6 项，共 18/18。独立临时副本交换两年龄字段 6/6 检出，移除缺位检查 6/6 检出。原 D03 全零替身 3 轮均被六种绑定拒绝。这些结果证明配置传递与错误处理，不代替实际系统采样。命令示例（各轮单独目录，旧库选项可重复）：

```sh
python -BI tests/binding_mask/run.py "$fixture_build" --abi3 "$abi3_dll" --legacy-abi4 "$d03_dll" --jna "$jna_jar"
```

## 平台与交付边界

WSL2 AlmaLinux 10.2 x64，GCC 14.3.1、CMake 3.31.8、Ninja、PipeWire 1.4.11。正式库关闭 PipeWire/Wlr，普通 CTest 6/6、Python 22/22。隔离库在 FD 测试中验证 16384 关闭，非零请求在资源接管前拒绝。按 [PipeWire 复验流程](D01_CACHE_VALIDATION.md) 执行离线检查 16/16、状态 29×30=870/870、协议主场景 68/68、生命周期 4/4、策略 34/34（180.19 秒），本机报告目录 `/tmp/tmp.3BnjgBcPsl`。最后的 Windows FramePool 专项调整不参与 Linux 编译。

Windows 两个正式 Release 各通过 Python 22、Node 9、TypeScript strict、C# Release、Java 36 项、Go 纯 Go 5 项、Rust 7 项（Debug 调用端）。真实 ABI 3 DLL 错代拒绝 6/6。Windows 离线 Python 52 项，51 通过，1 项 Linux 专用在 WSL 已通过。未跑本批远端 CI、Go cgo、macOS 原生、跨 GPU 或设备失效实机、正式发布包。D05/D06 未实施。
