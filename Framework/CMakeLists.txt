# GUI 框架：core + gfx 一个静态库，ui 另一个静态库。
#
# StarLightGlazeGraphics 是唯一允许出现图形 API 头的目标：它的公开头文件带有
# ID3D11Device / IDWriteFactory 等类型，所以系统库按 PUBLIC 传递，由依赖它的
# 目标继承。ui 与 App 只用 IRenderer / ITextRenderer / TextureHandle，不碰这些类型。

file(GLOB SLG_CORE_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/platform/*/*.cpp")
file(GLOB SLG_GFX_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/gfx/*.cpp")
file(GLOB SLG_UI_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/platform/*/*.cpp")

add_library(StarLightGlazeGraphics STATIC
    ${SLG_CORE_SOURCES}
    ${SLG_GFX_SOURCES})

# 预编译头：Windows SDK 与标准库会被每个编译单元从头解析一遍，这里只解析一次。
# 与 vcxproj 的 pch.cpp（/Yc）共用同一份 pch.h。
target_precompile_headers(StarLightGlazeGraphics PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src/pch.h")

# include 根是 Framework/src：源码里统一写 "core/..."、"gfx/..."、"ui/..."。
target_include_directories(StarLightGlazeGraphics PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src")

target_link_libraries(StarLightGlazeGraphics
    PUBLIC
        StarLightGlazeBuildFlags
        d3d11
        dxgi
        d3dcompiler
        dwrite
        user32
        gdi32
        ole32
        imm32
        shell32)

set_target_properties(StarLightGlazeGraphics PROPERTIES
    OUTPUT_NAME "StarLightGlaze.Graphics")

# ui 层只有一份实现，与 Graphics 分开成库：它不含任何图形 API 头。
add_library(StarLightGlazeFramework STATIC
    ${SLG_UI_SOURCES})

target_precompile_headers(StarLightGlazeFramework PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src/pch.h")

target_include_directories(StarLightGlazeFramework PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src")

target_link_libraries(StarLightGlazeFramework
    PUBLIC
        StarLightGlazeGraphics
        StarLightGlazeBuildFlags)

set_target_properties(StarLightGlazeFramework PROPERTIES
    OUTPUT_NAME "StarLightGlaze.Framework")
