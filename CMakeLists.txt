cmake_minimum_required(VERSION 3.21)

project(maa-capture
    VERSION 3.0.0
    DESCRIPTION "Standalone cross-platform screen and window capture library"
    LANGUAGES C CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
option(MWS_ENABLE_FRAMEPOOL "Enable Windows.Graphics.Capture when the SDK supports it" ON)
option(MWS_BUILD_SAMPLES "Build the sample executables" ${PROJECT_IS_TOP_LEVEL})
option(MWS_BUILD_TESTS "Build native API regression tests" ${PROJECT_IS_TOP_LEVEL})
option(MWS_BUILD_DESKTOP_TESTS "Build opt-in Windows desktop color/source verification" OFF)
option(MWS_ENABLE_PIPEWIRE "Request Linux PipeWire capture (unavailable during ABI 4 migration)" OFF)
option(MWS_ENABLE_WLR "Enable wlr-screencopy capture on Linux when dependencies are available" ON)

if(PROJECT_IS_TOP_LEVEL AND NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# Keep common code separate from explicit platform source lists.
set(MWS_COMMON_SOURCES source/CustomScreencap.cpp source/ScreencapMgr.cpp
    source/CaptureTypes.cpp source/MonitorSnapshot.cpp source/ScreencapBase.cpp)
set(MWS_SOURCES ${MWS_COMMON_SOURCES})
set(MWS_FRAMEPOOL_ENABLED 0)
set(MWS_WLR_DETECTED 0)
set(MWS_PIPEWIRE_DETECTED 0)
set(MWS_SCK_DETECTED 0)

if(WIN32)
    list(APPEND MWS_SOURCES
        source/Windows/MonitorSnapshot.cpp
        source/Windows/DesktopDupScreencap.cpp
        source/Windows/DesktopDupWindowScreencap.cpp
        source/Windows/FramePoolScreencap.cpp
        source/Windows/GdiScreencap.cpp
        source/Windows/PrintWindowScreencap.cpp
        source/Windows/PseudoMinimizeHelper.cpp
        source/Windows/ScreenDCScreencap.cpp)
    if(MWS_ENABLE_FRAMEPOOL)
        include(CheckCXXSourceCompiles)
        function(mws_check_framepool_sdk)
            set(CMAKE_CXX_STANDARD 20)
            check_cxx_source_compiles("#include <sdkddkver.h>
#if !defined(WDK_NTDDI_VERSION) || WDK_NTDDI_VERSION < 0x0A00000B
#error Windows 10 SDK 10.0.22000 or newer is required
#endif
#include <winrt/Windows.Graphics.Capture.h>
int main() { return 0; }" MWS_FRAMEPOOL_SDK_AVAILABLE)
        endfunction()
        mws_check_framepool_sdk()
        if(MWS_FRAMEPOOL_SDK_AVAILABLE)
            set(MWS_FRAMEPOOL_ENABLED 1)
        else()
            message(STATUS "maa-capture: FramePool disabled because the Windows SDK is unsupported")
        endif()
    endif()
elseif(APPLE)
    enable_language(OBJCXX)
    list(APPEND MWS_SOURCES source/MacOS/ScreenCaptureKitScreencap.mm source/MacOS/MonitorSnapshot.mm)
    set(MWS_SCK_DETECTED 1)
else()
    find_package(PkgConfig QUIET)
    if(MWS_ENABLE_WLR AND PkgConfig_FOUND)
        pkg_check_modules(MWS_WAYLAND QUIET IMPORTED_TARGET wayland-client)
        if(MWS_WAYLAND_FOUND)
            set(MWS_WLR_DETECTED 1)
            list(APPEND MWS_SOURCES
                source/Linux/MemfdBuffer.cpp
                source/Linux/WlrScreencap.cpp
                source/Linux/Wayland/WaylandClient.cpp
                source/Linux/Wayland/WaylandHelper.cpp
                include/maa-capture/Linux/Protocol/wlr-screencopy-priv.c)
        endif()
    endif()
    # Do not expose the ABI 3 backend's implicit replay or FD transfer contract.
    if(MWS_ENABLE_PIPEWIRE)
        message(STATUS "maa-capture: PipeWire unavailable pending ABI 4 session and cache support")
    endif()
    if(MWS_ENABLE_WLR AND NOT MWS_WLR_DETECTED)
        message(STATUS "maa-capture: wayland-client unavailable; Wlr disabled")
    endif()
endif()

# Use the public header for both the loader identity and build provenance.
set(MWS_ABI_HEADER "${CMAKE_CURRENT_SOURCE_DIR}/include/maa-capture/CaptureTypes.h")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${MWS_ABI_HEADER}")
file(STRINGS "${MWS_ABI_HEADER}" MWS_ABI_LINE REGEX "^#define[ \t]+MAA_WS_ABI_VERSION[ \t]+[1-9][0-9]*u[ \t]*$")
if(NOT MWS_ABI_LINE MATCHES "^#define[ \t]+MAA_WS_ABI_VERSION[ \t]+([1-9][0-9]*)u[ \t]*$")
    message(FATAL_ERROR "Expected exactly one ABI version in ${MWS_ABI_HEADER}")
endif()
set(MWS_ABI_VERSION "${CMAKE_MATCH_1}")

add_library(maa-capture SHARED ${MWS_SOURCES})
add_library(maa-capture::maa-capture ALIAS maa-capture)
set_target_properties(maa-capture PROPERTIES
    VERSION ${PROJECT_VERSION}
    SOVERSION ${MWS_ABI_VERSION}
    WINDOWS_EXPORT_ALL_SYMBOLS ON
    CXX_EXTENSIONS OFF
    OBJCXX_STANDARD 20
    OBJCXX_STANDARD_REQUIRED ON
    OBJCXX_EXTENSIONS OFF)
target_compile_features(maa-capture PUBLIC cxx_std_20)
target_include_directories(maa-capture
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/source)
target_compile_definitions(maa-capture
    PRIVATE MWS_BUILDING_LIBRARY
    PUBLIC MWS_USE_LIBRARY
        MWS_FRAMEPOOL_AVAILABLE=${MWS_FRAMEPOOL_ENABLED}
        MWS_WLR_AVAILABLE=${MWS_WLR_DETECTED}
        MWS_PIPEWIRE_AVAILABLE=${MWS_PIPEWIRE_DETECTED}
        MWS_SCK_AVAILABLE=${MWS_SCK_DETECTED})
execute_process(COMMAND git rev-parse HEAD WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    OUTPUT_VARIABLE MWS_COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(NOT MWS_COMMIT)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/SOURCE_COMMIT")
        file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/SOURCE_COMMIT" MWS_COMMIT LIMIT_COUNT 1)
    else()
        set(MWS_COMMIT "unknown")
    endif()
else()
    execute_process(COMMAND git status --porcelain --untracked-files=normal
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} OUTPUT_VARIABLE MWS_DIRTY ERROR_QUIET)
    if(MWS_DIRTY)
        string(APPEND MWS_COMMIT "-dirty")
    endif()
endif()
target_compile_definitions(maa-capture PRIVATE MWS_VERSION="${PROJECT_VERSION}" MWS_COMMIT="${MWS_COMMIT}")
set(MWS_SDK "${CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION}")
if(APPLE)
    execute_process(COMMAND xcrun --sdk macosx --show-sdk-version OUTPUT_VARIABLE MWS_SDK OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
elseif(NOT WIN32)
    set(MWS_SDK "system headers (${CMAKE_SYSTEM_NAME} ${CMAKE_SYSTEM_VERSION})")
endif()
configure_file(cmake/build-manifest.json.in ${CMAKE_CURRENT_BINARY_DIR}/build-manifest.json.in @ONLY)
add_custom_command(TARGET maa-capture POST_BUILD
    COMMAND ${CMAKE_COMMAND}
        "-DNATIVE_FILE=$<TARGET_FILE:maa-capture>"
        "-DTEMPLATE=${CMAKE_CURRENT_BINARY_DIR}/build-manifest.json.in"
        "-DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/maa-capture-build-$<CONFIG>.json"
        -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/write-provenance.cmake)
add_custom_target(maa-capture-provenance ALL
    COMMAND ${CMAKE_COMMAND}
        "-DNATIVE_FILE=$<TARGET_FILE:maa-capture>"
        "-DTEMPLATE=${CMAKE_CURRENT_BINARY_DIR}/build-manifest.json.in"
        "-DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/maa-capture-build-$<CONFIG>.json"
        -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/write-provenance.cmake
    DEPENDS maa-capture)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/maa-capture-build-$<CONFIG>.json"
    DESTINATION ${CMAKE_INSTALL_DATADIR}/maa-capture RENAME build-manifest.json)
# Options belong to this target so add_subdirectory does not alter parent targets.
if(MSVC)
    target_compile_options(maa-capture PRIVATE /utf-8)
    target_link_options(maa-capture PRIVATE
        $<$<CONFIG:Release>:/INCREMENTAL:NO>
        $<$<CONFIG:Release>:/OPT:REF>
        $<$<CONFIG:Release>:/OPT:ICF>)
else()
    target_compile_options(maa-capture PRIVATE
        "$<$<COMPILE_LANGUAGE:C,CXX,OBJCXX>:-finput-charset=UTF-8>"
        "$<$<COMPILE_LANGUAGE:C,CXX,OBJCXX>:-fexec-charset=UTF-8>")
endif()

if(WIN32)
    target_compile_definitions(maa-capture PRIVATE _WIN32_WINNT=0x0A00 NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(maa-capture PRIVATE d3d11 dxgi dwmapi runtimeobject winmm shcore)
elseif(APPLE)
    foreach(framework ApplicationServices AppKit CoreFoundation CoreMedia CoreVideo ScreenCaptureKit)
        find_library(MWS_${framework}_FRAMEWORK ${framework} REQUIRED)
        target_link_libraries(maa-capture PRIVATE ${MWS_${framework}_FRAMEWORK})
    endforeach()
else()
    if(MWS_WLR_DETECTED)
        target_link_libraries(maa-capture PUBLIC PkgConfig::MWS_WAYLAND)
    endif()
    if(MWS_PIPEWIRE_DETECTED)
        target_link_libraries(maa-capture PUBLIC PkgConfig::MWS_PIPEWIRE PRIVATE PkgConfig::MWS_DRM)
    endif()
endif()

if(MWS_BUILD_SAMPLES)
    foreach(sample cpp_interface c_callback c_only c_manager)
        if(sample MATCHES "^c_(only|manager)$")
            set(extension c)
        else()
            set(extension cpp)
        endif()
        add_executable(mws_sample_${sample} sample/external_${sample}.${extension})
        target_link_libraries(mws_sample_${sample} PRIVATE maa-capture::maa-capture)
        target_compile_features(mws_sample_${sample} PRIVATE c_std_11)
        if(MSVC)
            target_compile_options(mws_sample_${sample} PRIVATE /utf-8)
        endif()
    endforeach()
endif()

option(MWS_BUILD_PIPEWIRE_TESTS "Run isolated Linux PipeWire protocol regressions (never installed)" OFF)
if(MWS_BUILD_PIPEWIRE_TESTS)
    if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR NOT MWS_BUILD_TESTS)
        message(FATAL_ERROR "Isolated PipeWire tests require Linux and MWS_BUILD_TESTS")
    endif()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(PW_TEST REQUIRED IMPORTED_TARGET libpipewire-0.3>=1.1.0 libdrm)
    find_package(Python3 3.12 REQUIRED COMPONENTS Interpreter)
    find_program(DBUS_RUN_SESSION dbus-run-session REQUIRED)
    add_library(maa_pipewire_isolated SHARED ${MWS_COMMON_SOURCES} source/Linux/PipeWireScreencap.cpp)
    target_compile_features(maa_pipewire_isolated PRIVATE cxx_std_20)
    target_include_directories(maa_pipewire_isolated PRIVATE include source)
    target_compile_definitions(maa_pipewire_isolated PRIVATE MWS_BUILDING_LIBRARY MWS_PIPEWIRE_AVAILABLE=1 MWS_TEST_PIPEWIRE_EVENTS
        MWS_VERSION="${PROJECT_VERSION}" MWS_COMMIT="${MWS_COMMIT}")
    target_link_libraries(maa_pipewire_isolated PRIVATE PkgConfig::PW_TEST)
    add_executable(maa_pipewire_state tests/pipewire/state.cpp)
    target_compile_features(maa_pipewire_state PRIVATE cxx_std_20)
    target_include_directories(maa_pipewire_state PRIVATE include source)
    target_compile_definitions(maa_pipewire_state PRIVATE MWS_PIPEWIRE_AVAILABLE=1)
    target_link_libraries(maa_pipewire_state PRIVATE maa_pipewire_isolated PkgConfig::PW_TEST ${CMAKE_DL_LIBS})
    add_executable(maa_pipewire_fd tests/pipewire/fd.cpp)
    target_compile_features(maa_pipewire_fd PRIVATE cxx_std_20)
    target_include_directories(maa_pipewire_fd PRIVATE include)
    target_compile_definitions(maa_pipewire_fd PRIVATE MWS_PIPEWIRE_AVAILABLE=1)
    target_link_libraries(maa_pipewire_fd PRIVATE maa_pipewire_isolated PkgConfig::PW_TEST ${CMAKE_DL_LIBS})
    add_executable(maa_pipewire_route tests/pipewire/route.cpp)
    target_compile_features(maa_pipewire_route PRIVATE cxx_std_20)
    target_include_directories(maa_pipewire_route PRIVATE include source)
    target_compile_definitions(maa_pipewire_route PRIVATE MWS_PIPEWIRE_AVAILABLE=1)
    target_link_libraries(maa_pipewire_route PRIVATE maa_pipewire_isolated PkgConfig::PW_TEST)
    add_executable(maa_pipewire_producer tests/pipewire/producer.c)
    target_link_libraries(maa_pipewire_producer PRIVATE PkgConfig::PW_TEST)
endif()

if(MWS_BUILD_TESTS)
    enable_testing()
    if(MWS_BUILD_PIPEWIRE_TESTS)
        add_test(NAME pipewire_state COMMAND maa_pipewire_state)
        set_tests_properties(pipewire_state PROPERTIES TIMEOUT 10 LABELS pipewire)
        foreach(scenario cancel deadline format choice identity early_link direct-policy)
            add_test(NAME pipewire_commit_${scenario} COMMAND maa_pipewire_state ${scenario})
            set_tests_properties(pipewire_commit_${scenario} PROPERTIES TIMEOUT 10 LABELS pipewire)
        endforeach()
        foreach(scenario inactive close reuse error loop_failure context_failure manager_loop_failure manager_context_failure start_failure)
            add_test(NAME pipewire_fd_${scenario} COMMAND maa_pipewire_fd ${scenario})
            set_tests_properties(pipewire_fd_${scenario} PROPERTIES TIMEOUT 10 LABELS pipewire)
        endforeach()
        foreach(scenario paused intermediate last first error budget unknown pause_return resume_return empty_pool query_failure error_text)
            add_test(NAME pipewire_route_${scenario} COMMAND maa_pipewire_route ${scenario})
            set_tests_properties(pipewire_route_${scenario} PROPERTIES TIMEOUT 10 LABELS pipewire)
        endforeach()
        add_test(NAME pipewire_protocol COMMAND ${DBUS_RUN_SESSION} -- ${Python3_EXECUTABLE} -B
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/pipewire/regression.py $<TARGET_FILE:maa_pipewire_producer>
            $<TARGET_FILE:maa_pipewire_isolated> ${CMAKE_CURRENT_SOURCE_DIR}/bindings/python/src)
        set_tests_properties(pipewire_protocol PROPERTIES TIMEOUT 300 LABELS pipewire)
    endif()
    add_executable(maa_capture_native_smoke tests/native_smoke.cpp)
    target_link_libraries(maa_capture_native_smoke PRIVATE maa-capture::maa-capture)
    add_test(NAME native_api COMMAND maa_capture_native_smoke)
    add_executable(maa_capture_copy_text tests/copy_text.cpp)
    target_link_libraries(maa_capture_copy_text PRIVATE maa-capture::maa-capture)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        # Catch null memcpy arguments even for a zero byte count, without libubsan.
        target_compile_options(maa_capture_copy_text PRIVATE -fsanitize=nonnull-attribute -fsanitize-undefined-trap-on-error)
    endif()
    add_test(NAME copy_text COMMAND maa_capture_copy_text)
    # Exercise the header-only logger without loading the capture library or a desktop backend.
    add_executable(maa_capture_logger_exception tests/logger_exception.cpp)
    target_include_directories(maa_capture_logger_exception PRIVATE include)
    target_compile_features(maa_capture_logger_exception PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(maa_capture_logger_exception PRIVATE /utf-8)
    endif()
    foreach(scenario sink insertion manipulator allocation output)
        add_test(NAME logger_exception_${scenario} COMMAND maa_capture_logger_exception ${scenario})
    endforeach()
    add_executable(maa_capture_contracts tests/capture_contracts.cpp source/MonitorSnapshot.cpp)
    target_include_directories(maa_capture_contracts PRIVATE source)
    target_link_libraries(maa_capture_contracts PRIVATE maa-capture::maa-capture)
    add_test(NAME capture_contracts COMMAND maa_capture_contracts)
    # Keep clock validation independent of desktop enumeration and permissions.
    add_executable(maa_capture_sample_clock tests/sample_clock.cpp source/ScreencapBase.cpp)
    target_include_directories(maa_capture_sample_clock PRIVATE source)
    target_compile_definitions(maa_capture_sample_clock PRIVATE MWS_TEST_SOURCE_RESOLVER)
    target_link_libraries(maa_capture_sample_clock PRIVATE maa-capture::maa-capture)
    if(WIN32)
        target_compile_definitions(maa_capture_sample_clock PRIVATE _WIN32_WINNT=0x0A00 NOMINMAX WIN32_LEAN_AND_MEAN)
    endif()
    add_test(NAME sample_clock COMMAND maa_capture_sample_clock)
    set_tests_properties(sample_clock PROPERTIES TIMEOUT 10)
    # Compile the real C entry points with a test-only cancellation rendezvous.
    # The shared library and its exported API do not get the test hook.
    add_executable(maa_capture_cancel_epoch tests/cancel_epoch.cpp source/CustomScreencap.cpp)
    target_compile_definitions(maa_capture_cancel_epoch PRIVATE MWS_BUILDING_LIBRARY MWS_TEST_CANCEL_EPOCH)
    target_link_libraries(maa_capture_cancel_epoch PRIVATE maa-capture::maa-capture)
    add_test(NAME cancel_epoch COMMAND maa_capture_cancel_epoch)
    set_tests_properties(cancel_epoch PROPERTIES TIMEOUT 25)
    add_executable(maa_capture_frame_allocation tests/frame_allocation.cpp source/CustomScreencap.cpp)
    target_compile_definitions(maa_capture_frame_allocation PRIVATE MWS_BUILDING_LIBRARY MWS_TEST_FRAME_ALLOCATION)
    target_link_libraries(maa_capture_frame_allocation PRIVATE maa-capture::maa-capture)
    add_test(NAME frame_allocation COMMAND maa_capture_frame_allocation)
    if(WIN32)
        add_executable(maa_capture_native_age tests/native_age.cpp source/ScreencapBase.cpp)
        target_compile_definitions(maa_capture_native_age PRIVATE MWS_TEST_SOURCE_RESOLVER _WIN32_WINNT=0x0A00 NOMINMAX WIN32_LEAN_AND_MEAN)
        target_include_directories(maa_capture_native_age PRIVATE source)
        target_link_libraries(maa_capture_native_age PRIVATE maa-capture::maa-capture)
        add_test(NAME windows_native_age COMMAND maa_capture_native_age)
        add_executable(maa_capture_native_age_manager tests/native_age_manager.cpp source/ScreencapMgr.cpp source/ScreencapBase.cpp)
        target_compile_definitions(maa_capture_native_age_manager PRIVATE MWS_TEST_NATIVE_AGE_CLOCK MWS_TEST_SOURCE_RESOLVER _WIN32_WINNT=0x0A00 NOMINMAX WIN32_LEAN_AND_MEAN)
        target_link_libraries(maa_capture_native_age_manager PRIVATE maa-capture::maa-capture)
        add_test(NAME windows_native_age_manager COMMAND maa_capture_native_age_manager)
        set_tests_properties(windows_native_age windows_native_age_manager PROPERTIES TIMEOUT 15)
        add_executable(maa_capture_bitmap_readback tests/windows_bitmap_readback.cpp)
        target_link_libraries(maa_capture_bitmap_readback PRIVATE maa-capture::maa-capture)
        if(MSVC)
            target_compile_options(maa_capture_bitmap_readback PRIVATE /utf-8)
        endif()
        add_test(NAME windows_bitmap_readback COMMAND maa_capture_bitmap_readback)
        add_executable(maa_capture_dxgi_errors tests/windows_dxgi_errors.cpp)
        target_link_libraries(maa_capture_dxgi_errors PRIVATE maa-capture::maa-capture)
        if(MSVC)
            target_compile_options(maa_capture_dxgi_errors PRIVATE /utf-8)
        endif()
        add_test(NAME windows_dxgi_errors COMMAND maa_capture_dxgi_errors)
        add_executable(maa_capture_dxgi_mask tests/windows_dxgi_mask.cpp source/ScreencapBase.cpp)
        target_include_directories(maa_capture_dxgi_mask PRIVATE source)
        target_compile_definitions(maa_capture_dxgi_mask PRIVATE MWS_TEST_SOURCE_RESOLVER _WIN32_WINNT=0x0A00 NOMINMAX WIN32_LEAN_AND_MEAN)
        target_link_libraries(maa_capture_dxgi_mask PRIVATE maa-capture::maa-capture)
        if(MSVC)
            target_compile_options(maa_capture_dxgi_mask PRIVATE /utf-8)
        endif()
        add_test(NAME windows_dxgi_mask COMMAND maa_capture_dxgi_mask)
        if(MWS_FRAMEPOOL_ENABLED)
            find_package(Python3 QUIET COMPONENTS Interpreter)
            if(Python3_Interpreter_FOUND)
                set(framepool_capture "${CMAKE_CURRENT_SOURCE_DIR}/source/Windows/FramePoolScreencap.cpp")
                set(capture_base "${CMAKE_CURRENT_SOURCE_DIR}/source/ScreencapBase.cpp")
                set(framepool_extractor "${CMAKE_CURRENT_SOURCE_DIR}/tests/extract_framepool_errors.py")
                set(framepool_errors "${CMAKE_CURRENT_BINARY_DIR}/framepool_errors_extracted.inc")
                add_custom_command(OUTPUT "${framepool_errors}"
                    COMMAND "${Python3_EXECUTABLE}" -I "${framepool_extractor}" "${framepool_capture}" "${capture_base}" "${framepool_errors}"
                    DEPENDS "${framepool_extractor}" "${framepool_capture}" "${capture_base}" VERBATIM)
                add_executable(maa_capture_framepool_errors tests/windows_framepool_errors.cpp "${framepool_errors}")
                target_include_directories(maa_capture_framepool_errors PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
                target_link_libraries(maa_capture_framepool_errors PRIVATE maa-capture::maa-capture)
                if(MSVC)
                    target_compile_options(maa_capture_framepool_errors PRIVATE /utf-8)
                endif()
                add_test(NAME windows_framepool_errors COMMAND maa_capture_framepool_errors)
                set_tests_properties(windows_framepool_errors PROPERTIES TIMEOUT 20)
            else()
                message(STATUS "maa-capture: Windows FramePool error regression requires Python 3; test skipped")
            endif()
        endif()
    endif()
endif()
if(WIN32 AND MWS_BUILD_DESKTOP_TESTS)
    add_executable(maa_capture_desktop tests/windows_desktop.cpp)
    target_link_libraries(maa_capture_desktop PRIVATE maa-capture::maa-capture)
    if(MSVC)
        target_compile_options(maa_capture_desktop PRIVATE /utf-8)
    endif()
    if(MWS_BUILD_TESTS)
        add_test(NAME windows_desktop COMMAND maa_capture_desktop)
        set_tests_properties(windows_desktop PROPERTIES TIMEOUT 180 LABELS desktop)
    endif()
    add_executable(maa_capture_dxgi_window_roi tests/windows_dxgi_window_roi.cpp)
    target_link_libraries(maa_capture_dxgi_window_roi PRIVATE maa-capture::maa-capture user32 gdi32)
    if(MWS_BUILD_TESTS)
        add_test(NAME windows_dxgi_window_roi COMMAND maa_capture_dxgi_window_roi)
        set_tests_properties(windows_dxgi_window_roi PROPERTIES TIMEOUT 40 LABELS desktop SKIP_RETURN_CODE 77)
    endif()
    if(MSVC AND MWS_FRAMEPOOL_ENABLED)
        add_executable(maa_capture_framepool_close tests/windows_framepool_close.cpp)
        target_link_libraries(maa_capture_framepool_close PRIVATE maa-capture::maa-capture runtimeobject d3d11 CoreMessaging)
        target_compile_options(maa_capture_framepool_close PRIVATE /utf-8)
        if(MWS_BUILD_TESTS)
            add_test(NAME windows_framepool_close COMMAND maa_capture_framepool_close --require-closed)
            set_tests_properties(windows_framepool_close PROPERTIES TIMEOUT 45 LABELS desktop SKIP_RETURN_CODE 77)
        endif()
    endif()
endif()

install(TARGETS maa-capture EXPORT maa-capture-targets
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(DIRECTORY include/maa-capture DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
set(MWS_INSTALL_CMAKEDIR ${CMAKE_INSTALL_LIBDIR}/cmake/maa-capture)
configure_package_config_file(cmake/maa-capture-config.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/maa-capture-config.cmake
    INSTALL_DESTINATION ${MWS_INSTALL_CMAKEDIR})
write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/maa-capture-config-version.cmake
    VERSION ${PROJECT_VERSION} COMPATIBILITY SameMajorVersion)
install(EXPORT maa-capture-targets NAMESPACE maa-capture::
    DESTINATION ${MWS_INSTALL_CMAKEDIR})
install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/maa-capture-config.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/maa-capture-config-version.cmake
    DESTINATION ${MWS_INSTALL_CMAKEDIR})
