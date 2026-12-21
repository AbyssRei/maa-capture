# maa-capture

跨平台原生截图 SDK，提供 C/C++ 和六语言绑定。软件版本暂为 **3.0.0**；未发布的开发版本使用 **C ABI 4 / SOVERSION 4**，软件版本将在发布流程中另行提升。
创建入口统一为 `MaaWSManagerCreate`，策略按值嵌入配置。旧版 SDK、绑定和原生库不能混用；详见[迁移指南](docs/API_MIGRATION.md)。

- Windows：严格按显示器设备 key 捕获；支持窗口 GDI、FramePool、DXGI 裁剪、PrintWindow、ScreenDC。FramePool 和 DXGI 可显式设置[严格原生采样年龄上限](docs/INTEGRATION.md)，默认关闭。
- macOS 14+：ScreenCaptureKit 显示器/窗口捕获，按过滤器的 point/pixel 比例请求原生网格。
- Linux：支持已编入的 Wlr 会话输出；PipeWire 仅供隔离回归，不编入正式 SDK；稳定显示器身份查询返回不支持。
- C++、Python 提供完整快照、能力、错误及帧接口；其余绑定当前声明 Windows x64 的基本目标、回调、取帧和关闭接口。

```python
from maa_capture import CaptureOptions, Manager, MonitorTarget, monitors

snapshot = monitors()  # 枚举失败抛 CaptureException
primary = next((item for item in snapshot.items if item.primary), None)
if primary is None:
    raise RuntimeError("没有主显示器")
with Manager(CaptureOptions(target=MonitorTarget(primary.monitor_key))) as capture:
    if not capture.connect():
        raise RuntimeError(capture.last_error())
    frame = capture.screencap()
    if frame is None:
        raise RuntimeError(capture.last_error())
    print(frame.image.width, frame.image.height, frame.source.source_key)
```

目标必填且创建后不可变。省略 methods 时只选择目标范围内已编入的方法；
显示器目标不接受窗口方法，不提供来源回退或索引选屏。
帧独立拥有 BGR 像素和来源信息；Python 返回可保留的 bytes 与冻结元数据。
布局或来源改变时丢弃帧并返回结构化错误。

[构建](docs/BUILDING.md) · [集成契约](docs/INTEGRATION.md) ·
[API 迁移](docs/API_MIGRATION.md) · [平台几何](docs/SCREEN_CAPTURE.md) ·
[历史修复验证](docs/REPAIR_VALIDATION.md) · [历次验证](docs/CAPTURE_SOURCE_VALIDATION.md) · [发布](docs/RELEASING.md)

后续改进与代码依据见[改进建议](docs/OPTIMIZATION_RECOMMENDATIONS.md)，重写的分类、职责与验收安排见[重写建议](docs/REWRITE_PLAN.md)，最新上游快照及差异见[上游基线更新](docs/UPSTREAM_ALIGNMENT.md)。

完整源码分发物为 `maa-capture-v<version>-source.tar.gz`；
Python sdist 只代表 Python 分发范围。构建清单记录提交、工具链、选项和原生哈希；
Release 的 provenance 与 SHA256SUMS 关联全部资产。

当前实现与实机验收是独立状态。macOS、跨 GPU、旋转及插拔验收尚未在本次 Windows
工作环境完成，详见验证记录。许可证：[LGPL-3.0](LICENSE)。
