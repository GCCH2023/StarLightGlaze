#include "app/Application.h"

#include "app/MenuBuilder.h"
#include "app/RuntimeText.h"
#include "app/ToolbarModel.h"

#include "app/NavigatorPanel.h"

#include "app/ApplicationInternal.h"
#include "app/ToolCurve.h"
#include "app/ToolGradient.h"
#include "app/ToolShape.h"
#include "app/ToolShapeEdit.h"
#include "app/ToolPolyline.h"

#include "app/FilePicker.h"
#include "ui/ListPanel.h"
#include "ui/PropertiesPanel.h"
#include "app/StatusBarPanel.h"
#include "ui/IconListPanel.h"
#include "core/Config.h"
#include "core/Log.h"
#include "core/Text.h"
#include "ui/Control.h"
#include "ui/ExtentAllocator.h"
#include "ui/LayoutMetrics.h"
#include "ui/ListView.h"
#include "ui/SectionStack.h"
#include "ui/TabBar.h"
#include "ui/TextEdit.h"
#include "ui/ValueScale.h"

#include "ui/Key.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <filesystem>
#include <initializer_list>
#include <iterator>
#include <vector>

namespace app
{
namespace
{
    // 空白工作区：下列命令都以当前文档为作用对象，菜单已置灰，这里再挡住
    // 快捷键等非菜单入口，避免改动不可见的暂存文档。
    bool CommandNeedsDocument(Command command)
    {
        switch (command)
        {
        case Command::CloseDocument:
        case Command::CloseOtherDocuments:
        case Command::CloseAllDocuments:
        case Command::SaveDocument:
        case Command::SaveDocumentAs:
        case Command::SaveAllDocuments:
        case Command::ExportDocument:
        case Command::ImageSize:
        case Command::CanvasSize:
        case Command::ImageBackgroundColor:
        case Command::ImageOutline:
        case Command::ImageCropToSelection:
        case Command::ImageCropToContent:
        case Command::RotateDocumentClockwise:
        case Command::RotateDocumentCounterClockwise:
        case Command::RotateDocument180:
        case Command::FlipDocumentHorizontal:
        case Command::FlipDocumentVertical:
        case Command::FilterBrightnessContrast:
        case Command::FilterHueSaturation:
        case Command::FilterInvert:
        case Command::FilterGaussianBlur:
        case Command::SelectionSelectAll:
        case Command::SelectionDeselect:
        case Command::SelectionInvert:
        case Command::SelectionToggleOutline:
        case Command::Undo:
        case Command::Redo:
        case Command::Cut:
        case Command::Copy:
        case Command::Paste:
        case Command::LayerNewGroup:
        case Command::LayerNewVector:
        case Command::LayerRasterize:
        case Command::LayerDuplicate:
        case Command::LayerMergeDown:
        case Command::LayerMergeVisible:
        case Command::LayerFlatten:
        case Command::LayerRemove:
        case Command::LayerRename:
            return true;
        default:
            return false;
        }
    }

    // 色板去重：取色器只调通道浮点值，按显示精度比较即可。
    bool SameColor(const gfx::Color& a, const gfx::Color& b)
    {
        constexpr float kEpsilon = 1.0f / 512.0f;
        return std::abs(a.r - b.r) < kEpsilon && std::abs(a.g - b.g) < kEpsilon &&
               std::abs(a.b - b.b) < kEpsilon && std::abs(a.a - b.a) < kEpsilon;
    }

    // 「导出为」子菜单按可写格式生成；新增格式只需在注册表登记一项。
    std::vector<ui::MenuEntry> BuildExportEntries(bool enabled)
    {
        std::vector<ui::MenuEntry> entries;
        for (const auto& codec : paint::ImageCodecRegistry::Instance().Codecs())
        {
            const paint::CodecInfo& info = codec->Info();
            if (!info.canEncode)
            {
                continue;
            }
            // 助记字母取稳定 id 的首个 ASCII 字母，避免依赖本地化显示名。
            wchar_t mnemonic = 0;
            for (const wchar_t ch : info.id)
            {
                if (ch >= L'a' && ch <= L'z')
                {
                    mnemonic = static_cast<wchar_t>(ch - L'a' + L'A');
                    break;
                }
                if (ch >= L'A' && ch <= L'Z')
                {
                    mnemonic = ch;
                    break;
                }
            }
            entries.push_back(MenuItem(info.name, L"", Command::ExportDocument, enabled, false,
                                       mnemonic, info.id));
        }
        return entries;
    }
} // namespace

void Application::BuildCommands()
{
    m_commands.Clear();

    const auto chord = [](UINT key, bool ctrl = false, bool shift = false, bool alt = false)
    {
        ui::KeyChord entry;
        entry.key = key;
        entry.ctrl = ctrl;
        entry.shift = shift;
        entry.alt = alt;
        return entry;
    };
    // 只登记展示文本：例如由系统处理的 Alt+F4，不参与按键匹配。
    const auto label = [](const wchar_t* text)
    {
        ui::KeyChord entry;
        entry.literal = text;
        return entry;
    };

    auto& registry = m_commands;
    const std::wstring file = L"文件";
    const std::wstring edit = L"编辑";
    const std::wstring layer = L"图层";
    const std::wstring view = L"视图";
    const std::wstring tool = L"工具";
    const std::wstring help = L"帮助";

    registry.Add(Command::NewDocument, L"file.new", L"新建文档", file, { chord(L'N', true) });
    registry.Add(Command::OpenDocument, L"file.open", L"打开文档", file, { chord(L'O', true) });
    registry.Add(Command::CloseDocument, L"file.close", L"关闭文档", file, { chord(L'W', true) });
    registry.Add(Command::CloseOtherDocuments, L"file.closeOthers", L"关闭其他文档", file);
    // Ctrl+Alt+W：与关闭当前文档的 Ctrl+W 成对，避免误按成关窗退出。
    registry.Add(Command::CloseAllDocuments, L"file.closeAll", L"关闭全部文档", file,
                 { chord(L'W', true, false, true) });
    registry.Add(Command::NextDocument, L"file.nextDocument", L"下一个文档", file,
                 { chord(ui::key::Tab, true) });
    registry.Add(Command::PreviousDocument, L"file.previousDocument", L"上一个文档", file,
                 { chord(ui::key::Tab, true, true) });
    registry.Add(Command::SaveDocument, L"file.save", L"保存", file, { chord(L'S', true) });
    registry.Add(Command::SaveDocumentAs, L"file.saveAs", L"另存为", file,
                 { chord(L'S', true, true) });
    // Ctrl+Alt+S：避开保存（Ctrl+S）与另存为（Ctrl+Shift+S），也避开输入法的 Ctrl+Space 类组合。
    registry.Add(Command::SaveAllDocuments, L"file.saveAll", L"保存全部", file,
                 { chord(L'S', true, false, true) });
    registry.Add(Command::ExportDocument, L"file.export", L"导出图像", file);
    registry.Add(Command::Quit, L"file.quit", L"退出", file, { label(L"Alt+F4") });

    registry.Add(Command::ImageSize, L"image.size", L"图像大小", L"图像");
    registry.Add(Command::CanvasSize, L"image.canvasSize", L"画布大小", L"图像");
    registry.Add(Command::ImageBackgroundColor, L"image.backgroundColor", L"背景色", L"图像");
    registry.Add(Command::ImageOutline, L"image.outline", L"描边", L"图像");
    registry.Add(Command::ImageCropToSelection, L"image.cropToSelection", L"裁剪到选区",
                 L"图像");
    registry.Add(Command::ImageCropToContent, L"image.cropToContent", L"裁剪到内容边界",
                 L"图像");
    registry.Add(Command::RotateDocumentClockwise, L"image.rotateClockwise",
                 L"顺时针旋转文档 90°", L"图像");
    registry.Add(Command::RotateDocumentCounterClockwise, L"image.rotateCounterClockwise",
                 L"逆时针旋转文档 90°", L"图像");
    registry.Add(Command::RotateDocument180, L"image.rotate180", L"旋转文档 180°", L"图像");
    registry.Add(Command::FlipDocumentHorizontal, L"image.flipHorizontal", L"水平翻转文档",
                 L"图像");
    registry.Add(Command::FlipDocumentVertical, L"image.flipVertical", L"竖直翻转文档",
                 L"图像");

    const std::wstring filter = L"滤镜";
    registry.Add(Command::FilterBrightnessContrast, L"filter.brightnessContrast",
                 L"亮度/对比度", filter);
    registry.Add(Command::FilterHueSaturation, L"filter.hueSaturation", L"色相/饱和度",
                 filter);
    registry.Add(Command::FilterInvert, L"filter.invert", L"反相", filter,
                 { chord(L'I', true) });
    registry.Add(Command::FilterGaussianBlur, L"filter.gaussianBlur", L"高斯模糊", filter);

    const std::wstring selection = L"选区";
    registry.Add(Command::SelectionSelectAll, L"selection.all", L"全选", selection,
                 { chord(L'A', true) });
    registry.Add(Command::SelectionDeselect, L"selection.none", L"取消选择", selection,
                 { chord(L'D', true) });
    registry.Add(Command::SelectionInvert, L"selection.invert", L"反向选择", selection,
                 { chord(L'I', true, true) });
    registry.Add(Command::SelectionToggleOutline, L"selection.outline", L"显示选区边框",
                 selection);

    registry.Add(Command::Undo, L"edit.undo", L"撤销", edit, { chord(L'Z', true) });
    registry.Add(Command::Redo, L"edit.redo", L"重做", edit,
                 { chord(L'Y', true), chord(L'Z', true, true) });
    // 图层操作归到独立的“图层”分类，与顶级“图层”菜单一致；key 保持稳定不随之改名。
    registry.Add(Command::Cut, L"edit.cut", L"剪切图层", layer, { chord(L'X', true) });
    registry.Add(Command::Copy, L"edit.copy", L"复制图层", layer, { chord(L'C', true) });
    registry.Add(Command::Paste, L"edit.paste", L"粘贴图层", layer, { chord(L'V', true) });
    registry.Add(Command::LayerNewGroup, L"layer.group", L"新建组", layer,
                 { chord(L'G', true) });
    registry.Add(Command::LayerNewVector, L"layer.newVector", L"新建矢量图层", layer,
                 { chord(L'N', true, false, true) });
    registry.Add(Command::LayerRasterize, L"layer.rasterize", L"栅格化图层", layer);
    registry.Add(Command::LayerOutline, L"layer.outline", L"描边", layer);
    registry.Add(Command::LayerDuplicate, L"layer.duplicate", L"创建图层副本", layer,
                 { chord(L'J', true) });
    registry.Add(Command::LayerMergeDown, L"layer.mergeDown", L"向下合并", layer,
                 { chord(L'E', true) });
    registry.Add(Command::LayerMergeVisible, L"layer.mergeVisible", L"合并可见图层", layer,
                 { chord(L'E', true, true) });
    registry.Add(Command::LayerFlatten, L"layer.flatten", L"拼合图像", layer);
    registry.Add(Command::LayerRemove, L"layer.remove", L"删除图层", layer);
    registry.Add(Command::LayerRename, L"layer.rename", L"重命名图层", layer,
                 { label(L"F2") });
    registry.Add(Command::KeymapSettings, L"edit.keymap", L"快捷键设置", edit,
                 { chord(L'K', true) });

    registry.Add(Command::ToggleGrid, L"view.grid", L"显示网格", view,
                 { chord(ui::key::Quote, true) });
    registry.Add(Command::ViewPixelGrid, L"view.pixelGrid", L"显示像素网格", view);
    registry.Add(Command::PixelGridThreshold4, L"view.pixelGrid4", L"像素网格阈值 4 屏幕像素",
                 view);
    registry.Add(Command::PixelGridThreshold8, L"view.pixelGrid8", L"像素网格阈值 8 屏幕像素",
                 view);
    registry.Add(Command::PixelGridThreshold12, L"view.pixelGrid12", L"像素网格阈值 12 屏幕像素",
                 view);
    registry.Add(Command::PixelGridThreshold16, L"view.pixelGrid16", L"像素网格阈值 16 屏幕像素",
                 view);
    // 主题只切配色，不分配快捷键：单键区留给工具与颜色操作。
    registry.Add(Command::ThemeDark, L"view.themeDark", L"深色主题", view);
    registry.Add(Command::ThemeLight, L"view.themeLight", L"浅色主题", view);
    // 单键颜色操作沿用绘画软件的惯例：X 交换、D 回到黑/白。
    registry.Add(Command::SwapColors, L"color.swap", L"交换前景/背景色", tool,
                 { chord(L'X') });
    registry.Add(Command::ResetColors, L"color.reset", L"重置前景/背景色", tool,
                 { chord(L'D') });
    // 单键取色：在指针处弹出取色器，选完即改前景色，不必先摸到属性面板。
    registry.Add(Command::ColorPickerAtCursor, L"color.picker", L"指针处取色", tool,
                 { chord(L'C') });
    registry.Add(Command::ToggleCanvasFollowPanel, L"view.canvasFollowPanel",
                 L"画布随面板缩放", view);
    registry.Add(Command::ZoomIn, L"view.zoomIn", L"放大", view,
                 { chord(ui::key::Equals, true), chord(ui::key::Equals, true, true),
                   chord(ui::key::NumpadAdd, true) });
    registry.Add(Command::ZoomOut, L"view.zoomOut", L"缩小", view,
                 { chord(ui::key::Minus, true), chord(ui::key::NumpadSubtract, true) });
    registry.Add(Command::FitView, L"view.fit", L"适应窗口", view, { chord(L'0', true) });
    registry.Add(Command::ActualSize, L"view.actualSize", L"实际大小", view,
                 { chord(L'1', true) });
    registry.Add(Command::RotateViewClockwise, L"view.rotateClockwise", L"顺时针旋转 90°", view);
    registry.Add(Command::RotateViewCounterClockwise, L"view.rotateCounterClockwise",
                 L"逆时针旋转 90°", view);
    registry.Add(Command::MirrorViewHorizontal, L"view.mirrorHorizontal", L"水平镜像", view);
    registry.Add(Command::MirrorViewVertical, L"view.mirrorVertical", L"竖直镜像", view);
    registry.Add(Command::ResetViewTransform, L"view.resetTransform", L"重置画布变换", view);
    registry.Add(Command::ToggleNavigator, L"view.navigator", L"导航器", view);
    registry.Add(Command::DockNavigator, L"view.navigatorDock", L"停靠导航器", view);

    // 工具命令在枚举里与 kTools 同序连续：命令号减去 ToolBrush 就是工具下标。
    // 注册、分派与悬停提示都靠这一条对应，不再各维护一份工具名单。
    static_assert(static_cast<int>(Command::ToolBinPen) - static_cast<int>(Command::ToolBrush) ==
                      app::kToolCount - 1,
                  "工具命令与 kTools 不再一一对应：同步 Command 枚举或工具表");
    for (int index = 0; index < app::kToolCount; ++index)
    {
        const app::ToolSpec& spec = app::kTools[index];
        std::wstring key = L"tool.";
        key.append(spec.id);
        std::vector<ui::KeyChord> chords;
        if (spec.shortcut != 0)
        {
            chords.push_back(chord(spec.shortcut));
        }
        registry.Add(static_cast<Command>(static_cast<int>(Command::ToolBrush) + index),
                     std::move(key), spec.title, tool, std::move(chords));
    }

    // `[` / `]` 是画布聚焦时最常按的两个键，只调半径、不动工具；
    // 按住 Shift 走细调比例（见 ExecuteMenuCommand 里的 kBrushStepFine）。
    registry.Add(Command::BrushSizeDecrease, L"tool.brushSmaller", L"缩小笔刷", tool,
                 { chord(ui::key::LeftBracket) });
    registry.Add(Command::BrushSizeIncrease, L"tool.brushLarger", L"放大笔刷", tool,
                 { chord(ui::key::RightBracket) });

    registry.Add(Command::CommandPalette, L"view.palette", L"命令面板", view,
                 { chord(L'P', true, true) });

    // Ctrl+Space 是中文输入法的经典切换键，备用 Ctrl+Shift+Space 保证还能按到。
    registry.Add(Command::ToggleMaximizeArea, L"view.maximizeArea", L"最大化区域", view,
                 { chord(ui::key::Space, true), chord(ui::key::Space, true, true) });
    registry.Add(Command::ResetLayout, L"view.resetLayout", L"重置面板布局", view);
    registry.Add(Command::TogglePanelTools, L"panel.tools", L"工具列", L"面板");
    registry.Add(Command::TogglePanelProperties, L"panel.properties", L"属性面板", L"面板");
    registry.Add(Command::TogglePanelLayers, L"panel.layers", L"图层面板", L"面板");
    registry.Add(Command::TogglePanelHistory, L"panel.history", L"历史面板", L"面板");
    registry.Add(Command::TogglePanelColor, L"panel.color", L"颜色面板", L"面板");
    registry.Add(Command::SplitAreaLeftRight, L"layout.splitLeftRight", L"左右分割区域", L"布局");
    registry.Add(Command::SplitAreaTopBottom, L"layout.splitTopBottom", L"上下分割区域", L"布局");

    registry.Add(Command::About, L"help.about", L"关于 StarLightGlaze", help);
    registry.Add(Command::SettingsDialog, L"help.settings", L"设置", help);
    // 对话框按钮只由按钮自身触发，不参与搜索与匹配。
    registry.Add(Command::DialogConfirm, L"dialog.confirm", L"确定", L"对话框");
    registry.Add(Command::DialogCancel, L"dialog.cancel", L"取消", L"对话框");
}

std::wstring Application::ShortcutText(int command) const
{
    return m_commands.Label(command);
}

std::wstring Application::CommandName(int command) const
{
    const CommandInfo* info = m_commands.Find(command);
    return info != nullptr ? info->name : std::wstring{};
}

bool Application::HandleShortcut(const ui::KeyInput& in)
{
    const unsigned key = in.key;
    const ui::KeyModifiers modifiers{ in.shift, in.control, in.alt };
    const bool ctrl = modifiers.control;
    const bool shift = modifiers.shift;
    const bool alt = modifiers.alt;

    // 无修饰键的字符归输入框：`[` / `]` 这类单键命令不能从重命名框里抢走按键。
    // 带修饰键的组合仍然照常匹配，Ctrl+Z 等在输入框里另有各自的分支。
    if (!ctrl && !alt && ActiveTextField() != nullptr)
    {
        return false;
    }

    // 旧工作区只保存无 Shift 主绑定；方括号未精确命中时沿用主绑定执行细调。
    int command = static_cast<int>(Command::None);
    const bool matched = m_commands.Match(static_cast<UINT>(key), ctrl, shift, alt, &command) ||
        (shift && (key == ui::key::LeftBracket || key == ui::key::RightBracket) &&
         m_commands.Match(static_cast<UINT>(key), ctrl, false, alt, &command));
    if (!matched)
    {
        return false;
    }
    ExecuteMenuCommand(command, {}, modifiers);
    return true;
}

void Application::SelectTool(int tool)
{
    const int index = std::clamp(tool, 0, app::kToolCount - 1);
    if (m_state.activeTool == index)
    {
        return;
    }
    // 换工具就结束正在进行的画布文字编辑，免得输入框留在屏幕上却打不进字。
    if (m_appUi.textEditLayer >= 0)
    {
        CommitTextEdit();
    }
    // 曲线或折线还没收尾时换工具：先把已画出的段落结算，避免整条路径悄悄丢失。
    if (Curve().Busy() && index != app::kToolCurve)
    {
        FinishCurveTool();
    }
    if (Polyline().Busy() && index != app::kToolPolyline)
    {
        FinishPolylineTool(false);
    }
    // 渐变预览已经把颜色写进图层了，换工具前先结算成一步历史，免得画上去却撤不掉。
    if (Gradient().Busy() && index != app::kToolGradient)
    {
        EndGradient();
    }
    // 形状预览只是屏幕上的虚线，换工具直接丢掉，不必也不该写历史。
    if (Shape().Busy())
    {
        CancelActiveTool();
    }
    // 形状编辑的几何已经写进图层了，换工具前必须结算成一步历史。
    if (ShapeEdit().Dragging())
    {
        EndShapeEdit();
    }
    m_state.activeTool = index;
    // 硬度按工具分开存：换到喷枪要立刻套用它的那份柔边，否则第一笔会沿用画笔的硬度。
    ApplyBrushSettings();
    // 属性面板只显示当前工具的笔刷参数；焦点留在被隐藏的滑杆或选项上，
    // 方向键和空格仍会改一个看不见的值，换工具时一并收回。
    const auto brushSlotVisible = [index](ui::WidgetId id)
    {
        if (id < app::widget::kSliderBase || id >= app::widget::kSliderBase + kSliderCount)
        {
            return true;
        }
        const int slot = static_cast<int>(id - app::widget::kSliderBase);
        const BrushRowList rows = BrushRowsForTool(index);
        for (int i = 0; i < rows.count; ++i)
        {
            if (rows.slots[i] == slot)
            {
                return true;
            }
        }
        return false;
    };
    const bool toolOptionHidden =
        (index != kToolText &&
         (m_uiHost.Widgets().Focused() == app::widget::kSliderTextSize ||
          m_uiHost.Widgets().Focused() == app::widget::kTextFontRow ||
          m_uiHost.Widgets().Focused() == app::widget::kTextAlignRow ||
          m_uiHost.Widgets().Focused() == app::widget::kCheckTextBold ||
          m_uiHost.Widgets().Focused() == app::widget::kCheckTextItalic)) ||
        (index != kToolGradient && m_uiHost.Widgets().Focused() == app::widget::kCheckGradientRadial);
    if (toolOptionHidden || !brushSlotVisible(m_uiHost.Widgets().Focused()))
    {
        m_uiHost.Widgets().SetFocused(ui::kNoWidget);
    }
    SLG_LOG_INFO("tool selected: {}", core::ToUtf8(app::kToolTitles[index]));
    // 属性面板的内容随工具变化，切换工具要重新量一遍布局。
    BuildLayout();
    Invalidate();
}

std::vector<ui::ToolbarItem> Application::BuildToolbarItems() const
{
    return app::BuildToolbarItems(
        { CanUndo(), CanRedo(), m_state.showGrid,
          [this](int command) { return ShortcutText(command); } });
}

void Application::UpdateRuntimeText()
{
    // 空白工作区只跳过状态栏与图层/选中对象这些文档级信息；
    // 工具参数（笔刷、文字、曲线、渐变）与文档无关，照常派生，属性面板因此可操作。
    std::wstring layerName = app::kLayerFallbackName;
    if (!m_document.Layers().empty())
    {
        const size_t layerIndex = static_cast<size_t>(
            std::clamp(m_document.ActiveLayer(), 0,
                       static_cast<int>(m_document.Layers().size()) - 1));
        layerName = m_document.Layers()[layerIndex].name;
    }

    const RuntimeTextContext context{
        m_state,
        m_document,
        m_brush,
        m_stabilizerLevel,
        kMinBrushRadius,
        kMaxBrushRadius,
        m_cursorInCanvas && CanvasContains(m_cursorX, m_cursorY),
        m_cursorX,
        m_cursorY,
        m_view,
        Curve().Busy(),
        Curve().Points().size(),
        Polyline().Busy(),
        Polyline().Points().size(),
        CurrentSelection(),
        SelectedShapeIndex(),
        kMaxCornerRadius,
        kMaxShapeThickness,
        std::move(layerName),
        HasDocument(),
    };
    app::UpdateRuntimeText(context, m_state.runtime);

    // 混合模式跟着当前层走：更新下拉框的显示项。
    if (HasDocument() && !m_document.Layers().empty())
    {
        const size_t layerIndex = static_cast<size_t>(
            std::clamp(m_document.ActiveLayer(), 0,
                       static_cast<int>(m_document.Layers().size()) - 1));
        const int blendIndex = static_cast<int>(m_document.Layers()[layerIndex].blend);
        if (blendIndex >= 0 && blendIndex < paint::kBlendModeCount &&
            m_appUi.blendCombo.Selected() != blendIndex)
        {
            m_appUi.blendCombo.SetSelected(blendIndex);
        }
    }
}



std::vector<ui::MenuEntry> Application::BuildMenuEntries(int openMenu) const
{
    const MenuShortcutFn shortcut = [this](int command) { return ShortcutText(command); };
    switch (openMenu)
    {
    case 0:
        return app::BuildFileMenu(shortcut, BuildRecentFileEntries(),
                                  BuildExportEntries(HasDocument() && !m_exportTask.has_value()),
                                  static_cast<int>(m_documentSessions.size()));
    case 1:
        // 空白工作区没有可撤销的编辑：撤销/重做一并置灰。
        return app::BuildEditMenu(shortcut, HasDocument() && CanUndo(),
                                  HasDocument() && CanRedo());
    case 2:
        return app::BuildImageMenu(shortcut,
                                   HasDocument() && !m_processingTask.has_value(),
                                   HasDocument() && !m_processingTask.has_value() &&
                                       HasSelection(),
                                   HasDocument() && !m_processingTask.has_value() &&
                                       CanImageOutline());
    case 3:
    {
        LayerMenuState state;
        state.hasDocument = HasDocument();
        state.canCut = HasDocument() && CanCutActiveLayer();
        state.canCopy = HasDocument() && CanCopyActiveLayer();
        state.canPaste = HasDocument() && CanPasteLayer();
        state.canDuplicate = HasDocument() && CanDuplicateLayer();
        state.canMergeDown = HasDocument() && CanMergeLayerDown();
        state.canMergeVisible = HasDocument() && CanMergeVisibleLayers();
        state.canFlatten = HasDocument() && CanFlattenImage();
        state.canRasterize = HasDocument() && CanRasterizeActiveLayer();
        state.canOutline = HasDocument() && CanFilterActiveLayer();
        return app::BuildLayerMenu(shortcut, state);
    }
    case 4:
        return app::BuildFilterMenu(shortcut,
                                    HasDocument() && CanFilterActiveLayer());
    case 5:
        return app::BuildSelectionMenu(shortcut, HasSelection(), m_selectionShowOutline,
                                       HasDocument());
    case 6:
    {
        ViewMenuState state;
        state.toolPanel = m_appUi.layoutCtrl.Visible(area::kToolPanel);
        state.propertiesPanel = m_appUi.layoutCtrl.Visible(area::kProperties);
        state.layersPanel = m_appUi.layoutCtrl.Visible(area::kSidePanel);
        state.historyPanel = m_appUi.layoutCtrl.Visible(area::kHistory);
        state.colorPanel = m_appUi.layoutCtrl.Visible(area::kColor);
        state.maximized = m_appUi.layoutCtrl.Maximized() != area::kRoot;
        state.canSplit = m_appUi.layoutCtrl.NextHiddenPanel() != area::kRoot;
        state.darkTheme = m_appUi.themeKind == ui::ThemeKind::Dark;
        state.mirrorX = m_view.mirrorX;
        state.mirrorY = m_view.mirrorY;
        state.showNavigator = m_state.showNavigator;
        state.navigatorDocked = m_navigatorDocked;
        return app::BuildViewMenu(shortcut, state);
    }
    case 7:
        return app::BuildHelpMenu();
    default:
        return {};
    }
}

std::vector<ui::MenuEntry> Application::BuildAreaContextEntries(ui::AreaKey kind) const
{
    AreaContextState state;
    state.canMaximize = area::CanMaximize(kind);
    state.maximized = m_appUi.layoutCtrl.Maximized() == kind;
    state.splitTarget = area::IsPanel(kind) || kind == area::kCanvas;
    state.hasHiddenPanels = m_appUi.layoutCtrl.NextHiddenPanel() != area::kRoot;
    state.toolPanel = m_appUi.layoutCtrl.Visible(area::kToolPanel);
    state.propertiesPanel = m_appUi.layoutCtrl.Visible(area::kProperties);
    state.layersPanel = m_appUi.layoutCtrl.Visible(area::kSidePanel);
    state.historyPanel = m_appUi.layoutCtrl.Visible(area::kHistory);
    state.showNavigator = m_state.showNavigator;
    return app::BuildAreaContextMenu(
        kind, [this](int command) { return ShortcutText(command); }, state);
}

std::vector<ui::MenuEntry> Application::BuildLayerContextEntries() const
{
    // 调用方先把右键所在行设为当前层，所有命令都按当前层解释。
    LayerMenuState state;
    state.hasDocument = HasDocument();
    state.canCut = HasDocument() && CanCutActiveLayer();
    state.canCopy = HasDocument() && CanCopyActiveLayer();
    state.canPaste = HasDocument() && CanPasteLayer();
    state.canDuplicate = HasDocument() && CanDuplicateLayer();
    state.canMergeDown = HasDocument() && CanMergeLayerDown();
    state.canMergeVisible = HasDocument() && CanMergeVisibleLayers();
    state.canFlatten = HasDocument() && CanFlattenImage();
    state.canRasterize = HasDocument() && CanRasterizeActiveLayer();
    state.canOutline = HasDocument() && CanFilterActiveLayer();
    return app::BuildLayerContextMenu(
        [this](int command) { return ShortcutText(command); }, state,
        HasDocument() && m_document.Layers().size() > 1);
}

void Application::OpenAreaContextMenu(int x, int y)
{
    const ui::AreaKey kind = AreaKindAt(x, y);
    if (!area::CanMaximize(kind))
    {
        return;
    }
    m_appUi.contextArea = kind;
    OpenContextMenuEntries(x, y, BuildAreaContextEntries(kind));
}

void Application::OpenContextMenuEntries(int x, int y, std::vector<ui::MenuEntry> entries)
{
    if (!m_windowHost->NativeWindow())
    {
        return;
    }
    CommitLayerRename();
    m_appUi.popups.Open(&m_appUi.contextMenu, [&]
    {
        m_appUi.contextMenu.Open(static_cast<float>(x), static_cast<float>(y), std::move(entries));
    });
}

void Application::CloseContextMenu()
{
    m_appUi.contextMenu.Close();
}

void Application::CloseMenu()
{
    // 菜单栏与右键菜单互斥：任何命令收尾都把两个一起关掉。
    m_appUi.menu.Close();
    m_appUi.contextMenu.Close();
}

void Application::ExecuteMenuCommand(int command, std::wstring tag, ui::KeyModifiers modifiers)
{
    // 命令一开始执行就收起所有瞬态浮层：自绘菜单不像 Win32 的 TrackPopupMenu 那样
    // 同步阻塞到命令返回，所以"点完收起"必须有人做。条目点击已由控件自己 Close()
    // 处理，但键盘、工具栏按钮、对话框按钮这些入口也可能发生在菜单展开期间。
    // 收敛只放在这个唯一入口，业务函数不该知道菜单或下拉是开着还是关着。
    DismissPopups();

    const Command cmd = static_cast<Command>(command);
    if (!HasDocument() && CommandNeedsDocument(cmd))
    {
        return;
    }
    if (ExecuteFileCommand(cmd, tag) || ExecuteImageCommand(cmd) || ExecuteDialogCommand(cmd) ||
        ExecuteEditLayerCommand(cmd) || ExecuteToolCommand(cmd, modifiers) || ExecuteViewCommand(cmd) ||
        ExecuteLayoutCommand(cmd) || ExecuteColorCommand(cmd) || ExecuteAppCommand(cmd))
    {
        return;
    }
    const std::wstring name = CommandName(command);
    SLG_LOG_INFO("menu command: {} ({})", command,
                name.empty() ? std::string("未登记") : core::ToUtf8(name));
}

bool Application::ExecuteFileCommand(Command command, const std::wstring& tag)
{
    // 空白工作区没有文档可写：保存/导出直接忽略，避免产出空白文件。
    if (!HasDocument() &&
        (command == Command::SaveDocument || command == Command::SaveDocumentAs ||
         command == Command::SaveAllDocuments || command == Command::ExportDocument))
    {
        return true;
    }
    switch (command)
    {
    case Command::Quit:

        if (m_windowHost->NativeWindow().handle != nullptr)
        {
            m_windowHost->Close();
        }
        return true;

    case Command::CloseDocument:

        RequestCloseDocument(m_activeDocument);
        return true;

    case Command::CloseOtherDocuments:

        CloseOtherDocuments();
        return true;

    case Command::CloseAllDocuments:

        CloseAllDocuments();
        return true;

    case Command::NextDocument:

        CycleDocument(1);
        return true;

    case Command::PreviousDocument:

        CycleDocument(-1);
        return true;

    case Command::OpenDocument:

        RequestOpenDocument();
        return true;

    case Command::SaveDocument:

        SaveDocumentFile();
        return true;

    case Command::SaveDocumentAs:

        SaveDocumentAs();
        return true;

    case Command::SaveAllDocuments:

        SaveAllDocuments();
        return true;

    case Command::ExportDocument:

        ExportImageFile(tag);
        return true;

    case Command::OpenRecent:

        RequestOpenRecent(tag);
        return true;

    case Command::NewDocument:

        RequestNewDocument();
        return true;

    default:
        return false;
    }
}

bool Application::ExecuteImageCommand(Command command)
{
    switch (command)
    {
    case Command::ImageSize:

        ShowImageSizeDialog();
        return true;

    case Command::CanvasSize:

        ShowCanvasSizeDialog();
        return true;

    case Command::ImageBackgroundColor:

        ShowBackgroundColorDialog();
        return true;

    case Command::ImageOutline:

        ShowImageOutlineDialog();
        return true;

    case Command::ImageCropToSelection:

        CropDocumentToSelection();
        return true;

    case Command::ImageCropToContent:

        CropDocumentToContent();
        return true;

    case Command::RotateDocumentClockwise:

        RotateDocument(true);
        return true;

    case Command::RotateDocumentCounterClockwise:

        RotateDocument(false);
        return true;

    case Command::RotateDocument180:

        RotateDocument180();
        return true;

    case Command::FlipDocumentHorizontal:

        FlipDocument(true);
        return true;

    case Command::FlipDocumentVertical:

        FlipDocument(false);
        return true;

    case Command::FilterBrightnessContrast:

        ShowBrightnessContrastDialog();
        return true;

    case Command::FilterHueSaturation:

        ShowHueSaturationDialog();
        return true;

    case Command::FilterInvert:

        InvertActiveLayer();
        return true;

    case Command::FilterGaussianBlur:

        ShowGaussianBlurDialog();
        return true;

    case Command::SelectionSelectAll:

        SelectAllPixels();
        return true;

    case Command::SelectionDeselect:

        DeselectSelection();
        return true;

    case Command::SelectionInvert:

        InvertSelection();
        return true;

    case Command::SelectionToggleOutline:

        ToggleSelectionOutline();
        return true;

    default:
        return false;
    }
}

bool Application::ExecuteDialogCommand(Command command)
{
    switch (command)
    {
    case Command::DialogConfirm:
        if (m_appUi.pending.dialog == PendingDialog::UnsavedChanges)
        {
            // 先复制待执行操作：CloseDialog 会清空确认框状态。
            const PendingDocumentAction action = m_appUi.pending.action;
            const std::wstring path = m_appUi.pending.path;
            if (!SaveDocumentFile())
            {
                // 保存被取消或失败：保留确认框，让用户还能改选「不保存」。
                return true;
            }
            CloseDialog();
            ExecuteDocumentAction(action, path);
            return true;
        }
        if (m_appUi.pending.dialog == PendingDialog::RecoverDocument)
        {
            std::wstring error;
            if (!RestoreRecoveryDocument(error))
            {
                ShowFileError(L"无法恢复文档：\n" + error);
                return true;
            }
            CloseDialog();
            return true;
        }
        NormalizeDialogFields();
        if (m_appUi.newDoc.open && !CreateNewDocument())
        {
            // 参数不合法或资源创建失败：保留对话框并显示原因，原文档不受影响。
            return true;
        }
        if (m_appUi.imageSize.open && !ApplyImageSizeDialog())
        {
            return true;
        }
        if (m_appUi.canvasSize.open && !ApplyCanvasSizeDialog())
        {
            return true;
        }
        if (m_appUi.background.open && !ApplyBackgroundColorDialog())
        {
            return true;
        }
        if (m_appUi.filter.IsOpen() && !ApplyFilterDialog())
        {
            // 滤镜执行失败时保留对话框，参数与原因都还在。
            return true;
        }
        if (m_appUi.settings.open)
        {
            ApplySettingsDialog();
        }
        SLG_LOG_INFO("dialog confirmed");
        CloseDialog();
        return true;

    case Command::DialogDiscard:
        if (m_appUi.pending.dialog == PendingDialog::UnsavedChanges)
        {
            const PendingDocumentAction action = m_appUi.pending.action;
            const std::wstring path = m_appUi.pending.path;
            if (action == PendingDocumentAction::CloseWindow)
            {
                m_closeDiscardedGenerations.insert(m_documentGeneration);
            }
            CloseDialog();
            ExecuteDocumentAction(action, std::move(path));
            return true;
        }
        if (m_appUi.pending.dialog == PendingDialog::RecoverDocument)
        {
            // 用户明确丢弃：删掉恢复文件，下次启动不再询问。
            DiscardRecoveryFile();
        }
        CloseDialog();
        return true;

    case Command::DialogCancel:
    {
        const bool cancelBatch =
            m_appUi.pending.dialog == PendingDialog::UnsavedChanges &&
            m_appUi.pending.action == PendingDocumentAction::CloseDocument;
        CloseDialog();
        if (cancelBatch)
        {
            // 取消批量关闭：不再接着关闭剩余标签。
            CancelCloseBatch();
        }
        return true;
    }

    default:
        return false;
    }
}

bool Application::ExecuteEditLayerCommand(Command command)
{
    switch (command)
    {
    case Command::Undo:
        Undo();

        return true;

    case Command::Redo:
        Redo();

        return true;

    case Command::Cut:
        CutActiveLayer();

        return true;

    case Command::Copy:
        CopyActiveLayer();

        return true;

    case Command::Paste:
        PasteLayer();

        return true;

    case Command::LayerNewGroup:
        CreateLayerGroup();

        return true;

    case Command::LayerNewVector:
        AddVectorLayer();

        return true;

    case Command::LayerRasterize:
        RasterizeActiveLayer();

        return true;

    case Command::LayerOutline:
        ShowOutlineDialog();

        return true;

    case Command::LayerDuplicate:
        DuplicateLayer();

        return true;

    case Command::LayerMergeDown:
        MergeLayerDown();

        return true;

    case Command::LayerMergeVisible:
        MergeVisibleLayers();

        return true;

    case Command::LayerFlatten:
        FlattenImage();

        return true;

    case Command::LayerRemove:
        RemoveActiveLayer();

        return true;

    case Command::LayerRename:
        BeginLayerRename(m_document.ActiveLayer());

        return true;

    default:
        return false;
    }
}

bool Application::ExecuteToolCommand(Command command, ui::KeyModifiers modifiers)
{
    // 工具命令连续排列：落在区间内就按偏移选工具，不再逐个枚举。
    const int toolIndex = static_cast<int>(command) - static_cast<int>(Command::ToolBrush);
    if (toolIndex >= 0 && toolIndex < app::kToolCount)
    {
        SelectTool(toolIndex);

        return true;
    }

    switch (command)
    {
    case Command::BrushSizeDecrease:
        StepBrushSize(modifiers.shift ? 1.0f / kBrushStepFine
                                                            : 1.0f / kBrushStepCoarse);

        return true;

    case Command::BrushSizeIncrease:
        StepBrushSize(modifiers.shift ? kBrushStepFine : kBrushStepCoarse);

        return true;

    default:
        return false;
    }
}

bool Application::ExecuteViewCommand(Command command)
{
    switch (command)
    {
    case Command::ToggleGrid:
        ToggleGrid();

        return true;

    case Command::ViewPixelGrid:
        TogglePixelGrid();

        return true;

    case Command::PixelGridThreshold4:
        SetPixelGridThreshold(4);

        return true;

    case Command::PixelGridThreshold8:
        SetPixelGridThreshold(8);

        return true;

    case Command::PixelGridThreshold12:
        SetPixelGridThreshold(12);

        return true;

    case Command::PixelGridThreshold16:
        SetPixelGridThreshold(16);

        return true;

    case Command::ToggleCanvasFollowPanel:
        ToggleCanvasFollowPanel();

        return true;

    case Command::ZoomIn:
        ZoomCanvas(static_cast<int>(m_canvasBounds.left + m_canvasBounds.Width() * 0.5f),
                   static_cast<int>(m_canvasBounds.top + m_canvasBounds.Height() * 0.5f),
                   1.25f);

        return true;

    case Command::ZoomOut:
        ZoomCanvas(static_cast<int>(m_canvasBounds.left + m_canvasBounds.Width() * 0.5f),
                   static_cast<int>(m_canvasBounds.top + m_canvasBounds.Height() * 0.5f),
                   1.0f / 1.25f);

        return true;

    case Command::FitView:
        if (!m_canvasBounds.IsEmpty())
        {
            FitCanvasView(m_canvasBounds);
            // 适应窗口本身就要求“跟着视口走”，恢复自动适配。
            m_viewAutoFit = true;
            m_state.zoom = m_view.zoom;
            Invalidate();
        }

        return true;

    case Command::ActualSize:
        if (!m_canvasBounds.IsEmpty())
        {
            m_view.zoom = 1.0f;
            m_view.offsetX = m_canvasBounds.left + m_canvasBounds.Width() * 0.5f -
                             m_view.RotatedWidth(m_document.Width(), m_document.Height()) * 0.5f;
            m_view.offsetY = m_canvasBounds.top + m_canvasBounds.Height() * 0.5f -
                             m_view.RotatedHeight(m_document.Width(), m_document.Height()) * 0.5f;
            m_view.ClampTo(m_canvasBounds, m_document.Width(), m_document.Height(), 48.0f * m_uiHost.DpiScale());
            m_viewAutoFit = false;
            m_state.zoom = m_view.zoom;
            Invalidate();
        }

        return true;

    case Command::RotateViewClockwise:
        SetCanvasTransform(m_view.quarterTurns + 1, m_view.mirrorX, m_view.mirrorY);

        return true;

    case Command::RotateViewCounterClockwise:
        SetCanvasTransform(m_view.quarterTurns - 1, m_view.mirrorX, m_view.mirrorY);

        return true;

    case Command::MirrorViewHorizontal:
        SetCanvasTransform(m_view.quarterTurns, !m_view.mirrorX, m_view.mirrorY);

        return true;

    case Command::MirrorViewVertical:
        SetCanvasTransform(m_view.quarterTurns, m_view.mirrorX, !m_view.mirrorY);

        return true;

    case Command::ResetViewTransform:
        SetCanvasTransform(0, false, false);

        return true;

    case Command::ToggleNavigator:
        if (m_navigatorDocked)
        {
            // 停靠形态跟随布局树显隐，位置由布局记住。
            TogglePanelVisible(area::kNavigator);
        }
        else
        {
            m_state.showNavigator = !m_state.showNavigator;
            m_appUi.navigatorPanel->CancelPointer();
            SaveWorkspace();
            Invalidate();
        }

        return true;

    case Command::DockNavigator:
        if (m_appUi.layoutCtrl.Visible(area::kNavigator))
        {
            FloatNavigator();
        }
        else
        {
            DockNavigator();
        }

        return true;

    default:
        return false;
    }
}

bool Application::ExecuteLayoutCommand(Command command)
{
    switch (command)
    {
    case Command::ToggleMaximizeArea:
    {
        // 右键目标区域在弹出菜单时记录；命令由菜单控件在执行前收起弹层，
        // 这里直接沿用记下的区域即可。
        const ui::AreaKey context = m_appUi.contextArea;
        ToggleAreaMaximizedFromInput(context);
        return true;
    }

    case Command::ResetLayout:

        ResetLayout();
        return true;

    case Command::ThemeDark:
        SetTheme(ui::ThemeKind::Dark, true);

        return true;

    case Command::ThemeLight:
        SetTheme(ui::ThemeKind::Light, true);

        return true;

    case Command::TogglePanelTools:

        TogglePanelVisible(area::kToolPanel);
        return true;

    case Command::TogglePanelProperties:

        TogglePanelVisible(area::kProperties);
        return true;

    case Command::TogglePanelLayers:

        TogglePanelVisible(area::kSidePanel);
        return true;

    case Command::TogglePanelHistory:

        TogglePanelVisible(area::kHistory);
        return true;

    case Command::TogglePanelColor:

        TogglePanelVisible(area::kColor);
        return true;

    case Command::SplitAreaLeftRight:
    case Command::SplitAreaTopBottom:
    {
        // 与最大化一致：区域由右键弹出时记录，弹层已由菜单控件收起。
        const ui::AreaKey context = m_appUi.contextArea;
        SplitArea(ResolveActionArea(context),
                  command == Command::SplitAreaLeftRight ? ui::SplitAxis::Horizontal
                                                         : ui::SplitAxis::Vertical);
        return true;
    }

    default:
        return false;
    }
}

bool Application::ExecuteColorCommand(Command command)
{
    switch (command)
    {
    case Command::SwapColors:
        SwapColors();

        return true;

    case Command::ResetColors:
        ResetColors();

        return true;

    case Command::ColorPickerAtCursor:
        ToggleQuickColorPicker();

        return true;

    default:
        return false;
    }
}

bool Application::ExecuteAppCommand(Command command)
{
    switch (command)
    {
    case Command::About:

        ShowAboutDialog();
        return true;

    case Command::SettingsDialog:

        ShowSettingsDialog();
        return true;

    case Command::CommandPalette:

        ToggleCommandPalette();
        return true;

    case Command::KeymapSettings:

        ToggleKeymapPanel();
        return true;

    default:
        return false;
    }
}

void Application::DrawPopups()
{
    if (!m_windowHost->NativeWindow())
    {
        return;
    }
    m_appUi.popups.Draw({ m_uiHost.Renderer(), m_uiHost.Text(), m_uiHost.ThemeRef(), *m_uiHost.Widgets().State(), m_uiHost.DpiScale() });
}

void Application::OpenCommandPalette()
{
    if (!m_windowHost->NativeWindow())
    {
        return;
    }
    CommitLayerRename();
    CancelImeComposition();
    ResetTooltip();

    m_appUi.popups.Open(&m_appUi.palette, [&]
    {
        m_appUi.palette.Open(m_uiHost.DpiScale(), m_uiHost.ThemeRef(), m_uiHost.Text(), m_windowHost->ClientBounds());
    });
    StartCaretBlink();
    SLG_LOG_INFO("command palette opened ({} commands)", m_appUi.palette.RowCount());
}

void Application::CloseCommandPalette()
{
    m_appUi.palette.Close();
}

void Application::ToggleCommandPalette()
{
    if (m_appUi.palette.IsOpen())
    {
        CloseCommandPalette();
    }
    else
    {
        OpenCommandPalette();
    }
}

std::vector<ui::CommandPaletteItem> Application::SearchCommandPalette(std::wstring_view query) const
{
    std::vector<ui::CommandPaletteItem> items;
    const auto append = [&items, this](const CommandInfo& info)
    {
        items.push_back({ static_cast<int>(info.id), info.name,
                          m_commands.Label(static_cast<int>(info.id)), info.category });
    };
    if (query.empty())
    {
        // 空查询按注册顺序展示，天然按“文件/编辑/视图/工具”分组。
        for (const CommandInfo& info : m_commands.All())
        {
            if (info.id == Command::DialogConfirm || info.id == Command::DialogCancel ||
                info.id == Command::CommandPalette)
            {
                continue;
            }
            append(info);
        }
    }
    else
    {
        for (const CommandInfo* info : m_commands.Search(query))
        {
            append(*info);
        }
    }
    return items;
}

void Application::ExecutePaletteCommand(int command)
{
    const CommandInfo* info = m_commands.Find(command);
    if (info == nullptr)
    {
        return;
    }
    SLG_LOG_INFO("command palette run: {}", core::ToUtf8(info->key));
    ExecuteMenuCommand(command);
}

std::vector<ui::KeymapRow> Application::SearchKeymapRows(std::wstring_view query) const
{
    std::vector<ui::KeymapRow> rows;
    const auto append = [&rows](const CommandInfo& info)
    {
        if (info.id == Command::DialogConfirm || info.id == Command::DialogCancel ||
            info.id == Command::CommandPalette)
        {
            return;
        }
        std::wstring shortcuts;
        for (const ui::KeyChord& chord : info.chords)
        {
            const std::wstring label = ui::FormatChord(chord);
            if (label.empty())
            {
                continue;
            }
            if (!shortcuts.empty())
            {
                shortcuts += L" / ";
            }
            shortcuts += label;
        }
        rows.push_back({ static_cast<int>(info.id), info.name, shortcuts,
                         JoinChords(info.chords) != JoinChords(info.defaults) });
    };
    if (query.empty())
    {
        for (const CommandInfo& info : m_commands.All())
        {
            append(info);
        }
    }
    else
    {
        for (const CommandInfo* info : m_commands.Search(query))
        {
            append(*info);
        }
    }
    return rows;
}

ui::KeymapEditResult Application::ApplyKeymapChord(int command, const ui::KeyChord& chord)
{
    const CommandInfo* info = m_commands.Find(command);
    if (info == nullptr)
    {
        return { false, true, L"命令不存在" };
    }
    if (IsMenuMnemonicChord(chord))
    {
        return { false, true, ui::FormatChord(chord) + L" 是菜单助记键，请换一个键" };
    }

    std::vector<ui::KeyChord> chords;
    chords.push_back(chord);
    for (const ui::KeyChord& existing : info->chords)
    {
        if (!existing.Bound())
        {
            chords.push_back(existing);
        }
    }
    const Command conflict = m_commands.Rebind(command, std::move(chords));
    if (conflict != Command::None)
    {
        const CommandInfo* other = m_commands.Find(static_cast<int>(conflict));
        const std::wstring owner = other != nullptr ? other->name : std::wstring(L"其它命令");
        return { false, true,
                 std::format(L"「{}」已占用 {}，请按其它键", owner, ui::FormatChord(chord)) };
    }
    return { true, false, std::format(L"已改为 {}", ui::FormatChord(chord)) };
}

ui::KeymapEditResult Application::ClearKeymapBinding(int command)
{
    const CommandInfo* info = m_commands.Find(command);
    if (info == nullptr)
    {
        return { false, true, L"命令不存在" };
    }
    std::vector<ui::KeyChord> chords;
    for (const ui::KeyChord& existing : info->chords)
    {
        if (!existing.Bound())
        {
            chords.push_back(existing);
        }
    }
    if (chords.size() == info->chords.size())
    {
        return { false, false, L"该命令没有可清除的绑定" };
    }
    m_commands.Rebind(command, std::move(chords));
    return { true, false, std::format(L"已清除「{}」的绑定", info->name) };
}

ui::KeymapEditResult Application::ResetKeymapBinding(int command)
{
    const CommandInfo* info = m_commands.Find(command);
    if (info == nullptr)
    {
        return { false, true, L"命令不存在" };
    }
    m_commands.ResetToDefaults(command);
    return { true, false, std::format(L"「{}」已恢复默认", info->name) };
}

ui::KeymapEditResult Application::ResetAllKeymapBindings()
{
    m_commands.ResetAllToDefaults();
    return { true, false, L"已全部恢复默认" };
}

bool Application::IsKeymapToggleChord(const ui::KeyChord& chord) const
{
    const CommandInfo* toggle = m_commands.Find(static_cast<int>(Command::KeymapSettings));
    if (toggle == nullptr)
    {
        return false;
    }
    for (const ui::KeyChord& bound : toggle->chords)
    {
        if (bound.Bound() && ui::SameChord(bound, chord))
        {
            return true;
        }
    }
    return false;
}

void Application::SyncKeymapViewport()
{
    if (!m_windowHost->NativeWindow())
    {
        return;
    }
    const gfx::Rect client = m_windowHost->ClientBounds();
    m_appUi.keymap.SetViewport(static_cast<int>(std::max(client.Width(), 0.0f)),
                         static_cast<int>(std::max(client.Height(), 0.0f)), m_uiHost.DpiScale());
}

void Application::OpenKeymapPanel()
{
    if (!m_windowHost->NativeWindow())
    {
        return;
    }
    CommitLayerRename();
    CancelImeComposition();
    ResetTooltip();

    SyncKeymapViewport();
    m_appUi.popups.Open(&m_appUi.keymap, [&] { m_appUi.keymap.Open(m_uiHost.ThemeRef(), m_uiHost.Text()); });
    StartCaretBlink();
    SLG_LOG_INFO("keymap panel opened ({} commands)", m_appUi.keymap.RowCount());
    Invalidate();
}

void Application::CloseKeymapPanel()
{
    if (!m_appUi.keymap.IsOpen())
    {
        return;
    }
    CancelImeComposition();
    m_appUi.keymap.Close();
    StopCaretBlink();
    Invalidate();
}

void Application::ToggleKeymapPanel()
{
    if (m_appUi.keymap.IsOpen())
    {
        CloseKeymapPanel();
    }
    else
    {
        OpenKeymapPanel();
    }
}

void Application::AfterKeymapInput()
{
    if (!m_appUi.keymap.IsOpen())
    {
        StopCaretBlink();
    }
    Invalidate();
}

void Application::OpenCombo()
{
    if (!m_windowHost->NativeWindow() || m_appUi.root == nullptr || m_appUi.blendCombo.IsOpen())
    {
        return;
    }
    CommitLayerRename();

    gfx::Rect row{};
    if (!m_appUi.root->FindWidget(app::widget::kComboBlend, &row))
    {
        return;
    }
    const float scroll = m_appUi.propertiesPanel->Scroll().Offset();
    row.top -= scroll;
    row.bottom -= scroll;

    const gfx::Rect windowBounds = m_windowHost->ClientBounds();
    const gfx::Rect control = ui::layout::ComboControl(row, m_uiHost.DpiScale());

    m_appUi.popups.Open(&m_appUi.blendCombo, [&]
    {
        m_appUi.blendCombo.Open(control, m_uiHost.DpiScale(), m_uiHost.ThemeRef(), m_uiHost.Text(), windowBounds);
    });
    ResetTooltip();
    Invalidate();
}

void Application::CloseCombo()
{
    m_appUi.blendCombo.Close();
}

void Application::OpenColorPicker()
{
    if (!m_windowHost->NativeWindow() || m_appUi.root == nullptr || m_appUi.colorPicker.IsOpen())
    {
        return;
    }
    CommitLayerRename();

    gfx::Rect row{};
    if (!m_appUi.root->FindWidget(m_appUi.colorPickAnchor, &row))
    {
        return;
    }
    const float scroll = m_appUi.propertiesPanel->Scroll().Offset();
    row.top -= scroll;
    row.bottom -= scroll;

    const gfx::Rect windowBounds = m_windowHost->ClientBounds();

    ResetTooltip();
    m_appUi.colorPicker.SetColor(TargetColor());
    m_appUi.popups.Open(&m_appUi.colorPicker, [&] { m_appUi.colorPicker.Open(row, m_uiHost.DpiScale(), windowBounds); });
    m_uiHost.Widgets().SetFocused(m_appUi.colorPickAnchor);
    Invalidate();
}

void Application::CloseColorPicker()
{
    m_appUi.newDoc.colorPick = false;
    m_appUi.background.colorPick = false;
    m_appUi.filter.outlineColorPick = false;
    m_appUi.quickColorPick = false;
    if (!m_appUi.colorPicker.IsOpen())
    {
        return;
    }
    m_appUi.colorPicker.Close();
    Invalidate();
}

void Application::ToggleQuickColorPicker()
{
    // 取色器已经开着时，C 只负责收起：不进二次嵌套，也不会在拖拽中途换锚点。
    if (m_appUi.colorPicker.IsOpen())
    {
        CloseColorPicker();
        return;
    }
    // 正在落笔/拉渐变/拉选区时不抢按键，否则弹层会和进行中的手势互相打架。
    if (!m_windowHost->NativeWindow() || ToolSessionActive(ToolSession::Stroke) || Gradient().Busy() ||
        ToolSessionActive(ToolSession::Selection))
    {
        return;
    }

    const gfx::Point cursor = m_windowHost->CursorPosition();
    const gfx::Rect client = m_windowHost->ClientBounds();
    const float x = std::clamp(static_cast<float>(cursor.x), client.left, client.right);
    const float y = std::clamp(static_cast<float>(cursor.y), client.top, client.bottom);
    OpenQuickColorPickerAt(x, y);
}

void Application::OpenQuickColorPickerAt(float x, float y)
{
    if (!m_windowHost->NativeWindow() || m_appUi.root == nullptr)
    {
        return;
    }
    CommitLayerRename();

    const gfx::Rect windowBounds = m_windowHost->ClientBounds();

    ResetTooltip();
    // 快捷键取色永远改前景色：背景槽只参与交换，不在这里被“选中”。
    m_state.secondaryColorTarget = false;
    m_appUi.colorPicker.SetColor(m_state.brushColor);
    const gfx::Rect point{ x, y, x, y };
    m_appUi.popups.Open(&m_appUi.colorPicker, [&]
    {
        m_appUi.colorPicker.Open(point, m_uiHost.DpiScale(), windowBounds, ui::ColorPicker::Anchor::Cursor);
    });
    m_appUi.quickColorPick = true;
    m_appUi.quickColorPickX = x;
    m_appUi.quickColorPickY = y;
    SLG_LOG_INFO("color picker at cursor ({:.0f}, {:.0f})", static_cast<double>(x),
                static_cast<double>(y));
    Invalidate();
}

void Application::EndColorPickerPointer()
{
    if (!m_appUi.colorPicker.IsDragging())
    {
        return;
    }
    m_appUi.colorPicker.OnPointerUp();
    if (m_windowHost->HasCapture())
    {
        m_windowHost->Capture(false);
    }
    // 指针处取色是一次性动作：松手就是选完了，直接收起弹层回到画布。
    if (m_appUi.quickColorPick)
    {
        m_appUi.quickColorPick = false;
        m_appUi.colorPicker.Close();
    }
    Invalidate();
}

bool Application::HandleColorPickerKey(const ui::KeyInput& in)
{
    if (!m_appUi.colorPicker.IsOpen())
    {
        return false;
    }
    const unsigned key = in.key;
    const bool shift = in.shift;
    switch (key)
    {
    case ui::key::Escape:
    case ui::key::Enter:
    case ui::key::Space:
        CloseColorPicker();
        return true;
    case 'C':
        // 再按一次 C 收起：弹层开着时按键先到这里，不会重复打开一份新的。
        CloseColorPicker();
        return true;
    case ui::key::Tab:
        m_appUi.colorPicker.FocusRegion(m_appUi.colorPicker.NextRegion(shift ? -1 : 1));
        Invalidate();
        return true;
    case ui::key::Left:
    case ui::key::Right:
    case ui::key::Up:
    case ui::key::Down:
    {
        const float step = shift ? 0.05f : 0.01f;
        const float dx = key == ui::key::Left ? -step : (key == ui::key::Right ? step : 0.0f);
        const float dy = key == ui::key::Up ? -step : (key == ui::key::Down ? step : 0.0f);
        if (m_appUi.colorPicker.Nudge(m_appUi.colorPicker.FocusedRegion(), dx, dy))
        {
            ApplyColorToBrush();
        }
        return true;
    }
    default:
        return true;
    }
}

bool Application::HasTransientPopup() const
{
    return m_appUi.popups.HasTransient();
}

void Application::DismissPopups()
{
    m_appUi.popups.Dismiss();
}

void Application::RelayoutPopups()
{
    if (!m_windowHost->NativeWindow())
    {
        return;
    }
    RelayoutPopups(m_windowHost->ClientBounds());
}

void Application::RelayoutPopups(const gfx::Rect& windowBounds)
{
    if (windowBounds.IsEmpty() || m_appUi.root == nullptr)
    {
        return;
    }
    m_appUi.popups.Relayout(windowBounds);
    Invalidate();
}

void Application::RelayoutColorPicker(const gfx::Rect& windowBounds)
{
    if (!m_appUi.colorPicker.IsOpen())
    {
        return;
    }
    if (m_appUi.quickColorPick)
    {
        const auto focused = m_appUi.colorPicker.FocusedRegion();
        const gfx::Color color = m_appUi.colorPicker.Color();
        const gfx::Rect point{ m_appUi.quickColorPickX, m_appUi.quickColorPickY, m_appUi.quickColorPickX,
                               m_appUi.quickColorPickY };
        m_appUi.colorPicker.Open(point, m_uiHost.DpiScale(), windowBounds, ui::ColorPicker::Anchor::Cursor);
        m_appUi.colorPicker.SetColor(color);
        m_appUi.colorPicker.FocusRegion(focused);
        return;
    }

    gfx::Rect row{};
    if (!m_appUi.root->FindWidget(m_appUi.colorPickAnchor, &row))
    {
        CloseColorPicker();
        return;
    }
    const float scroll = m_appUi.propertiesPanel->Scroll().Offset();
    row.top -= scroll;
    row.bottom -= scroll;
    const auto focused = m_appUi.colorPicker.FocusedRegion();
    const gfx::Color color = m_appUi.colorPicker.Color();
    m_appUi.colorPicker.Open(row, m_uiHost.DpiScale(), windowBounds);
    m_appUi.colorPicker.SetColor(color);
    m_appUi.colorPicker.FocusRegion(focused);
}

bool Application::BeginColorPickerPointer(int x, int y)
{
    const ui::PointerInput in{ static_cast<float>(x), static_cast<float>(y), false };
    if (!m_appUi.colorPicker.OnPointerDown(in))
    {
        return false;
    }
    // 弹层的拖动状态在弹层自己那儿，宿主只负责把后续消息留在本窗口。
    m_windowHost->Capture(true);
    ApplyColorToBrush();
    return true;
}

void Application::UpdateColorPickerPointer(int x, int y)
{
    const ui::PointerInput in{ static_cast<float>(x), static_cast<float>(y), false };
    if (m_appUi.colorPicker.OnPointerMove(in))
    {
        ApplyColorToBrush();
    }
}

void Application::CancelColorPickerPointer()
{
    m_appUi.colorPicker.OnPointerCancel();
}

gfx::Color Application::TargetColor() const noexcept
{
    return m_state.secondaryColorTarget ? m_state.secondaryColor : m_state.brushColor;
}

void Application::SetTargetColor(const gfx::Color& color)
{
    if (m_state.secondaryColorTarget)
    {
        m_state.secondaryColor = color;
    }
    else
    {
        m_state.brushColor = color;
        // 来源是 RGBA：HSV 记忆值跟着重算，面板指示点才不会停在上一个颜色上。
        m_state.SyncColorHsvFromRgb();
        ApplyBrushSettings();
    }
    Invalidate();
}

void Application::SwapColors()
{
    std::swap(m_state.brushColor, m_state.secondaryColor);
    m_state.SyncColorHsvFromRgb();
    ApplyBrushSettings();
    if (m_appUi.colorPicker.IsOpen() && !m_appUi.newDoc.colorPick &&
        !m_appUi.background.colorPick)
    {
        m_appUi.colorPicker.SetColor(TargetColor());
    }
    SLG_LOG_INFO("colors swapped");
    Invalidate();
}

void Application::ResetColors()
{
    m_state.brushColor = { 0.0f, 0.0f, 0.0f, 1.0f };
    m_state.secondaryColor = { 1.0f, 1.0f, 1.0f, 1.0f };
    m_state.SyncColorHsvFromRgb();
    ApplyBrushSettings();
    if (m_appUi.colorPicker.IsOpen() && !m_appUi.newDoc.colorPick &&
        !m_appUi.background.colorPick)
    {
        m_appUi.colorPicker.SetColor(TargetColor());
    }
    SLG_LOG_INFO("colors reset to black/white");
    Invalidate();
}

void Application::AddPaletteColor()
{
    const gfx::Color color = TargetColor();
    const auto duplicate = std::find_if(
        m_state.swatches.begin(), m_state.swatches.end(),
        [&color](const gfx::Color& existing) { return SameColor(existing, color); });
    if (duplicate != m_state.swatches.end())
    {
        SLG_LOG_INFO("palette color already stored");
        return;
    }
    // 新色块追加到末尾；满了就挤掉最前面最旧的一格。
    if (static_cast<int>(m_state.swatches.size()) >= ui::kPaletteCapacity)
    {
        m_state.swatches.erase(m_state.swatches.begin());
    }
    m_state.swatches.push_back(color);
    SLG_LOG_INFO("palette color added ({})", m_state.swatches.size());
    SaveWorkspace();
    BuildLayout();
    Invalidate();
}

void Application::ApplyPaletteColor(int index)
{
    if (index < 0 || index >= static_cast<int>(m_state.swatches.size()))
    {
        return;
    }
    const gfx::Color color = m_state.swatches[static_cast<size_t>(index)];
    SetTargetColor(color);
    SLG_LOG_INFO("palette color applied: {:.2f} {:.2f} {:.2f} {:.2f}", color.r, color.g,
                color.b, color.a);
}

void Application::RemovePaletteColor(int index)
{
    if (index < 0 || index >= static_cast<int>(m_state.swatches.size()))
    {
        return;
    }
    m_state.swatches.erase(m_state.swatches.begin() + index);
    SLG_LOG_INFO("palette color removed ({})", m_state.swatches.size());
    SaveWorkspace();
    BuildLayout();
    Invalidate();
}

void Application::ApplyColorToBrush()
{
    if (m_appUi.background.colorPick)
    {
        // 「背景色」对话框里的取色器改的是对话框中的自定义色，不动画笔。
        m_appUi.background.color = m_appUi.colorPicker.Color();
        m_appUi.background.background = kNewDocBackgroundCustom;
        Invalidate();
        return;
    }
    if (m_appUi.newDoc.colorPick)
    {
        // 对话框里的取色器改的是新建画布的背景色，不动画笔。
        m_appUi.newDoc.backgroundColor = m_appUi.colorPicker.Color();
        m_appUi.newDoc.background = kNewDocBackgroundCustom;
        Invalidate();
        return;
    }
    if (m_appUi.filter.outlineColorPick)
    {
        // 描边对话框里的取色器只改描边颜色，不动画笔。
        m_appUi.filter.outlineColor = m_appUi.colorPicker.Color();
        UpdateFilterSummary();
        Invalidate();
        return;
    }
    SetTargetColor(m_appUi.colorPicker.Color());
}

void Application::SelectComboItem(int index)
{
    m_appUi.blendCombo.SetSelected(index);
    const int selected = m_appUi.blendCombo.Selected();
    if (selected >= 0 && selected < paint::kBlendModeCount && !m_document.Layers().empty())
    {
        const size_t activeIndex = static_cast<size_t>(
            std::clamp(m_document.ActiveLayer(), 0, static_cast<int>(m_document.Layers().size()) - 1));
        app::LayerItem& layer = m_document.Layers()[activeIndex];
        const paint::BlendMode blend = static_cast<paint::BlendMode>(selected);
        // 组本身不参与合成，改了也不会有效果；只写普通图层。
        if (!layer.group && layer.blend != blend)
        {
            layer.blend = blend;
            RecordHistory(L"混合模式");
        }
    }
    SLG_LOG_INFO("blend mode: {}", core::ToUtf8(m_appUi.blendCombo.SelectedText()));
    Invalidate();
}


} // namespace app
