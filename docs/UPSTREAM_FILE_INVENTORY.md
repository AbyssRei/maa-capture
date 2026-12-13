# 固定版本的逐文件盘点

本库 `git ls-tree -r 2c526e207b4787ac54dcccbe3f62bb8a2936df22` 有 **137** 个跟踪路径；上游 `git ls-tree -r 86853d162fe581611432f63087b0a432898bb95b` 有 **857** 个路径（含 gitlink）。本表按本库路径和上游变化逐行列出，不将两种独立架构强行做文本一对一 diff。不纳入本地未跟踪的审计探针或构建产物。建议与影响链接到[取舍与验收](UPSTREAM_AUDIT_ACTIONS.md)、[主线复核](UPSTREAM_CURRENT_BASELINE.md)、[补充差异](UPSTREAM_SUPPLEMENT.md)。

## 本库全部跟踪路径

短 SHA 为该路径在固定本库版本的 Git blob。上游映射沿用历史索引，CMake 或绑定的多文件映射表示对照范围，不表示单文件等价。无单一对应的路径按用途说明归属。

| 本库文件 | Git blob | 归属 / 上游对应 |
| --- | --- | --- |
| [.github/dependabot.yml](../.github/dependabot.yml) | `f470120733e1` | 构建、安装、CI、来源与发布比较；B01–B08、U03/U04/U06/U09 |
| [.github/workflows/build.yml](../.github/workflows/build.yml) | `4eb7dbe1d1bd` | 构建、安装、CI、来源与发布比较；B01–B08、U03/U04/U06/U09 |
| [.gitignore](../.gitignore) | `29e9b9d732e3` | 构建、安装、CI、来源与发布比较；B01–B08、U03/U04/U06/U09 |
| [CHANGELOG.md](../CHANGELOG.md) | `960653a437da` | 历史基线、契约、设计或验证记录；审计索引与 U01–U09 |
| [CMakeLists.txt](../CMakeLists.txt) | `c2f37b5224d3` | 构建、安装、CI、来源与发布比较；B01–B08、U03/U04/U06/U09；上游对应 [.gitmodules](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/.gitmodules)、[CMakeLists.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/CMakeLists.txt)、[source/CMakeLists.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/CMakeLists.txt)、[source/MaaFramework/CMakeLists.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/CMakeLists.txt)、[source/MaaLinuxControlUnit/CMakeLists.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaLinuxControlUnit/CMakeLists.txt)、[source/MaaMacOSControlUnit/CMakeLists.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaMacOSControlUnit/CMakeLists.txt)、[source/MaaWin32ControlUnit/CMakeLists.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaWin32ControlUnit/CMakeLists.txt) |
| [CMakePresets.json](../CMakePresets.json) | `1afad72277de` | 构建、安装、CI、来源与发布比较；B01–B08、U03/U04/U06/U09 |
| [LICENSE](../LICENSE) | `f168e7dd84ef` | 许可证与安装/分发；B07 |
| [README.md](../README.md) | `4f1d22d29c59` | 历史基线、契约、设计或验证记录；审计索引与 U01–U09 |
| [bindings/README.md](../bindings/README.md) | `3b9606fb872f` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22；上游对应 [source/binding/NodeJS/src/apis/controller.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/binding/NodeJS/src/apis/controller.cpp)、[source/binding/NodeJS/src/apis/controller.d.ts](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/binding/NodeJS/src/apis/controller.d.ts)、[source/binding/Python/maa/controller.py](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/binding/Python/maa/controller.py) |
| [bindings/csharp/MaaCapture.cs](../bindings/csharp/MaaCapture.cs) | `3da877399866` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/csharp/NativeTypes.cs](../bindings/csharp/NativeTypes.cs) | `07c8d9897749` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/csharp/test/TestProgram.cs](../bindings/csharp/test/TestProgram.cs) | `93f1054aaeca` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/csharp/test/test.csproj](../bindings/csharp/test/test.csproj) | `a6f1464e8cb3` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/golang/custom_cgo.go](../bindings/golang/custom_cgo.go) | `e79425523666` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/golang/go.mod](../bindings/golang/go.mod) | `33c6c5bbfa4d` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/golang/maa_capture.go](../bindings/golang/maa_capture.go) | `b97e2ecb2de3` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/golang/release_nocgo.go](../bindings/golang/release_nocgo.go) | `4c58b4f611c8` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/golang/test/main.go](../bindings/golang/test/main.go) | `b8f06b7c8521` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/golang/types.go](../bindings/golang/types.go) | `912d9ca795af` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/java/MaaCapture.java](../bindings/java/MaaCapture.java) | `ea0bbe0d7318` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/java/NativeTypes.java](../bindings/java/NativeTypes.java) | `780ee0ba8d12` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/java/README.md](../bindings/java/README.md) | `a00f7acfc4e6` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/java/Sample.java](../bindings/java/Sample.java) | `eed860b2ee7e` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/java/fetch-jna.ps1](../bindings/java/fetch-jna.ps1) | `081288f7a8df` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/nodejs/index.d.ts](../bindings/nodejs/index.d.ts) | `c37c8aacff84` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/nodejs/index.js](../bindings/nodejs/index.js) | `bc24f3a68334` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/nodejs/package.json](../bindings/nodejs/package.json) | `a1127d634fd0` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/nodejs/test-types.ts](../bindings/nodejs/test-types.ts) | `39cb4c62f685` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/nodejs/test.js](../bindings/nodejs/test.js) | `72c5d61bf959` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/nodejs/types.js](../bindings/nodejs/types.js) | `a021c2bf88bc` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/nodejs/win32_helper.js](../bindings/nodejs/win32_helper.js) | `94eebaced7a8` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/python/LICENSE](../bindings/python/LICENSE) | `f168e7dd84ef` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/python/README.md](../bindings/python/README.md) | `580e97fe9d3c` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/python/pyproject.toml](../bindings/python/pyproject.toml) | `1454b9b352e8` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/python/src/maa_capture/__init__.py](../bindings/python/src/maa_capture/__init__.py) | `af183ca50c9d` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/python/src/maa_capture/_core.py](../bindings/python/src/maa_capture/_core.py) | `8219c90a1115` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/python/src/maa_capture/_ffi.py](../bindings/python/src/maa_capture/_ffi.py) | `72abd6a95999` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/python/src/maa_capture/_loader.py](../bindings/python/src/maa_capture/_loader.py) | `a261817859a6` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/python/src/maa_capture/_native/README.md](../bindings/python/src/maa_capture/_native/README.md) | `67245bb7a2ef` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/python/src/maa_capture/_types.py](../bindings/python/src/maa_capture/_types.py) | `020c12bef546` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/python/src/maa_capture/_win32.py](../bindings/python/src/maa_capture/_win32.py) | `c484b85da288` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/python/src/maa_capture/py.typed](../bindings/python/src/maa_capture/py.typed) | `e69de29bb2d1` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/python/tests/test_binding.py](../bindings/python/tests/test_binding.py) | `6a343cbb5fa1` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/python/tests/test_old_library.py](../bindings/python/tests/test_old_library.py) | `4b9a52d28fff` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/rust/Cargo.lock](../bindings/rust/Cargo.lock) | `69521db0d228` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/rust/Cargo.toml](../bindings/rust/Cargo.toml) | `65126419ee25` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/rust/examples/demo.rs](../bindings/rust/examples/demo.rs) | `2211bc57de01` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/rust/src/lib.rs](../bindings/rust/src/lib.rs) | `fc932562e1f6` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [bindings/rust/src/types.rs](../bindings/rust/src/types.rs) | `4ca15a13af5f` | 六语言绑定/依赖/测试；F01–F06、S05、S12、S14/S15、S18–S22 |
| [cmake/build-manifest.json.in](../cmake/build-manifest.json.in) | `81b1f121729f` | 构建、安装、CI、来源与发布比较；B01–B08、U03/U04/U06/U09 |
| [cmake/maa-capture-config.cmake.in](../cmake/maa-capture-config.cmake.in) | `a08e52b28ca2` | 构建、安装、CI、来源与发布比较；B01–B08、U03/U04/U06/U09 |
| [cmake/write-provenance.cmake](../cmake/write-provenance.cmake) | `4e0be81b3a95` | 构建、安装、CI、来源与发布比较；B01–B08、U03/U04/U06/U09 |
| [docs/API_MIGRATION.md](../docs/API_MIGRATION.md) | `683a31874636` | 历史基线、契约、设计或验证记录；审计索引与 U01–U09 |
| [docs/BUILDING.md](../docs/BUILDING.md) | `ed8346394e3a` | 历史基线、契约、设计或验证记录；审计索引与 U01–U09 |
| [docs/CAPTURE_SOURCE_IMPLEMENTATION_PLAN.md](../docs/CAPTURE_SOURCE_IMPLEMENTATION_PLAN.md) | `9104073cae20` | 历史基线、契约、设计或验证记录；审计索引与 U01–U09 |
| [docs/CAPTURE_SOURCE_VALIDATION.md](../docs/CAPTURE_SOURCE_VALIDATION.md) | `26548517a292` | 历史基线、契约、设计或验证记录；审计索引与 U01–U09 |
| [docs/INTEGRATION.md](../docs/INTEGRATION.md) | `6c7b23bf5205` | 历史基线、契约、设计或验证记录；审计索引与 U01–U09 |
| [docs/OPTIMIZATION_RECOMMENDATIONS.md](../docs/OPTIMIZATION_RECOMMENDATIONS.md) | `ed047d4835ab` | 历史基线、契约、设计或验证记录；审计索引与 U01–U09 |
| [docs/RELEASING.md](../docs/RELEASING.md) | `83c614be0acb` | 历史基线、契约、设计或验证记录；审计索引与 U01–U09 |
| [docs/REPAIR_VALIDATION.md](../docs/REPAIR_VALIDATION.md) | `6a7da51be2b5` | 历史基线、契约、设计或验证记录；审计索引与 U01–U09 |
| [docs/REWRITE_PLAN.md](../docs/REWRITE_PLAN.md) | `74366d3f6605` | 历史基线、契约、设计或验证记录；审计索引与 U01–U09 |
| [docs/SCREEN_CAPTURE.md](../docs/SCREEN_CAPTURE.md) | `9a9844fb0b0f` | 历史基线、契约、设计或验证记录；审计索引与 U01–U09 |
| [docs/TROUBLESHOOTING.md](../docs/TROUBLESHOOTING.md) | `2ba0900f7e13` | 历史基线、契约、设计或验证记录；审计索引与 U01–U09 |
| [docs/UPSTREAM_ALIGNMENT.md](../docs/UPSTREAM_ALIGNMENT.md) | `91356a8dd3f8` | 历史基线、契约、设计或验证记录；审计索引与 U01–U09 |
| [include/maa-capture/CaptureControl.hpp](../include/maa-capture/CaptureControl.hpp) | `0b08fb881565` | 本库独立协调/API/图像层，不与 Framework 文件一一对应；C01–C32、R01–R07、F01、U01/U05 |
| [include/maa-capture/CaptureTypes.h](../include/maa-capture/CaptureTypes.h) | `b08ceebfa782` | 本库独立协调/API/图像层，不与 Framework 文件一一对应；C01–C32、R01–R07、F01、U01/U05 |
| [include/maa-capture/CaptureTypes.hpp](../include/maa-capture/CaptureTypes.hpp) | `a0b6830e4185` | 本库独立协调/API/图像层，不与 Framework 文件一一对应；C01–C32、R01–R07、F01、U01/U05 |
| [include/maa-capture/Common.h](../include/maa-capture/Common.h) | `4269bb3f9c00` | 本库独立协调/API/图像层，不与 Framework 文件一一对应；C01–C32、R01–R07、F01、U01/U05 |
| [include/maa-capture/CustomScreencap.h](../include/maa-capture/CustomScreencap.h) | `3885e641bfbd` | 本库独立协调/API/图像层，不与 Framework 文件一一对应；C01–C32、R01–R07、F01、U01/U05 |
| [include/maa-capture/Image.hpp](../include/maa-capture/Image.hpp) | `2c836352454b` | 本库独立协调/API/图像层，不与 Framework 文件一一对应；C01–C32、R01–R07、F01、U01/U05 |
| [include/maa-capture/Linux/MemfdBuffer.h](../include/maa-capture/Linux/MemfdBuffer.h) | `0b3ea2ace4a6` | Linux 平台差异和使用边界；L01–L40、R08–R11、U01/U02；上游对应 [source/MaaLinuxControlUnit/Base/MemfdBuffer.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaLinuxControlUnit/Base/MemfdBuffer.h) |
| [include/maa-capture/Linux/PipeWireScreencap.h](../include/maa-capture/Linux/PipeWireScreencap.h) | `d9d2b22e5513` | Linux 平台差异和使用边界；L01–L40、R08–R11、U01/U02；上游对应 [source/MaaLinuxControlUnit/Screencap/PipeWireScreencap.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaLinuxControlUnit/Screencap/PipeWireScreencap.h) |
| [include/maa-capture/Linux/Protocol/wlr-screencopy-priv.c](../include/maa-capture/Linux/Protocol/wlr-screencopy-priv.c) | `63d56c6138e7` | Linux 平台差异和使用边界；L01–L40、R08–R11、U01/U02；上游对应 [source/MaaLinuxControlUnit/Wayland/Protocol/wlr-screencopy-priv.c](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaLinuxControlUnit/Wayland/Protocol/wlr-screencopy-priv.c) |
| [include/maa-capture/Linux/Protocol/wlr-screencopy.h](../include/maa-capture/Linux/Protocol/wlr-screencopy.h) | `6fccee84615e` | Linux 平台差异和使用边界；L01–L40、R08–R11、U01/U02；上游对应 [source/MaaLinuxControlUnit/Wayland/Protocol/wlr-screencopy.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaLinuxControlUnit/Wayland/Protocol/wlr-screencopy.h) |
| [include/maa-capture/Linux/WaylandClient.h](../include/maa-capture/Linux/WaylandClient.h) | `2d4afb543be3` | Linux 平台差异和使用边界；L01–L40、R08–R11、U01/U02；上游对应 [source/MaaLinuxControlUnit/Wayland/WaylandClient.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaLinuxControlUnit/Wayland/WaylandClient.h) |
| [include/maa-capture/Linux/WaylandHelper.h](../include/maa-capture/Linux/WaylandHelper.h) | `aaccebab61e3` | Linux 平台差异和使用边界；L01–L40、R08–R11、U01/U02；上游对应 [source/MaaLinuxControlUnit/Wayland/WaylandHelper.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaLinuxControlUnit/Wayland/WaylandHelper.h) |
| [include/maa-capture/Linux/WlrScreencap.h](../include/maa-capture/Linux/WlrScreencap.h) | `a46bbaa68a2d` | Linux 平台差异和使用边界；L01–L40、R08–R11、U01/U02；上游对应 [source/MaaLinuxControlUnit/Screencap/WlrScreencap.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaLinuxControlUnit/Screencap/WlrScreencap.h) |
| [include/maa-capture/Logger.h](../include/maa-capture/Logger.h) | `b1e9f1253d8b` | 本库独立协调/API/图像层，不与 Framework 文件一一对应；C01–C32、R01–R07、F01、U01/U05 |
| [include/maa-capture/MaaWSCustomScreencap.h](../include/maa-capture/MaaWSCustomScreencap.h) | `9a5a0d4e0cbb` | 本库独立协调/API/图像层，不与 Framework 文件一一对应；C01–C32、R01–R07、F01、U01/U05 |
| [include/maa-capture/MacOS/ScreenCaptureKitScreencap.h](../include/maa-capture/MacOS/ScreenCaptureKitScreencap.h) | `f96811765d43` | macOS 平台差异和使用边界；M01–M08、R11；上游对应 [source/MaaMacOSControlUnit/Screencap/ScreenCaptureKitScreencap.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaMacOSControlUnit/Screencap/ScreenCaptureKitScreencap.h) |
| [include/maa-capture/ScreencapBase.h](../include/maa-capture/ScreencapBase.h) | `524bb3ddc63c` | 本库独立协调/API/图像层，不与 Framework 文件一一对应；C01–C32、R01–R07、F01、U01/U05 |
| [include/maa-capture/ScreencapMgr.h](../include/maa-capture/ScreencapMgr.h) | `83d539a44c57` | 本库独立协调/API/图像层，不与 Framework 文件一一对应；C01–C32、R01–R07、F01、U01/U05 |
| [include/maa-capture/Windows/DesktopDupScreencap.h](../include/maa-capture/Windows/DesktopDupScreencap.h) | `10c07a6d38bb` | Windows 平台差异和使用边界；W01–W39；上游对应 [source/MaaWin32ControlUnit/Screencap/DesktopDupScreencap.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaWin32ControlUnit/Screencap/DesktopDupScreencap.h) |
| [include/maa-capture/Windows/DesktopDupWindowScreencap.h](../include/maa-capture/Windows/DesktopDupWindowScreencap.h) | `ba70f7312310` | Windows 平台差异和使用边界；W01–W39；上游对应 [source/MaaWin32ControlUnit/Screencap/DesktopDupWindowScreencap.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaWin32ControlUnit/Screencap/DesktopDupWindowScreencap.h) |
| [include/maa-capture/Windows/ForegroundUtils.h](../include/maa-capture/Windows/ForegroundUtils.h) | `52c0032cf154` | Windows 平台差异和使用边界；W01–W39；上游对应 [source/MaaWin32ControlUnit/Base/ForegroundUtils.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaWin32ControlUnit/Base/ForegroundUtils.h) |
| [include/maa-capture/Windows/FramePoolScreencap.h](../include/maa-capture/Windows/FramePoolScreencap.h) | `5feaa7843920` | Windows 平台差异和使用边界；W01–W39；上游对应 [source/MaaWin32ControlUnit/Screencap/FramePoolScreencap.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaWin32ControlUnit/Screencap/FramePoolScreencap.h) |
| [include/maa-capture/Windows/FramePoolWithPseudoMinimizeScreencap.h](../include/maa-capture/Windows/FramePoolWithPseudoMinimizeScreencap.h) | `d2507081b77f` | Windows 平台差异和使用边界；W01–W39；上游对应 [source/MaaWin32ControlUnit/Screencap/FramePoolWithPseudoMinimizeScreencap.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaWin32ControlUnit/Screencap/FramePoolWithPseudoMinimizeScreencap.h) |
| [include/maa-capture/Windows/GdiScreencap.h](../include/maa-capture/Windows/GdiScreencap.h) | `491b46a07f59` | Windows 平台差异和使用边界；W01–W39；上游对应 [source/MaaWin32ControlUnit/Screencap/GdiScreencap.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaWin32ControlUnit/Screencap/GdiScreencap.h) |
| [include/maa-capture/Windows/HwndUtils.hpp](../include/maa-capture/Windows/HwndUtils.hpp) | `87d4f63a8b2c` | Windows 平台差异和使用边界；W01–W39；上游对应 [source/MaaWin32ControlUnit/Screencap/HwndUtils.hpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaWin32ControlUnit/Screencap/HwndUtils.hpp) |
| [include/maa-capture/Windows/PrintWindowScreencap.h](../include/maa-capture/Windows/PrintWindowScreencap.h) | `ac2d06a5dd5a` | Windows 平台差异和使用边界；W01–W39；上游对应 [source/MaaWin32ControlUnit/Screencap/PrintWindowScreencap.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaWin32ControlUnit/Screencap/PrintWindowScreencap.h) |
| [include/maa-capture/Windows/PrintWindowWithPseudoMinimizeScreencap.h](../include/maa-capture/Windows/PrintWindowWithPseudoMinimizeScreencap.h) | `63b9bd1b8125` | Windows 平台差异和使用边界；W01–W39；上游对应 [source/MaaWin32ControlUnit/Screencap/PrintWindowWithPseudoMinimizeScreencap.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaWin32ControlUnit/Screencap/PrintWindowWithPseudoMinimizeScreencap.h) |
| [include/maa-capture/Windows/PseudoMinimizeHelper.h](../include/maa-capture/Windows/PseudoMinimizeHelper.h) | `3143acc81ea8` | Windows 平台差异和使用边界；W01–W39；上游对应 [source/MaaWin32ControlUnit/Screencap/PseudoMinimizeHelper.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaWin32ControlUnit/Screencap/PseudoMinimizeHelper.h) |
| [include/maa-capture/Windows/SafeDXGI.hpp](../include/maa-capture/Windows/SafeDXGI.hpp) | `5c8ece7b779e` | Windows 平台差异和使用边界；W01–W39；上游对应 [source/MaaWin32ControlUnit/Screencap/SafeDXGI.hpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaWin32ControlUnit/Screencap/SafeDXGI.hpp) |
| [include/maa-capture/Windows/SafeWindows.hpp](../include/maa-capture/Windows/SafeWindows.hpp) | `f6634a4ff03e` | 本库新增平台层/适配辅助，不存在同路径等价物；Windows 平台差异和使用边界；W01–W39 |
| [include/maa-capture/Windows/ScreenDCScreencap.h](../include/maa-capture/Windows/ScreenDCScreencap.h) | `dfd5f02cd44c` | Windows 平台差异和使用边界；W01–W39；上游对应 [source/MaaWin32ControlUnit/Screencap/ScreenDCScreencap.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaWin32ControlUnit/Screencap/ScreenDCScreencap.h) |
| [sample/diagnose_capture.py](../sample/diagnose_capture.py) | `98a007de815e` | 本库的门禁、实例或示例；S05、B06 及各条目的验证要求 |
| [sample/external_c_callback.cpp](../sample/external_c_callback.cpp) | `ba4dae439f92` | 本库的门禁、实例或示例；S05、B06 及各条目的验证要求 |
| [sample/external_c_manager.c](../sample/external_c_manager.c) | `f638348298f3` | 本库的门禁、实例或示例；S05、B06 及各条目的验证要求 |
| [sample/external_c_only.c](../sample/external_c_only.c) | `f411b67beb7f` | 本库的门禁、实例或示例；S05、B06 及各条目的验证要求 |
| [sample/external_cpp_interface.cpp](../sample/external_cpp_interface.cpp) | `5be37fc6be40` | 本库的门禁、实例或示例；S05、B06 及各条目的验证要求 |
| [scripts/check-legacy-c-consumer.py](../scripts/check-legacy-c-consumer.py) | `d7e0c8ccfdae` | 构建、安装、CI、来源与发布比较；B01–B08、U03/U04/U06/U09 |
| [scripts/check-project.py](../scripts/check-project.py) | `42b83345dcdd` | 构建、安装、CI、来源与发布比较；B01–B08、U03/U04/U06/U09 |
| [scripts/check-python-dist.py](../scripts/check-python-dist.py) | `048c68e68d5c` | 构建、安装、CI、来源与发布比较；B01–B08、U03/U04/U06/U09 |
| [scripts/check-release-assets.py](../scripts/check-release-assets.py) | `e3a17261401f` | 构建、安装、CI、来源与发布比较；B01–B08、U03/U04/U06/U09 |
| [scripts/create-source-archive.py](../scripts/create-source-archive.py) | `3ba6917d3b3c` | 构建、安装、CI、来源与发布比较；B01–B08、U03/U04/U06/U09 |
| [scripts/generate-ffi.py](../scripts/generate-ffi.py) | `bf5670705020` | 构建、安装、CI、来源与发布比较；B01–B08、U03/U04/U06/U09 |
| [scripts/package-sdk.py](../scripts/package-sdk.py) | `8c7201a648b8` | 构建、安装、CI、来源与发布比较；B01–B08、U03/U04/U06/U09 |
| [scripts/verify-sdk.py](../scripts/verify-sdk.py) | `6e589dd811e2` | 构建、安装、CI、来源与发布比较；B01–B08、U03/U04/U06/U09 |
| [scripts/verify-source-archive.py](../scripts/verify-source-archive.py) | `d9ae21cf90f8` | 构建、安装、CI、来源与发布比较；B01–B08、U03/U04/U06/U09 |
| [source/CaptureInternal.hpp](../source/CaptureInternal.hpp) | `890b853b6e75` | 本库独立协调/API/图像层，不与 Framework 文件一一对应；C01–C32、R01–R07、F01、U01/U05 |
| [source/CaptureTypes.cpp](../source/CaptureTypes.cpp) | `ba13704b2db0` | 本库独立协调/API/图像层，不与 Framework 文件一一对应；C01–C32、R01–R07、F01、U01/U05 |
| [source/CustomScreencap.cpp](../source/CustomScreencap.cpp) | `973cadde7796` | 本库独立协调/API/图像层，不与 Framework 文件一一对应；C01–C32、R01–R07、F01、U01/U05 |
| [source/Linux/MemfdBuffer.cpp](../source/Linux/MemfdBuffer.cpp) | `dc134e384730` | Linux 平台差异和使用边界；L01–L40、R08–R11、U01/U02；上游对应 [source/MaaLinuxControlUnit/Base/MemfdBuffer.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaLinuxControlUnit/Base/MemfdBuffer.cpp) |
| [source/Linux/PipeWireScreencap.cpp](../source/Linux/PipeWireScreencap.cpp) | `bb24c3338026` | Linux 平台差异和使用边界；L01–L40、R08–R11、U01/U02；上游对应 [source/MaaLinuxControlUnit/Screencap/PipeWireScreencap.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaLinuxControlUnit/Screencap/PipeWireScreencap.cpp) |
| [source/Linux/Wayland/WaylandClient.cpp](../source/Linux/Wayland/WaylandClient.cpp) | `64232bceaeb4` | Linux 平台差异和使用边界；L01–L40、R08–R11、U01/U02；上游对应 [source/MaaLinuxControlUnit/Wayland/WaylandClient.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaLinuxControlUnit/Wayland/WaylandClient.cpp) |
| [source/Linux/Wayland/WaylandHelper.cpp](../source/Linux/Wayland/WaylandHelper.cpp) | `584adb503942` | Linux 平台差异和使用边界；L01–L40、R08–R11、U01/U02；上游对应 [source/MaaLinuxControlUnit/Wayland/WaylandHelper.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaLinuxControlUnit/Wayland/WaylandHelper.cpp) |
| [source/Linux/WlrScreencap.cpp](../source/Linux/WlrScreencap.cpp) | `da12de6a7424` | Linux 平台差异和使用边界；L01–L40、R08–R11、U01/U02；上游对应 [source/MaaLinuxControlUnit/Screencap/WlrScreencap.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaLinuxControlUnit/Screencap/WlrScreencap.cpp) |
| [source/MacOS/MacCaptureInternal.hpp](../source/MacOS/MacCaptureInternal.hpp) | `59929c68a7c2` | 本库新增平台层/适配辅助，不存在同路径等价物；macOS 平台差异和使用边界；M01–M08、R11 |
| [source/MacOS/MonitorSnapshot.mm](../source/MacOS/MonitorSnapshot.mm) | `fa951ed6cfdb` | 本库新增平台层/适配辅助，不存在同路径等价物；macOS 平台差异和使用边界；M01–M08、R11 |
| [source/MacOS/ScreenCaptureKitScreencap.mm](../source/MacOS/ScreenCaptureKitScreencap.mm) | `258181a38131` | macOS 平台差异和使用边界；M01–M08、R11；上游对应 [source/MaaMacOSControlUnit/Screencap/ScreenCaptureKitScreencap.mm](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaMacOSControlUnit/Screencap/ScreenCaptureKitScreencap.mm) |
| [source/MonitorSnapshot.cpp](../source/MonitorSnapshot.cpp) | `09281d1cd11f` | 本库独立协调/API/图像层，不与 Framework 文件一一对应；C01–C32、R01–R07、F01、U01/U05 |
| [source/ScreencapBase.cpp](../source/ScreencapBase.cpp) | `8c3216016121` | 本库独立协调/API/图像层，不与 Framework 文件一一对应；C01–C32、R01–R07、F01、U01/U05 |
| [source/ScreencapMgr.cpp](../source/ScreencapMgr.cpp) | `70b4c6ba8baf` | 本库独立协调/API/图像层，不与 Framework 文件一一对应；C01–C32、R01–R07、F01、U01/U05 |
| [source/WindowStateTransaction.hpp](../source/WindowStateTransaction.hpp) | `a71ca082cb99` | 本库新增平台层/适配辅助，不存在同路径等价物；本库独立协调/API/图像层，不与 Framework 文件一一对应；C01–C32、R01–R07、F01、U01/U05 |
| [source/Windows/DesktopDupScreencap.cpp](../source/Windows/DesktopDupScreencap.cpp) | `b8d417216ede` | Windows 平台差异和使用边界；W01–W39；上游对应 [source/MaaWin32ControlUnit/Screencap/DesktopDupScreencap.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaWin32ControlUnit/Screencap/DesktopDupScreencap.cpp) |
| [source/Windows/DesktopDupWindowScreencap.cpp](../source/Windows/DesktopDupWindowScreencap.cpp) | `546eb46e1680` | Windows 平台差异和使用边界；W01–W39；上游对应 [source/MaaWin32ControlUnit/Screencap/DesktopDupWindowScreencap.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaWin32ControlUnit/Screencap/DesktopDupWindowScreencap.cpp) |
| [source/Windows/FramePoolScreencap.cpp](../source/Windows/FramePoolScreencap.cpp) | `eee8134306ab` | Windows 平台差异和使用边界；W01–W39；上游对应 [source/MaaWin32ControlUnit/Screencap/FramePoolScreencap.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaWin32ControlUnit/Screencap/FramePoolScreencap.cpp) |
| [source/Windows/GdiScreencap.cpp](../source/Windows/GdiScreencap.cpp) | `546e5abb538d` | Windows 平台差异和使用边界；W01–W39；上游对应 [source/MaaWin32ControlUnit/Screencap/GdiScreencap.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaWin32ControlUnit/Screencap/GdiScreencap.cpp) |
| [source/Windows/MonitorSnapshot.cpp](../source/Windows/MonitorSnapshot.cpp) | `eede1b2cb6cc` | 本库新增平台层/适配辅助，不存在同路径等价物；Windows 平台差异和使用边界；W01–W39 |
| [source/Windows/PrintWindowScreencap.cpp](../source/Windows/PrintWindowScreencap.cpp) | `ce93fc4785c6` | Windows 平台差异和使用边界；W01–W39；上游对应 [source/MaaWin32ControlUnit/Screencap/PrintWindowScreencap.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaWin32ControlUnit/Screencap/PrintWindowScreencap.cpp) |
| [source/Windows/PseudoMinimizeHelper.cpp](../source/Windows/PseudoMinimizeHelper.cpp) | `99a67c15577c` | Windows 平台差异和使用边界；W01–W39；上游对应 [source/MaaWin32ControlUnit/Screencap/PseudoMinimizeHelper.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaWin32ControlUnit/Screencap/PseudoMinimizeHelper.cpp) |
| [source/Windows/ScreenDCScreencap.cpp](../source/Windows/ScreenDCScreencap.cpp) | `b9e46370daf3` | Windows 平台差异和使用边界；W01–W39；上游对应 [source/MaaWin32ControlUnit/Screencap/ScreenDCScreencap.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaWin32ControlUnit/Screencap/ScreenDCScreencap.cpp) |
| [tests/capture_contracts.cpp](../tests/capture_contracts.cpp) | `36bfe38bf2ec` | 本库的门禁、实例或示例；S05、B06 及各条目的验证要求 |
| [tests/install-consumer/CMakeLists.txt](../tests/install-consumer/CMakeLists.txt) | `7ff12c003e7f` | 本库的门禁、实例或示例；S05、B06 及各条目的验证要求 |
| [tests/native_smoke.cpp](../tests/native_smoke.cpp) | `244e0f83e222` | 本库的门禁、实例或示例；S05、B06 及各条目的验证要求 |
| [tests/test_release_assets.py](../tests/test_release_assets.py) | `ce4c952ba2a2` | 本库的门禁、实例或示例；S05、B06 及各条目的验证要求 |
| [tests/windows_desktop.cpp](../tests/windows_desktop.cpp) | `67e604f3907c` | 本库的门禁、实例或示例；S05、B06 及各条目的验证要求 |

## 历史覆盖索引的 Git blob 复核

[历史索引](UPSTREAM_DIFF_COVERAGE.md)的 **89** 个上游 Git blob 均与旧提交的树对象一致，其中 **69** 个在新提交仍为同一 blob、**20** 个已变；仅比较字节身份，不重跑历史探针。

| 已变化的历史路径（新提交链接） | 新 Git blob | 复核归属 |
| --- | --- | --- |
| [include/MaaFramework/MaaDef.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/include/MaaFramework/MaaDef.h) | `b7845bd770b550d4eb1faeb002ba75fa889d1b5b` | U08/U09：框架任务、OCR、插件或配套测试 |
| [source/LibraryHolder/ControlUnit/ControlUnit.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/LibraryHolder/ControlUnit/ControlUnit.cpp) | `7f83a5ed33aea40ec4161403e1eb7f32b7ed9357` | U03/U04/B01–B03：构建/接口/SDK |
| [source/MaaAdbControlUnit/Manager/ScreencapAgent.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaAdbControlUnit/Manager/ScreencapAgent.cpp) | `cf962e3821190baabfb04ac94b31a368e96cbf8a` | U07：设备截图、输入和发现 |
| [source/MaaFramework/Base/AsyncRunner.hpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Base/AsyncRunner.hpp) | `6d1923940669abc209e6d2a205566b975b0c62eb` | U05/F02：动作调度/通知 |
| [source/MaaFramework/Controller/ControllerAgent.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Controller/ControllerAgent.cpp) | `3666c3f932cf717f0cdec01301ec4d54141c4bbd` | U05/F02：动作调度/通知 |
| [source/MaaFramework/Controller/ControllerAgent.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Controller/ControllerAgent.h) | `cbfb2e70a920cc2ee0867f3c49f5f41a67aa4177` | U05/F02：动作调度/通知 |
| [source/MaaIOSControlUnit/Session/IOSSession.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaIOSControlUnit/Session/IOSSession.cpp) | `df766c57d70c75c943eff56068c5f098b31b3a7b` | U07：iOS/桥接 |
| [source/MaaLinuxControlUnit/Manager/LinuxControlUnitMgr.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaLinuxControlUnit/Manager/LinuxControlUnitMgr.cpp) | `63f19dc68541e15a3668ae2c5674154f3f3f3a07` | U01：Linux 回滚 |
| [source/MaaLinuxControlUnit/Manager/LinuxControlUnitMgr.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaLinuxControlUnit/Manager/LinuxControlUnitMgr.h) | `199ab3c1d02df75e67307bf5ba6fb3860111c344` | U01：Linux 回滚 |
| [CMakeLists.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/CMakeLists.txt) | `5b93d799ba8e9dee46bea4864d5efbc1ca2861bf` | U03/U04/B01–B03：构建/接口/SDK |
| [source/CMakeLists.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/CMakeLists.txt) | `efa6f1746ebc710728f220c5d6be482284a13f0e` | U03/U04/B01–B03：构建/接口/SDK |
| [source/MaaLinuxControlUnit/CMakeLists.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaLinuxControlUnit/CMakeLists.txt) | `04283ad48296c7fccd54acd72142b50df4381441` | U03/U04/B01–B03：构建/接口/SDK |
| [source/MaaMacOSControlUnit/CMakeLists.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaMacOSControlUnit/CMakeLists.txt) | `e96a72020d2aac7dec1b0b7a55b9a7dc22e55868` | U03/U04/B01–B03：构建/接口/SDK |
| [source/MaaWin32ControlUnit/CMakeLists.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaWin32ControlUnit/CMakeLists.txt) | `f7ab29e91b7721b14572320546d788053258f5c6` | U03/U04/B01–B03：构建/接口/SDK |
| [source/binding/NodeJS/src/apis/controller.d.ts](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/binding/NodeJS/src/apis/controller.d.ts) | `545a75a053e85053999a8ea84df189ba328a70fd` | U05/F02：动作调度/通知 |
| [source/MaaToolkit/Portal/PortalHelper.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaToolkit/Portal/PortalHelper.cpp) | `47b0b82cd82248e0fa560ad53342140f425a1275` | U02：Portal 所有权 |
| [source/Common/MaaController.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/Common/MaaController.cpp) | `9b8c9103972301a204ef29658eeb17bb346e96fc` | U05/F02：动作调度/通知 |
| [source/MaaAgentClient/Client/AgentClient.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaAgentClient/Client/AgentClient.cpp) | `2a441d51833a6299a4c9576cbce963d8ecc3755c` | U08/S10：Agent 与远程协议 |
| [source/MaaFramework/API/MaaFramework.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/API/MaaFramework.cpp) | `ddf41895ad822b6254d8daa0fee6455341dd48de` | U08/U09：框架任务、OCR、插件或配套测试 |
| [source/include/MaaAgent/Message.hpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/include/MaaAgent/Message.hpp) | `e6831a396b5a7d4bd206864c4550e8df8c6ba51c` | U08/S10：Agent 与远程协议 |

## 上游旧基线到当前主线的全部变更路径

`git diff --name-status -M d829851 86853d1`：**253** 项（新增 77、修改 170、删除 5、重命名 1）。文件列为 GitHub 固定版本，删除项链接指向历史版本。影响/建议列为路径归类，行为详见对应审计编号；分层以外的条目不意味着逐分支或设备验收。

| 状态 | 上游路径 | 影响／建议归属 |
| --- | --- | --- |
| M | [.github/workflows/release.yml](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/.github/workflows/release.yml) | U09/B06/B08：工程与发布；保留独立发布；借鉴诊断 |
| M | [.github/workflows/schema.yml](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/.github/workflows/schema.yml) | U09/B06/B08：工程与发布；保留独立发布；借鉴诊断 |
| M | [.github/workflows/test.yml](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/.github/workflows/test.yml) | U09/B06：验证门禁；采用相关场景 |
| M | [.gitignore](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/.gitignore) | U09/B06/B08：工程与发布；保留独立发布；借鉴诊断 |
| M | [3rdparty/XDeviceBridge](https://github.com/MaaXYZ/MaaFramework/tree/86853d162fe581611432f63087b0a432898bb95b/3rdparty/XDeviceBridge) | U07：iOS/桥接；按需适配，不引入核心 |
| M | [3rdparty/include/MaaPlugin/MaaPluginAPI.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/3rdparty/include/MaaPlugin/MaaPluginAPI.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| A | [3rdparty/include/rapidxml/LICENSE_1_0.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/3rdparty/include/rapidxml/LICENSE_1_0.txt) | U07：设备截图、输入和发现；隔离，不引入核心 |
| A | [3rdparty/include/rapidxml/README.md](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/3rdparty/include/rapidxml/README.md) | U07：设备截图、输入和发现；隔离，不引入核心 |
| A | [3rdparty/include/rapidxml/rapidxml.hpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/3rdparty/include/rapidxml/rapidxml.hpp) | U07：设备截图、输入和发现；隔离，不引入核心 |
| M | [CMakeLists.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/CMakeLists.txt) | U03/U04/B01–B03：构建/接口/SDK；独立 ABI；按需采用 SDK |
| M | [README.md](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/README.md) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [README_en.md](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/README_en.md) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [cmake/MaaFrameworkConfig.cmake.in](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/cmake/MaaFrameworkConfig.cmake.in) | U03/U04/B01–B03：构建/接口/SDK；独立 ABI；按需采用 SDK |
| M | [docs/en_us/2.2-IntegratedInterfaceOverview.md](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/docs/en_us/2.2-IntegratedInterfaceOverview.md) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [docs/en_us/2.3-CallbackProtocol.md](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/docs/en_us/2.3-CallbackProtocol.md) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [docs/en_us/2.4-ControlMethods.md](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/docs/en_us/2.4-ControlMethods.md) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [docs/en_us/3.1-PipelineProtocol.md](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/docs/en_us/3.1-PipelineProtocol.md) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [docs/en_us/5.1-Troubleshooting.md](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/docs/en_us/5.1-Troubleshooting.md) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [docs/zh_cn/2.2-集成接口一览.md](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/docs/zh_cn/2.2-%E9%9B%86%E6%88%90%E6%8E%A5%E5%8F%A3%E4%B8%80%E8%A7%88.md) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [docs/zh_cn/2.3-回调协议.md](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/docs/zh_cn/2.3-%E5%9B%9E%E8%B0%83%E5%8D%8F%E8%AE%AE.md) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [docs/zh_cn/2.4-控制方式说明.md](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/docs/zh_cn/2.4-%E6%8E%A7%E5%88%B6%E6%96%B9%E5%BC%8F%E8%AF%B4%E6%98%8E.md) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [docs/zh_cn/3.1-任务流水线协议.md](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/docs/zh_cn/3.1-%E4%BB%BB%E5%8A%A1%E6%B5%81%E6%B0%B4%E7%BA%BF%E5%8D%8F%E8%AE%AE.md) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [docs/zh_cn/5.1-问题反馈.md](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/docs/zh_cn/5.1-%E9%97%AE%E9%A2%98%E5%8F%8D%E9%A6%88.md) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [include/MaaControlUnit/ControlUnitAPI.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/include/MaaControlUnit/ControlUnitAPI.h) | U03/U04/B01–B03：构建/接口/SDK；独立 ABI；按需采用 SDK |
| M | [include/MaaControlUnit/IOSControlUnitAPI.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/include/MaaControlUnit/IOSControlUnitAPI.h) | U03/U04/B01–B03：构建/接口/SDK；独立 ABI；按需采用 SDK |
| R088 | [source/include/ControlUnit/IOSDeviceAPI.h](https://github.com/MaaXYZ/MaaFramework/blob/d8298517762d9c673dd0474864e01e619bb17eb0/source/include/ControlUnit/IOSDeviceAPI.h) → [include/MaaControlUnit/IOSDeviceAPI.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/include/MaaControlUnit/IOSDeviceAPI.h) | U03/U04/B01–B03：构建/接口/SDK；独立 ABI；按需采用 SDK |
| M | [include/MaaControlUnit/MaaControlUnitAPI.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/include/MaaControlUnit/MaaControlUnitAPI.h) | U03/U04/B01–B03：构建/接口/SDK；独立 ABI；按需采用 SDK |
| M | [include/MaaFramework/Global/MaaGlobal.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/include/MaaFramework/Global/MaaGlobal.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [include/MaaFramework/Instance/MaaResource.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/include/MaaFramework/Instance/MaaResource.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [include/MaaFramework/Instance/MaaTasker.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/include/MaaFramework/Instance/MaaTasker.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [include/MaaFramework/MaaDef.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/include/MaaFramework/MaaDef.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [include/MaaFramework/MaaMsg.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/include/MaaFramework/MaaMsg.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [include/MaaFramework/MaaPort.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/include/MaaFramework/MaaPort.h) | U03/U04/B01–B03：构建/接口/SDK；独立 ABI；按需采用 SDK |
| M | [source/CMakeLists.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/CMakeLists.txt) | U03/U04/B01–B03：构建/接口/SDK；独立 ABI；按需采用 SDK |
| M | [source/Common/MaaContext.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/Common/MaaContext.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/Common/MaaController.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/Common/MaaController.cpp) | U05/F02：动作调度/通知；只在异步适配借鉴 |
| M | [source/Common/MaaResource.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/Common/MaaResource.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/Common/MaaTasker.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/Common/MaaTasker.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| A | [source/ControlUnitCommon/ControlUnitAPI.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/ControlUnitCommon/ControlUnitAPI.cpp) | U03/U04/B01–B03：构建/接口/SDK；独立 ABI；按需采用 SDK |
| M | [source/LibraryHolder/CMakeLists.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/LibraryHolder/CMakeLists.txt) | U03/U04/B01–B03：构建/接口/SDK；独立 ABI；按需采用 SDK |
| M | [source/LibraryHolder/ControlUnit/ControlUnit.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/LibraryHolder/ControlUnit/ControlUnit.cpp) | U03/U04/B01–B03：构建/接口/SDK；独立 ABI；按需采用 SDK |
| M | [source/MaaAdbControlUnit/CMakeLists.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaAdbControlUnit/CMakeLists.txt) | U07：设备截图、输入和发现；隔离，不引入核心 |
| A | [source/MaaAdbControlUnit/EmulatorExtras/ModAVDExtras.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaAdbControlUnit/EmulatorExtras/ModAVDExtras.cpp) | U07：设备截图、输入和发现；隔离，不引入核心 |
| A | [source/MaaAdbControlUnit/EmulatorExtras/ModAVDExtras.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaAdbControlUnit/EmulatorExtras/ModAVDExtras.h) | U07：设备截图、输入和发现；隔离，不引入核心 |
| M | [source/MaaAdbControlUnit/Manager/InputAgent.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaAdbControlUnit/Manager/InputAgent.cpp) | U07：设备截图、输入和发现；隔离，不引入核心 |
| M | [source/MaaAdbControlUnit/Manager/InputAgent.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaAdbControlUnit/Manager/InputAgent.h) | U07：设备截图、输入和发现；隔离，不引入核心 |
| M | [source/MaaAdbControlUnit/Manager/ScreencapAgent.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaAdbControlUnit/Manager/ScreencapAgent.cpp) | U07：设备截图、输入和发现；隔离，不引入核心 |
| M | [source/MaaAdbControlUnit/Manager/ScreencapAgent.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaAdbControlUnit/Manager/ScreencapAgent.h) | U07：设备截图、输入和发现；隔离，不引入核心 |
| M | [source/MaaAdbControlUnit/Screencap/RawByNetcat.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaAdbControlUnit/Screencap/RawByNetcat.cpp) | U07：设备截图、输入和发现；隔离，不引入核心 |
| M | [source/MaaAgentClient/Client/AgentClient.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaAgentClient/Client/AgentClient.cpp) | U08/S10：Agent 与远程协议；只在远程适配处理 |
| M | [source/MaaAgentClient/Client/AgentClient.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaAgentClient/Client/AgentClient.h) | U08/S10：Agent 与远程协议；只在远程适配处理 |
| M | [source/MaaAgentServer/API/MaaAgentServerNotImpl.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaAgentServer/API/MaaAgentServerNotImpl.cpp) | U08/S10：Agent 与远程协议；只在远程适配处理 |
| M | [source/MaaAgentServer/RemoteInstance/RemoteResource.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaAgentServer/RemoteInstance/RemoteResource.cpp) | U08/S10：Agent 与远程协议；只在远程适配处理 |
| M | [source/MaaAgentServer/RemoteInstance/RemoteResource.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaAgentServer/RemoteInstance/RemoteResource.h) | U08/S10：Agent 与远程协议；只在远程适配处理 |
| M | [source/MaaAgentServer/RemoteInstance/RemoteTasker.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaAgentServer/RemoteInstance/RemoteTasker.cpp) | U08/S10：Agent 与远程协议；只在远程适配处理 |
| M | [source/MaaAndroidNativeControlUnit/CMakeLists.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaAndroidNativeControlUnit/CMakeLists.txt) | U03/U04/B01–B03：构建/接口/SDK；独立 ABI；按需采用 SDK |
| M | [source/MaaCustomControlUnit/CMakeLists.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaCustomControlUnit/CMakeLists.txt) | U03/U04/B01–B03：构建/接口/SDK；独立 ABI；按需采用 SDK |
| M | [source/MaaDbgControlUnit/CMakeLists.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaDbgControlUnit/CMakeLists.txt) | U03/U04/B01–B03：构建/接口/SDK；独立 ABI；按需采用 SDK |
| M | [source/MaaFramework/API/MaaFramework.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/API/MaaFramework.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Base/AsyncRunner.hpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Base/AsyncRunner.hpp) | U05/F02：动作调度/通知；只在异步适配借鉴 |
| M | [source/MaaFramework/Controller/ControllerAgent.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Controller/ControllerAgent.cpp) | U05/F02：动作调度/通知；只在异步适配借鉴 |
| M | [source/MaaFramework/Controller/ControllerAgent.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Controller/ControllerAgent.h) | U05/F02：动作调度/通知；只在异步适配借鉴 |
| M | [source/MaaFramework/Global/OptionMgr.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Global/OptionMgr.cpp) | U06/U08：日志维护、框架选项；保留轻量日志 |
| M | [source/MaaFramework/Global/OptionMgr.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Global/OptionMgr.h) | U06/U08：日志维护、框架选项；保留轻量日志 |
| M | [source/MaaFramework/Global/PluginMgr.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Global/PluginMgr.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Global/PluginMgr.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Global/PluginMgr.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Resource/FastDeployOCRSession.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Resource/FastDeployOCRSession.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Resource/FastDeployOCRSession.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Resource/FastDeployOCRSession.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| A | [source/MaaFramework/Resource/InferenceContext.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Resource/InferenceContext.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Resource/InferenceResMgr.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Resource/InferenceResMgr.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Resource/InferenceResMgr.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Resource/InferenceResMgr.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Resource/NcnnOCRSession.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Resource/NcnnOCRSession.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Resource/NcnnOCRSession.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Resource/NcnnOCRSession.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Resource/OCRResMgr.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Resource/OCRResMgr.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Resource/OCRResMgr.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Resource/OCRResMgr.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Resource/OrtSession.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Resource/OrtSession.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Resource/OrtSession.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Resource/OrtSession.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Resource/PipelineChecker.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Resource/PipelineChecker.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Resource/PipelineChecker.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Resource/PipelineChecker.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Resource/PipelineDumper.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Resource/PipelineDumper.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Resource/PipelineParser.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Resource/PipelineParser.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Resource/PipelineResMgr.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Resource/PipelineResMgr.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Resource/PipelineResMgr.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Resource/PipelineResMgr.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Resource/PipelineTypesV2.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Resource/PipelineTypesV2.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Resource/ResourceMgr.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Resource/ResourceMgr.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Resource/ResourceMgr.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Resource/ResourceMgr.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| A | [source/MaaFramework/Resource/WeChatOCRABI.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Resource/WeChatOCRABI.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| A | [source/MaaFramework/Resource/WeChatOCRSession.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Resource/WeChatOCRSession.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| A | [source/MaaFramework/Resource/WeChatOCRSession.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Resource/WeChatOCRSession.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Task/ActionTask.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Task/ActionTask.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Task/Component/ActionHelper.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Task/Component/ActionHelper.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Task/Component/Recognizer.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Task/Component/Recognizer.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Task/Component/Recognizer.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Task/Component/Recognizer.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Task/Context.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Task/Context.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Task/Context.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Task/Context.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Task/PipelineTask.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Task/PipelineTask.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Task/PipelineTask.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Task/PipelineTask.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Task/RecognitionTask.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Task/RecognitionTask.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Task/TaskBase.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Task/TaskBase.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Task/TaskBase.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Task/TaskBase.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Tasker/RuntimeCache.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Tasker/RuntimeCache.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Tasker/RuntimeCache.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Tasker/RuntimeCache.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Tasker/Tasker.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Tasker/Tasker.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Tasker/Tasker.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Tasker/Tasker.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Vision/InferenceCache.hpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Vision/InferenceCache.hpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| A | [source/MaaFramework/Vision/OCRBatcher.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Vision/OCRBatcher.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| A | [source/MaaFramework/Vision/OCRBatcher.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Vision/OCRBatcher.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| A | [source/MaaFramework/Vision/OCRCondition.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Vision/OCRCondition.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| A | [source/MaaFramework/Vision/OCRCondition.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Vision/OCRCondition.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Vision/OCRSession.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Vision/OCRSession.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| A | [source/MaaFramework/Vision/OCRTypes.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Vision/OCRTypes.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| A | [source/MaaFramework/Vision/OCRUtils.hpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Vision/OCRUtils.hpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Vision/OCRer.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Vision/OCRer.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Vision/OCRer.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Vision/OCRer.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Vision/VisionBase.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Vision/VisionBase.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Vision/VisionBase.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Vision/VisionBase.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaFramework/Vision/VisionTypes.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaFramework/Vision/VisionTypes.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/MaaGamepadControlUnit/CMakeLists.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaGamepadControlUnit/CMakeLists.txt) | U03/U04/B01–B03：构建/接口/SDK；独立 ABI；按需采用 SDK |
| M | [source/MaaIOSControlUnit/API/IOSDeviceAPI.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaIOSControlUnit/API/IOSDeviceAPI.cpp) | U07：iOS/桥接；按需适配，不引入核心 |
| M | [source/MaaIOSControlUnit/CMakeLists.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaIOSControlUnit/CMakeLists.txt) | U07：iOS/桥接；按需适配，不引入核心 |
| M | [source/MaaIOSControlUnit/Session/IOSSession.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaIOSControlUnit/Session/IOSSession.cpp) | U07：iOS/桥接；按需适配，不引入核心 |
| M | [source/MaaIOSControlUnit/Session/XdbClient.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaIOSControlUnit/Session/XdbClient.h) | U07：iOS/桥接；按需适配，不引入核心 |
| M | [source/MaaLinuxControlUnit/CMakeLists.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaLinuxControlUnit/CMakeLists.txt) | U03/U04/B01–B03：构建/接口/SDK；独立 ABI；按需采用 SDK |
| M | [source/MaaLinuxControlUnit/Manager/LinuxControlUnitMgr.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaLinuxControlUnit/Manager/LinuxControlUnitMgr.cpp) | U01：Linux 回滚；采用事务原则 |
| M | [source/MaaLinuxControlUnit/Manager/LinuxControlUnitMgr.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaLinuxControlUnit/Manager/LinuxControlUnitMgr.h) | U01：Linux 回滚；采用事务原则 |
| M | [source/MaaMacOSControlUnit/CMakeLists.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaMacOSControlUnit/CMakeLists.txt) | U03/U04/B01–B03：构建/接口/SDK；独立 ABI；按需采用 SDK |
| M | [source/MaaPlayCoverControlUnit/CMakeLists.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaPlayCoverControlUnit/CMakeLists.txt) | U03/U04/B01–B03：构建/接口/SDK；独立 ABI；按需采用 SDK |
| M | [source/MaaRecordControlUnit/CMakeLists.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaRecordControlUnit/CMakeLists.txt) | U03/U04/B01–B03：构建/接口/SDK；独立 ABI；按需采用 SDK |
| M | [source/MaaReplayControlUnit/CMakeLists.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaReplayControlUnit/CMakeLists.txt) | U03/U04/B01–B03：构建/接口/SDK；独立 ABI；按需采用 SDK |
| M | [source/MaaToolkit/API/MaaToolkitIOSDevice.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaToolkit/API/MaaToolkitIOSDevice.cpp) | U07：iOS 发现；隔离，不引入核心 |
| M | [source/MaaToolkit/API/MaaToolkitPortal.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaToolkit/API/MaaToolkitPortal.cpp) | U02：Portal 所有权；采用回滚；重做移交 |
| M | [source/MaaToolkit/AdbDevice/AdbDeviceFinder.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaToolkit/AdbDevice/AdbDeviceFinder.cpp) | U07：设备截图、输入和发现；隔离，不引入核心 |
| M | [source/MaaToolkit/AdbDevice/AdbDeviceFinder.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaToolkit/AdbDevice/AdbDeviceFinder.h) | U07：设备截图、输入和发现；隔离，不引入核心 |
| A | [source/MaaToolkit/AdbDevice/AdbDeviceSerial.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaToolkit/AdbDevice/AdbDeviceSerial.h) | U07：设备截图、输入和发现；隔离，不引入核心 |
| M | [source/MaaToolkit/AdbDevice/AdbDeviceWin32Finder.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaToolkit/AdbDevice/AdbDeviceWin32Finder.cpp) | U07：设备截图、输入和发现；隔离，不引入核心 |
| M | [source/MaaToolkit/AdbDevice/AdbDeviceWin32Finder.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaToolkit/AdbDevice/AdbDeviceWin32Finder.h) | U07：设备截图、输入和发现；隔离，不引入核心 |
| A | [source/MaaToolkit/AdbDevice/VBoxConfig.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaToolkit/AdbDevice/VBoxConfig.h) | U07：设备截图、输入和发现；隔离，不引入核心 |
| A | [source/MaaToolkit/AdbDevice/VBoxConfigDiscovery.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaToolkit/AdbDevice/VBoxConfigDiscovery.h) | U07：设备截图、输入和发现；隔离，不引入核心 |
| M | [source/MaaToolkit/CMakeLists.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaToolkit/CMakeLists.txt) | U03/U07：Toolkit 依赖；按需适配，不搬整库 |
| M | [source/MaaToolkit/Portal/PortalHelper.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaToolkit/Portal/PortalHelper.cpp) | U02：Portal 所有权；采用回滚；重做移交 |
| M | [source/MaaToolkit/Portal/PortalHelper.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaToolkit/Portal/PortalHelper.h) | U02：Portal 所有权；采用回滚；重做移交 |
| M | [source/MaaUtils](https://github.com/MaaXYZ/MaaFramework/tree/86853d162fe581611432f63087b0a432898bb95b/source/MaaUtils) | U06/B02：MaaUtils；复核依赖，不整体引入 |
| M | [source/MaaWin32ControlUnit/CMakeLists.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/MaaWin32ControlUnit/CMakeLists.txt) | U03/U04/B01–B03：构建/接口/SDK；独立 ABI；按需采用 SDK |
| M | [source/binding/NodeJS/src/apis/constant.d.ts](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/binding/NodeJS/src/apis/constant.d.ts) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [source/binding/NodeJS/src/apis/context.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/binding/NodeJS/src/apis/context.cpp) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [source/binding/NodeJS/src/apis/context.d.ts](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/binding/NodeJS/src/apis/context.d.ts) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [source/binding/NodeJS/src/apis/controller.d.ts](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/binding/NodeJS/src/apis/controller.d.ts) | U05/F02：动作调度/通知；只在异步适配借鉴 |
| M | [source/binding/NodeJS/src/apis/global.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/binding/NodeJS/src/apis/global.cpp) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [source/binding/NodeJS/src/apis/global.d.ts](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/binding/NodeJS/src/apis/global.d.ts) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [source/binding/NodeJS/src/apis/job.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/binding/NodeJS/src/apis/job.cpp) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [source/binding/NodeJS/src/apis/pipeline.d.ts](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/binding/NodeJS/src/apis/pipeline.d.ts) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [source/binding/NodeJS/src/apis/plugin.d.ts](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/binding/NodeJS/src/apis/plugin.d.ts) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [source/binding/NodeJS/src/apis/resource.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/binding/NodeJS/src/apis/resource.cpp) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [source/binding/NodeJS/src/apis/resource.d.ts](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/binding/NodeJS/src/apis/resource.d.ts) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [source/binding/NodeJS/src/apis/resource.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/binding/NodeJS/src/apis/resource.h) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [source/binding/NodeJS/src/apis/tasker.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/binding/NodeJS/src/apis/tasker.cpp) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [source/binding/NodeJS/src/apis/tasker.d.ts](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/binding/NodeJS/src/apis/tasker.d.ts) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [source/binding/NodeJS/src/apis/tasker.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/binding/NodeJS/src/apis/tasker.h) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [source/binding/NodeJS/src/apis/types.d.ts](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/binding/NodeJS/src/apis/types.d.ts) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [source/binding/NodeJS/src/foundation/spec/nodejs/callback.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/binding/NodeJS/src/foundation/spec/nodejs/callback.h) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [source/binding/Python/maa/context.py](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/binding/Python/maa/context.py) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [source/binding/Python/maa/define.py](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/binding/Python/maa/define.py) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [source/binding/Python/maa/event_sink.py](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/binding/Python/maa/event_sink.py) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [source/binding/Python/maa/pipeline.py](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/binding/Python/maa/pipeline.py) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [source/binding/Python/maa/resource.py](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/binding/Python/maa/resource.py) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [source/binding/Python/maa/tasker.py](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/binding/Python/maa/tasker.py) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [source/include/Common/MaaTypes.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/include/Common/MaaTypes.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/include/Common/TaskResultTypes.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/include/Common/TaskResultTypes.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/include/MaaAgent/Message.hpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/include/MaaAgent/Message.hpp) | U08/S10：Agent 与远程协议；只在远程适配处理 |
| M | [source/include/Utils/EventDispatcher.hpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/include/Utils/EventDispatcher.hpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [source/modules/MaaFramework.cppm](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/source/modules/MaaFramework.cppm) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| A | [test/README.md](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/README.md) | U09/B06：验证门禁；采用相关场景 |
| M | [test/TestingDataSet](https://github.com/MaaXYZ/MaaFramework/tree/86853d162fe581611432f63087b0a432898bb95b/test/TestingDataSet) | U08/U09：识别测试数据；隔离，不引入核心 |
| M | [test/adb_pipe/CMakeLists.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/adb_pipe/CMakeLists.txt) | U07：设备截图、输入和发现；隔离，不引入核心 |
| A | [test/adb_pipe/netcat.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/adb_pipe/netcat.cpp) | U07：设备截图、输入和发现；隔离，不引入核心 |
| M | [test/agent/agent_child_test.py](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/agent/agent_child_test.py) | U08/S10：Agent 与远程协议；只在远程适配处理 |
| M | [test/agent/agent_main_test.py](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/agent/agent_main_test.py) | U08/S10：Agent 与远程协议；只在远程适配处理 |
| M | [test/agent/agent_tcp_main_test.py](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/agent/agent_tcp_main_test.py) | U08/S10：Agent 与远程协议；只在远程适配处理 |
| M | [test/agent/agent_test_utils.py](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/agent/agent_test_utils.py) | U08/S10：Agent 与远程协议；只在远程适配处理 |
| A | [test/agent/remote_contract.py](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/agent/remote_contract.py) | U08/S10：Agent 与远程协议；只在远程适配处理 |
| M | [test/ios_test/xdb_integration_test.py](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/ios_test/xdb_integration_test.py) | U07：iOS/桥接；按需适配，不引入核心 |
| M | [test/linux_test/CMakeLists.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/linux_test/CMakeLists.txt) | U09/B06：验证门禁；采用相关场景 |
| A | [test/linux_test/README.md](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/linux_test/README.md) | U09/B06：验证门禁；采用相关场景 |
| A | [test/linux_test/manager_cleanup/CMakeLists.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/linux_test/manager_cleanup/CMakeLists.txt) | U01：Linux 回滚；采用事务原则 |
| A | [test/linux_test/manager_cleanup/support/Backends.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/linux_test/manager_cleanup/support/Backends.h) | U01：Linux 回滚；采用事务原则 |
| A | [test/linux_test/manager_cleanup/support/Input/EiInput.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/linux_test/manager_cleanup/support/Input/EiInput.h) | U01：Linux 回滚；采用事务原则 |
| A | [test/linux_test/manager_cleanup/support/Input/NoneInput.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/linux_test/manager_cleanup/support/Input/NoneInput.h) | U01：Linux 回滚；采用事务原则 |
| A | [test/linux_test/manager_cleanup/support/Input/UInput.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/linux_test/manager_cleanup/support/Input/UInput.h) | U01：Linux 回滚；采用事务原则 |
| A | [test/linux_test/manager_cleanup/support/Input/WlrInput.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/linux_test/manager_cleanup/support/Input/WlrInput.h) | U01：Linux 回滚；采用事务原则 |
| A | [test/linux_test/manager_cleanup/support/MaaUtils/Logger.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/linux_test/manager_cleanup/support/MaaUtils/Logger.h) | U01：Linux 回滚；采用事务原则 |
| A | [test/linux_test/manager_cleanup/support/Screencap/NoneScreencap.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/linux_test/manager_cleanup/support/Screencap/NoneScreencap.h) | U01：Linux 回滚；采用事务原则 |
| A | [test/linux_test/manager_cleanup/support/Screencap/PipeWireScreencap.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/linux_test/manager_cleanup/support/Screencap/PipeWireScreencap.h) | U01：Linux 回滚；采用事务原则 |
| A | [test/linux_test/manager_cleanup/support/Screencap/WlrScreencap.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/linux_test/manager_cleanup/support/Screencap/WlrScreencap.h) | U01：Linux 回滚；采用事务原则 |
| A | [test/linux_test/manager_cleanup/support/Wayland/WaylandClient.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/linux_test/manager_cleanup/support/Wayland/WaylandClient.h) | U01：Linux 回滚；采用事务原则 |
| A | [test/linux_test/manager_cleanup_test.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/linux_test/manager_cleanup_test.cpp) | U01：Linux 回滚；采用事务原则 |
| A | [test/linux_test/portal_cleanup/CMakeLists.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/linux_test/portal_cleanup/CMakeLists.txt) | U02：Portal 所有权；采用回滚；重做移交 |
| A | [test/linux_test/portal_cleanup/logging/MaaUtils/Logger.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/linux_test/portal_cleanup/logging/MaaUtils/Logger.h) | U02：Portal 所有权；采用回滚；重做移交 |
| M | [test/linux_test/portal_fd_test.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/linux_test/portal_fd_test.cpp) | U02：Portal 所有权；采用回滚；重做移交 |
| A | [test/nodejs/api-contract.ts](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/nodejs/api-contract.ts) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [test/nodejs/binding.ts](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/nodejs/binding.ts) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [test/nodejs/inject-client.cjs](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/nodejs/inject-client.cjs) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [test/nodejs/inject-server.cjs](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/nodejs/inject-server.cjs) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| A | [test/ocr_regression/validate_corpus.py](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/ocr_regression/validate_corpus.py) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [test/package/CMakeLists.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/package/CMakeLists.txt) | U03/U04/B01–B03：构建/接口/SDK；独立 ABI；按需采用 SDK |
| A | [test/package/MaaCustomControlUnit.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/package/MaaCustomControlUnit.cpp) | U03/U04/B01–B03：构建/接口/SDK；独立 ABI；按需采用 SDK |
| A | [test/package/MaaWin32ControlUnit.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/package/MaaWin32ControlUnit.cpp) | U03/U04/B01–B03：构建/接口/SDK；独立 ABI；按需采用 SDK |
| M | [test/pipeline/CMakeLists.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/pipeline/CMakeLists.txt) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [test/pipeline/main.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/pipeline/main.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| D | [test/pipeline/module/BatchOcrRepro.cpp](https://github.com/MaaXYZ/MaaFramework/blob/d8298517762d9c673dd0474864e01e619bb17eb0/test/pipeline/module/BatchOcrRepro.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| D | [test/pipeline/module/BatchOcrRepro.h](https://github.com/MaaXYZ/MaaFramework/blob/d8298517762d9c673dd0474864e01e619bb17eb0/test/pipeline/module/BatchOcrRepro.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| A | [test/pipeline/module/ControllerActionEvents.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/pipeline/module/ControllerActionEvents.cpp) | U05/F02：动作调度/通知；只在异步适配借鉴 |
| A | [test/pipeline/module/ControllerActionEvents.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/pipeline/module/ControllerActionEvents.h) | U05/F02：动作调度/通知；只在异步适配借鉴 |
| A | [test/pipeline/module/InferenceContext.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/pipeline/module/InferenceContext.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| A | [test/pipeline/module/InferenceContext.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/pipeline/module/InferenceContext.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| A | [test/pipeline/module/OCRCache.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/pipeline/module/OCRCache.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| A | [test/pipeline/module/OCRCache.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/pipeline/module/OCRCache.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| A | [test/pipeline/module/OCRCondition.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/pipeline/module/OCRCondition.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| A | [test/pipeline/module/OCRCondition.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/pipeline/module/OCRCondition.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| A | [test/pipeline/module/OCRRegression.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/pipeline/module/OCRRegression.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| A | [test/pipeline/module/OCRRegression.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/pipeline/module/OCRRegression.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| A | [test/pipeline/module/RuntimeCache.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/pipeline/module/RuntimeCache.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| A | [test/pipeline/module/RuntimeCache.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/pipeline/module/RuntimeCache.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| A | [test/pipeline/module/RuntimeEvents.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/pipeline/module/RuntimeEvents.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| A | [test/pipeline/module/RuntimeEvents.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/pipeline/module/RuntimeEvents.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| D | [test/pipeline/resources/BatchOcrRepro/MaaRecording.jsonl](https://github.com/MaaXYZ/MaaFramework/blob/d8298517762d9c673dd0474864e01e619bb17eb0/test/pipeline/resources/BatchOcrRepro/MaaRecording.jsonl) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| D | [test/pipeline/resources/BatchOcrRepro/Screenshot/hbr_battle.png](https://github.com/MaaXYZ/MaaFramework/blob/d8298517762d9c673dd0474864e01e619bb17eb0/test/pipeline/resources/BatchOcrRepro/Screenshot/hbr_battle.png) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| D | [test/pipeline/resources/BatchOcrRepro/resource/pipeline/batch_ocr_repro.json](https://github.com/MaaXYZ/MaaFramework/blob/d8298517762d9c673dd0474864e01e619bb17eb0/test/pipeline/resources/BatchOcrRepro/resource/pipeline/batch_ocr_repro.json) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| A | [test/plugin/CMakeLists.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/plugin/CMakeLists.txt) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| A | [test/plugin/fixture.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/plugin/fixture.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| A | [test/plugin/fixture.h](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/plugin/fixture.h) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| A | [test/plugin/main.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/plugin/main.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [test/python/binding_test.py](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/python/binding_test.py) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [test/python/ios_management_test.py](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/python/ios_management_test.py) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| M | [test/python/pipeline_test.py](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/python/pipeline_test.py) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| A | [test/python/runtime_events_test.py](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/python/runtime_events_test.py) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| A | [test/python/test_api_contract.py](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/python/test_api_contract.py) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| A | [test/python/test_c_api_contract.py](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/python/test_c_api_contract.py) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| A | [test/python/test_log_maintenance.py](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/python/test_log_maintenance.py) | U06/U08：日志维护、框架选项；保留轻量日志 |
| A | [test/python/test_pipeline_contract.py](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/python/test_pipeline_contract.py) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| A | [test/python/test_pipeline_execution.py](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/python/test_pipeline_execution.py) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| A | [test/python/test_plugin_management.py](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/python/test_plugin_management.py) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| A | [test/python/test_schema_contract.py](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/python/test_schema_contract.py) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| A | [test/python/test_tasker_capture.py](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/python/test_tasker_capture.py) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| A | [test/python/wechat_ocr_contract_test.py](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/python/wechat_ocr_contract_test.py) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| A | [test/python/wechat_ocr_test.py](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/python/wechat_ocr_test.py) | U07–U09/F02/F05：框架文档或绑定/测试；保持分层；借鉴契约测试 |
| A | [test/requirements.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/requirements.txt) | U09/B06：验证门禁；采用相关场景 |
| A | [test/run_tests.py](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/run_tests.py) | U09/B06：验证门禁；采用相关场景 |
| A | [test/run_unit_tests.py](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/run_unit_tests.py) | U09/B06：验证门禁；采用相关场景 |
| A | [test/toolkit_vbox/CMakeLists.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/toolkit_vbox/CMakeLists.txt) | U07：设备截图、输入和发现；隔离，不引入核心 |
| A | [test/toolkit_vbox/vbox_config_test.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/toolkit_vbox/vbox_config_test.cpp) | U07：设备截图、输入和发现；隔离，不引入核心 |
| A | [test/wechat_ocr/CMakeLists.txt](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/wechat_ocr/CMakeLists.txt) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| A | [test/wechat_ocr/fake_sdk.cpp](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/test/wechat_ocr/fake_sdk.cpp) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
| M | [tools/pipeline.schema.json](https://github.com/MaaXYZ/MaaFramework/blob/86853d162fe581611432f63087b0a432898bb95b/tools/pipeline.schema.json) | U08/U09：框架任务、OCR、插件或配套测试；不引入捕获核心 |
