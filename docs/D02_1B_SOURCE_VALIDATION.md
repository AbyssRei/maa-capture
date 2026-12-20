# 第 2 批 D02-1B 验证：PipeWire 来源身份与实际路由

2026-12-20。基线 [7fdbc87b](https://github.com/AbyssRei/maa-capture/commit/7fdbc87b43fafef83f1998b4b38aef0b0aeca686)，验证对象为该基线之上的 D02-1B 工作树，软件 3.0.0、C ABI 4。参见[分批计划](D01_D06_IMPLEMENTATION.md)、[第 1 批采样与失效验证](BATCH_1_PIPEWIRE_VALIDATION.md)、[D02-1 FD 所有权](D02_1_FD_VALIDATION.md)和[构建说明](BUILDING.md#linux-隔离-pipewire-回归)。

**结论：来源身份保护通过本地 Linux 隔离库验收；`db05a64a` 修正队列恢复后，远端 CI 的 68 个协议场景已通过。** 原版请求不存在的节点会收到其他来源的图像，并把图像标成请求的节点；当前实现拒绝该请求。即使配置仍指向正确来源，外部客户端改接其他来源后，捕获端也会拒绝交付。本阶段不启用正式 SDK 的 PipeWire，不宣称已实现完整停用、真实 Portal 授权或所有环境下零瞬时错误建链。

## 1. 最终结果与证据范围

WSL2 AlmaLinux 10.2 x64，GCC/G++ 14.3.1、CMake 3.31.8、Ninja 1.11.1、Python 3.12.13、PipeWire 1.4.11、WirePlumber 0.5.10、libdrm 2.4.128。最终为新建的 **Release、FramePool ON** 构建；`MWS_BUILD_TESTS=ON`、`MWS_BUILD_PIPEWIRE_TESTS=ON`，正式 PipeWire、Wlr、桌面测试和样例均关闭。

| 最终本地检查 | 结果 | 计数口径 |
| --- | --- | --- |
| Linux 常规 CTest | 6/6 | 排除 `pipewire` 标签 |
| 确定性入口 | 810/810 | 7 个状态、9 个 FD、11 个路由入口，各重复 30 次 |
| 真实协议 | 68/68，80.01 秒 | 1 个 CTest 入口、68 个独立场景，不是 68 个 CTest 用例 |
| T06 更新后额外真实路由复跑 | 18/18 | 六场景 × 3 轮，不计入上一行 |
| 离线 CI 检查 | Linux 12/12；Windows 11 通过、1 跳过 | 名单、JUnit、失败诊断预算等，不是原生后端测试 |
| 正式 Linux 共享库 | 25 个 `MaaWS` 导出 | 不含隔离库测试入口；本阶段未修改 C ABI 布局 |

原始 `state.xml` 为 `tests=27`，`protocol.xml` 为 `tests=1`；两者 `failures=disabled=skipped=0`。重复运行次数来自 `state.log` 的 810 次通过，不把 JUnit 的 27 项乘算成独立报告。`passed.txt` 的 68 个唯一名称与[独立 CI 名单](../scripts/pipewire-ci.py)及[执行器](../tests/pipewire/regression.py)一致。上表记录最终修订后的首轮，不把中间版本或专项重复计为最终全量多轮。

**文档复跑：** 从第 8 节原样提取命令，在另一组全新目录构建并通过：Linux 离线 12/12、常规 6/6、确定性 810/810、协议 68/68（80.35 秒），CI 名单和 JUnit 校验退出码为 0。另比对两次构建的正式 Linux 库，25 个 `MaaWS` 导出名称一致。两轮合计确定性 1620/1620、协议 136/136，均为本地同一配置。

协议 68 项构成：第 1 批 22 项、FD 7 项、`identity-*` 10 项、排队与刷新失败 2 项、Registry 断开与转换暂停 2 项、`override-*` 16 项、同步连接/回滚错误与纯格式变化 3 项、外部改链 6 项。真实场景使用私有 D-Bus 会话、各自的 PipeWire daemon 和 WirePlumber 策略进程、合成 MemFd 生产者；部分用例在辅助进程注入错误或确定时序，不能推算自然发生频率。

## 2. 验收契约

- **授权与来源分开。** 非负 FD 的复制、移交及一次性消费沿用 D02-1。避免回退到普通 daemon 不等于同一 daemon 内不会选错媒体来源。普通 daemon 允许在清理成功后显式重连，但不能自动改换来源。
- **先解析，再固定。** [共享参数校验](../source/CaptureTypes.cpp)拒绝 Node ID 0 和 `PW_ID_ANY`，包括非负 FD 请求。正式 SDK 也会先拒绝这些非法参数，不代表启用了 PipeWire。捕获连接自己的 Registry 完成初始枚举后核实目标；首次取得完整证据时固定 Node ID、Core cookie、64 位 `object.serial`，首帧失败或关闭原生连接不解除固定。serial 按完整 64 位比较；低 32 位不等于 `SPA_ID_INVALID` 是 PipeWire `keys.h` 的保留值保证。
- **配置不是实际链路证明。** [连接和交付实现](../source/Linux/PipeWireScreencap.cpp)按 serial 定向；[路由状态](../source/Linux/PipeWireRoute.hpp)独立核对可见的直接 Link、接收节点、来源、唯一性及 ACTIVE 状态。未知输入暂停交付，确认冲突终止当前路由。已固定目标丢失或身份变化不能通过重新连接接受替代来源。
- **样本不能跨越失效。** 路由代次与格式代次分开；暂停可以保留同一缓冲池，格式不变不能证明旧数据有效。转换完成后重新持锁验证；公共层仍保留候选、缓存、暂存首帧和解绑后提交检查。路由恢复不能重新激活旧样本。公开 `session_id`、`sample_id`、`frame_id` 不代替原生来源证据。

关键错误：无效参数 `INVALID_ARGUMENT`（1）；授权耗尽或清理失败后重连 `INVALID_STATE`（2）；首次查无目标 `TARGET_NOT_FOUND`（5）；配置或实际来源冲突 `SOURCE_MISMATCH`（7）；样本代次失效 `LAYOUT_CHANGED`（8）；已固定目标被替换 `TARGET_CHANGED`（9）；原生操作失败 `CAPTURE_FAILED`（13）。`CONNECT` 阶段为 3，`CAPTURE` 为 4。仅有可信原生错误时填写原生码和域。

## 3. 原版缺陷与重连对照

以下编号 `D02-R04` 指上一阶段的错源问题，**不是**本阶段 `ID-R04` 的旧队列问题。除注明基线外，后文的“修复前”指对应轮次的中间工作树，不表示全部问题都在 `7fdbc87b` 上出现。

| 实验 | 复现与复验 |
| --- | --- |
| `7fdbc87b`：请求不存在的 98765，同时有可用来源 41 | 原版 3/3 错连且错误标注；修复后同一独立探针 3/3 返回 5，无交付、无 TX。仓库另测普通和借用 FD 两条路径 |
| 仅把停用改成完整关闭的早期实验库 | 同 daemon 3/3 错收同号替代来源；服务重启 3/3 错收，其中 2/3 连 serial 也复用。原版同 daemon 对照 3/3 拒绝，不能归为原版已有的同号重连缺陷 |
| 初始查询与连接之间替换生产者 | 编号定向实验 3/3 接受替代；按旧 serial 定向并禁止回退、移动后 3/3 拒绝 |
| 同 daemon、同号、不同 serial | 独立直接后端 3/3 拒绝；`identity-same-number` 专项 30/30 实测同号复用并拒绝，替代生产者不发帧 |
| daemon 重启与同源重连 | 真实重启 3/3 观察到 cookie 变化、Node ID 复用；不假设 serial 每次也复用。同源重连对照取得新像素与新样本，未把公开会话代次问题算作已解决 |

```text
原版：requested=98765 linked=41 reported=b'pipewire:node:98765'
修复：requested=98765 rejected=5 delivered=0 TX=0
同号：same-core True (41,43) (41,53) error 9
```

T01 的普通 Manager 替换常见 `41/43 → 45/52`，不能证明同号复用。因此[辅助进程](../tests/pipewire/state.cpp)保留同一个 C++ 后端，第一次取帧后完整关闭原生连接，确认旧接收客户端消失，同 daemon 替换生产者，再用原实例取帧。不复用编号就明确失败，不用重试筛选。确定性夹具另测低 32 位相同而高位不同的 serial，以及同号同 serial 但 Core 不同的情况。`identity-first-timeout` 在真实协议中延迟首帧，验证超期后替换生产者也不能解除固定。此实验不证明 Manager 的 `inactive()` 已完整关闭。

## 4. 路由与缓冲失效：ID-R01～R07

| 编号 | 修复前证据 | 修复与仓库回归 |
| --- | --- | --- |
| R01 早到 Link | 本端 ID 尚未分配，无关 `81 → 80` 也触发 `terminal=1 error=7` | 暂存端点值而非借用字典，确认接收端后筛选。`pipewire_commit_early_link` 检查无关、已移除和真实冲突 |
| R02 双 Manager 异常清理 | 模拟供帧异常 3/3 对同一句柄调用两次销毁；真实辅助夹具也报告调用两次 | 启动第二个 Manager 前转移第一个句柄所有权；`identity-dual`、`identity-dual-failure` 验证共存和异常清理 |
| R03 Registry 初始化错误 | 捕获 loop 启动返回 `-EAGAIN`，原为 `13/3/native=0`，修复后 3/3 为 `13/3/native=11` | 只对捕获 loop 注入故障，其他线程转发；[FD 测试](../tests/pipewire/fd.cpp)同时验证授权已消费 |
| R04 恢复后交付旧帧 | 延迟真实第 2 帧出队并在恢复后补调 process，3/3 错误交付 `seq=2 sample=2 flags=1`，格式代次仍为 3。正常调度对照未自然复现 | 见下方四组对照；`route-queued`、`route-flush-failure` 使用真实队列 |
| R05 缓冲归还失败 | 暂停时归还 `-EIO` 后竟可恢复；普通 process 中间归还失败仍进入 Ready | 已取出的缓冲各归还一次；首错终止交付，次错单独记录。`paused`、`intermediate`、`last` 及 T02 两个清理分支 |
| R06 从未活跃的 Link 被移除 | `flush=1 first_recycled=1`，误清唯一首帧 | `pipewire_route_first`：正常首次 ACTIVE 不执行恢复清理 |
| R07 Link ERROR | `terminal=0 route_error=0`，错误被当作普通暂停 | `pipewire_route_error`：终止并复制借用原因，后续 ACTIVE 不恢复；长文本见 R13 |

R05～R07 同一独立注入组连续 3 轮复现，最初 5 个[路由回归入口](../tests/pipewire/route.cpp)修复前全部失败、修复后全部通过。T02 在暂停和恢复的清队列路径分别注入归还失败，两个新增用例在已有实现上即通过，属于补覆盖。

### R04 四组对照与恢复预算

只推迟真实 MemFd 数据出队，不伪造帧。A 原版 10/10 错收旧帧；B 只排空、C 只 `flush(false)`、D 刷新并在失效和恢复时分别排空，各 10/10 拒绝旧帧；40/40 可恢复第 3 帧。每组再做 3 轮 × 3 次暂停恢复：A 9/9 错收，其余各 9/9 拒绝，后续新帧 36/36 恢复。刷新 `-EIO` 注入 10/10 拒绝。选择 D 不是因为 B、C 在该样本上失败，而是同时覆盖失效时积压与恢复前重新排队。

最终回归交付 `1 → 3 → 5 → 7`，拒绝 2、4、6，逐像素检查且不要求缓冲重注册。S04：固定上限实验 3/3 出现 `taken=257 returned=257 native=16`，改为最多回收当前已注册池容量；达到预算后查 `avail_buffers`，有剩余时报告库侧预算错误，不伪造 errno。T05 在查询返回 `-EIO` 而 errno 为 `EINVAL` 时仍保留 `EIO`；临时移除原生码后测试按预期失败。

S05：缺少输入端点的 Link 原来移除后仍 3/3 处于错误 7。现在首次未知输入废弃旧样本，最后一个未知输入消失且原路由有效、清队列成功后才恢复。若未知输入早于首次 ACTIVE，也要先清掉归属不明的数据。

**S12/S13 的边界：** 上述刷新适用于可恢复失效。Link ERROR 或确认来源冲突直接终止当前路由，不走恢复流程。队列恢复失败后，当前路由不能继续交付；若后续资源释放成功，普通 daemon 可显式重连，专项 3/3 得到 `seq=3 flags=5`。回滚、解绑或释放本身失败则禁止复用 Manager。非负 FD 授权不因重连而恢复。

## 5. 连接、交付与错误诊断：ID-R08～R13

| 编号 | 独立证据与最终断言 |
| --- | --- |
| R08 异步握手断开 | 私有 socket 对端收到 16 字节后关闭。Core 日志 `res=-32`，原来 3/3 `13/3/native=0`；修复后 3/3 `13/3/native=32 domain=errno`。`registry-disconnect` 还检查授权不可重用 |
| R09 转换后漏验 | 取出真实帧解锁后触发暂停，`epoch=1→2 verified=0 gen=3→3`，直接 `capture_image()` 原来 3/3 仍交付全部 3072 像素；公共层和 Manager 对照原已拒绝。修复后直接与公共取图各 3/3 拒绝，单纯延迟不暂停各 3/3 正常 |
| R10 原生配置覆盖 | 原库对 `PIPEWIRE_NODE` 和 `PIPEWIRE_PROPS` 各 3/3 向错误来源建链，6/6 返回 7，未观测到错误帧交付。C+ 独立复验 48/48，详见下一节 |
| R11 回滚断开失败 | 注入 `-EIO`，原来 3/3 修正配置后同一 Manager 仍可重连。修复后普通 daemon 3/3、私有 FD 3/3 保留主错 7，另记 `native=5` 并拒绝重连。`rollback-error` 断言只报告一次 |
| R12 同步连接失败 | `pw_stream_connect()` 返回 `-EPIPE`，故意设置 `errno=22`。原来 3/3 丢失错误；修复后 3/3 为 `13/3/native=32` 而非 22。`connect-error` 还验普通 daemon 清理成功可重试 |
| R13 超长 Link 原因 | 296 字节合法文本、容量 256，原来 3/3 仅报 `PipeWire link failed`。用当前头文件重编原探针后 3/3 保留 `negotiation failure: …` 前缀及 ASCII `...` 标识。`pipewire_route_error_text` 覆盖 10 种输入 |

```text
R11: event=manager_cleanup_failed action=release code=14 stage=3 method=64 native=5 domain=errno primary_preserved=1
     connect 0 7 3 0  /  retry 0 (2, 'Provider cleanup failed; destroy and recreate the Manager')
R12: injected connect=-32 errno=22  /  connect 0 13 3 32 b'Cannot connect PipeWire stream'
```

T03 使用真实帧，转换前在锁内注入格式 A→B→A，保持 ACTIVE 与路由代次不变，只改变格式代次。原实现已通过；临时移除格式代次比较后 `conversion-format` 正确失败。R13 的错误字符串在回调内复制、按完整 UTF-8 码点保留前缀，空或非法文本安全回退。旧探针内联了旧实现，仅换动态库仍运行原逻辑；复验必须重新编译，不能据此误判新库。

## 6. R10：配置覆盖与 C+ 三层保护

[PipeWire 1.4.11](https://github.com/PipeWire/pipewire/blob/1.4.11/src/pipewire/stream.c#L2059-L2070) 和 [1.6.2](https://github.com/PipeWire/pipewire/blob/1.6.2/src/pipewire/stream.c#L2131-L2142) 源码均在连接内应用规则与环境覆盖。1.6.2 此处仅作源码核对。本地请求 A `41/43`（Node/serial），覆盖后实际出现 B `44/46 → 48`，`target.object=46`。错误建链、生产者 TX 和 SDK 交付是三件不同的事。

1. **连接前预检。** 不修改进程环境。校验 NODE、AUTOCONNECT、PROPS；拒绝冲突、旧式选择器、重复受保护键、尾随异常、删除目标或削弱保护的配置。15 种输入 × 3 轮比较原生解析器：普通解析对 `{ target.object=46 broken= }` 仍应用 46，检查式返回 `-22` 并保留 43；两者都可能接受尾随文本，不能只检查返回值。隔离构建要求 PipeWire ≥ 1.1.0（S09）；模拟 1.0.9 的 pkg-config 元数据确实被拒绝，不等于已在最低版本编译。
2. **持锁复验。** 创建 Stream 后及原生连接成功返回后核验有效属性。实测 `NEW=43/(null)`、`CONNECT=46`，只检查创建时属性不足。连接后先持锁拒绝并断开，不能先等待协商。人为延迟 150 ms：持锁 3/3 未观察到节点、Link 或 TX；先解锁则 3/3 错误来源发帧，两组均未错源交付。
3. **验证实际 Link。** 配置正确仍可能被外部改链。继续核对本接收端的唯一实际输入，并在转换后和交付前复验，见 T04。

设计阶段共 94 次双来源实验加 6 次持锁时序对照。其中三层实验库正常 15/15，冲突 34/34 拒绝。实施后的独立探针另测 48 次：正常 15/15 正确交付，冲突 33/33 返回 7，观察者未见捕获节点、错误 Link 或 TX。仓库保留 16 个 `override-*` 场景，包括 FD 消费、普通 daemon 修正后重试和同源对照。进程环境须保持稳定；不承诺任意策略或版本下绝无瞬时建链。

## 7. T04/T06：绕过配置变化，直接改变私有图

先正常连 A，再由独立 `pw-link` 改变实际端点。按生产者与接收进程身份找到节点，核实接收端 serial、原目标和保护属性不变。`pw-dump` 必须证明指定端点 ACTIVE；建链命令失败、仅协商或普通取图超时都不算拒绝成功。

| 仓库场景 | 必须观察到的行为 |
| --- | --- |
| `route-extra-waiting`、`route-extra-pending`、`route-extra-cached` | 分别在等待、首帧暂存、已缓存时追加 B。A、B 均 ACTIVE，B 不主动供帧；连续两次取图均为 7，不交付旧样本 |
| `route-extra-removed` | 确认冲突后移除 B，恢复原 A 链接也不能解除本路由的终止状态 |
| `route-replaced` | 仅结束该场景的策略子进程，确认 A 断开，连 B 并确认 B 实际 `TX 1`，两次取图均拒绝 |
| `route-relinked` | 同样移除原链接后重接 A，必须取得逐像素正确的新样本，不能回放旧帧 |

独立实验含正常连续取图对照，共 7 组 × 10 轮，70/70 通过。固化后六项 × 10 轮，60/60；50 次冲突中的 100 次取图均为错误 7，等待用例 3.42～24.87 ms 返回。双链接时只让一个生产者驱动图；实际错误来源发帧由替换场景单独证明。临时移除第三层端点和额外输入检查后，3/3 错发暂存 A、3/3 交付 B 的 3072 个反序像素。五个仓库负例均检出保护失效，同源正例仍通过。**这是故意破坏保护的对照，不是当前库错源交付。**

T06 修复前，两条同源不同接收端的事件 3/3 都只记录 `link=41`。[独立观察器](../tests/pipewire/producer.c)现记录 Link ID、输出、输入；初始事件在同步点前核对，新事件只查建链命令前记录的位置之后。以下来自不同场景，编号由 daemon 分配，不硬编码：

```text
替换：link=46 output=41 input=44 → synced → link=46 output=48 input=44
重建：link=46 output=41 input=44 → synced → link=46 output=41 input=44
```

临时观察器错报 Link ID、错报输入节点、漏报重建事件三组均按预期失败：即使快照为 ACTIVE，仍提示 `timed out waiting for link=46 output=41 input=44`。最终六项另跑 3 轮 18/18 通过。S10 已按实际所有权说明停循环后先拆路由代理，再销毁 Stream 和 Core；S11 保留 D02-1 的历史 29 项数字，复跑以检出版本的独立名单为准。

## 8. 复跑与验收

按[构建依赖和诊断规则](BUILDING.md#linux-隔离-pipewire-回归)准备 Linux 普通用户环境，包括 `pw-link`。从仓库根目录执行，使用新构建及报告目录，不依赖历史临时探针。直接执行 `regression.py` 枚举时使用 `-B`，不要用会移除同目录模块搜索路径的 `-I`；不要用 `-O` 禁用断言。

```bash
set -euo pipefail
build=$(mktemp -d)
export MWS_PW_REPORT=$(mktemp -d)
printf 'build=%s report=%s\n' "$build" "$MWS_PW_REPORT"
pw-link --version
cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DMWS_ENABLE_FRAMEPOOL=ON -DMWS_BUILD_TESTS=ON -DMWS_BUILD_PIPEWIRE_TESTS=ON \
  -DMWS_ENABLE_PIPEWIRE=OFF -DMWS_ENABLE_WLR=OFF -DMWS_BUILD_SAMPLES=OFF
cmake --build "$build" --parallel 5
python3 -BI tests/test_pipewire_ci.py
python3 -B tests/pipewire/regression.py --list-scenarios
python3 -BI scripts/pipewire-ci.py inventory "$build"
ctest --test-dir "$build" -LE pipewire --no-tests=error --output-on-failure
ctest --test-dir "$build" -L pipewire -E '^pipewire_protocol$' --repeat until-fail:30 \
  --no-tests=error --output-junit "$MWS_PW_REPORT/state.xml" --output-on-failure \
  | tee "$MWS_PW_REPORT/state.log"
python3 -BI scripts/pipewire-ci.py state
ctest --test-dir "$build" -R '^pipewire_protocol$' --no-tests=error \
  --output-junit "$MWS_PW_REPORT/protocol.xml" -V
python3 -BI scripts/pipewire-ci.py protocol
python3 -BI scripts/pipewire-ci.py summary
```

检查原始 JUnit、重复日志、唯一完成名单和退出码。失败时从 `current.txt`、`runtime.txt` 及对应场景日志定位；不能跳过失败项、放宽断言或把超时当作来源不匹配。每轮使用独立报告目录。历史 A/B/C/D、故障库和临时负对照仅说明选择依据，以上命令复跑的是已入库的保护及验收场景，不会生成这些历史变体。

## 9. 未验收项与交接

- **远端 CI 已通过（2026-12-20）。** `main` 推送 [db05a64a](https://github.com/AbyssRei/maa-capture/commit/db05a64a818ef93ad39223d92b6acef6d6a1bb90) 触发 [GitHub Actions #50597394771](https://github.com/AbyssRei/maa-capture/actions/runs/50597394771)，首次运行成功，无重试：14 项成功、0 项失败，`release` 和 `publish-pypi` 按分支规则跳过，未发布。

  [pipewire-regression](https://github.com/AbyssRei/maa-capture/actions/runs/50597394771/job/156124436992) 在 Ubuntu 26.04.1 x64 上运行，GCC 15.2.0、CMake 4.5.1、PipeWire `1.6.2-1ubuntu1.3`、WirePlumber 0.5.13、libdrm 2.4.134。构建配置与第 8 节相同，只运行一轮。

  | 检查 | 远端结果 |
  | --- | --- |
  | CI 离线清单 | `inventory` 通过，状态测试 28 项、协议入口 1 项 |
  | 确定性状态 CTest | 28/28，含新增的 `pipewire_route_empty_pool` |
  | 真实协议 CTest | `pipewire_protocol` 1/1，耗时 72.39 秒，68 个场景，日志末尾为 `All PipeWire protocol scenarios passed` |
  | 三平台常规 Release CTest | Windows x64 FramePool ON 9/9、OFF 8/8；Linux x64 和 macOS ARM64 各 6/6 |

  **修复前的远端失败：** 推送 [f54f6dd1](https://github.com/AbyssRei/maa-capture/commit/f54f6dd1) 后的 [源运行 #50594431437](https://github.com/AbyssRei/maa-capture/actions/runs/50594431437) 在 `pipewire-regression` 的协议场景步骤失败，最后启动的场景是 `route-replaced`，该提交的源运行保持失败。原因已在本机隔离复现：原链接移除后流进入 PAUSED 且注册缓冲数为 0，队列恢复仍查询流时间，PipeWire 1.6.2 对该查询返回 `-EIO`，于是进入终止路径而不是等待下一次 ACTIVE。`db05a64a` 改为注册缓冲数为 0 时直接跳过查询，`flush`、非空队列的查询和既有失败断言不变。

  **本地对照：** 同一隔离 Release 构建分别加载 PipeWire 1.4.11 和 1.6.2。`empty_pool` 修复前失败 3/3，修复后失败 0/5；两个运行时上确定性状态测试均为 28/28，协议入口均通过（68.12 秒和 67.05 秒），各一轮。1.6.2 一侧的 daemon 和客户端工具加载 Ubuntu 包中的运行库，WirePlumber 为本机版本，不计作真实桌面或 Portal 验收。
- **跨平台与 ABI。** 早期 D02-1B 工作树的 Windows Release 非桌面测试 FramePool ON 9/9、OFF 8/8，两套各 25 个导出；不能算作后续 C+ 与最终修订的 Windows 原生复验。最终未重跑 Windows 桌面、macOS 原生或六语言错代拒绝矩阵。隔离库不作为 SDK 安装或发布。
- **环境边界。** 未完成真实 Portal 授权、撤权、受限 Registry、DMA-BUF、跨版本缓冲重注册或真实桌面验收。cookie 仅为实例提示，无法追溯首次解析前的编号复用；只证明当前连接可见的直接链路，不验证任意中间节点。首个 Link 确认前到达的唯一帧可能被丢弃；排空不能排除之后才到达的在途媒体数据。
- **D02-2 仍待实施。** 普通 daemon 停用仍保留原生资源，重连时才重新枚举。早期同源重连虽取得新像素和样本，`session_id` 仍为 1。完整停用、服务端节点回收、会话代次推进、取消与资源压力循环须分别验收。隔离库保留的最多三次超时回放不是第 3 批 D01 正式默认策略。
