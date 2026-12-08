#include "app/AppSettings.h"

#include "app/AppMetrics.h"
#include "app/AppUi.h"
#include "app/ColorText.h"
#include "app/DocumentDialogs.h"
#include "app/EditorState.h"
#include "app/NavigatorPanel.h"
#include "app/ToolState.h"
#include "core/Settings.h"
#include "paint/ImageFilter.h"

#include <algorithm>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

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

// 色板整表存成一个值，项之间用逗号分隔（颜色文本本身不含逗号）。
// 旧版本写成 color.palette.count + color.palette.N 两项，由 WorkspaceIO::Restore 迁移。
std::wstring FormatPalette(const std::vector<gfx::Color>& swatches)
{
    std::wstring text;
    for (size_t index = 0; index < swatches.size(); ++index)
    {
        if (index != 0)
        {
            text += L',';
        }
        text += FormatColor(swatches[index]);
    }
    return text;
}

std::vector<gfx::Color> ParsePalette(std::wstring_view text)
{
    std::vector<gfx::Color> swatches;
    size_t start = 0;
    while (start < text.size() && static_cast<int>(swatches.size()) < ui::kPaletteCapacity)
    {
        size_t end = text.find(L',', start);
        if (end == std::wstring_view::npos)
        {
            end = text.size();
        }
        // 单项写坏只丢这一项，不影响其余色块。
        gfx::Color color{};
        if (ParseColor(text.substr(start, end - start), color))
        {
            swatches.push_back(color);
        }
        start = end + 1;
    }
    return swatches;
}
} // namespace

void RegisterEditorSettings(core::Settings& settings, EditorState& state, AppUi& ui,
                            bool& canvasFollowPanel, bool& navigatorDocked)
{
    // ---- 画笔与工具参数 ----
    // 这些值原先只活在内存里，关掉程序就回到默认值；绑定后随配置往返。
    // brushRadius 不绑：它是 brushSize 经笔刷曲线换算出来的结果显示，不是独立输入。
    settings.Bind(L"tool.brush.size", state.brushSize, kUnitMin, kUnitMax);
    // 二值笔的尺寸位置单独存：它的刻度是 1~10px 直径，与画笔那个位置不通用。
    settings.Bind(L"tool.binpen.size", state.binPenSize, kUnitMin, kUnitMax);
    settings.Bind(L"tool.brush.opacity", state.brushOpacity, kUnitMin, kUnitMax);
    settings.Bind(L"tool.brush.hardness", state.brushHardness, kUnitMin, kUnitMax);
    // 硬度按工具分开存：喷枪那份默认 0（柔边），与画笔各自记住。
    settings.Bind(L"tool.airbrush.hardness", state.airbrushHardness, kUnitMin, kUnitMax);
    // 间距只存比例本身（0.01~1），不存滑杆位置：换了映射函数也不会读错旧值。
    // 与硬度同样分两份：喷枪调过的间距不该出现在画笔上。
    settings.Bind(L"tool.brush.spacing", state.brushSpacing, kBrushSpacingMin, kBrushSpacingMax);
    settings.Bind(L"tool.airbrush.spacing", state.airbrushSpacing, kBrushSpacingMin,
                  kBrushSpacingMax);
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

    // ---- 当前工具与渐变/文字参数 ----
    settings.Bind(L"tool.active", state.activeTool, 0, kToolCount - 1);
    settings.Bind(L"tool.gradientRadial", state.gradientRadial);
    // 空字体名会让 DirectWrite 建不出文本格式，缺省或写坏时保持原值。
    settings.BindCustom(
        L"tool.textFamily", [&state] { return state.textFamily; },
        [&state](std::wstring_view text)
        {
            if (!text.empty())
            {
                state.textFamily = text;
            }
        });
    settings.Bind(L"tool.textSize", state.textSize, kTextSizeMin, kTextSizeMax);
    settings.Bind(L"tool.textBold", state.textBold);
    settings.Bind(L"tool.textItalic", state.textItalic);
    settings.Bind(L"tool.textAlign", state.textAlign, 0, 2);

    // ---- 面板分节折叠与视图开关 ----
    settings.Bind(L"panel.brushSection", state.brushSectionExpanded);
    settings.Bind(L"panel.layerSection", state.layerSectionExpanded);
    settings.Bind(L"panel.gradientSection", state.gradientSectionExpanded);
    settings.Bind(L"panel.textSection", state.textSectionExpanded);
    settings.Bind(L"panel.shapeSection", state.shapeSectionExpanded);
    settings.Bind(L"color.viewWheel", state.colorViewWheel);
    settings.Bind(L"color.viewHsv", state.colorViewHsv);
    settings.Bind(L"color.viewPalette", state.colorViewPalette);
    settings.Bind(L"view.grid", state.showGrid);
    settings.Bind(L"view.gridSize", state.gridSize, 4, 1024);
    settings.Bind(L"view.pixelGrid", state.showPixelGrid);
    settings.Bind(L"view.pixelGridThreshold", state.pixelGridThreshold, 2, 64);
    settings.Bind(L"view.navigator", state.showNavigator);
    settings.Bind(L"view.canvasFollowPanel", canvasFollowPanel);
    settings.Bind(L"view.navigatorDocked", navigatorDocked);
    // 记住设置对话框上次停留的页签，重开时直接回到该页。
    settings.Bind(L"view.settingsPage", ui.settings.page, 0,
                  SettingsDialogState::kPageCount - 1);

    // ---- 颜色 ----
    // 主色与辅色存 #RRGGBBAA；主色读回后要把色相/饱和度/明度记忆值重算一遍，
    // 否则下次打开时色轮指示点还停在上次运行的位置。
    settings.BindCustom(
        L"color.primary", [&state] { return FormatColor(state.brushColor); },
        [&state](std::wstring_view text)
        {
            if (ParseColor(text, state.brushColor))
            {
                state.SyncColorHsvFromRgb();
            }
        });
    settings.BindCustom(
        L"color.secondary", [&state] { return FormatColor(state.secondaryColor); },
        [&state](std::wstring_view text) { ParseColor(text, state.secondaryColor); });
    settings.BindCustom(
        L"color.palette", [&swatches = state.swatches] { return FormatPalette(swatches); },
        [&swatches = state.swatches](std::wstring_view text)
        {
            swatches = ParsePalette(text);
        });

    // ---- 导航器浮出卡片 ----
    // 停靠与否由宿主的 view.navigatorDocked 与布局树记录；卡片自身要记的是
    // 「停在哪（自由坐标，没拖动过则退回吸附角）」与「是否折叠」。
    NavigatorPanel& navigator = *ui.navigatorPanel;
    settings.BindCustom(
        L"view.navigatorCollapsed",
        [&navigator] { return std::wstring(navigator.Collapsed() ? L"1" : L"0"); },
        [&navigator](std::wstring_view text)
        {
            navigator.SetCollapsed(text == L"1" || text == L"true" || text == L"True");
        });
    settings.BindCustom(
        L"view.navigatorCorner", [&navigator] { return core::FormatInt(navigator.Corner()); },
        [&navigator](std::wstring_view text)
        {
            if (const std::optional<int> parsed = core::ParseInt(text))
            {
                navigator.SetCorner(*parsed);
            }
        });
    // 拖动后的自由位置，写成 "x,y" 两个画布相对比例（0~1）：换窗口大小或 DPI 后卡片
    // 仍在画布的同一相对位置。从未拖动过就写空值——空值读回时不算「已摆位」，
    // 卡片仍按吸附角定位，不会莫名其妙跳到左上角。
    // 旧版这里存的是客户区像素，数值远大于 1；那种值直接丢弃、退回吸附角，
    // 而吸附角在拖动时就已更新到同一象限，观感基本一致。
    settings.BindCustom(
        L"view.navigatorPos",
        [&navigator]
        {
            if (!navigator.FreePlaced())
            {
                return std::wstring{};
            }
            return std::format(L"{},{}", core::FormatFloat(navigator.FreeAnchorX()),
                               core::FormatFloat(navigator.FreeAnchorY()));
        },
        [&navigator](std::wstring_view text)
        {
            const size_t comma = text.find(L',');
            if (comma == std::wstring_view::npos)
            {
                return;
            }
            const std::optional<float> x = core::ParseFloat(text.substr(0, comma));
            const std::optional<float> y = core::ParseFloat(text.substr(comma + 1));
            // 比例不会超过 1；超出的只可能是旧版像素坐标，旧值不能直接换算（缺画布尺寸）。
            if (!x || !y || *x > 1.0f || *y > 1.0f)
            {
                return;
            }
            navigator.SetFreeAnchor(*x, *y);
        });

    // ---- 主题 ----
    // 写语义值而不是索引：以后新增主题时旧配置仍然可读。
    settings.BindCustom(
        L"ui.theme",
        [&kind = ui.themeKind]
        {
            return kind == ui::ThemeKind::Light ? std::wstring(L"light") : std::wstring(L"dark");
        },
        [&kind = ui.themeKind](std::wstring_view text)
        {
            kind = text == L"light" ? ui::ThemeKind::Light : ui::ThemeKind::Dark;
        });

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
