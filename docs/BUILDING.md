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

在普通用户会话中安装 PipeWire、SPA、libdrm 开发包，以及 `pipewire`、`pw-dump`、支持 `-p policy` 的 WirePlumber、`dbus-run-session` 和 Python 3.12+。以下命令只增加测试目标，不改变正常 SDK 的方法列表；不需要 Portal 或屏幕共享权限。

```sh
cmake -S . -B build-pw -G Ninja -DCMAKE_BUILD_TYPE=Release -DMWS_BUILD_PIPEWIRE_TESTS=ON
cmake --build build-pw --parallel
ctest --test-dir build-pw -L pipewire --output-on-failure
```

`-L pipewire` 运行 13 个确定性入口（5 个状态测试、8 个 FD 测试）和 1 个真实协议入口。用 `ctest --test-dir build-pw -V` 查看全部测试、临时目录和交付记录。不要禁用 Python 断言。

- `pipewire_state`：格式失效、缓存像素隔离及解绑后复验。
- `pipewire_commit_cancel`、`pipewire_commit_deadline`：最终复验期间取消或超期，要求停用一次且可重连。
- `pipewire_commit_format`、`pipewire_commit_choice`：SPA 色彩参数、modifier 及固定值与候选值的区分。
- `pipewire_fd_inactive`、`pipewire_fd_close`：直接调用 C++ 后端，检查未移交副本立即失效、同号复用及重复关闭。
- `pipewire_fd_reuse`、`pipewire_fd_error`：仅在独立测试程序中模拟接管函数关闭副本、立即复用同号 FD 并返回 `ECONNREFUSED`，检查回滚、再次连接拒绝和原生错误字段。此注入不影响真实协议入口。
- `pipewire_fd_*failure`：在直接 C++ 后端与 C ABI Manager 两条路径分别注入线程循环创建失败（`EMFILE`）和上下文创建失败（`ENOMEM`）。检查 FD 移交前的回滚、同号复用保护、连接阶段原生错误和禁止重试。
- `pipewire_protocol`：独立 D-Bus、每场景私有 PipeWire 和 WirePlumber、合成 MemFd 视频节点与真实 Manager C 接口。测试完成后关闭私有进程，保留日志。

隔离库的 FD 路径：`pipewire_fd = -1` 明确选择普通 daemon；非负 FD 只在创建 Manager 期间借用，库使用 `F_DUPFD_CLOEXEC` 复制。原件始终由调用方关闭，建议创建返回后尽快关闭；副本与原件共享底层连接，不得并行操作。未连接即停用或销毁会放弃副本；首次连接尝试结束后授权不可复用，重新连接须使用新授权和新 Manager。7 个 `fd-*` 场景以私有 socket 验证复制失败、未连接销毁和停用、移交前后回滚、原件保留及数字复用；移交后超时使用不应答的 socket 对，不依赖路由策略。不代表真实 Portal 授权或服务端节点清理已验收。

隔离库保留最多三次连续超时回放，不代表正式 SDK 的默认策略。基线、逐像素负例、重协商实验与后续验收边界见[第 1 批验证记录](BATCH_1_PIPEWIRE_VALIDATION.md)。

### PipeWire CI 与失败诊断

[主工作流](../.github/workflows/build.yml)中的 `pipewire-regression` 在 `ubuntu-26.04` 独立 runner 上与三平台构建并行，限时 15 分钟。只构建隔离库、状态测试、FD 所有权测试与生产者，不安装到 SDK，不参与制品聚合。该任务失败会阻止 Release 和 PyPI，不阻塞其他构建及 wheel 验证，不在 macOS 自动重试范围内。

[验收脚本](../scripts/pipewire-ci.py)核对 CTest 名单、两份 JUnit 和 29 个场景的完成名单；缺项、重复、额外项目或跳过均不能通过。验收名单与执行器有意独立维护：`--list-scenarios` 只枚举，不加载原生库或启动媒体实例；新增场景须同步更新双方。先核对原始 JUnit 中的全部用例和汇总，再逐项确认执行状态，不能过滤失败项后再比较。CTest 汇总必须包含与用例数一致的 `tests` 和值为零的 `failures`、`disabled`、`skipped`；`errors` 可省略，出现时必须为零。每个场景独立进程组，使用短路径私有 socket；通过进程身份、策略元数据和活动链接核实连接。测试库专用计数器记录原生等待、格式变化和断连，正式库不导出这些符号。单场景上限 35 秒，协议入口上限 180 秒；不在取图仍运行时销毁 Manager。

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

失败时先查看 Actions 摘要中的首个未完成场景，再查看 `pipewire-diagnostics-<run_id>-<attempt>`（保留 7 天）。诊断包含已产生的构建和测试日志、JUnit、失败场景的进程日志与精简图快照，不收集整个运行目录、环境变量或帧数据。场景控制文件损坏时，摘要提示读取异常；无法确认失败场景或运行目录时跳过场景专属文件，仍收集独立的构建日志、测试日志和 JUnit。此容错仅用于诊断，不放宽验收。`phase=setup`、`capture`、`cleanup` 分别标识准备、取帧及退出阶段。仅在检查通过后计入完成数。该任务不是 Portal、DMA-BUF 或桌面实机验收。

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

Windows x64 CI 额外运行反向错代检查。C 切换脚本的 `--build-abi3 <新目录>` 需要完整 Git 历史，从脚本固定的 `07f9222e` 构建 Release、FramePool OFF 的真实 ABI 3 SDK。完成当前绑定的编译及同代运行后，在仓库根目录运行 `./scripts/check-abi3-bindings.ps1 -NativeDir <新目录>/sdk/bin`（Rust 仍链接当前 ABI 4 导入库）。[六语言检查](../scripts/check-abi3-bindings.ps1)使用独立进程，只有明确的 ABI 不匹配才通过，缺少依赖或其他创建错误均失败。旧 SDK 仅用于测试，不加入分发包。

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
