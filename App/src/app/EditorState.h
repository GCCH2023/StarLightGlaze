#pragma once

#include "app/AppMetrics.h"
#include "app/ColorModel.h"
#include "app/Layer.h"
#include "app/ToolState.h"
#include "gfx/Types.h"
#include "paint/BitmapLayer.h"
#include "paint/Blend.h"
#include "paint/TextRaster.h"
#include "ui/Selection.h"
#include "ui/Widgets.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace app
{


// 随交互每帧变化的文本：绘制前由宿主整串拼好，控件层不做格式化。
struct EditorText
{
    // 状态栏左右两段。
    std::wstring statusLeft;
    std::wstring statusRight;
    // 指针落在画布上时的文档像素坐标；离开画布为空串，状态栏据此隐去。
    std::wstring statusCursor;
    // 与属性面板滑块行一一对应；缺项时滑块只画轨道不画数值。
    std::vector<std::wstring> sliderValues;
    std::vector<float> sliderPositions;
    // 曲线工具的平滑度预设行：落笔前的折线密度。
    std::wstring curveSmoothValue;
    float curveSmoothPosition = 0.5f;
    // 图层区的不透明度行：与当前活动图层对应。
    std::wstring layerOpacityValue;
    float layerOpacityPosition = 1.0f;
    // 文字工具分节：字号滑杆的显示值与位置，字体/对齐的当前值。
    std::wstring textSizeValue;
    float textSizePosition = 0.0f;
    std::wstring textFontValue;
    std::wstring textAlignValue;
    // 形状编辑分节：选中对象的描边粗细、曲线平滑度、圆角、挤出厚度与颜色。
    std::wstring shapeSizeValue;
    float shapeSizePosition = 0.0f;
    std::wstring shapeSmoothValue;
    float shapeSmoothPosition = 0.5f;
    std::wstring shapeCornerValue;
    float shapeCornerPosition = 0.0f;
    std::wstring shapeThicknessValue;
    float shapeThicknessPosition = 0.0f;
    gfx::Color shapeColor{};
};

// 应用状态：工具参数/选择 + 界面呈现偏好。
// 通用交互状态由 ui::WidgetTree 持有；本类型只描述编辑器自身的数据。
// ToolState 是"画什么、用什么颜色、选中了哪些图层"的那一半，跨会话保持；
// 本类型只补界面呈现：视图缩放、分节折叠、面板视图开关与每帧文本。
struct EditorState final : ToolState
{
    // 新建文档的默认值：最近一次成功新建用过的尺寸与分辨率。
    // 没有打开文档时新建就按它预填，关掉程序再打开也还在这里。
    // 背景不在这里：它跟着新建表单本身走（见 app::NewDocumentForm）。
    struct DocumentDefaults
    {
        int width = kDefaultDocumentWidth;
        int height = kDefaultDocumentHeight;
        int resolution = kDefaultDocumentResolution;
        // 0 像素/英寸，1 像素/厘米。
        int resolutionUnit = 0;
    };

    float zoom = 1.0f;

    bool showGrid = false;
    // 常规网格间距：以文档像素为单位，可在设置对话框里修改。
    int gridSize = 120;
    // 逐像素网格：放大到单个像素足够大时显示，二值笔会自动启用。
    bool showPixelGrid = false;
    // 逐像素网格阈值：一个文档像素至少占多少屏幕像素才显示网格。
    int pixelGridThreshold = 8;
    // 导航器浮层：画布右上角的缩略图，点按可快速把视图移到对应位置。
    bool showNavigator = true;
    bool brushSectionExpanded = true;
    bool layerSectionExpanded = true;
    bool gradientSectionExpanded = true;
    // 颜色面板的三个视图开关：视图区里竖排叠加，各自独立。
    bool colorViewWheel = true;
    bool colorViewHsv = true;
    bool colorViewPalette = true;
    bool textSectionExpanded = true;
    // 形状编辑：选中对象后出现的「形状」分节，独立记住折叠状态。
    bool shapeSectionExpanded = true;

    // 图层数量上限（组与图层合计），由宿主的策略决定，不是文档内容。
    int maxLayers = 0;

    DocumentDefaults documentDefaults;

    // 每帧变化的状态栏与滑块文本。
    EditorText runtime;

    void ClearTransientState()
    {
        runtime = {};
    }
};

} // namespace app
