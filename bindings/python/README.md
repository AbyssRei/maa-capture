# maa-capture Python

[maa-capture](https://github.com/AbyssRei/maa-capture) 的 ABI 4 绑定，Python 3.12+，仅依赖标准库。

```python
from maa_capture import CaptureOptions, Manager, MonitorTarget, monitors, runtime_info

print(runtime_info())
items = monitors().items
if not items:
    raise RuntimeError("没有显示器")
with Manager(CaptureOptions(target=MonitorTarget(items[0].monitor_key))) as capture:
    if not capture.connect():
        raise RuntimeError(capture.last_error())
    frame = capture.screencap()
    if frame is None:
        raise RuntimeError(capture.last_error())
    print(frame.image.width, frame.source.desktop_rect, frame.source.layout_after)
```

`MonitorTarget` 必须来自设备 key；`WindowTarget(window_id, platform, process_id=0)`
显式区分 Windows(1) 与 macOS(2)。Linux 使用
`WlrTarget(socket_name="", output_index=0)`；编译期编入 PipeWire 的 Linux 运行库可使用
`PipeWireTarget(fd, node_id)`（`fd=-1` 使用普通 daemon，非负 fd 为外部授权句柄）。
创建后更换来源需要关闭并新建管理器。methods=0 表示按目标自动选择，
显式方法中任何不可用或跨范围位都会失败。

自定义来源：

```python
from maa_capture import CaptureOptions, Manager, CustomTarget, ScreencapCallbacks, provider_frame

def capture():
    return provider_frame(source_key="example", data=bytes([10,20,30,255]),
                          width=1, height=1)

with Manager(CaptureOptions(target=CustomTarget("example"))) as manager:
    callbacks = ScreencapCallbacks(capture)
    if not manager.register_custom_unit("example", callbacks) or not manager.connect():
        raise RuntimeError(manager.last_error())
    frame = manager.screencap()
```

回调异常转换为失败并记录日志，可用 `last_callback_errors()` 读取原始异常和阶段。
`KeyboardInterrupt`、`SystemExit` 等在原生调用与清理结束后重抛；上下文管理器不会用清理异常覆盖代码块已抛出的异常。
同一个 `ScreencapCallbacks` 可注册给不同 Manager；各注册独立持有像素缓冲，绑定返回的帧与来源元数据可独立保留。
`close()` 可重复，关闭后操作抛 RuntimeError；`inactive()` 释放当前资源，再次使用须 connect。

`set_lib_path(path)` / `MAA_WS_LIB` 指定文件或目录；`lib_path()` 报告已知实际路径，
系统搜索无法定位时为 None。加载首先验证 ABI 4，再配置所有必需符号；混装直接拒绝。
不提供 DLL 别名、hwnd 推断目标或分步来源 setter。

聚合 wheel 内置 Windows x64、Linux x64、macOS ARM64 原生库及对应构建清单。
其他架构必须明确提供匹配构建；安装成功不等于该平台有可运行的原生库。
`monitors()` 在 Linux 抛不支持错误；macOS 枚举错误不会冒充成功的空列表。

诊断：`python sample/diagnose_capture.py --list-monitors`；
`--target monitor --key <key> --samples 5` 输出 JSON。
原生捕获在子进程运行，`--timeout` 控制硬超时；
仅显式指定 `--output`、`--image-output`、`--log-output` 时写文件。
`CapturePolicy` 包含 FramePool/DXGI 缓存、严格后台、fresh-only、诊断、独立的库侧/原生年龄以及连接/取图/首帧超时（纳秒，0 不限制）。非零 `max_native_sample_age_ns` 要求功能位 16384；缺位时绑定抛出 `RuntimeError`。有能力位且配置传给原生创建时，自定义来源或无可信原生时间的授权方法集合会引发 `CaptureException`（`error.code == 3`，`UNSUPPORTED_OPTION`）；显式指定未知、未编入（如 FramePool OFF 时指定 FramePool）或超出目标范围的方法则为 `error.code == 4`（`METHOD_UNAVAILABLE`）。两种年龄同时设置时均须满足，原生年龄不退回库侧时间。

运行库未报告 PipeWire 方法或功能位 4096 时，Python 绑定会在原生创建前以 `RuntimeError` 拒绝 `pipewire_cache`（标志 32）与 `PipeWireTarget`。编译期编入 PipeWire 的 Linux 正式运行库报告功能位 4096，可使用 `PipeWireTarget(fd=-1, node_id=...)` 或调用方已有的有效 FD；非负原件在创建期间须保持有效，由调用方关闭。默认静默超时 `screencap()` 返回 `None`，`last_error().code` 为 11；只有显式 `pipewire_cache=True` 才允许有效旧样本标记为 `REUSED` 后回放。

`frame.sample.protected_content_status` 为 `ProtectedContentStatus` 三态：`UNKNOWN`、`NOT_REPORTED_MASKED`、`MASKED`；未知编码视为 UNKNOWN。功能位 4096、8192、16384 分别代表 PipeWire 缓存、保护内容状态、原生年龄；实际功能须查询运行时，不可仅凭 ABI 推断。
