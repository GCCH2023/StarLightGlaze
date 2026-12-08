# StarLightGlaze 构建脚本（MSVC / x64）
#
# 两个子项目：
#   Framework/   GUI 框架静态库：core、gfx、ui
#   App/         StarLightGlaze 画图应用：app、paint
#
# 依赖方向 core <- gfx <- ui <- app/paint 由各目标的 include 目录约束。
# 只能使用 MSVC（依赖 Win32、D3D11、DirectWrite）。

cmake_minimum_required(VERSION 3.20)

project(StarLightGlaze
    VERSION 0.2.0
    DESCRIPTION "StarLightGlaze 自绘 GUI 框架与绘图应用"
    LANGUAGES CXX)

if(NOT MSVC)
    message(FATAL_ERROR "本工程依赖 Win32、D3D11 与 DirectWrite，只能用 MSVC 构建。")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")

set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# 两个子项目共享的编译约定。
add_library(StarLightGlazeBuildFlags INTERFACE)
target_compile_definitions(StarLightGlazeBuildFlags INTERFACE
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _WIN32_WINNT=0x0A00
    WINVER=0x0A00)
target_compile_options(StarLightGlazeBuildFlags INTERFACE
    /utf-8
    /Zc:__cplusplus
    /W4
    /permissive-
    # 并行编译。MSBuild 生成的工程默认不带 /MP，两条构建路径要在这里对齐，
    # 否则 CMake 构建会退化成单核逐文件编译。
    /MP)

add_subdirectory(Framework)
add_subdirectory(App)
