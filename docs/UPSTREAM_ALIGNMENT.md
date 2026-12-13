# 上游基线更新与截图差异

本文保留 2026-11-08 的重写基线与几何对照。2026-11-23 的 [主线复核](UPSTREAM_CURRENT_BASELINE.md) 对照 `86853d16`，以及[逐项取舍与本轮验证](UPSTREAM_AUDIT_ACTIONS.md)；它们不把本文的历史探针当成新上游二进制结果。

核对日期：2026-11-08。本次为文档审阅，不修改运行时代码，也未重跑上游或本库桌面测试。
重写对照固定为 [MaaFramework d829851](https://github.com/MaaXYZ/MaaFramework/tree/d8298517762d9c673dd0474864e01e619bb17eb0)，
其 `source/MaaUtils` 指向 `55be777e326db9419f45b4082e2bf2a1ed10e697`。这是核对时的 main 快照，今后的主线变化须另行审阅。
旧基线为 MaaFramework `0fc6025c2fc224a171b57d89505e8d47acd2a8b1`、MaaUtils `f8994a38ddc6858800dfea8a04e958a0adbfb184`；
已有测试记录中的旧提交和结果是历史证据，不因更新目标而自动变成新基线的测试结果。

## 变更范围

[两版对比](https://github.com/MaaXYZ/MaaFramework/compare/0fc6025c2fc224a171b57d89505e8d47acd2a8b1...d8298517762d9c673dd0474864e01e619bb17eb0)包含 29 个主线提交。
对本库现有桌面截图范围重点核对了 Windows 窗口几何、Portal FD 及 MaaUtils 子模块；这不是对所有新增控制器、传递依赖和间接影响的完整审计。
旧计划涉及的 PseudoMinimize、PipeWire、Memfd 和 Wayland 源文件在该对比中未变化，原有分析可继续作为静态审阅依据，仍须在目标环境验收。

| 上游变化 | 与本项目的关系及处理 |
| --- | --- |
| [#1587](https://github.com/MaaXYZ/MaaFramework/pull/1587)，合并提交 `b69608b2f60d71c6278289354cc6b0b6e42d784a` | Windows 窗口几何行为变更；纳入 A 的 F6 对照，具体差异见下文。 |
| [#1585](https://github.com/MaaXYZ/MaaFramework/pull/1585) | Toolkit Portal 从 D-Bus 取得的 FD 已归调用方所有，上游删除多余的 `dup`，并增加 FD 计数回归。本库不实现该 Portal helper，而接收外部授权的 FD；不能据此宣称本库或宿主的授权链已验证。 |
| [MaaUtils 更新](https://github.com/MaaXYZ/MaaUtils/compare/f8994a38ddc6858800dfea8a04e958a0adbfb184...55be777e326db9419f45b4082e2bf2a1ed10e697) | 包含 POSIX 子进程管道期限/EOF 和 DXGI factory 创建失败处理；重写时核对实际使用的依赖路径与失败语义，不能假定这两项均已移植到本库。 |
| iOS 控制器及 ADB 截图变化 | 上游新增 iOS 控制器及其他设备侧行为；当前 README 声明的桌面 SDK 范围不因此自动扩大。是否纳入须单独决定，纳入时再审查依赖、接口和验收。 |

## F6：窗口几何

新上游 [HwndUtils.hpp](https://github.com/MaaXYZ/MaaFramework/blob/d8298517762d9c673dd0474864e01e619bb17eb0/source/MaaWin32ControlUnit/Screencap/HwndUtils.hpp) 保留最大化/最小化窗口豁免。
对其他窗口，只有 `WS_POPUP` 客户区的屏幕坐标四边精确等于所选显示器 `rcMonitor` 时才成为全屏豁免候选；
坐标比较先加宽。候选重新读取外矩形、客户区、原点和 style；查询失败返回失败，状态发生变化时用刷新后的几何继续校正。
该复核有界，无法防止其他进程在返回后再次改变窗口。普通窗口按 `rcWork` 限制、定位，可能移动或缩小窗口。

本库 [HwndUtils.hpp](../include/maa-capture/Windows/HwndUtils.hpp) 以外窗口矩形及 ±8px 容差判断豁免，校正参考 `rcMonitor`；仓库内搜索目前只发现定义及其日志，未发现调用点。
现有 [平台几何说明](SCREEN_CAPTURE.md) 中 DXGI 窗口裁剪对越界返回错误，不移动或缩小窗口。
因此这是工具函数及潜在提取行为的差异，不能直接描述为现有 SDK 已经按任一调整规则运行。
是否在新库某后端采用上游调整，或保留严格拒绝越界的路径，须作为显式兼容/产品决策记录；不能在抽取中悄悄改变窗口副作用。

| 场景 | 对照与验收要求 |
| --- | --- |
| 精确全屏 popup | 客户区与显示器逐边相等，含负坐标及 DWM 外边框；复核不变时豁免。 |
| 非精确或非 popup | 四边分别偏移 ±1/±7/±8/±9px、过大窗口、普通有框窗口与不同任务栏边，按上游工作区规则比较位置和大小。 |
| 查询与竞争 | 初次及复核查询失败；两次查询间移动、改变尺寸或 style；确认失败与刷新几何的处理，不能把一次复核视作原子操作。 |
| 副作用与调用链 | 保持最大化/最小化豁免、调整优先级及定位 flags；明确各方法是否实际调用 helper，与严格拒绝越界路径分别测试。 |
| 桌面 | 在适用 Windows 桌面检验窗口与像素；物理多屏、混合 DPI、跨 GPU、独占全屏和游戏单独记录，未运行即标为未验证。 |

上游 PR 报告了脚本与三个真实桌面几何/像素场景的验证；该证据不等于本库完整 ScreenDC/DXGI 调用链验收。

## Portal FD 边界

上游 Toolkit 的修复针对 `dbus_message_get_args` 返回的描述符，不改变本库外部授权接口的责任划分。
调用方负责获取和管理 Portal 会话，并遵守 [本库 FD 连接契约](SCREEN_CAPTURE.md)；重写和集成时应对授权成功、失败、连接消费、关闭和重复连接分别验证所有权和释放，避免泄漏或重复关闭。
上游的模拟 Portal FD 回归可作为设计参考，实际宿主与桌面环境仍需独立验证。

后续升级应记录新旧提交及子模块、列出截图和依赖差异、决定兼容行为，并重跑受影响的对照与平台门禁；不要让日常构建隐式跟随上游 main。
