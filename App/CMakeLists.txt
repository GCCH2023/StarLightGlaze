# StarLightGlaze 画图应用：app + paint，链接框架静态库。
# 图像编解码使用系统图像组件，只有应用目标需要这份导入库。

file(GLOB SLG_APP_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/app/*.cpp")
file(GLOB SLG_PAINT_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/paint/*.cpp")

add_executable(StarLightGlaze WIN32
    "${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp"
    ${SLG_APP_SOURCES}
    ${SLG_PAINT_SOURCES})

# 与 vcxproj 的 pch.cpp（/Yc）共用同一份 pch.h。
target_precompile_headers(StarLightGlaze PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src/pch.h")

# 应用自己的 include 根（app/、paint/），框架头经 PUBLIC 依赖传递。
target_include_directories(StarLightGlaze PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src")

target_link_libraries(StarLightGlaze PRIVATE
    StarLightGlazeFramework
    windowscodecs)
