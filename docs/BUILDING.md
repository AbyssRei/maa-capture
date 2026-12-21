# 构建与验证

需要 CMake 3.21+、C++20；Windows SDK 10.0.22000+ 可启用 FramePool，
macOS 需要 14+ SDK 和 ScreenCaptureKit；Linux 的 Wlr 按 wayland-client 探测启用；当前 ABI 4 暂不编入 PipeWire，即使请求 MWS_ENABLE_PIPEWIRE=ON 也不会启用。

```powershell
python scripts/check-project.py
python scripts/generate-ffi.py --check
cmake -S . -B build -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

Linux/macOS 省略 -A x64。MWS_ENABLE_FRAMEPOOL=OFF 可检查关闭后端的能力报告；
仍须构建完整测试目标后运行 ctest。MWS_BUILD_SAMPLES/MWS_BUILD_TESTS 控制消费者与回归。

### Linux 隔离 PipeWire 回归

在普通用户会话中安装 PipeWire ≥ 1.1.0（隔离库使用 `pw_properties_update_string_checked`）、配套 SPA 和 libdrm 开发包，以及 `pipewire`、`pw-dump`、`pw-link`、支持 `-p policy` 的 WirePlumber、`dbus-run-session` 和 Python 3.12+。以下命令只增加测试目标，不改变正常 SDK 的方法列表；不需要 Portal 或屏幕共享权限。

```sh
cmake -S . -B build-pw -G Ninja -DCMAKE_BUILD_TYPE=Release -DMWS_BUILD_PIPEWIRE_TESTS=ON
cmake --build build-pw --parallel
ctest --test-dir build-pw -L pipewire --output-on-failure
```

`-L pipewire` 运行 29 个确定性入口（8 个状态测试、9 个 FD 测试、12 个路由测试）和 1 个真实协议入口。用 `ctest --test-dir build-pw -V` 查看全部测试、临时目录和交付记录。不要禁用 Python 断言。

- `pipewire_state`：格式失效、缓存像素隔离及解绑后复验。
- `pipewire_commit_cancel`、`pipewire_commit_deadline`：最终复验期间取消或超期，要求停用一次且可重连。
- `pipewire_commit_direct-policy`：直接 C++ 新帧及回放在最终复验时取消、超期、超龄，以及复验旧样本不破坏新缓存。
- `pipewire_commit_format`、`pipewire_commit_choice`：SPA 色彩参数、modifier 及固定值与候选值的区分。
- `pipewire_commit_identity`：同号不同 serial、服务实例变化、额外输入、错误链接、路由暂停恢复后的旧帧拒绝，以及 serial 解析边界。
- `pipewire_commit_early_link`：接收端编号尚未就绪时暂存链接端点，不允许交付；编号确认后忽略无关或已移除链接，拒绝指向本端的错误来源。
- `pipewire_fd_inactive`、`pipewire_fd_close`：直接调用 C++ 后端，检查未移交副本立即失效、同号复用及重复关闭。
- `pipewire_fd_reuse`、`pipewire_fd_error`：仅在独立测试程序中模拟接管函数关闭副本、立即复用同号 FD 并返回 `ECONNREFUSED`，检查回滚、再次连接拒绝和原生错误字段。此注入不影响真实协议入口。
- `pipewire_fd_*failure`：在直接 C++ 后端与 C ABI Manager 两条路径分别注入线程循环创建失败（`EMFILE`）和上下文创建失败（`ENOMEM`）。另由 `pipewire_fd_start_failure` 在真实 FD 移交后仅使捕获线程启动返回 `-EAGAIN`，验证不误用旧 errno。检查回滚、同号复用保护、连接阶段原生错误和禁止重试。
- `pipewire_route_paused`、`pipewire_route_intermediate`、`pipewire_route_last`：仅在独立可执行程序中注入缓冲归还失败，要求停止交付、保留首个错误、已取出的缓冲各归还一次。
- `pipewire_route_pause_return`、`pipewire_route_resume_return`：分别在暂停与恢复清队列时注入归还失败，确认只归还一次、保留 `EIO` 且无法恢复交付。
- `pipewire_route_first`、`pipewire_route_error`：未激活的链接被替换后不得清除唯一首帧；链接报错时终止等待并保留原因，不按普通暂停恢复。
- `pipewire_route_error_text`：在回调返回前复制错误原因。合法 UTF-8 超过 255 字节时按完整码点保留前缀并追加 `...`；空或非法文本改用通用错误。
- `pipewire_route_budget`：每次清理最多归还当前注册缓冲池容量的缓冲。达到上限后通过 `pw_stream_get_time_n` 检查 `avail_buffers`，不再额外取一个。仍有缓冲时报告库侧 `CAPTURE_FAILED`，不伪造原生 errno；`pipewire_route_query_failure` 在恢复清理达到预算时让查询返回 `-EIO`，要求保留原生错误而非报告预算耗尽。
- `pipewire_route_unknown`：缺失或无法解析输入编号的链接不能证明来源冲突，也不能证明无关。暂停交付并废弃旧样本，等所有此类链接移除后，只有原路由仍有效且队列清理成功才恢复。已确认的冲突仍终止捕获。
- `pipewire_protocol`：独立 D-Bus、每场景私有 PipeWire 和 WirePlumber、合成 MemFd 视频节点与真实 Manager C 接口。测试完成后关闭私有进程，保留日志。

隔离库的 FD 路径：`pipewire_fd = -1` 明确选择普通 daemon；非负 FD 只在创建 Manager 期间借用，库使用 `F_DUPFD_CLOEXEC` 复制。原件始终由调用方关闭，建议创建返回后尽快关闭；副本与原件共享底层连接，不得并行操作。未连接即停用或销毁会放弃副本；首次连接尝试结束后授权不可复用，重新连接须使用新授权和新 Manager。7 个 `fd-*` 场景以私有 socket 验证复制失败、未连接销毁和停用、移交前后回滚、原件保留及数字复用；移交后超时使用不应答的 socket 对，不依赖路由策略。不代表真实 Portal 授权或服务端节点清理已验收。

D02-1B 要求明确的 Node ID（不接受 0 或 `PW_ID_ANY`）。后端从捕获连接自己的 Registry 取得节点 64 位 `object.serial` 和 Core cookie，首次取得完整证据时固定，首帧失败或停用不解除。按 serial 定向连接，检查本接收端的实际输入链接；不接受额外输入或未验证路由上的帧。路由恢复不使旧样本重新有效。10 个 `identity-*` 场景覆盖无效编号、两种连接模式的缺失目标、同源重连、来源替换、首帧超期后替换、daemon 重启、双 Manager 共存及第二个 Manager 创建前供帧失败时的单次销毁。

`registry-disconnect` 让私有 socket 对端收到握手数据后断开，要求 CONNECT 保留 `EPIPE` 且授权不可重用。`conversion-pause` 在直接 C++ 取图离开 loop 锁后、像素转换前触发真实暂停，验证转换后的路由、格式代次复验拒绝失效样本。公共层的最终复验仍独立执行。

`connect-error` 在辅助进程中注入同步连接失败，核对 CONNECT 保存 `-EPIPE` 对应的原生错误而非旧 errno，并验证普通 daemon 可以重试。`rollback-error` 使连接规则削弱禁止移动保护，再令断开返回 `-EIO`；要求保留来源不匹配主错、另记一次清理诊断并禁止复用 Manager。`conversion-format` 使用真实帧，在转换前持锁注入格式 A→B→A，保持路由代次和 ACTIVE 状态不变，单独验证格式代次失效，不代表原生协商自然产生此时序。

16 个 `override-*` 场景使用双来源和独立 Registry 观察者，检查冲突环境、保护属性削弱和连接阶段 `stream.rules` 改写，也验证同源和无关配置仍可取帧。宿主应在连接期间保持进程环境稳定。库不修改环境；`PIPEWIRE_NODE` 必须与固定 serial 的十进制表示一致，`PIPEWIRE_AUTOCONNECT` 不得关闭自动连接。`PIPEWIRE_PROPS` 用原生解析器预检；不接受旧式 `node.target`、重复的受保护键、目标删除或冲突、关闭自动连接/禁止回退/禁止移动保护、无法可靠解析的输入。配置冲突按 CONNECT / `SOURCE_MISMATCH` 拒绝，不伪造 errno。清理成功时普通 daemon 可修正配置重试，已消费的授权不可重用。

创建 Stream 后复验有效属性；原生连接返回后在同一次 loop 持锁期间再次核验，冲突时先拒绝并断开，不进入格式等待。仍检查实际 Link。观察者检查两次同步间可见的接收节点和链接，并核对生产者 TX。未观察到建链不等于证明所有版本、外部策略及权限配置下绝无瞬时建链。

`identity-same-number` 由生产者同目录的 `maa_pipewire_state` 保留同一个 C++ 后端，完整关闭第一次连接后替换生产者。必须实测同 daemon、Node ID 相同、serial 不同，且后端拒绝新来源。若分配器未复用编号，测试明确失败，不把目标不存在计为同号验证。daemon 重启时编号与 serial 同时复用的对照由 `pipewire_commit_identity` 确定性注入，真实重启不假定分配器必然复用 serial。

ID-T04：在目标 A 已连接、初始 Link 为 ACTIVE 后，通过 `pw-link` 只改变本场景私有 daemon 的实际路由。按进程身份找到 A、B 和接收端，检查接收端身份、`target.object` 与保护属性，结合 Registry 观察事件及 `pw-dump` 的 ACTIVE 端点验收。建链失败、只出现协商事件或取图超时都不算正确拒绝。观察者记录 Link ID、输出节点、输入节点三元组，逐项匹配 ACTIVE 快照。新建链接只接受本次建链命令前记录的日志位置之后的事件，完整三元组复用时旧记录也不算。节点、端口及 Link 编号均动态获取，不要求编号复用。

- `route-extra-waiting`、`route-extra-pending`、`route-extra-cached`：分别在等待新帧、尚未领取首帧、已有缓存时追加 B。要求两条链接同时 ACTIVE，B 不主动供帧，连续两次取图均为 `SOURCE_MISMATCH` 且无帧。
- `route-extra-removed`：确认双链接冲突已被接收端观察后移除 B，恢复为原 A 链接也不能解除本次会话的终止状态。
- `route-replaced`、`route-relinked`：仅停止该场景的 WirePlumber 子进程，确认原链接移除且接收端已失效，再手动连接 B 或 A。前者要求 B 实际发送反序颜色帧且两次取图均拒绝；后者必须恢复交付 A 的新样本，逐像素验证，不允许缓存回放。测试需要私有图建链权限，不代表真实 Portal 授权范围。

ID-R04：已活动的路由发生可恢复失效（例如暂停）时先禁止发布，调用 `pw_stream_flush(stream, false)` 并回收可出队缓冲；恢复 ACTIVE 时再次检查队列，清理成功才允许发布。正常首次 ACTIVE 不执行恢复清理；若此前已有不明输入，则必须先清掉归属不明的排队数据。刷新或归还失败时拒绝继续交付，保留原生错误。`route-queued` 在真实队列上人为推迟出队，连续三次暂停恢复，要求丢弃旧帧 2、4、6，逐像素验证新帧 3、5、7，且不重新注册缓冲池。`route-flush-failure` 注入 `-EIO` 并检查重复取图均失败。两者不证明自然发生频率，也不能排除清理后才到达的在途数据。

Link ERROR、已确认的来源冲突等直接终止当前路由，不进入上述恢复刷新流程；冲突消失也不能让该路由重新交付。捕获期间刷新、回收或队列查询失败同样终止该路由，但不等于资源释放失败：后续释放成功时，普通 daemon 可显式 `connect` 重新解析原目标、建立新连接。若回滚、解绑或资源释放本身失败，则按[清理契约](INTEGRATION.md)另记诊断并禁止复用 Manager，须销毁重建。非负 FD 的一次性授权不因这一区分而恢复。

身份保证从库首次解析开始，不追溯此前的编号复用。cookie 不是授权凭据；仅验证当前连接可见的直接链接，不跟踪中间处理节点。受限 Portal 中证据不足时不交付，仍需实机验收。链接确认前到达的帧会被丢弃，若来源不再供帧则可能超时。普通 daemon 停用时结束会话并释放流，下一次连接重新解析且会话代次推进。

隔离库默认严格等待；显式缓存才允许回放，不再按静默次数推断断流。`strict-consecutive` 验证连续四次超时，`cached-consecutive` 验证连续四次回放；`consecutive` 仅供旧库基线对照。基线、逐像素负例、重协商实验与后续验收边界见[第 1 批验证记录](BATCH_1_PIPEWIRE_VALIDATION.md)。

### PipeWire CI 与失败诊断

[主工作流](../.github/workflows/build.yml)中的 `pipewire-regression` 在 `ubuntu-26.04` 独立 runner 上与三平台构建并行，限时 15 分钟。只构建隔离库、状态测试、FD 所有权测试、路由测试与生产者，不安装到 SDK，不参与制品聚合。该任务失败会阻止 Release 和 PyPI，不阻塞其他构建及 wheel 验证，不在 macOS 自动重试范围内。

[验收脚本](../scripts/pipewire-ci.py)核对 CTest 名单、两份 JUnit 和 68 个主场景、4 个生命周期场景和 34 个策略场景的独立完成名单；缺项、重复、额外项目或跳过均不能通过。验收名单与执行器有意独立维护：`--list-scenarios`、`--list-lifecycle`、`--list-policy` 只枚举，不加载原生库或启动媒体实例；新增场景须同步更新双方。先核对原始 JUnit 中的全部用例和汇总，再逐项确认执行状态，不能过滤失败项后再比较。CTest 汇总必须包含与用例数一致的 `tests` 和值为零的 `failures`、`disabled`、`skipped`；`errors` 可省略，出现时必须为零。每个场景独立进程组，使用短路径私有 socket；通过进程身份、策略元数据和活动链接核实连接。隔离库的测试接口记录原生等待、格式变化、断连、路由及缓冲注册事件，并仅在指定场景注入转换前暂停、延迟出队和刷新失败；正式库不导出这些符号。指定场景复跑时在三个路径参数后追加 `--only 场景名...`，复用正式监督器的环境清理、私有目录与进程组，不允许同时设置 `MWS_PW_REPORT`，不计入全量验收。单场景上限 35 秒，协议入口上限 300 秒；不在取图仍运行时销毁 Manager。

本地复跑 CI 的检查步骤时使用新目录，先完成上面的配置和构建。以下命令从仓库根目录执行：

```sh
python3 -BI tests/test_pipewire_ci.py
export MWS_PW_REPORT="$(mktemp -d)"
python3 -I scripts/pipewire-ci.py inventory build-pw
ctest --test-dir build-pw -L pipewire -E '^pipewire_protocol$' --no-tests=error --output-junit "$MWS_PW_REPORT/state.xml" --output-on-failure
python3 -I scripts/pipewire-ci.py state
ctest --test-dir build-pw -R '^pipewire_protocol$' --no-tests=error --output-junit "$MWS_PW_REPORT/protocol.xml" -V
python3 -I scripts/pipewire-ci.py protocol
python3 -I scripts/pipewire-ci.py summary
```

失败时先查看 Actions 摘要中的首个未完成场景，再查看 `pipewire-diagnostics-<run_id>-<attempt>`（保留 7 天）。诊断包含已产生的构建和测试日志、JUnit、失败场景的进程日志与精简图快照，不收集整个运行目录、环境变量或帧数据。场景控制文件损坏时，摘要提示读取异常；任一组完成名单含重复、未知或跨组名称时，该组不作场景归因；无法确认失败场景或运行目录时跳过场景专属文件，仍收集独立的构建日志、测试日志和 JUnit。此容错仅用于诊断，不放宽验收。`phase=setup`、`capture`、`cleanup` 分别标识准备、取帧及退出阶段。仅在检查通过后计入完成数。该任务不是 Portal、DMA-BUF 或桌面实机验收。

[离线回归](../tests/test_pipewire_ci.py)覆盖名单遗漏、重复、异常 JUnit、日志预算和符号链接过滤。失败时仅上传新建的 `upload` 白名单目录，不上传原始报告目录。场景控制台限 64 KiB，单个子进程文件写入限 4 MiB，生产者控制日志超过 64 KiB 直接失败，不截断后判断帧数。每份原始 JUnit 超过 8 MiB 则拒绝验收。诊断副本中单个进程日志限 1 MiB、图快照限 512 KiB、构建或测试日志和 JUnit 各限 4 MiB，文件内容合计不超过 16 MiB。截断时保留首尾并标记原始字节数；不完整 XML/JSON 另标 `.truncated.txt`。本机复验失败收集时，在新的报告目录完成测试后运行 `MWS_PW_FAILED=true python3 -BI scripts/pipewire-ci.py summary`。

### 安装及独立消费

安装及独立消费：

```powershell
cmake --install build --config Release --prefix build-install
cmake -S tests/install-consumer -B build-consumer -DCMAKE_PREFIX_PATH="$PWD/build-install"
cmake --build build-consumer --config Release --parallel
```

安装后的包支持 `find_package(maa-capture CONFIG REQUIRED)`，也支持显式请求
`find_package(maa-capture CONFIG REQUIRED COMPONENTS maa-capture)`；两种写法都链接
`maa-capture::maa-capture`。未知必选组件会使查找失败，未知可选组件不会。
这是 `find_package` 的组件名，不是 `cmake --install --component` 的安装分组。
用独立构建目录配置消费者并加 `-DMWS_TEST_PACKAGE_COMPONENTS=ON` 可验证显式组件及缺失组件的行为。

Windows 运行消费者前把安装目录的 bin 加入 PATH，并在 finally 恢复环境。
Python 回归入口为 bindings/python/tests/test_binding.py，可传原生库绝对路径；
源树运行时临时设置 PYTHONPATH=bindings/python/src，结束后恢复。
默认回归使用可控 provider，不自动修改真实桌面拓扑。

窗口状态、选择事务和 FramePool 静态/动态测试只操作自有 Win32 窗口，显式启用：

```powershell
cmake -S . -B build-desktop -A x64 -DMWS_BUILD_DESKTOP_TESTS=ON
cmake --build build-desktop --config Release --parallel
ctest --test-dir build-desktop -C Release --output-on-failure
```

这会将 windows_desktop 加入 CTest；无交互桌面的 CI 保持默认 OFF。
桌面测试父进程的 180 秒超时是测试保护，不代表库支持硬取消。
[Python 旧库回归](../bindings/python/tests/test_old_library.py)使用 ABI 3 库验证新绑定拒绝错代加载。[C 切换回归](../scripts/check-legacy-c-consumer.py)用 ABI 4 安装目录验证 25 个导出、ABI 3 调用方版本拒绝、旧配置拒绝及旧采样尺寸不写入。

Windows x64 安装六语言依赖后，在仓库根运行 `python -BI tests/binding_mask/run.py <独立构建目录> --abi3 <真实旧版DLL>`（可用 `--jna <jar>` 指定本地 JNA）。本地省略 `--abi3` 只跳过该错代负例；Windows CI 使用本次构建的冻结 ABI 3 DLL 验证拒绝发生在配置 ABI 4 签名之前。

[绑定遮罩矩阵](../tests/binding_mask/run.py) 先从 C ABI 核验输入，再让六种公开 Manager 在独立进程中读取连续样本。声明和未声明 8192 的两个 DLL 均交付原值 1、2、0、99；没有能力或编码未知时绑定必须返回 0。第三个 DLL 刻意提供与缺位场景相同的样本编号和全零结果；必须仅因其会话标识不同被拒绝。标识由独立测试工程在配置时按模式生成，并经实际交付的 `session_id` 读回，不是文件哈希。各探针从统一执行器接收目标、方法和帧数。所有专用探针及替身都在 SDK 归档范围外，不访问桌面，不得放入正式库搜索路径。实机 DXGI 证据另验。

SDK 解包验证拒绝遮罩测试工程目录、原 Rust 专用探针及原 C# `--mask-fixture` 入口；正式库仍须与清单哈希一致。运行 `python -BI tests/test_sdk_archive.py` 可独立检查误入包的反例与普通绑定测试的保留。

Windows x64 CI 额外运行反向错代检查。C 切换脚本的 `--build-abi3 <新目录>` 需要完整 Git 历史，从脚本固定的 `07f9222e` 构建 Release、FramePool OFF 的真实 ABI 3 SDK。完成当前绑定的编译及同代运行后，在仓库根目录运行 `./scripts/check-abi3-bindings.ps1 -NativeDir <新目录>/sdk/bin`（Rust 仍链接当前 ABI 4 导入库）。[六语言检查](../scripts/check-abi3-bindings.ps1)使用独立进程，只有明确的 ABI 不匹配才通过，缺少依赖或其他创建错误均失败。旧 SDK 仅用于测试，不加入分发包。

### Windows D04 同代旧库能力位与原生年龄

在下节历史命令中，D04 对照将旧库提交改为 `7522dcc2`、两行旧库的预期三位掩码改为 `8192`、两行当前库的预期改为 `24576`。预期完整掩码 ON `0x2fdf → 0x6fdf`、OFF `0x2fcf → 0x6fcf`。Windows CI 从 Git 归档构建真实 D03 库，给上方独立矩阵分别传 `--legacy-abi4 <ON 构建目录>/Release/maa-capture.dll` 和 `--legacy-abi4 <OFF 构建目录>/Release/maa-capture.dll`。保留各构建目录下的 `maa-capture-build-Release.json`；入口核验提交 `7522dcc261a91f5482659a4f8ca00549080b5e9a` 和 DLL SHA-256，Python、Node 子进程还核对实际加载路径、文件哈希、运行时提交、ABI、方法及能力。单独复制 DLL 或传入缺位替身均不合格。年龄矩阵与 D03 遮罩矩阵分开判定；替身回显库侧/原生上限和策略标志只验证绑定传参，不模拟系统时间。

固定时钟及解绑复验命令见 [D04 记录](D04_NATIVE_AGE_VALIDATION.md)，双屏本地桌面运行要求与证据见[实机记录](D04_DESKTOP_VALIDATION.md)。

### Windows D03 同代旧库能力位对照（历史命令，当前库须使用 D03 版本）

与 ABI 3 错代检查不同，这里使用未接入 D03 的真实 ABI 4 基线 `659490f4`，检查 4096（PipeWire 缓存）、8192（遮罩报告）、16384（原生年龄）三位在基线全部关闭，在接入 D03 的 Windows DLL 中仅 8192 开启。以下命令从仓库根目录在 Git Bash 中执行；只归档已提交源码，在全新临时目录构建旧库，保留日志和 DLL，不修改或重配工作区现有构建。当前两套 Release DLL 须已构建，按实际目录修改路径。生成器示例为 Visual Studio 18 2026，须使用支持 FramePool 的 Windows SDK。

```sh
set -euo pipefail
root=$(mktemp -d)
printf 'baseline_root=%s\n' "$root"
mkdir "$root/src"
commit=$(git rev-parse '659490f4^{commit}')
git archive --format=tar --output="$root/baseline.tar" "$commit"
sha256sum "$root/baseline.tar"
tar -xf "$root/baseline.tar" -C "$root/src"
printf '%s\n' "$commit" > "$root/src/SOURCE_COMMIT"
for fp in ON OFF; do
  b="$root/$fp"
  cmake -S "$root/src" -B "$b" -G 'Visual Studio 18 2026' -A x64 \
    -DMWS_ENABLE_FRAMEPOOL="$fp" -DMWS_BUILD_TESTS=OFF \
    -DMWS_BUILD_SAMPLES=OFF -DMWS_BUILD_DESKTOP_TESTS=OFF > "$b-configure.log" 2>&1
  cmake --build "$b" --config Release --target maa-capture --parallel 4 > "$b-build.log" 2>&1
done

probe() {
  python -I - "$1" "$2" "$3" "$4" <<'PY'
import ctypes as C, hashlib, json, sys
from pathlib import Path

p = Path(sys.argv[1]).resolve(strict=True)
expected_mask, expected_framepool = map(int, sys.argv[2:4])
expected_commit = sys.argv[4]
manifest = json.loads((p.parent.parent / 'maa-capture-build-Release.json').read_text())
sha = hashlib.sha256(p.read_bytes()).hexdigest()
lib = C.CDLL(str(p))
lib.MaaWSGetAbiVersion.argtypes = []
lib.MaaWSGetAbiVersion.restype = C.c_uint32
lib.MaaWSGetApiFeatures.argtypes = []
lib.MaaWSGetApiFeatures.restype = C.c_uint64
abi, features = lib.MaaWSGetAbiVersion(), lib.MaaWSGetApiFeatures()
mask = features & (4096 | 8192 | 16384)
print(f'{p}: ABI={abi} features={features:#x} three_bits={mask:#x} '
      f'framepool={int(bool(features & 16))} sha256={sha} commit={manifest["commit"]}')
assert sha == manifest['native_sha256']
assert abi == manifest['abi'] == 4
assert mask == expected_mask
assert int(bool(features & 16)) == expected_framepool == manifest['options']['framepool']
if expected_commit:
    assert manifest['commit'] == expected_commit
PY
}
for round in 1 2 3; do
  printf 'Round %s\n' "$round"
  probe "$root/ON/Release/maa-capture.dll" 0 1 "$commit"
  probe "$root/OFF/Release/maa-capture.dll" 0 0 "$commit"
  probe "$PWD/build-manager-cleanup/Release/maa-capture.dll" 8192 1 ''
  probe "$PWD/build-manager-cleanup-no-framepool/Release/maa-capture.dll" 8192 0 ''
done | tee "$root/features-comparison.log"
```

每次在独立 Python 进程按绝对路径加载指定 DLL，直接查询原生导出，不依赖当前绑定的解码。每种配置预期三次通过，ABI 均为 4；对照的完整功能掩码在该基线与 D03 分别为 FramePool ON `0x0fdf` / `0x2fdf`、OFF `0x0fcf` / `0x2fcf`。这只验证能力宣告及其差异，不验证真实帧遮罩触发。

### Windows D03 实机 ROI

在已有 VS x64 Release、FramePool ON、启用桌面测试的构建目录上运行 `python -I -B -u scripts/verify-dxgi-roi.py <构建目录>`。该入口会重建 ROI 及其依赖，在活动本地桌面上运行普通自有窗口，记录加载库与阶段耗时。退出 77 表示未观测到自然回放，不能算作通过；详见[实机复验边界](D03_ROI_RECHECK.md)。

### Windows 桌面持续流

`maa_capture_desktop --soak-seconds 120 --output <新目录>` 另外执行持续流及句柄/GDI 对象稳定性检查；
这不是 Qt 应用 QThread 或冻结包的验收。
当前持续流组合启用缓存（可用时）、严格后台、限量诊断、5 秒采样年龄/连接/首帧预算和 500ms 取图预算。
桌面套件包含真实 DXGI 无更新观察及实际样本后的受控 WAIT_TIMEOUT/错误回归；
静态像素仍可能有鼠标/合成器更新，不把未发生原生超时的输出误判为默认语义失败。

结构生成以 CaptureTypes.h 为唯一来源。修改后运行 scripts/generate-ffi.py，
所有生成文件须随契约提交。CI 的 --check 防止 FFI 声明漂移。
每次链接后生成 build/maa-capture-build-Release.json；
本地未提交变更的提交标识带 -dirty，不能冒充可发布来源。

六语言运行门禁、最终 wheel 安装、源码包重建和 SDK 解压消费由 CI 执行。
跨平台编译/桌面验收须查看各自结果，不能以 Windows 成功替代 macOS。
下一轮桌面验证按[跨平台实机验收清单](NATIVE_ACCEPTANCE_CHECKLIST.md)执行和记录。

### macOS 托管 runner 分配失败时的自动重试

[独立工作流](../.github/workflows/retry-infrastructure.yml)只处理本仓库 `main` 最新 push 的「构建与发布」失败。它在 Ubuntu 上运行[判定脚本](../scripts/retry_infrastructure.py)，只读取默认分支的脚本，不执行触发方的构建产物。只有当所有未通过且未跳过的任务均属于已知 macOS 构建、源码重建或 wheel 矩阵，且任务取消、未分配 runner、零执行步骤、GitHub 错误注解明确为托管 runner 未接单时，才请求 `rerun-failed-jobs`。不重跑全套任务。PR、标签、手动触发、整次运行取消、编译或测试失败、混合失败及证据不足均不自动重试。

首次失败等待 60 秒，第 2 次失败等待 180 秒。控制器先核对 `main` 最新 push 和提交，再在发出 POST 前最后一次查询源运行。若已排队、状态改变或尝试号推进则停止。按 GitHub `run_attempt` 计入人工重跑，观察到第 3 次后不再自动请求。并发组只串行化同一源运行的控制任务；最后一次查询与 POST 不是原子操作，不能保证与人工并发时总次数绝不超限。要手动重跑，请先停止控制任务并核实源运行状态。

工作流任务限时 90 分钟，checkout 单独限时 5 分钟，两轮重试共享 80 分钟脚本预算，为初始化和摘要写入留出余量。若 checkout 失败，独立步骤在 Job Summary 标明控制器未启动、未请求重跑；runner 中断或任务被强制终止时不能保证摘要写出。脚本从退避配置推导尝试上限，调整时须同步工作流的 `run_attempt` 门槛，离线回归检查二者一致。

每次 API 调用（包括 POST 及结果不明时的只读回查）以 60 秒和剩余预算中的较小值为超时上限。轮询间隔最多 30 秒，不超过剩余预算；若不足以完成规定的退避，不提前重跑。预算耗尽后停止发出请求并记录摘要。查询失败、HTTP 冲突或拒绝、轮询超时均写入 Job Summary，并以非零状态退出。POST 超时或响应不明时只回查一次源运行，记录观察到的尝试号和状态或回查失败，不重发请求；新尝试不一定由本控制器发起。是否通过以原「构建与发布」运行的最终结论为准。超限或控制任务报错后由维护者检查源运行，不会自动发布。

离线回归：`python tests/test_retry_infrastructure.py`。调整主工作流名称、macOS 标签或矩阵名称时，同步更新触发条件、任务白名单和测试。默认分支已实测 `workflow_run` 触发、内置令牌权限和一次重跑恢复三个任务，详见[自动重试实测记录](CAPTURE_SOURCE_VALIDATION.md#macos-runner-自动重试实测2026-12-17)。

焦点干扰补测可运行 `maa_capture_desktop --focus-cycles 60 --output <新目录>`。
每屏覆盖无切换、原最小化时序、切其他自有窗口、程序恢复目标与独立宿主线程；
CSV 记录每次获取/释放前后的 HWND、输入时间、样式和最小化状态。
补测期间勿操作桌面；焦点控制不可用或输入变化需查看原始记录，不应直接归因于库。
外部程序恢复并激活目标也可取消最小化意图，无须键鼠输入。
