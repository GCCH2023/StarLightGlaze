# GUI 框架：core + gfx + ui 静态库。
# 公开头文件带有 ID3D11Device / IDWriteFactory 等类型，所以系统库按 PUBLIC 传递。

file(GLOB SLG_CORE_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/platform/*/*.cpp")
file(GLOB SLG_GFX_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/gfx/*.cpp")
file(GLOB SLG_UI_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/platform/*/*.cpp")

add_library(StarLightGlazeFramework STATIC
    ${SLG_CORE_SOURCES}
    ${SLG_GFX_SOURCES}
    ${SLG_UI_SOURCES})

# 预编译头：Windows SDK 与标准库会被每个编译单元从头解析一遍，这里只解析一次。
# 与 vcxproj 的 pch.cpp（/Yc）共用同一份 pch.h。
target_precompile_headers(StarLightGlazeFramework PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src/pch.h")

# include 根是 Framework/src：源码里统一写 "core/..."、"gfx/..."、"ui/..."。
target_include_directories(StarLightGlazeFramework PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src")

target_link_libraries(StarLightGlazeFramework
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

set_target_properties(StarLightGlazeFramework PROPERTIES
    OUTPUT_NAME "StarLightGlaze.Framework")
