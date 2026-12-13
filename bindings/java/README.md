# Java（Windows x64，ABI 2）

运行 JNA 示例：

```powershell
./fetch-jna.ps1
javac -encoding UTF-8 -d build-classes -cp .deps/jna.jar NativeTypes.java MaaCapture.java Sample.java
java --enable-native-access=ALL-UNNAMED "-Djna.library.path=../../build/Release" -cp "build-classes;.deps/jna.jar" maa.capture.Sample
```

目标通过 customTarget/monitorTarget/windowTarget 显式创建；
Manager 使用 AutoCloseable，screencap 返回复制后的 CaptureFrame。
回调内存持续至 release_frame，异常转换为失败。`Manager.lastCallbackErrors()` 返回最近一次 connect、screencap、inactive 或首次 close 中捕获的回调异常快照，包含 `capture`/`inactive` 阶段和原始 `Throwable`；重复 close 不清除该快照。完整快照辅助封装未提供。

回归测试可将 `CallbackTests.java` 加入上述 javac 命令，然后运行 `maa.capture.CallbackTests`，并分别对启用及禁用 FramePool 的 DLL 执行。