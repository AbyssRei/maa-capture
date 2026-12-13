# 固定版本 SPA 对照探针

`pipewire_spa_real.cpp` 在两边截图源码的原始格式构建、解析和回调代码上运行 PipeWire 1.4.11 的真实 SPA header-only builder、parser 和 filter。格式表、回调信号和日志是替身；Windows 版本还声明了未在测试路径调用的 POSIX locale 类型和函数。本程序没有启动 PipeWire 服务、连接生产者、执行图片复制或验证平台 ABI。

本次使用的 [PipeWire 1.4.11 源码包](https://codeload.github.com/PipeWire/pipewire/tar.gz/refs/tags/1.4.11) SHA-256 为 `49a6cf6ea7a34acd3a9dd05e0758ce5831f1918e1ce47b7ab66662a357045504`。这个摘要标识本次下载的归档字节，不代表运行环境中安装的 PipeWire 版本。`spa/pod/parser.h`、`spa/pod/filter.h`、`spa/pod/builder.h`、`spa/param/format-utils.h` 和 `spa/param/video/raw-utils.h` 的 SHA-256 分别为：

```text
b07a84072668d7365f09810cfd7849062669dabf543e6f5b1bf74de5c5245310
446d6de6b08b6078656f48ead5f989fab4f0dc99a9a028edf71891a170f796e8
c124ccdb364e5619f8e98e690ec509c4d4260f6d4375bcfd9477b64f5c185c34
33dc44e28bd1c57ccb0d19c3aa46395ca94386e1df20015b35bf041d6d126e72
e72be4d5f0638eeb2952f007a2a27a41b7dd41b9f90d2f36bd941146238369bb
```

例如，在已配置 C++ 工具链的 Windows PowerShell 中，从仓库根目录执行（替换上游源码缓存及 SPA 源码路径；`clang++` 需使用带 MSVC C++ 头文件和链接器的开发环境）：

```powershell
$taskBuild = Join-Path $env:TEMP 'maa-capture-spa-probe'
$taskUpstream = '固定上游源码目录/source/MaaLinuxControlUnit/Screencap/PipeWireScreencap.cpp'
$taskSpaInclude = 'PipeWire-1.4.11/spa/include'
New-Item -ItemType Directory -Force $taskBuild | Out-Null
python docs/audit/extract_pipewire_pod.py $taskUpstream source/Linux/PipeWireScreencap.cpp "$taskBuild/pipewire_pod_extracted.inc"
python docs/audit/extract_pipewire_parser.py $taskUpstream source/Linux/PipeWireScreencap.cpp "$taskBuild/pipewire_parser_extracted.inc"
python docs/audit/extract_pipewire_format.py $taskUpstream source/Linux/PipeWireScreencap.cpp "$taskBuild/pipewire_format_extracted.inc"
clang++ -std=c++20 -D_CRT_SECURE_NO_WARNINGS -I $taskBuild -I $taskSpaInclude docs/audit/pipewire_spa_real.cpp -o "$taskBuild/pipewire_spa_real.exe"
& "$taskBuild/pipewire_spa_real.exe"
```

提取脚本在写出函数前核验两份完整源码的 Git blob。需检查每条命令的退出码，不要在提取或编译失败后运行旧文件。成功运行时，两个构建函数在两种输入顺序下过滤 RGB 返回 `-EINVAL`，RGBA 返回 0；普通及 `Choice(None)` 格式的 `spa_format_parse` 返回 2，`spa_format_video_raw_parse` 返回 3。错误媒体类型和缺失媒体属性也由受测回退接受。完整上下文、实验局限与建议见[差异审计 L29、L35 和 L37](../UPSTREAM_DIFFERENCE_AUDIT.md)。
