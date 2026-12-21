# Standalone fixture only. Never build or install these DLLs with the SDK.
cmake_minimum_required(VERSION 3.21)
project(binding_mask LANGUAGES CXX)
# Give each freshly configured test build its own wire identity, including
# the intentionally wrong DLL used as a negative control.
string(RANDOM LENGTH 9 ALPHABET 0123456789 build_id)
file(WRITE "${CMAKE_BINARY_DIR}/fixture-id.txt" "${build_id}")
set(index 0)
foreach(mode IN ITEMS enabled disabled zero age)
    math(EXPR index "${index} + 1")
    add_library(mask_${mode} SHARED fixture.cpp)
    target_compile_features(mask_${mode} PRIVATE cxx_std_17)
    target_include_directories(mask_${mode} PRIVATE ../../include)
    target_compile_definitions(mask_${mode} PRIVATE MWS_BUILDING_LIBRARY MASK_SESSION=${index}${build_id}ULL)
    set_target_properties(mask_${mode} PROPERTIES OUTPUT_NAME maa-capture
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/${mode}"
        ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/${mode}")
endforeach()
target_compile_definitions(mask_enabled PRIVATE REPORT_MASK)
target_compile_definitions(mask_zero PRIVATE ZERO_REPORTS)
target_compile_definitions(mask_age PRIVATE REPORT_AGE)
