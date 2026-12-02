#include "app/AppSettings.h"

#include "app/AppMetrics.h"
#include "app/AppUi.h"
#include "app/ColorText.h"
#include "app/DocumentDialogs.h"
#include "app/EditorState.h"
#include "app/ToolState.h"
#include "core/Settings.h"
#include "paint/ImageFilter.h"

#include <algorithm>
#include <optional>
#include <string_view>

namespace app
{
namespace
{
// 工具滑杆、笔压、纹理、混色这类值在模型里都是 [0,1] 的归一化位置。
constexpr float kUnitMin = 0.0f;
constexpr float kUnitMax = 1.0f;

// 数字输入框内部就是个 int，只在对话框打开时读写；
// 绑定成 int 之后，跨会话保留的「上次输入值」自然就留在字段里。
void BindNumberField(core::Settings& settings, std::wstring_view key, ui::NumberField& field,
                     int min, int max)
{
    settings.BindCustom(
        key,
        [&field, min, max] { return core::FormatInt(std::clamp(field.Value(), min, max)); },
        [&field, min, max](std::wstring_view text)
        {
            if (const std::optional<int> parsed = core::ParseInt(text))
            {
                field.SetValue(std::clamp(*parsed, min, max));
            }
        });
}
} // namespace

void RegisterEditorSettings(core::Settings& settings, EditorState& state, AppUi& ui)
{
    // ---- 画笔与工具参数 ----
    // 这些值原先只活在内存里，关掉程序就回到默认值；绑定后随配置往返。
    // brushRadius 不绑：它是 brushSize 经笔刷曲线换算出来的结果显示，不是独立输入。
    settings.Bind(L"tool.brush.size", state.brushSize, kUnitMin, kUnitMax);
    settings.Bind(L"tool.brush.opacity", state.brushOpacity, kUnitMin, kUnitMax);
    settings.Bind(L"tool.brush.hardness", state.brushHardness, kUnitMin, kUnitMax);
    settings.Bind(L"tool.brush.pressureSize", state.brushPressureSize, kUnitMin, kUnitMax);
    settings.Bind(L"tool.brush.pressureOpacity", state.brushPressureOpacity, kUnitMin, kUnitMax);
    settings.Bind(L"tool.brush.pressureCurve", state.brushPressureCurve, kUnitMin, kUnitMax);
    settings.Bind(L"tool.brush.stabilizer", state.brushStabilizer, kUnitMin, kUnitMax);
    settings.Bind(L"tool.brush.tipTexture", state.brushTipTexture, kUnitMin, kUnitMax);
    settings.Bind(L"tool.brush.paperTexture", state.brushPaperTexture, kUnitMin, kUnitMax);
    settings.Bind(L"tool.brush.mixing", state.brushMixing, kUnitMin, kUnitMax);
    settings.Bind(L"tool.brush.dilution", state.brushDilution, kUnitMin, kUnitMax);
    settings.Bind(L"tool.brush.colorExtend", state.brushColorExtend, kUnitMin, kUnitMax);
    settings.Bind(L"tool.fill.tolerance", state.fillTolerance, kUnitMin, kUnitMax);
    settings.Bind(L"tool.curve.smoothness", state.curveSmoothness, kUnitMin, kUnitMax);

    // ---- 新建文档的默认值 ----
    // 没有打开文档时新建表单按这几项预填，避免每次都从 1920×1080 重填一遍。
    EditorState::DocumentDefaults& defaults = state.documentDefaults;
    settings.Bind(L"doc.new.width", defaults.width, 1, kMaxDocumentExtent);
    settings.Bind(L"doc.new.height", defaults.height, 1, kMaxDocumentExtent);
    settings.Bind(L"doc.new.resolution", defaults.resolution, 72, 2400);
    settings.Bind(L"doc.new.resolutionUnit", defaults.resolutionUnit, 0, 1);

    // 背景直接绑表单字段，不再另存一份副本：表单自己保留选择，
    // 所以「改成红色 → 关掉对话框 → 再打开」和重启后都能还原。
    // 索引决定白/黑/指定色/透明，颜色只在「指定色」时参与栅格化。
    NewDocumentForm& form = ui.newDoc;
    settings.Bind(L"doc.new.background", form.background, kNewDocBackgroundWhite,
                  kNewDocBackgroundTransparent);
    settings.BindCustom(
        L"doc.new.backgroundColor", [&form] { return FormatColor(form.backgroundColor); },
        [&form](std::wstring_view text) { ParseColor(text, form.backgroundColor); });

    // ---- 滤镜参数 ----
    // 对话框本来就「保留上次使用值」，这里把这份记忆延长到跨会话。
    FilterDialogState& filter = ui.filter;
    BindNumberField(settings, L"filter.brightness", filter.brightness, -100, 100);
    BindNumberField(settings, L"filter.contrast", filter.contrast, -100, 100);
    BindNumberField(settings, L"filter.hue", filter.hue, -180, 180);
    BindNumberField(settings, L"filter.saturation", filter.saturation, -100, 100);
    BindNumberField(settings, L"filter.blurRadius", filter.blurRadius, 0, paint::kMaxBlurRadius);
}

} // namespace app
