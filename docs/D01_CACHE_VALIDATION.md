# 第 3 批 D01：PipeWire 默认严格等待与显式缓存

2026-12-20，基线 `adf19d46`，软件 3.0.0 / C ABI 4。仅本地工作树；[迁移说明](API_MIGRATION.md#pipewire-静态画面与显式缓存仅隔离测试库)。正式 SDK 仍关闭 PipeWire。

## 环境和基线

WSL2 AlmaLinux 10.2 x64，GCC/G++ 14.3.1、CMake 3.31.8、Ninja 1.11.1、Python 3.12.13、PipeWire 1.4.11、WirePlumber 0.5.10、libdrm 2.4.128。Release，FramePool 配置 ON（Linux 不启用 Windows 后端），`MWS_BUILD_TESTS`、`MWS_BUILD_PIPEWIRE_TESTS` 开启，正式 PipeWire、Wlr、桌面测试和样例关闭。私有 daemon、WirePlumber、可控 MemFd producer，实际 Manager C 接口及 Python 绑定；不等同于真实桌面或 Portal。

在实施前重建原库并独立保留副本。先用当前 `strict-consecutive` 对照旧库；`cached-consecutive` 在旧库创建阶段即被拒绝。首次各跑一轮，之后用同一旧库各补两轮。旧行为是已确认要修改的契约，不记作原实现缺陷。

- 默认连续静默 3/3 轮均为三次 `REUSED`，第 4 次 `13 PipeWire producer stalled`，新严格断言失败。原 `consecutive` 断言在基线上另跑 1/1 通过。
- 显式缓存 3/3 返回 `3 Requested ABI 4 policy is not implemented`。旧 Python 目标封装在新原生能力接通后仍无条件拒绝，`python-strict`、`python-cache` 各失败 1/1，接通运行时探测后各通过。
- 中间版本仅关闭默认缓存时，`switch-before-request`、`switch-first-pending` 各一次误报 `TIMEOUT`。旧路径依赖缓存复验才发现等待前已改变的格式。现在超时时核对已发布格式与路由代次，失效返回布局错误，不以回放掩盖。原 `fresh` 断言在无缓存下得到 `TIMEOUT` 而非 `STALE_FRAME`，按新契约分开验证两种输入。

## 实现与断言边界

仅隔离库报告缓存功能位 4096。策略位 32 通过普通 daemon 和一次性 FD 两条路径传入后端；未开启时不保存公共回放副本。后端不再对静默计数或重放旧像素，公共发布层仍是唯一决定是否回放的位置。仅普通无更新超时可触发，逐次校验来源、路由、格式、会话、新鲜度和年龄；总期限、取消、断连与其他捕获错误不能触发。Manager 保留暂存首帧及解绑后的最终复验。没有改动约 3 秒的后端单次等待上限。

保留历史探针和断言。主清单中的旧 `consecutive` 改由独立 `strict-consecutive` 验收，旧函数仅供对照原库；`normal`、`fresh`、`age`、`short`、`route-extra-cached` 和模拟缓存夹具现在显式授权缓存。新增策略清单单独校验，不把旧断言改成新的返回值。协议入口预算从 180 秒调到 300 秒以容纳真实等待，单场景仍为 35 秒。

## 首次本地验收（独立审查前）

| 检查 | 结果 |
| --- | --- |
| 离线 CI 检查、Linux 常规 Release | 14/14、6/6 |
| 状态、路由与 FD 确定性回归 | 28 项各 30 轮，840/840，含可写副本不污染缓存 |
| 私有协议 | 1/1，131.52 秒；主清单 68/68、生命周期 4/4、策略 16/16；JUnit 和三个完成清单通过 |
| 额外关键矩阵 | 下列 9 个场景再各跑 2 轮，18/18，不计实施中的单次探针 |
| 默认连续静默、显式连续静默 | 各 3 轮，每轮 4 次：12/12 `TIMEOUT`；12/12 `REUSED`，无第四次升级；恢复后均得到下一真实样本 |
| 无首帧 | 默认和缓存各 3/3 连接普通等待到期返回 `TIMEOUT`，未连接取图失败，恢复后重新连接得到首帧 |
| 组合及终止 | 显式缓存加 fresh 和年龄、年龄内回放、总期限、取消、同尺寸换格式各 3/3。主矩阵另测默认 fresh、默认年龄、缓存过龄、首帧撤源、断连、重连、错误方法与目标、FD 自动选方法 |

全量日志摘录（各次捕获独立计时）：

```text
strict-consecutive error=11 No new PipeWire frame elapsed=3.000124
cached-consecutive seq=1 sample_id=1 sampled=524571626322 session=1 frame_id=1 flags=5
cached-consecutive seq=1 sample_id=1 sampled=524571626322 session=1 frame_id=5 flags=2
cached-consecutive seq=2 sample_id=2 sampled=536605965047 session=1 frame_id=6 flags=1
cache-fresh-age error=17 Frame does not satisfy sampling freshness policy
cache-deadline error=16 Capture operation deadline exceeded elapsed=0.202858
cache-cancel error=15 Capture operation cancelled elapsed=0.041912
```

采样时间与 `timestamp_ns` 一致，原生时间与域保持 0/UNKNOWN。回放逐字节比对像素，交付号递增、交付时间推进。对普通静默，只在显式缓存候选存在但不满足新鲜度或年龄时报告 `STALE_FRAME`；默认无新样本返回 `TIMEOUT`。有效暂存首帧 `NEW | CONNECT_PENDING` 不是回放。

Windows 11 x64、MSVC 19.52.37029、CMake 4.4.3。Release FramePool ON 9/9、OFF 8/8，两套各 25 个导出与头一致，Python 各 21/21。ON 的安装消费者验证同代调用、旧配置和短采样输出拒绝。Windows 正式库 Node.js 9/9、Java 35 项、C# Release、Rust 5/5（Debug 调用方）通过；Python、Node.js、Java、C#、Rust 均明确拒绝冻结 ABI 3 Release OFF DLL。项目及 FFI 检查通过。ABI 4 六语言沿用已预留的策略与采样类型；Windows 专用绑定验证不支持路径，不视为原生 PipeWire 验证。

## 第一轮审查后复现与修订（同日、同一 Release 配置）

以下基线为**审查前的 D01 工作树**，不是 `adf19d46` 的旧产品行为。在修改实现前保存隔离库，先跑独立失败断言。直接 C++ 测试由 producer 同目录的 `maa_pipewire_state` 进程执行；复跑旧库要把此助手链接到旧库，不能只换 Python 加载路径。一次补测因助手 RPATH 仍指向新库，`publish-strict` 意外通过，该轮不计入旧库次数。

- `publish-strict` / `publish-cache`：在真实后端完成取图后、直接 C++ 公共层发布前，由测试子类触发真实格式重协商并等待接收端确认。原默认路径 `late format: returned=1 error=0`，显式缓存原本就拒绝。复验现位于可选副本创建之后、交付之前，不再受缓存开关控制。未观察到 Manager 同类误交付，不能将受控时序当作自然发生频率。
- 等待中换格式、改尺寸、暂停再恢复，各测默认和显式缓存。旧路径先报 `8 PipeWire format invalidated`，恢复有效后再次静默仍报 `8 PipeWire sample format or route changed`。等待分支报告失效时清除旧发布标记后，下一次静默返回 `11 No new PipeWire frame`，恢复供帧取得新样本。连接等待首帧时换格式，旧库为 `code=8 stage=4`，修订后为 `code=8 stage=3`。
- 首帧测试在原生等待期间独立确认格式事件、生产者 streaming 与真实活动链接，超时前没有 TX；恢复后重验链接。初次新增断言未去掉 producer 状态行末空格，两项夹具失败，按原始日志去除首尾空白后通过。Python 两种模式均在已连接 FD 上测试，将调用方默认 daemon 指向不可用地址，观察进程仍查询私有图，日志 `FD-only: link=46 output=41 input=44`。
- 显式缓存增加 A → B → A 失效。组合策略对照：首次有效样本在新操作开始后取样，延迟约 350 ms 供帧，超过 200 ms 库侧上限，默认与缓存均报 `STALE_FRAME`（实测 0.373 / 0.371 秒），下一次及时供帧成功。与年龄有效但被 `fresh_only` 拒绝的回放分开。
- 损坏的生命周期和策略名单原先都被当作空名单，独立注入非法 UTF-8 后两项均错误选择了专属诊断。现在报告完成数不可用并跳过该场景归因；正式清单校验仍严格。新增场景期间曾触发旧 16 项清单计数失败，现执行器与独立名单分别核对 28 项策略。

修订后 Linux 常规 6/6、离线 CI 15/15、确定性 28 × 30 = 840/840，真实协议 1/1（165.91 秒），主场景 68/68、生命周期 4/4、策略 28/28，合计 100/100。Windows Release FramePool ON 9/9、OFF 8/8，Python 各 21/21，两个 DLL 各 25 个导出，C 安装消费者和错代检查通过。Windows ON 实库 Java 35 项、Node 9/9、C# Release、Rust 6/6（Debug 调用方），Go 1.27.5 `CGO_ENABLED=0` 4/4；Go 使用临时官方发行包，解包前核对 SHA-256。Rust 和 Go 新增真实 DLL 不支持缓存拒绝。六语言均拒绝冻结 ABI 3 DLL，不代表六语言均支持原生 PipeWire。

修订前共核对 9 个场景各 3 轮（首次一轮及保存原库后独立重链补两轮）：默认直接发布误交付 3/3，显式缓存对照正确拒绝 3/3，等待中失效后重复布局错误 6 组 × 3 = 18/18，连接错误阶段误报 3/3。修订后全量一轮外，以下 23 个场景各补两轮，46/46 通过；按三轮统计，直接发布两种模式均拒绝 6/6，等待失效后恢复静默 18/18 为先布局错误、再超时，连接阶段 3/3 正确。真机自然竞争发生频率未测。

## 复跑

按 [D02-1B 第 8 节](D02_1B_SOURCE_VALIDATION.md#8-复跑与验收)设置 `build` 与独立 `MWS_PW_REPORT`，构建并运行清单、状态和协议入口。`--list-policy` 枚举策略场景。额外两轮使用同一监督器清理宿主环境、核对场景名称并管理子进程。仓库根目录执行：

```bash
set -e
for i in 1 2; do
  env -u MWS_PW_REPORT dbus-run-session -- python3 -B tests/pipewire/regression.py \
    "$build/maa_pipewire_producer" "$build/libmaa_pipewire_isolated.so" "$PWD/bindings/python/src" \
    --only publish-strict publish-cache strict-switch-idle cache-switch-idle strict-resize-idle \
    cache-resize-idle strict-pause-idle cache-pause-idle strict-first cache-first first-invalidated \
    python-strict python-cache cache-cycle strict-age-new cache-age-new strict-consecutive cached-consecutive \
    cache-fresh-age cache-age-valid cache-cancel cache-deadline cache-switch
done
```

对照旧产品行为时使用 `adf19d46` 的隔离库与 producer、当前场景脚本，分别用 `--only` 运行 `consecutive`、`strict-consecutive`、`cached-consecutive`；后两项预期失败，须核对具体错误。

## 第二轮审查：发布边界及诊断（2026-12-20）

基线是第一轮审查后的 D01 工作树，**不是旧产品契约**。同一 WSL AlmaLinux 10.2、PipeWire 1.4.11、Release 隔离配置。先加独立断言再改实现，保留历史断言。以下仅报告本地证据。

| 边界 | 修改前 | 最终结果 |
| --- | --- | --- |
| 原生转换后、直接 C++ 发布前重协商 | 默认及显式缓存各三轮，已拒绝后静默再次报 8 | 6/6 首次 `LAYOUT_CHANGED`，恢复有效并静默后 `TIMEOUT`，恢复送帧得到 NEW |
| Manager 连接候选发布前失效 | 两模式共 6/6 `code=8 stage=4` | 6/6 `code=8 stage=3`（CONNECT） |
| Manager 解绑至最终交付时换格式 | 中间版无缓存通过，显式缓存仍保留旧副本，下一次静默断言失败 | 两模式 6/6 首次拒绝，随后超时 |
| 直接 C++ 绑定操作策略，最终复验中取消、期限届满或库侧年龄越限 | 状态夹具注入，新帧及回放 6 组 × 3 轮均错误交付 | 新增确定性入口 30/30，6 × 30 = 180 次策略拒绝，分别为 15、16、17；另验证旧样本复验不破坏新缓存 |
| 已交付 NEW 后 `fresh_only` 下等待回放，另加年龄上限 8 秒对照 | 两组首次即正确，属于覆盖补强 | 6/6 先取 seq=2，再进入原生等待，约 3 秒后 `STALE_FRAME`，期间无 TX 3，恢复后 seq=3 |
| 诊断完成名单 | 主协议、生命周期、策略三组 × 重复、未知、跨组名称，9/9 错误归因 | 9/9 拒绝归因，另测 9 个合法名单对照；正式验收仍严格检查完整集合 |

发布复验只确认当前会话最新样本的代次失效，不能因旧样本查询而清空更新的缓存。Manager 内部筛除暂存帧后仍尝试重新取样；若仅超时，向调用方报告这一次布局变化。中间版曾在 `switch-first-pending`、`format-cycle` 误报 TIMEOUT，最终均已回归。直接 C++ 策略测试使用隔离状态夹具，不能据此声称 Manager 曾误交付。

最初用格式事件计数变化作为继续取图的信号，一轮 `publish-strict` 在重协商过渡期再次观察到 8；该次不作稳定静默证据。现先等待接收端 RGBA、已验证路由及 STREAMING，再计时，要求第二次等待至少 2.5 秒。另在独立目录仅换回旧 `validate_pending_frame` 函数并重新链接接收器，以相同稳定夹具对照三轮：直接发布两模式 6/6 再次报 `PipeWire sample format or route changed`，连接两模式 6/6 阶段为 4，Manager 解绑两模式 6/6 后续超时断言失败。此为单函数对照，不重复计为完整旧库复现。

```text
late format: returned=0 error=8
idle after late format: error=11 message=No new PipeWire frame
connect publish error=8 stage=3
late policy replay=1 fault=15 fired=1 returned=0 error=15
fresh-consumed seq=2 flags=1 -> error=17 elapsed=3.000139 -> seq=3 flags=1
```

最终 Linux 常规 6/6、离线 CI 16/16、状态 29 × 30 = 870/870。真实协议 1/1（182.59 秒），68 主场景 + 4 生命周期 + 34 策略 = 106/106，JUnit 和三份清单通过。另按上节 `--only` 方式追加两轮，11 × 2 = 22/22（与全量合计三轮），场景名如下：

```text
publish-strict publish-cache connect-publish-strict connect-publish-cache
commit-idle-strict commit-idle-cache switch-first-pending format-cycle cache-cycle
fresh-consumed fresh-consumed-age
```

Windows Release FramePool ON 9/9、OFF 8/8，Python 各 21/21，两套各 25 个导出。ON 安装 C 消费者、Node 9/9、Java 35 项、C# Release、Rust 6/6（Debug 调用方）、Go 1.27.5（纯 Go）均通过，六语言冻结 ABI 3 DLL 拒绝对照均通过。项目检查及 FFI 生成一致性通过。

## 未验证

Go cgo 回调矩阵未执行，纯 Go 已独立验证。未执行本批远端 CI、PipeWire 1.6.2、真实 Wayland/Portal 授权撤销、DMA-BUF、macOS 原生或 Debug 原生矩阵。私有 producer 的移除、daemon 停止不等同于真实撤权。第 4 批 DXGI 遮罩、第 5 批原生年龄未启用。
