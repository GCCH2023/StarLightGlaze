#pragma once

#include "app/Tools.h"
#include "app/WidgetIds.h"

#include "paint/Blend.h"
#include "ui/Widgets.h"

#include <algorithm>
#include <cmath>
#include <iterator>

// 本应用专属的界面容量与文案。
//
// 控件层（ui/）不内置任何应用文字，也不假设菜单、工具、滑块、图层的数量；
// 这些都由这里定义，由宿主分别注入给标题栏与各面板。
// 换一个项目复用时，只要替换本文件的内容即可。

namespace app
{

// ---- 容量 ----
// 决定顶栏菜单、属性滑块、图层列表的数量与上限。
// 工具个数不在这里：它等于 Tools.h 里 kTools 的表长，加一个工具就是加一行。
inline constexpr int kMenuCount = 8;
inline constexpr int kSliderCount = 14;
// 数量必须落在 ui::widget 预留的 id 段内：加菜单/工具/滑块时先扩段，再改这里。
static_assert(kMenuCount <= static_cast<int>(ui::kMenuButtonSlots), "菜单数量超出 id 段容量");
static_assert(kToolCount <= static_cast<int>(app::widget::kToolSlots), "工具数量超出 id 段容量");
static_assert(kSliderCount <= static_cast<int>(app::widget::kSliderSlots), "滑块数量超出 id 段容量");
// 新建/打开文档只有一张可编辑图层；kLayerCount 供测试准备多图层场景使用。
inline constexpr int kInitialLayerCount = 1;
inline constexpr int kLayerCount = 12;
inline constexpr int kMaxLayerCount = 32;
// 文档像素上限：单边与总量。新建、画布变换与读档共用同一组边界，
// 避免读档路径先分配出编辑器根本装不下的位图。
inline constexpr int kMaxDocumentExtent = 16384;
inline constexpr long long kMaxDocumentPixels = 64LL * 1024 * 1024;
// 新建文档的默认尺寸与打印分辨率：首次运行、或当前没有打开文档时用它预填表单。
// 之后每次成功新建都会覆盖，持久化由 core::Settings 负责。
inline constexpr int kDefaultDocumentWidth = 1920;
inline constexpr int kDefaultDocumentHeight = 1080;
inline constexpr int kDefaultDocumentResolution = 72;

// ---- 顶栏与工具列 ----
inline constexpr const wchar_t* kMenuTitles[kMenuCount] = {
    L"文件", L"编辑", L"图像", L"图层", L"滤镜", L"选择", L"视图", L"帮助"
};
// Alt 助记键与上面的菜单一一对应；菜单条展示文本与 WM_SYSKEYDOWN 分发共用此表。
inline constexpr wchar_t kMenuMnemonics[kMenuCount] = {
    L'F', L'E', L'I', L'T', L'L', L'S', L'V', L'H'
};

// 版本号：与 CMake 的 project(VERSION) 保持一致，关于对话框等处统一展示。
inline constexpr const wchar_t* kAppVersion = L"0.1.0";

// ---- 属性面板 ----
inline constexpr const wchar_t* kSliderLabels[kSliderCount] = {
    L"大小", L"不透明度", L"硬度", L"笔压大小", L"笔压透明", L"笔压曲线", L"抖动修正",
    L"笔尖纹理", L"纸纹", L"混色", L"稀释", L"色延伸", L"容差", L"间距"
};
// 落笔时要单独问一句的槽位：抖动修正在有的工具上不生效（喷枪跟手落点）。
inline constexpr int kSliderSlotStabilizer = 6;
static_assert(kSliderLabels[kSliderSlotStabilizer] == std::wstring_view(L"抖动修正"));
// 笔刷间距：追加在末尾而不是插到硬度后面，避免既有槽位号整体后移把配置键弄错位；
// 面板里显示在第几行由 Tools.h 的 rows 决定，与槽位号无关。
inline constexpr int kSliderSlotSpacing = kBrushSlotSpacing;
static_assert(kSliderLabels[kSliderSlotSpacing] == std::wstring_view(L"间距"));

// 间距的取值域：相邻两个落点的距离占直径的比例，范围 1%~100%。
// 滑杆位置与间距之间是线性映射，位置 0 对应下限而不是 0——间距为 0 会让一段线
// 切出无穷多个落点。
inline constexpr float kBrushSpacingMin = 0.01f;
inline constexpr float kBrushSpacingMax = 1.0f;
// 二值笔的间距固定 15%：按尺寸在 0.2（小）与 0.06（大）之间插值，
// 我们的尺寸档只有 1~10px，取中间值在两端的差别不到一个像素，不必再开一个面板参数。
inline constexpr float kBinPenSpacing = 0.15f;
inline float BrushSpacingToPosition(float spacing) noexcept
{
    return std::clamp((spacing - kBrushSpacingMin) / (kBrushSpacingMax - kBrushSpacingMin),
                      0.0f, 1.0f);
}
inline float BrushSpacingFromPosition(float position) noexcept
{
    return kBrushSpacingMin +
           std::clamp(position, 0.0f, 1.0f) * (kBrushSpacingMax - kBrushSpacingMin);
}
// 形状编辑的「形状」分节：选中对象的描边粗细、曲线平滑度、圆角、挤出厚度与颜色。
inline constexpr const wchar_t* kShapeSizeLabel = L"描边粗细";
inline constexpr const wchar_t* kShapeSmoothLabel = L"平滑度";
inline constexpr const wchar_t* kShapeCornerLabel = L"圆角";
inline constexpr const wchar_t* kShapeThicknessLabel = L"厚度";

inline constexpr const wchar_t* kLayerSectionTitle = L"图层";
inline constexpr const wchar_t* kGradientSectionTitle = L"渐变";
inline constexpr const wchar_t* kColorLabel = L"颜色";
inline constexpr const wchar_t* kBlendLabel = L"混合模式";
inline constexpr const wchar_t* kOpacityLabel = L"不透明度";
inline constexpr const wchar_t* kGridLabel = L"显示网格";
inline constexpr const wchar_t* kGradientRadialLabel = L"径向渐变";
inline constexpr const wchar_t* kPaletteSectionTitle = L"色板";
inline constexpr const wchar_t* kTextSectionTitle = L"文字";
inline constexpr const wchar_t* kTextFontLabel = L"字体";
inline constexpr const wchar_t* kTextAlignLabel = L"对齐";
inline constexpr const wchar_t* kTextBoldLabel = L"粗体";
inline constexpr const wchar_t* kTextItalicLabel = L"斜体";
inline constexpr const wchar_t* kTextSizeLabel = L"字号";
inline constexpr const wchar_t* kTextAlignNames[] = { L"左对齐", L"居中", L"右对齐" };
// 字体候选：属性面板的字体行按此顺序轮换，字符串直接作为排版族名。
inline constexpr const wchar_t* kTextFonts[] = {
    L"Microsoft YaHei UI", L"SimSun", L"SimHei", L"KaiTi", L"FangSong",
    L"DengXian", L"Segoe UI", L"Georgia", L"Times New Roman", L"Consolas"
};
// 字号范围（画布像素）；滑杆位置 0..1 线性映射到这个区间并取整。
inline constexpr float kTextSizeMin = 8.0f;
inline constexpr float kTextSizeMax = 200.0f;
inline float TextSizeToPosition(float size) noexcept
{
    return std::clamp((size - kTextSizeMin) / (kTextSizeMax - kTextSizeMin), 0.0f, 1.0f);
}
inline float TextSizeFromPosition(float position) noexcept
{
    return std::round(kTextSizeMin +
                      std::clamp(position, 0.0f, 1.0f) * (kTextSizeMax - kTextSizeMin));
}

// 混合模式文案：顺序与 paint::BlendMode 一一对应。
inline constexpr const wchar_t* kBlendModeNames[] = {
    L"正常", L"正片叠底", L"滤色", L"叠加", L"柔光", L"强光", L"变暗", L"变亮",
    L"颜色加深", L"颜色减淡", L"线性减淡", L"线性加深", L"亮光", L"线性光", L"点光",
    L"实色混合", L"差值", L"排除", L"减去", L"除法"
};
static_assert(std::size(kBlendModeNames) == static_cast<std::size_t>(paint::kBlendModeCount),
              "kBlendModeNames 必须与 paint::BlendMode 一一对应");

// ---- 图层面板 ----
inline constexpr const wchar_t* kEmptyLayerHint = L"暂无图层";
inline constexpr const wchar_t* kEmptyHistoryHint = L"暂无历史";
inline constexpr const wchar_t* kLayerFallbackName = L"图层";

// ---- 面板标题 ----
// 工具列默认只有一格宽，标题要短到窄列里也放得下。
inline constexpr const wchar_t* kToolPanelTitle = L"工具";
inline constexpr const wchar_t* kPropertiesTitle = L"属性";
inline constexpr const wchar_t* kSidePanelTitle = L"图层";
inline constexpr const wchar_t* kHistoryTitle = L"历史";
inline constexpr const wchar_t* kWindowTitle = L"StarLightGlaze";
// 尚未保存过的新文档名；启动时的初始文档与"新建"共用，避免两处字面量漂移。
inline constexpr const wchar_t* kUntitledDocumentName = L"未命名 1";

} // namespace app
