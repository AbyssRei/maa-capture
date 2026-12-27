# 发布

4.0.0 是 SDK/绑定的破坏性 MAJOR 版本，C ABI 4，SOVERSION 4，25 个 MaaWS 导出；ABI 不匹配的绑定须通过 ABI 查询拒绝加载。后续发布仍按下述流程另行提交版本提升。

正式发布前确认版本未占用，
同步 CMake、Python 元数据/__version__、Node、Rust/Cargo.lock、C# 工程和 CHANGELOG。
本仓库只接受三段稳定版本；不覆盖已发布资产。

公共 C ABI 与 SDK/绑定的 SemVer 分别判断。破坏性变更须按软件版本策略提升 MAJOR；不能仅以函数名不变判断二进制兼容性。SONAME/install-name 跟随 C ABI 代际 4。

先让实现提交的分支 CI 完成，再单独创建版本提升提交并推送；验证该提交后，另行推送附注标签 v<version>。
版本提交与标签不得合并在同一次 push 中。
标签必须与源码版本一致。发布依赖各平台构建/测试、六语言检查、
最终聚合 wheel 在三平台 Python 3.12 和当前版安装，以及独立源码/SDK 消费。
桌面验收记录独立于无桌面 CI，未执行的项目保持未验证。

固定资产：

- maa-capture-v<version>-windows-x64.7z
- maa-capture-v<version>-linux-x64.tar.gz
- maa-capture-v<version>-macos-arm64.tar.gz
- maa_capture-<version>-py3-none-any.whl
- maa_capture-<version>.tar.gz（Python sdist）
- maa-capture-v<version>-source.tar.gz（完整原生源码）
- maa-capture-v<version>-provenance.json
- SHA256SUMS

create-source-archive.py 从指定已跟踪提交生成完整源码包，包含 SOURCE_COMMIT；
不读取工作树产物。原生构建清单包含版本、完整提交、C ABI、编译器/SDK、OS/架构、
选项和链接后 SHA-256；安装 SDK 和 wheel 内嵌对应清单。构建清单和动态库代际取自 C 头文件；
聚合时以源码包内的 C 头文件为准，拒绝混用其他 ABI 的原生清单。未提交构建带 -dirty，
check-release-assets.py 拒绝与源码提交不一致的来源。

provenance 关联源码包、SDK、Python 分发物及三平台原生库；
SHA256SUMS 包含 provenance 自身哈希，不包含自身，避免循环引用。
verify-source-archive.py 在独立目录仅从源码资产构建并验证安装消费者；
verify-sdk.py 仅使用解压后的 SDK 头文件、库和示例。除清单和哈希外，它还检查 Linux ELF 的 SONAME（`objdump`）和 macOS Mach-O 的 install name（`otool`），并确认 ABI 代际的加载文件指向正确的二进制内容。
scripts/check-release-assets.py 是分支和 Release 共用的完整性入口。

SONAME/install-name 代际为 4，SDK 打包保留版本文件和符号链接。
验证 ABI 查询及不匹配代际的绑定拒绝加载；C/C++ SDK 消费者必须成套替换并重编译。
迁移详情见 [API_MIGRATION.md](API_MIGRATION.md)。
