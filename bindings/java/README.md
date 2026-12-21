# Java（Windows x64，ABI 4）

使用 PowerShell 7.2+。脚本从 Maven Central 选择最新的三段数字稳定版，输出实际版本；下载和复用前依次尝试 SHA-512、SHA-256 摘要。仅当两个摘要都返回 404 时，改用 JNA 官方仓库同版本 `dist/jna.jar` 的 SHA-256 比对。无法核实或内容不符则失败，不回退到 SHA-1。动态校验不等同于预先审定的固定摘要。临时网络错误和限流每个请求最多尝试 4 次。超时参数为 45 秒；支持 `OperationTimeoutSeconds` 的 PowerShell 另设 45 秒读取空闲超时，不保证请求总耗时上限。服务端要求等待超过 60 秒时停止。

运行 JNA 示例：

```powershell
./fetch-jna.ps1
javac -encoding UTF-8 -d build-classes -cp .deps/jna.jar NativeTypes.java MaaCapture.java Sample.java
java --enable-native-access=ALL-UNNAMED "-Djna.library.path=../../build/Release" -cp "build-classes;.deps/jna.jar" maa.capture.Sample
```

需要 ABI 4 原生库；ABI 3 会在调用创建接口前拒绝。`Manager` 只接受 `CaptureOptions`，仅传目标时方法和策略默认为零，`CapturePolicy` 的六项依次为标志、库侧最大年龄、原生最大年龄、连接超时、取图超时和首帧超时；时长为纳秒，0 表示不设限。Java `long` 为有符号值，所有时长必须在 0 到 Long.MAX_VALUE 范围内。两个年龄限制同时设置时均须满足；原生时钟与库侧时钟不可直接比较。`POLICY_PIPEWIRE_CACHE` 为独立许可，不得绕过 `POLICY_FRESH_ONLY`；当前 Windows 原生库不支持该许可。原生库负责验证目标、方法及后端能力。

采样信息的 `MaaCapture.protectedContentStatus(frame.sample())` 返回 UNKNOWN、NOT_REPORTED_MASKED 或 MASKED。Windows DXGI 按帧报告整个输出的遮罩状态，窗口 ROI 沿用该报告，不能定位遮罩；NOT_REPORTED_MASKED 不保证像素完整，MASKED 不改变截图成败。其他后端、自定义来源、缺少能力位 8192 的旧库或未知编码均按 UNKNOWN 处理。当前绑定仅支持 Windows x64；当前正式原生库未启用 PipeWire，不提供 Portal FD 路径。

目标通过 customTarget/monitorTarget/windowTarget 显式创建；
Manager 使用 AutoCloseable，screencap 返回复制后的 CaptureFrame。
回调内存持续至 release_frame，异常转换为失败。`Manager.lastCallbackErrors()` 返回最近一次 connect、screencap、inactive 或首次 close 中捕获的回调异常快照，包含 `capture`/`inactive` 阶段和原始 `Throwable`；重复 close 不清除该快照。完整快照辅助封装未提供。

回归测试可将 `CallbackTests.java` 加入上述 javac 命令，然后运行 `maa.capture.CallbackTests`，并分别对启用及禁用 FramePool 的 ABI 4 DLL 执行。使用 `maa.capture.CallbackTests --layout-only` 可只运行无需原生库的布局和参数测试。PipeWire 缓存及严格原生年龄限制分别要求功能位 4096 和 16384。非零 `maxNativeSampleAgeNs` 仅适用于支持的 Windows FramePool/DXGI 方法；缺位时绑定抛出 `UnsupportedOperationException`，有位但目标或方法不受支持时原生拒绝创建。Java 的年龄上限使用非负 `long`（最大 `Long.MAX_VALUE`）。遮罩状态功能位为 8192。