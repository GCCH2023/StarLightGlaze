# StarLightGlaze

用 C++20 从零自绘 GUI 的开源图像编辑器，非 Web 套壳、非 Electron。

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)

StarLightGlaze 由一个自绘 GUI 框架和一个图像编辑应用组成：窗口、控件、布局、输入路由和渲染全部由项目自身实现，界面基于 Direct3D 11 与 DirectWrite 绘制，不依赖 Qt、MFC 等第三方界面库。

当前版本 **0.2.0**，处于早期开发阶段，功能与文件格式仍在持续完善。

## 功能

### 绘图与编辑

- 画笔、橡皮、二值笔、油漆桶、吸管、魔棒
- 矩形、椭圆、直线、折线、曲线、文字
- 渐变工具与形状编辑
- 前景/背景色、指针处取色、笔刷大小快捷调整

### 图层

- 栅格图层、矢量图层、图层组
- 复制、删除、重命名、向下合并、合并可见、拼合图像、栅格化
- 图层缩略图与多选

### 图像与选区

- 图像大小、画布大小
- 顺时针/逆时针旋转 90°、180°、水平/竖直翻转
- 亮度/对比度、色相/饱和度、反相、高斯模糊
- 图层/选区描边，以及沿整幅图像轮廓的图像描边
- 全选、取消选择、反向选择、选区边框显示
- 矩形选区、套索、变换

### 文档

- 多文档标签页，支持关闭当前/其他/全部文档
- 关闭最后一个文档后停留在空白工作区，不退出程序
- 空白工作区可按上次设置一键新建图像
- 未保存确认、崩溃恢复与自动保存
- 原生文档格式 `.slg`，可导出 PNG、JPEG、BMP、GIF

### 界面与工作流

- 深色/浅色主题
- 可自定义快捷键
- 统一设置对话框：主题、面板、视图分页，记住上次页签，支持重置面板布局与恢复默认设置
- 常规网格大小可配置并随缩放自动稀疏，800% 以上可显示逐像素网格
- 导航器、画布随面板缩放
- 画布使用预乘 alpha 与最近纹素取样，缩放不出现灰边、像素不模糊
- 文档内存预算与像素缓存淘汰，尽量在大图、多文档场景下保持响应
- 记住窗口尺寸与面板布局

## 系统要求

- Windows 10 / Windows 11，64 位
- Direct3D 11 与 DirectWrite（系统自带）
- Visual C++ 运行库（构建机通常已具备；分发时可附带对应 Redistributable）

## 构建

需要 Visual Studio 2022（安装「使用 C++ 的桌面开发」工作负载与 Windows 10/11 SDK）以及 CMake 3.20+。工程只支持 MSVC。

### 方式一：CMake

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

产物位于 `build/bin/Release/StarLightGlaze.exe`。

### 方式二：Visual Studio / MSBuild

用 VS 2022 打开 `StarLightGlaze.sln`，选择 `Release | x64` 后生成；也可以在「Developer Command Prompt for VS 2022」中执行：

```powershell
msbuild StarLightGlaze.sln /t:Build /p:Configuration=Release /p:Platform=x64 /m
```

产物位于 `build/x64/Release/StarLightGlaze.exe`。

## 项目结构

```
App/
  src/app/      应用层：窗口、文档、命令、面板、工具
  src/paint/    绘制与图像处理：位图、滤镜、变换、编解码
Framework/
  src/core/     基础设施：配置、日志、任务、文件系统
  src/gfx/      Direct3D 11 渲染与文本渲染
  src/ui/       自绘控件、布局、输入路由、弹窗与剪贴板
```

依赖方向为 `core <- gfx <- ui <- app/paint`，由各目标的 include 目录约束。

## 运行说明

配置、日志与恢复文件写入 `%LOCALAPPDATA%\StarLightGlaze`。首次启动时窗口会居中并最大化；之后启动恢复上次的窗口与面板布局。

## 截图

![StarLightGlaze 主界面](docs/screenshots/main_window.png)

主界面：菜单栏、工具栏、颜色面板、画布、属性与图层面板。

## 已知限制

- 仅支持 Windows x64。
- 0.2.x 早期版本，内部接口与 `.slg` 文件格式仍可能调整。
- 不兼容 PSD、AI 等专有格式。
- 暂无插件系统与脚本接口。
- 界面文本目前为中文，尚未做多语言。

## 反馈

Bug 与功能建议请提交 GitHub Issues，并尽量附上：

- 版本号与 Windows 版本
- 复现步骤
- 相关日志（`%LOCALAPPDATA%\StarLightGlaze\logs`）或截图

<!-- 联系方式与赞助渠道后续补充。 -->

## 许可证

本项目以 [GNU General Public License v3.0](LICENSE) 发布。你可以自由使用、修改和分发本项目；分发衍生作品时需同样以 GPL-3.0 开源并提供对应源码。

图像编解码使用 Windows Imaging Component（系统组件），项目本身不包含第三方源码。
