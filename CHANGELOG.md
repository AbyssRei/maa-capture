# 更新日志

版本遵循 [SemVer 2.0.0](https://semver.org/lang/zh-CN/)，
提交遵循 [Conventional Commits 1.0.0](https://www.conventionalcommits.org/zh-hans/v1.0.0/)。
已发布的发行版不覆盖、不重新发布。

## Unreleased

## 4.0.0（2026-12-27）

- CI：Go 绑定无第三方模块，关闭工具链缓存；JNA 跟进最新稳定版，校验强摘要，临时下载失败有限重试；npm 严格检查依赖安装脚本，仅按包名批准 Koffi。
- BREAKING CHANGE：C ABI / SOVERSION 升至 4。统一 `MaaWSManagerCreate`，移除两个独立策略入口，策略嵌入配置；x64 创建配置 880 字节，采样信息 64 字节。六语言绑定和 SDK 须成套升级，软件按 SemVer MAJOR 发布 4.0.0。
- Linux 正式 SDK 在构建期探测到 libpipewire-0.3 ≥ 1.1.0 与 libdrm 时编入 PipeWire 后端，报告 `MAA_WS_FEATURE_PIPEWIRE_CACHE`（4096）与 PipeWire 方法；未编入时不报告并拒绝。PipeWire 静态画面默认返回 `TIMEOUT`，只有显式开启缓存才可回放有效样本。带测试事件接口的 `maa_pipewire_isolated` 仍仅用于回归，不安装。
- Windows FramePool 与 DXGI 支持独立的 `max_native_sample_age_ns`（功能位 16384）。零不启用；不支持的方法不参与严格试用，时间无效或过龄的样本不交付。
- Windows DXGI 按样本报告输出级遮罩三态；窗口裁剪、暂存和回放保留原报告。其他来源为未知，不改变交付结果或 C ABI 4。
- Windows FramePool 的 `SystemRelativeTime` 和 DXGI 的 `LastPresentTime` 归一化为单调 QPC 纳秒；零、无效或仅指针更新时原生时间未知。其他后端和自定义来源的原生时间未知，缓存保留原始元数据；没有 PipeWire 时间戳变更。原生时间不是应用渲染时间或内容变化证明。
- `sampled_at_ns` / `timestamp_ns` 为库侧读取前时间，`delivered_at_ns` 独立记录交付；`fresh_only` 和 `max_sample_age_ns` 使用库侧时间语义。

## 3.0.0（2026-10-26）

- BREAKING CHANGE：Rust/Go 公开 CaptureFrame 新增 sample 字段，需更新完整结构字面量；C++ 基类与管理器布局、可复制性改变，所有 SDK 消费方须成套重编译。软件按 MAJOR 发布，原 C ABI 2 的结构及入口仍兼容。

- 同一库实例内的窗口临时状态使用共享租约，在实际修改时取快照，最后释放时按所拥有的样式位恢复；部分失败可回滚并保留错误。
- 自动选择逐个试用并清理候选，正式重验胜出者，暂存并复验正式首帧；固定 GDI 拒绝逻辑最小化窗口。
- ABI 2 增加独立的不可变捕获策略与帧采样元数据查询。FramePool 无更新缓存显式启用，旧 C 结构及旧入口的严格等待行为保持兼容。
- 六语言绑定增加能力探测、缓存开关及采样信息；C++ SDK 类布局改变，需成套重新编译。
- 可选 E1–E5：独立高级策略支持 DXGI 无更新缓存、严格后台候选过滤、fresh-only/采样年龄、总时限/首帧期限与独立取消句柄；补充行为能力查询及限量内部诊断。默认配置保持兼容，系统阻塞调用不承诺硬取消。
- 修复 Go 绑定把 C 的 8 位布尔返回值按整个寄存器判断的问题，避免取消/失败被误报为成功。

## 2.0.0（2026-10-26）

- BREAKING CHANGE：统一 ABI 2 显式目标、独立帧、来源元数据和带长度的回调协议；删除旧 setter、索引选屏及仅返回图像的接口。
- Windows 增加不可变显示器快照、设备路径身份、严格 DXGI 输出/适配器匹配和前后布局校验；删除主屏回退。
- 修复 DXGI 纹理解除映射后引用、DDB 图像方向和 FramePool 旧帧/边界钳制问题。
- macOS 采用 display UUID、过滤器像素比例和独立异步共享状态；实机验收独立于无桌面 CI。
- 六语言绑定迁移至 ABI 2；Python 提供冻结值对象、完整查询与子进程诊断。
- 新增完整源码包、SDK/wheel 构建清单、来源哈希及三平台最终资产验证流程。

## 1.0.0

- 项目与仓库统一命名为 `maa-capture`；Python / Rust / Go 模块名为 `maa_capture`，Java 包为 `maa.capture`。
- CMake 选项限定于目标，新增可重定位的安装包配置和安装后消费验证。
- 截图候选按需构造，未选中来源停用；修正 FramePool 关闭配置及伪最小化清理。
- Python 提供显式 close 与上下文管理，补充生命周期回归。
- 扩充平台、构建、集成、故障排查及发布文档。
- Windows 专用源码与头文件移入对应的 `Windows/` 子目录，公共接口保留在顶层。
- 修正 Python 包正文中的主仓库链接，CI 同时验证 wheel / sdist 的元数据与 README。

- 确立跨平台 C ABI、C++ 扩展接口和多语言绑定的首个稳定版。
- 库、头文件路径、包名、命名空间和文档统一使用 maa-capture。
- 最新稳定依赖按兼容范围或上游浮动引用解析；Java 构建时获取最新 JNA。
- Windows、Linux、macOS CI 验证原生库、六语言绑定和 Python 原生回调。
- 分支推送与版本标签分开推送。

## 0.4.0

- 查询本构建可用的内置截图方式。
- 枚举显示器，查询主屏标记与设备名称。
- macOS 显示器名称按 displayID 匹配 NSScreen.localizedName。

## 0.3.0

- Windows、Linux Wlr 与 macOS 的整屏截图支持显示器索引选择。

## 0.2.0

- Python 绑定改为标准 src 包，提供跨平台库加载与内置原生库分发。
- 增加 wheel / sdist 构建、安装验证和可选 PyPI 发布。

## 0.1.2

- 无边框全屏跳过条件收紧为窗口与显示器矩形在容差内重合。
- 过大的窗口继续执行尺寸限制与归位，避免 Desktop Duplication 裁剪越界。
- 增加三平台原生构建、多语言编译检查及标签发布工作流。

## 0.1.1

- 使用完整显示器矩形处理窗口尺寸，保留无边框全屏窗口的几何信息。

## 0.1.0

- 合并初始实现与 Linux / macOS 截图实现，建立跨平台库。
- 提供 Win32 六种截图方式、Linux PipeWire / Wlr 与 macOS ScreenCaptureKit。
- 提供 C++ 继承、C 回调、统一测速管理器和六种语言绑定。
