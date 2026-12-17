# 截图来源实施验证记录

日期：2026-10-26（Asia/Shanghai）。状态：Windows 本机与三平台 CI 已通过；实机验收范围见下文。

本轮已实现 ABI 2 统一目标/帧/回调、显示器快照、Windows 严格来源、macOS 原生像素路径、
六语言迁移、子进程诊断和发布资产流程。原计划保留为设计基线，不能将本记录视为
P0—P6 全矩阵完成证明。

## 本机环境与构建

- Windows 11 专业工作站版，10.0.26300，x64。
- MSVC 19.51.36257，Windows SDK 10.0.26100.0；FramePool 开启/关闭均测试。
- GPU：NVIDIA RTX 4070 Laptop（32.0.16.1742）、AMD Radeon 610M（32.0.21045.16010）；
  存在 GameViewer 虚拟显示适配器。本记录未据此推断两台屏幕必定分属不同 GPU。
- 原生版本：2.0.0，ABI 2；源码基线 099434c870e9db021245863bcd7c50fa85bd5843，工作树实现带 -dirty。
- 2026-10-26 本机验收候选 SHA-256：
`663f771a527dfc1950218d150ebf60a37188abac030ae49130f3b247250386e4`。
  后续重新链接时以 build/maa-capture-build-Release.json 为准。

## 已执行

- 默认和关闭 FramePool：各 2 项原生 CTest 回归通过。
- 拓扑 provider：同名屏、重排、负坐标、旋转/比例字段、歧义、空列表、变化重试、失败区分。
- 严格来源/帧：错误 provider 不发布帧，丢失 monitor key 不回退，独立帧跨取图及销毁管理器保留，
  填充 BGRA 转 BGR，声明长度/步长错误、结构大小及无效范围诊断。
- Python：8 项回归，含冻结数据、异常、close/with、ABI/缺失符号拒绝和枚举。
- Node.js/C#/Java/Rust/Go cgo：新 ABI 回调、取帧、关闭运行验证；Node TypeScript 类型检查。
  Go 无 cgo 编译检查通过。其余五语言只声明 Windows x64。
- Windows 双屏：主屏 100%，左侧副屏 150%；按各自设备 key 取帧，实际身份与请求匹配。
- 每屏分别验证 GDI、FramePool、DXGI 窗口裁剪、PrintWindow、ScreenDC 的 320×240
  原生像素四象限色块，检查 BGR 颜色、方向和内容边界；整屏画面上的相同区域也通过。
- 每屏 20 次 PrintWindow 最小化/恢复循环，重复 inactive 后样式与最小化意图恢复。
- 安装后的 find_package(maa-capture 2) 消费者构建/运行通过。
- 从独立本地提交候选创建的完整源码包，已在独立临时目录重建并通过原生/Python 回归及安装后消费；
  从该候选打包的 Windows SDK 解压后，C/C++ 样例构建/运行通过。该隔离提交仅用于本地验证，
  不等同于原仓库已提交或 Release 已生成。
- 3 项来源清单回归通过，验证哈希图、资产篡改、提交错配与缺失资产拒绝。
- Windows Python 3.12.14 从实际构建的 wheel 安装后 8 项回归通过；本地该 wheel 仅装入 Windows 库，
  不等同于三平台聚合 wheel 验收。

五帧独立诊断采样（含布局核验，不代表吞吐基准）：

| 屏幕 | 像素网格 | 桌面原点 | 帧数 | p50 / p95 |
|---|---|---|---|---|
| 0 | 1920×1080 | (0, 0) | 5 | 32.18 / 36.53 ms |
| 1 | 2560×1440 | (-2560, 0) | 5 | 66.91 / 67.54 ms |

色块输出仅包含测试程序自己的窗口：build/validation-colors/monitor-0.ppm、monitor-1.ppm。
原始诊断 JSON 位于 build/monitor-0.json、monitor-1.json；日志位于 build/desktop-validation.log。
这些本地产物不随源码分发。复现：

```powershell
cmake -S . -B build -A x64 -DMWS_BUILD_DESKTOP_TESTS=ON
cmake --build build --config Release --parallel
./build/Release/maa_capture_desktop.exe --output build/validation-colors
```

循环暴露并修复了预恢复几何拒绝、跨线程窗口样式恢复死锁及 WinRT 工厂缓存失效崩溃。
伪最小化恢复改为调用线程执行；用户重新激活后的恢复发生在下一次截图/停用，
不再由后台线程同步改动宿主窗口。FramePool 使用专属 MTA 工作线程；没有新帧时返回超时，
不使用缓存像素冒充新捕获。

## 后续实机验收与调用方交接项目

- macOS Retina/普通屏像素、边框/阴影、TCC 拒绝/撤销/恢复、迟到回调实机检查。
- Linux 授权来源截图运行；Wlr 方向标志及
  Portal FD 消费后禁止切换到 daemon 的修复尚无实机结果。
- 插拔、主屏切换、镜像、旋转屏、明确跨 GPU 输出及 Windows 125%+200% 组合。
- 全平台连续资源/CPU/内存对比；当前色块和恢复循环不替代资源泄漏长期测量。
- 版本标签产生的正式 Release 资产，仍须通过同一套构建、最终 wheel 与来源哈希校验。

本机无法替代以上验收。来源/布局核验是前后采样，不声称原子桌面事务；
暂未实现的旋转或不可表达的跨屏几何明确返回不支持。

## 本次提交与发版顺序

按用户授权，本次以 Windows 本机回归和 GitHub Actions 全平台构建/资产验证作为发版门槛；
不使用 WSL 验证 Linux 构建。先分组提交实现并推送 main，全部 CI 通过后再独立提交版本提升，
推送并验证版本提交，最后单独推送 v2.0.0 标签。实机未验证的项目继续保留，不视为已通过。

## 三平台 CI（2026-10-26）

实现提交 `1ec78be91466c9048615383cedfa3e68c01e14e9` 的
[完整 GitHub Actions 验证](https://github.com/AbyssRei/maa-capture/actions/runs/40268918946) 已通过：

- Windows x64、Linux x64、macOS ARM64 原生构建、回归与解压 SDK 的 C/C++ 消费。
- Windows 关闭 FramePool 构建，以及六语言回调/取帧/关闭的运行验证。
- Linux 的 PipeWire/Wlr 和 macOS 的 ScreenCaptureKit 已在构建清单中确认为启用。
- 三平台独立源码包重建，以及 Python 3.12/当前版的最终聚合 wheel 安装回归。
- 八项分发资产的哈希与原生/源码提交来源关联校验。

该轮验证沿用版本提升前的开发元数据，ABI 代际为 2；正式版本在其通过后独立提升至 2.0.0。
本次没有使用 WSL 验证 Linux，Linux 结果来自 GitHub 托管 runner。

## Windows 双屏实机复验（2026-12-14）

本轮执行的用例全部通过，无 CTest 跳过。基线为 `a842ccd476f69c68bb71f4ae22ae1e88b45e7702`；构建时只有验收清单文档改动，清单中的提交标记带 `-dirty`，不作为正式发布资产。使用 Windows 11 x64（10.0.26300）本地交互桌面、CMake 4.4.3、MSVC 19.52.37029.0、SDK 10.0.28000.0、Release。主屏 1920×1080、100%、原点 `(0,0)`；左侧副屏 2560×1440、150%、原点 `(-2560,0)`。未将两个输出与适配器 LUID 对照，**不算跨 GPU 验收**。

| 项目 | FramePool 开 | FramePool 关 |
| --- | --- | --- |
| 非桌面 CTest，各 1 轮 | 8/8 通过 | 7/7 通过 |
| 桌面 CTest，各 3 轮 | 3 项 × 3 轮，9/9 通过 | 2 项 × 3 轮，6/6 通过 |
| DXGI 自有窗口跨输出补测 | 3/3 通过 | 3/3 通过 |
| 主屏 120 秒长跑，各 1 轮 | FramePool 缓存路径：702 帧，句柄 435→422，GDI 9→9 | PrintWindow：738 帧，句柄 255→253，GDI 9→9 |
| C ABI 2：`MaaWS` 导出名称 | 与基线一致，27/27 | 与基线一致，27/27 |

- [桌面套件](../tests/windows_desktop.cpp)在双屏验证了 320×240 BGR 色块、整屏来源与 DXGI 窗口裁剪、严格后台及每屏每轮 20 次最小化/停用状态恢复。套件含受控故障注入（如强制 DXGI 无更新），不能把这些结果记成系统自然失效。[独立 DXGI ROI 回归](../tests/windows_dxgi_window_roi.cpp#L106)另验证更新后的像素、采样标记及帧在 Manager 销毁后仍可读。
- 跨输出补测先用固定 DXGI 窗口方法捕获自有测试窗，再重连以暂存首帧并把窗口移过两屏分界。首次取图没有交付旧暂存帧，新建 Manager 也拒绝连接；两条路径均报 `UNSUPPORTED_GEOMETRY`（12），库未移动或缩放窗口。移回单屏后恢复捕获，先前已交付的测试像素仍可读。此项使用临时探针，不是现有 CTest 的一部分。
- 自然 DXGI 无更新超时和缓存回放各自在**副屏 6/6 次触发，主屏 0/6 次触发**（两配置各 3 轮）。主屏记为「未触发」，不是失败，也不算覆盖。启用 FramePool 的[关闭用例](../tests/windows_framepool_close.cpp#L119) CTest 3/3 通过；第 1、3 轮日志分别记录了两种缓存设置的 WinRT `Closed`、拒绝失效帧和旧像素保留，第 2 轮没有保存对应的详细输出行。
- 长跑的资源数字是进入运行约 3 秒后的暖机采样到最后一帧的变化，**不是**停用后计数，不证明无泄漏；本轮不作吞吐比较。停用后资源回稳、真实硬件移除或非注入 `ACCESS_LOST`、热插拔、镜像/旋转、更多系统／WinRT／驱动版本仍待验证。未运行 Linux 或 macOS 实机用例，未保存屏幕图像。

复跑方法见[跨平台实机验收清单](NATIVE_ACCEPTANCE_CHECKLIST.md)。本轮在独立临时目录分别配置 FramePool 开/关，在每个构建目录执行 `ctest --test-dir <构建目录> -C Release -L '^desktop$' -j 1 -V`，桌面用例串行运行。证据在验收主机本地，不随仓库分发：`controls-{on,off}.log`、`desktop-{on,off}-{1,2,3}.log`、`cross-output-{on,off}-{1,2,3}.log`、`soak-{on,off}.log`，以及临时 `dxgi_cross_output.py`、两套 `maa-capture-build-Release.json`。

- FramePool 开 DLL SHA-256：`6bddbe9a6ffe9203008843557b535cebba1b32ba9b292a4f1b89c4fb1cab2bb8`
- FramePool 关 DLL SHA-256：`3fe8df5c71b2a156232f91e3b9b201d071c7f39fa9787417bbdd3b82d9c982cc`

## R06 Linux ABI 3 交叉构建与 WSL2 验证（2026-12-14）

本节独立于上面的 ABI 2 历史结果。基线为 `1c99b891cc4143f0d661001e661d1df74d0d51ed`，构建包含未提交的 R06 改动，清单提交号带 `-dirty`。软件版本为 3.0.0，C ABI 为 3。这是本地开发验证，不是正式 SDK 或发布资产。

在 Windows x64 主机使用 CMake 4.4.3、Ninja、Zig 0.17.0（Clang 22.1.8）交叉构建 Linux x86_64 Release，目标为 `x86_64-linux-gnu.2.34`。运行环境为 AlmaLinux 10 / WSL2（内核 `6.18.33.2-microsoft-standard-WSL2`，glibc 2.39，Python 3.12.13）。显式设置 `MWS_ENABLE_PIPEWIRE=OFF`、`MWS_ENABLE_WLR=OFF`；清单确认两项均未编入。原生回归直接运行五个与 CTest 对应的 Linux ELF 测试程序，未启动桌面或截图会话。

| 检查（每项 1 轮） | 结果与证据 |
| --- | --- |
| 原生回归 | **5/5**。`native_api`、`capture_contracts`、`sample_clock`、`cancel_epoch`、`frame_allocation` 通过。时钟夹具验证了库侧取样时间不变、原生时间独立、回放保留原值、下一未知帧不继承前值；夹具不代表 Linux 后端已提供原生采样时间。 |
| C / C++ 示例及安装消费者 | 示例 **2/2**；普通包查找与显式组件查找 **2/2**。消费者的 ELF `NEEDED` 和库的 `SONAME` 均为 `libmaa-capture.so.3`；`ldd` 确认两套安装消费者实际解析到安装目录。版本文件、代际加载名、未版本化文件的内容及构建清单哈希一致，运行时查询返回 ABI 3。 |
| 旧 C 调用方 | **2/2**。用基线 ABI 2 头重新链接后，原样例经版本保护退出 1；独立短结构用例绕过版本保护后，采样查询仍返回失败且缓冲区（含哨兵）不变。验证的是拒绝，不是跨代兼容。 |
| Python 源码绑定及离线 wheel | 源码绑定 **18/18**，干净虚拟环境 **18/18**。安装时不访问索引，运行时不设置库路径覆盖；确认加载虚拟环境内 wheel 自带的 Linux ELF。wheel 包含真实 Windows DLL 与 Linux ELF，macOS 条目仅为不可运行的验证夹具，不能作为三平台候选包。 |
| 解包 SDK 加载名检查 | 真实 Linux 安装库通过。正确 install name 的 ARM64 Mach-O 夹具通过；错配 ELF SONAME、错配 Mach-O install name、代际加载文件内容错误三种负例均被拒绝。Mach-O 只用 LLVM 读取，没有在 macOS 执行。 |

Linux 库 SHA-256：`5d1ef361be85d220409ee1b0bb74ad5fc1104ee873d85cc10df0518ce68e853c`。本地 wheel 夹具 SHA-256：`2f52cf7f05f1d38147adbf8e8d7a9a99b1489c7093c993572e4266dfc202ad1a`。

复跑时分别配置普通与 `-DMWS_TEST_PACKAGE_COMPONENTS=ON` 的安装消费者；用 `objdump -p` 查 ELF `SONAME` / `NEEDED`，再用 `ldd` 确认实际解析路径。详细入口见[构建说明](BUILDING.md)。本机临时目录 `maa-r06-linux.IFgG0v` 的证据不随仓库分发：`configure.log`、`build.log`、`elf-loader.log`、`wsl-tests-rerun.log`、`install-runtime-rerun.log`、`legacy-runtime-rerun.log`、`wheel-runtime-rerun.log` 和 `maa-capture-build-Release.json`。

**本地未覆盖：**启用 PipeWire/Wlr 的 Linux 构建及真实 Wayland 桌面、Portal 授权与回放/失效路径；macOS 原生 SDK 构建、`otool` 检查与运行。其中构建和无桌面运行已由下方三平台 CI 补齐，桌面和正式发布资产仍未验收。

## R06 ABI 3 三平台 CI（2026-12-14）

提交 `af3b9b9bed2f6011bed70a35fbc3ec1a38a6541d` 推送 `main` 后，[GitHub Actions #49276422866](https://github.com/AbyssRei/maa-capture/actions/runs/49276422866) 于 11:41:33 UTC 结束：**13 个任务通过，0 个失败，2 个发布任务按预期跳过**。这是 C ABI 3、软件版本 3.0.0 的分支 CI，未打标签，未发布 GitHub Release 或 PyPI 包。

| 平台（Release，各配置 1 轮） | 原生 CTest | SDK 与绑定证据 |
| --- | --- | --- |
| [Windows x64](https://github.com/AbyssRei/maa-capture/actions/runs/49276422866/job/151607652448) | FramePool 开 **8/8**，关 **7/7** | 六语言绑定运行检查与解包 SDK 消费通过。 |
| [Linux x64](https://github.com/AbyssRei/maa-capture/actions/runs/49276422866/job/151607651976) | **5/5** | PipeWire 和 Wlr 均编入；解包 SDK 消费通过，ELF SONAME 验证为 `libmaa-capture.so.3`。 |
| [macOS ARM64](https://github.com/AbyssRei/maa-capture/actions/runs/49276422866/job/151607652478) | **5/5** | 原生构建与解包 SDK 消费通过；`otool` 验证 Mach-O install name 为 `@rpath/libmaa-capture.3.dylib`。 |

- 三平台均通过旧 ABI 2 C 调用方拒绝检查；绕过版本保护的短采样结构仍被拒绝，缓冲区不变。三平台从独立源码归档重建并运行安装消费者均通过。
- 使用真实三平台二进制的聚合 wheel、sdist 及八项资产来源和 SHA-256 校验通过；最终 wheel 在三平台的 Python 3.12 和当前版上分别干净安装并运行绑定回归，共 **6/6** 个任务通过。此处不是上节含 macOS 夹具的本地 wheel。
- **仍未验收：**Linux Wayland/Portal 真实桌面与授权、回放及会话失效，macOS ScreenCaptureKit 桌面权限和取图，以及正式发布资产。CI 的时钟夹具不验证真实桌面采样；[实机验收项](NATIVE_ACCEPTANCE_CHECKLIST.md)保持未勾选。

## macOS runner 自动重试实测（2026-12-17）

提交 `4f343438ac4de04afc052e986f8af3629e4b723b` 推送到 `main` 后，GitHub 托管 runner 发生真实分配故障。控制器仅发送一次重跑请求，三个受影响的任务全部恢复，未人工重跑、未更换提交。以下时间均为 UTC。

| 时间 | 远端证据 |
| --- | --- |
| 15:47:31 | [主工作流第 1 次运行](https://github.com/AbyssRei/maa-capture/actions/runs/50088469286/attempts/1)中，macOS ARM64 源码包重建和 Python 3.12、3.x 两个最终 wheel 任务均被取消。三者均无 runner、零执行步骤，GitHub 错误注解为 `The job was not acquired by Runner of type hosted even after multiple attempts`。 |
| 15:47:44 | `workflow_run` 触发的[自动重试控制器](https://github.com/AbyssRei/maa-capture/actions/runs/50092860583)识别出上述三个任务，开始等待 60 秒。 |
| 15:48:45 | 控制器使用内置 `GITHUB_TOKEN` 请求重跑未通过任务，日志记录 `Requested attempt 2/3.`。 |
| 15:59:21 | 控制器记录 `Attempt 2/3 concluded: success.`。[主工作流第 2 次运行](https://github.com/AbyssRei/maa-capture/actions/runs/50088469286/attempts/2)最终 **13 成功、0 失败、2 跳过**；跳过的是 `release` 和 `publish-pypi`。 |

主工作流成功后，[后续重试工作流](https://github.com/AbyssRei/maa-capture/actions/runs/50095269193)按条件跳过，未发起第 3 次运行。本次验证了默认分支事件触发、令牌读取注解与请求重跑、多个任务合并重试及成功后停止。它不代表 macOS 桌面截图已验收。

**仅本地验证：**[离线回归](../tests/test_retry_infrastructure.py) 25/25 通过。180 秒第二次退避、尝试次数上限、人工重跑竞争、API 异常及预算耗尽均未在本次远端运行触发；checkout 失败摘要只在本地模拟写入。触发条件和人工操作限制见[构建说明](BUILDING.md#macos-托管-runner-分配失败时的自动重试)。
