# 构建与验证

需要 CMake 3.21+、C++20；Windows SDK 10.0.22000+ 可启用 FramePool，
macOS 需要 14+ SDK 和 ScreenCaptureKit；Linux 的 PipeWire/libdrm/wayland-client 按探测启用。

```powershell
python scripts/check-project.py
python scripts/generate-ffi.py --check
cmake -S . -B build -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

Linux/macOS 省略 -A x64。MWS_ENABLE_FRAMEPOOL=OFF 可检查关闭后端的能力报告；
仍须构建完整测试目标后运行 ctest。MWS_BUILD_SAMPLES/MWS_BUILD_TESTS 控制消费者与回归。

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
ABI 3 的 [Python 旧库回归](../bindings/python/tests/test_old_library.py)以 ABI 2 原生库为输入，确认新绑定在初始化前拒绝旧库。[旧 C 调用方回归](../scripts/check-legacy-c-consumer.py)以 ABI 3 安装目录为输入，确认 ABI 2 调用方拒绝新库；若绕过版本检查，新的帧采样查询仍拒绝旧尺寸，且不写入旧缓冲。两项均不表示 ABI 2 与 ABI 3 可以混用。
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
