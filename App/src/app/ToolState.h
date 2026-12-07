#pragma once

#include "app/ColorModel.h"
#include "app/Tools.h"
#include "app/WidgetIds.h"
#include "gfx/Types.h"
#include "ui/Selection.h"
#include "ui/Widgets.h"

#include <string>
#include <vector>

namespace app
{

// 色板容量（ui::kPaletteCapacity）随颜色模型一起定义，这里只校验 id 段够不够。
static_assert(ui::kPaletteCapacity <= static_cast<int>(app::widget::kPaletteSlots),
              "色板容量超出 app::widget::kPaletteBase 预留的 id 段");

// 工具参数与用户选择：画什么、用什么颜色、选中了哪些图层。
//
// 与交互状态（ui::UiState 的悬停/按下/焦点）分开：这些值跨会话保持，
// 交互状态则每帧随指针与焦点变化。EditorState 把两者组合成宿主手里的聚合。
struct ToolState
{
    int activeTool = 0;

    float brushSize = 0.18f;
    // 二值笔自己的尺寸位置：它的量程只有 1~10px 直径，与画笔的 1~160px 不是一回事。
    // 共用位置会让在二值笔下拖直径把画笔的尺寸一起改掉（位置是同一个数，量程不同）。
    // 默认 0 对应 1px 直径。
    float binPenSize = 0.0f;
    float brushRadius = 16.0f;
    float brushOpacity = 1.0f;
    float brushHardness = 0.7f;
    // 笔刷间距：相邻落点距离占直径的比例，0.15 为默认档。
    // 喷枪靠它把柔边一层层叠上去：调大变成颗粒感，调小更实、落点更多。
    float brushSpacing = 0.15f;
    // 喷枪自己的硬度：每个工具各存一份参数，喷枪的默认值是 0——
    // 圆心到边缘一路衰减，没有硬核，笔迹因此是柔边的一层层叠色而不是实心线。
    // 与画笔的硬度互不影响，面板、快捷键与落笔统一经 HardnessSlot() 取。
    float airbrushHardness = 0.0f;
    // 喷枪自己的间距：默认与画笔同为 15%，但各自记住——
    // 喷枪常调大成颗粒、画笔常调小求实，来回换工具不该互相污染。
    float airbrushSpacing = 0.15f;
    // 笔压影响量 [0,1]；曲线存滑杆位置 [0,1]，落笔时再映射成指数。
    float brushPressureSize = 0.8f;
    float brushPressureOpacity = 0.5f;
    float brushPressureCurve = 0.5f;
    // 抖动修正强度 [0,1]，落笔时换算成 0–16 级。
    float brushStabilizer = 0.0f;
    // 纹理强度 [0,1]：笔尖纤维与画布纸纹各自调制覆盖度，0 为纯色圆点。
    float brushTipTexture = 0.0f;
    float brushPaperTexture = 0.0f;
    // 混色 [0,1]：画笔色向画布取色靠拢的比例。
    // 稀释 [0,1]：压低这一笔的覆盖度，颜色更透。
    // 色延伸 [0,1]：起笔取到的颜色沿笔迹保留的程度。
    float brushMixing = 0.0f;
    float brushDilution = 0.0f;
    float brushColorExtend = 0.0f;
    // 颜色容差 [0,1]：魔棒与油漆桶按通道最大差判断像素是否同类，0 只取完全相同的颜色。
    float fillTolerance = 0.12f;
    // 曲线工具的折线化平滑度 [0,1]：落笔前预设，新建的曲线形状带上这个值。
    float curveSmoothness = 0.5f;

    gfx::Color brushColor{ 0.09f, 0.10f, 0.12f, 1.0f };
    // 第二个颜色槽：不参与落笔，可与前景互换，也可直接存进色板。
    gfx::Color secondaryColor{ 1.0f, 1.0f, 1.0f, 1.0f };
    // 取色器与色板当前作用的槽位：false 前景，true 背景。
    bool secondaryColorTarget = false;
    // 记住的色相 [0,1)：颜色只存 RGBA，灰/黑/白算不出色相，滑轨要沿用上一次的值，
    // 否则把明度拖到 0 再拖回来，色相会整条跳回红色。
    float colorHue = 0.0f;
    // 同理记住饱和度与明度：纯黑在 RGBA 里反算不出饱和度（任何饱和度都是黑），
    // 明度拖到 0 时若从 RGBA 回读，饱和度会整条归零、指示点跳位。
    float colorSaturation = 0.0f;
    float colorValue = 0.0f;
    // 用户色板：按加入顺序保存，最多 ui::kPaletteCapacity 个。
    std::vector<gfx::Color> swatches;

    // 渐变工具的形状：径向勾选时按圆形推进，否则沿拖动方向线性推进。
    bool gradientRadial = false;

    // 文字工具参数：字号以画布像素计，改动后立即重排正在编辑的文字层。
    std::wstring textFamily = L"Microsoft YaHei UI";
    float textSize = 48.0f;
    bool textBold = false;
    bool textItalic = false;
    int textAlign = 0;

    // 图层树与当前层在 app::Document 里（文档内容）；这里只留交互侧的多选集合：
    // 按图层 id 存，重排/增删后不会指错行，当前项见 Document::ActiveLayer()。
    ui::SelectionModel layerSelection;

    // 颜色来自 RGBA 时（取色器、色板、吸管、读档、交换）把 HSV 记忆值重算一遍；
    // 来自 HSV 时（拖滑轨、拖色轮）由调用方直接写三个分量，不走这里。
    // 实现在 ColorModel.cpp：换算函数只在那边。
    void SyncColorHsvFromRgb();

    // 按工具取参数槽：只给喷枪单开一份，其余工具共用画笔那份。
    // 两个 Slot 都走这里，避免"哪个工具用哪份"的规则散成好几处。
    float& PerToolSlot(float& shared, float& airbrushSlot) noexcept
    {
        return activeTool == kToolAirbrush ? airbrushSlot : shared;
    }

    const float& PerToolSlot(const float& shared, const float& airbrushSlot) const noexcept
    {
        return activeTool == kToolAirbrush ? airbrushSlot : shared;
    }

    // 当前工具生效的尺寸槽位。
    // 只给二值笔单开一份：它的量程是 1~10px 直径，与画笔的位置不是同一个刻度。
    // 其余工具（含喷枪）共用画笔那份，相比每个工具各存一份是简化，
    // 但尺寸位置本身就是刻度而非像素值，共用不会把两边的绝对值搅在一起。
    float& SizeSlot() noexcept
    {
        return activeTool == kToolBinPen ? binPenSize : brushSize;
    }

    float SizeSlot() const noexcept
    {
        return activeTool == kToolBinPen ? binPenSize : brushSize;
    }

    // 当前工具生效的硬度槽位。喷枪与画笔的柔边程度本就该各记一份，
    // 其余工具沿用画笔的那一份，免得为一个容差之类的参数再开一套存储。
    float& HardnessSlot() noexcept
    {
        return PerToolSlot(brushHardness, airbrushHardness);
    }

    float HardnessSlot() const noexcept
    {
        return PerToolSlot(brushHardness, airbrushHardness);
    }

    // 当前工具生效的间距槽位，与硬度同一套规则。
    float& SpacingSlot() noexcept
    {
        return PerToolSlot(brushSpacing, airbrushSpacing);
    }

    float SpacingSlot() const noexcept
    {
        return PerToolSlot(brushSpacing, airbrushSpacing);
    }
};

} // namespace app
