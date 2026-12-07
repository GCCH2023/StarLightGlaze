#include "app/Application.h"

#include "app/ApplicationInternal.h"
#include "app/ToolCurve.h"
#include "app/ToolGradient.h"
#include "app/ToolPolyline.h"
#include "app/ToolShape.h"
#include "app/ToolShapeEdit.h"

#include "ui/PropertiesPanel.h"

#include "ui/Control.h"
// 按键从窗口消息进入框架就在这个文件：
// 引一次平台核对表，词表编号与虚拟键码对不上时编不过。
#include "ui/Key.h"
#include <algorithm>

namespace app
{

ui::CursorKind Application::CursorAt(int x, int y) const
{
    // 调直径时鼠标是独占的，可能已经拖到画布外或面板上；光标方向又随拖动变化，
    // 统一给中性的十字，不让面板或分割条的指针把它盖掉。
    if (m_brushSizeDrag)
    {
        return ui::CursorKind::Cross;
    }
    // 画布右键取色按住期间：即便当前是画笔工具，也切到滴管光标。
    if (m_rightSampling && CanvasContains(x, y))
    {
        return ui::CursorKind::Eyedropper;
    }
    if (m_appUi.keymap.IsOpen())
    {
        return m_appUi.keymap.IsOverFilter(static_cast<float>(x), static_cast<float>(y))
                   ? ui::CursorKind::IBeam
                   : ui::CursorKind::Arrow;
    }
    if (m_appUi.palette.IsOpen())
    {
        return m_appUi.palette.IsOverQuery(static_cast<float>(x), static_cast<float>(y))
                   ? ui::CursorKind::IBeam
                   : ui::CursorKind::Arrow;
    }
    if (m_appUi.colorPicker.IsOpen() &&
        m_appUi.colorPicker.Bounds().Contains(static_cast<float>(x), static_cast<float>(y)))
    {
        return m_appUi.colorPicker.CursorAt(static_cast<float>(x), static_cast<float>(y));
    }
    if (m_appUi.dialog.IsOpen())
    {
        const float fx = static_cast<float>(x);
        const float fy = static_cast<float>(y);
        if (m_appUi.dialog.IsChoiceOpen())
        {
            return m_appUi.dialog.HitTestChoiceItem(fx, fy) >= 0 ? ui::CursorKind::Hand
                                                          : ui::CursorKind::Arrow;
        }
        const int row = m_appUi.dialog.HitTestField(fx, fy);
        if (row >= 0)
        {
            const ui::DialogField& field = m_appUi.dialog.Fields()[static_cast<size_t>(row)];
            gfx::Rect trailing{};
            const bool onTrailing = m_appUi.dialog.FieldTrailingBounds(static_cast<size_t>(row),
                                                                  &trailing) &&
                                    trailing.Contains(fx, fy);
            if (!onTrailing && field.edit != nullptr)
            {
                return ui::CursorKind::IBeam;
            }
            if (onTrailing || field.IsChoice())
            {
                return ui::CursorKind::Hand;
            }
        }
        return m_appUi.dialog.HitTestButton(fx, fy) >= 0 ? ui::CursorKind::Hand
                                                   : ui::CursorKind::Arrow;
    }
    if (m_appUi.renameEdit.Contains(static_cast<float>(x), static_cast<float>(y)))
    {
        return ui::CursorKind::IBeam;
    }
    if (m_panning || LayerListDragging() || m_appUi.layoutCtrl.DockDragging())
    {
        return ui::CursorKind::SizeAll;
    }

    const ui::CursorKind splitterCursor =
        m_appUi.layoutCtrl.SplitterSession().CursorAt(static_cast<float>(x), static_cast<float>(y));
    if (splitterCursor != ui::CursorKind::Arrow)
    {
        return splitterCursor;
    }

    const bool overMenu = m_appUi.menu.PointerOverEntry(static_cast<float>(x), static_cast<float>(y)) ||
                          m_appUi.blendCombo.HoveredItem() >= 0;
    if (overMenu)
    {
        return ui::CursorKind::Hand;
    }
    for (const ui::AreaKey kind : kScrollAreas)
    {
        if (m_appUi.root == nullptr)
        {
            break;
        }
        const ui::Area* area = m_appUi.root->FindKey(kind);
        const ui::ScrollablePanel* panel = m_appUi.layoutCtrl.ScrollPanelOf(kind);
        if (area == nullptr || panel == nullptr || !panel->IsScrollable(m_uiHost.Widgets().State()))
        {
            continue;
        }
        const ui::PanelFrame& frame = area->Frame();
        const float fx = static_cast<float>(x);
        const float fy = static_cast<float>(y);
        if (!panel->Scroll().IsDragging() &&
            (frame.track.IsEmpty() || !frame.track.Contains(fx, fy)))
        {
            continue;
        }
        return frame.track.Height() >= frame.track.Width() ? ui::CursorKind::SizeNorthSouth
                                                            : ui::CursorKind::SizeWestEast;
    }
    if (m_appUi.textEditLayer >= 0 &&
        TextEditBounds().Contains(static_cast<float>(x), static_cast<float>(y)))
    {
        return ui::CursorKind::IBeam;
    }
    if (!HasDocument() && CanvasContains(x, y) && WelcomeHoverAt(x, y) != 0)
    {
        // 欢迎页上的入口都是可点的，鼠标移上去给手型而不是画布的十字。
        return ui::CursorKind::Hand;
    }
    // 色轮的饱和度/明度方框是取色区：悬停时用滴管光标，提示这里点下去就是取颜色，
    // 与色板格子、滚轮等普通控件区分开。
    if (m_appUi.colorPanel != nullptr && m_appUi.layoutCtrl.Visible(area::kColor) &&
        m_appUi.colorPanel->IsOverWheelSquare(static_cast<float>(x), static_cast<float>(y)))
    {
        return ui::CursorKind::Eyedropper;
    }
    if (m_uiHost.HitTestAt(x, y) != ui::kNoWidget || NavigatorContains(x, y))
    {
        return ui::CursorKind::Hand;
    }
    if (m_state.activeTool == kToolShapeEdit && CanvasContains(x, y))
    {
        if (ShapeEdit().Dragging())
        {
            return ui::CursorKind::SizeAll;
        }
        float documentX = 0.0f;
        float documentY = 0.0f;
        m_view.ScreenToDocument(static_cast<float>(x), static_cast<float>(y),
                                m_document.Width(), m_document.Height(), documentX, documentY);
        if (ShapeEditHitAt(documentX, documentY))
        {
            return ui::CursorKind::Hand;
        }
    }
    if (CanvasContains(x, y))
    {
        // 画笔/橡皮按住 Alt 是临时取色；取色会话从按下持续到抬笔，
        // 中途即使松开 Alt 也保持滴管，避免取色过程中光标来回跳。
        if ((m_state.activeTool == kToolBrush || m_state.activeTool == kToolEraser ||
             m_state.activeTool == kToolAirbrush) &&
            (m_windowHost->Modifiers().alt || ToolSessionActive(ToolSession::Sampling)))
        {
            return ui::CursorKind::Eyedropper;
        }
        // 工具自己的光标写在工具表里：画笔是窄箭头，吸管是滴管，其余用十字看清坐标。
        return app::CursorForTool(m_state.activeTool);
    }
    return ui::CursorKind::Arrow;
}

// 手势进行中的按键：拖拽、选区、形状拖画、形状编辑、曲线、折线。
// Esc 一律是放弃，此时任何快捷键都不该插进来改写布局或工具。
bool Application::HandleGestureKey(unsigned key)
{
    // 调直径拖到一半按 Esc：回到按下时的直径，与其它拖拽“放弃”的语义一致；
    // 期间其它快捷键一律不理，免得手势途中被改写工具或布局。
    if (m_brushSizeDrag)
    {
        if (key == ui::key::Escape)
        {
            SetBrushRadius(m_brushSizeDragRadius);
            EndBrushSizeDrag();
        }
        return true;
    }

    // 拖拽中按 Esc 放弃：布局、图层顺序、面板尺寸都不改动。
    if ((LayerListPressed() || m_appUi.layoutCtrl.SplitterSession().IsDragging()) && key == ui::key::Escape)
    {
        EndDragSession();
        m_uiHost.Widgets().SetPressed(ui::kNoWidget);
        m_windowHost->Capture(false);
        Invalidate();
        return true;
    }

    // 拖动过程中不响应其它快捷键，避免布局在拖拽途中被改写。
    if (LayerListPressed() || m_appUi.layoutCtrl.SplitterSession().IsDragging())
    {
        return true;
    }

    // 选区拖动中按 Esc 放弃：掩码与历史都不变，只丢掉这一帧预览。
    if (ToolSessionActive(ToolSession::Selection) && key == ui::key::Escape)
    {
        CancelSelectionDrag();
        m_uiHost.Widgets().SetPressed(ui::kNoWidget);
        m_windowHost->Capture(false);
        return true;
    }

    if (ToolSessionActive(ToolSession::Selection))
    {
        return true;
    }

    // 形状拖动中按 Esc 放弃：像素与历史都不变，只丢掉这一帧预览。
    if (Shape().Busy() && key == ui::key::Escape)
    {
        CancelActiveTool();
        m_uiHost.Widgets().SetPressed(ui::kNoWidget);
        m_windowHost->Capture(false);
        return true;
    }

    if (Shape().Busy())
    {
        return true;
    }

    // 形状编辑拖动中按 Esc 放弃：几何与像素都退回按下时的样子。
    if (ShapeEdit().Dragging() && key == ui::key::Escape)
    {
        CancelShapeEdit();
        m_uiHost.Widgets().SetPressed(ui::kNoWidget);
        m_windowHost->Capture(false);
        return true;
    }

    if (ShapeEdit().Dragging())
    {
        return true;
    }

    // 渐变进行中按 Esc 放弃：预览已经把颜色写进图层，靠落笔备份整层贴回。
    if (Gradient().Busy() && key == ui::key::Escape)
    {
        CancelActiveTool();
        m_uiHost.Widgets().SetPressed(ui::kNoWidget);
        m_windowHost->Capture(false);
        return true;
    }

    // 曲线进行中：Esc 放弃整条，Enter 结束并沿曲线落笔。
    if (Curve().Busy() && key == ui::key::Escape)
    {
        CancelActiveTool();
        m_uiHost.Widgets().SetPressed(ui::kNoWidget);
        m_windowHost->Capture(false);
        return true;
    }

    if (Curve().Busy() && key == ui::key::Enter)
    {
        FinishCurveTool();
        m_windowHost->Capture(false);
        return true;
    }

    // 折线进行中：Esc 放弃整条，Enter 结束并只连已放下的顶点。
    if (Polyline().Busy() && key == ui::key::Escape)
    {
        CancelActiveTool();
        m_uiHost.Widgets().SetPressed(ui::kNoWidget);
        m_windowHost->Capture(false);
        return true;
    }

    if (Polyline().Busy() && key == ui::key::Enter)
    {
        FinishPolylineTool(false);
        m_windowHost->Capture(false);
        return true;
    }
    return false;
}

// 文本输入：属性面板与画布文字的编辑键、快捷键表、调色板、取色器、
// 对话框与图层重命名的收尾语义。它们拿到按键后，快捷键层不再参与。
bool Application::HandleTextInputKey(const ui::KeyInput& in)
{
    if (m_appUi.renameEdit.IsActive() && m_appUi.renameEdit.OnKey(in))
    {
        return true;
    }
    const unsigned key = in.key;
    if (m_appUi.palette.IsOpen() && m_appUi.palette.OnKey(in))
    {
        return true;
    }

    // 非对话框场景共用同一套编辑键；没有活动输入框时会自动让行给快捷键层。
    if (!m_appUi.dialog.IsOpen())
    {
        const bool shift = in.shift;
        const bool control = in.control;
        // 快捷键面板的普通键有自身语义（空检索框时 Del 解除绑定），
        // 只把 Ctrl 组合交给统一入口，其余仍由面板处理；改绑捕获期间全部让行。
        const bool keymapPlainKey =
            m_appUi.keymap.IsOpen() && (!control || m_appUi.keymap.IsCapturing());
        if (!keymapPlainKey && HandleTextEditKey(key, shift, control, false))
        {
            if (m_appUi.keymap.IsOpen())
            {
                StartCaretBlink();
                AfterKeymapInput();
            }
            return true;
        }
    }

    // 画布文字编辑优先吃掉按键：回车提交、Esc 取消，其余不再触发工具快捷键。
    if (m_appUi.textEditLayer >= 0)
    {
        switch (key)
        {
        case ui::key::Escape:
            CancelTextEdit();
            return true;
        case ui::key::Enter:
            CommitTextEdit();
            return true;
        case ui::key::Tab:
            CommitTextEdit();
            CycleFocus(in.shift ? -1 : 1);
            return true;
        default:
            return true;
        }
    }

    if (m_appUi.keymap.IsOpen() && m_appUi.keymap.OnKey(in))
    {
        if (m_appUi.keymap.IsOpen())
        {
            StartCaretBlink();
        }
        AfterKeymapInput();
        return true;
    }

    // 取色器无论是属性面板还是新建文档打开的，都在各自宿主之前处理按键。
    if (HandleColorPickerKey(in))
    {
        return true;
    }

    if (m_appUi.dialog.IsOpen())
    {
        return m_appUi.dialog.OnKey(in);
    }

    return false;
}

// 菜单与快捷键：混合模式下拉、菜单弹层与子菜单、F10 菜单栏焦点，
// 最后才是全局快捷键表。弹层打开时快捷键让行。
bool Application::HandleMenuKey(const ui::KeyInput& in)
{
    const unsigned key = in.key;
    if (key == ui::key::F2)
    {
        const int index = LayerIndexFromWidget(m_uiHost.Widgets().Focused());
        if (index >= 0)
        {
            BeginLayerRename(index);
            return true;
        }
    }

    if (m_appUi.blendCombo.IsOpen() && m_appUi.blendCombo.HandleKey(key) != ui::ComboInputResult::Ignore)
    {
        return true;
    }

    // 菜单自己决定认领哪些键：展开时是条目导航、Esc、助记字母，未展开时是
    // Alt/F10 进出焦点与焦点态下的左右换菜单。宿主不必知道菜单处于哪一步。
    if (!m_appUi.blendCombo.IsOpen() && m_appUi.menu.HandleKey(static_cast<unsigned>(key)))
    {
        m_appUi.popups.NotifyOpened(&m_appUi.menu);
        return true;
    }

    if (!m_appUi.menu.IsOpen() && !m_appUi.blendCombo.IsOpen() && HandleShortcut(in))
    {
        return true;
    }
    return false;
}

// 面板控件：焦点循环、滑杆微调、工具条与工具列、图层行导航、
// 形状删除、历史步骤、属性面板翻页与控件激活。只认焦点落在谁身上。
bool Application::HandlePanelWidgetKey(const ui::KeyInput& in)
{
    const unsigned key = in.key;
    if (key == ui::key::Tab)
    {
        const bool backward = in.shift;
        CycleFocus(backward ? -1 : 1);
        return true;
    }

    if (m_uiHost.Widgets().Focused() >= app::widget::kSliderBase &&
        m_uiHost.Widgets().Focused() < app::widget::kSliderBase + app::kSliderCount &&
        ui::IsSliderAdjustKey(static_cast<unsigned>(key)))
    {
        // Shift 进入细调步长，Home/End 直接到两端，方便不用鼠标微调。
        const bool shift = in.shift;
        if (m_uiHost.Widgets().Focused() - app::widget::kSliderBase == app::kSliderSlotSpacing)
        {
            // 间距存的是比例而非滑杆位置：先按位置调整再换算回来，
            // Home/End 才会落在 1% 与 100%，而不是一个会被夹掉的 0%。
            const float position = app::BrushSpacingToPosition(m_state.SpacingSlot());
            m_state.SpacingSlot() = app::BrushSpacingFromPosition(
                ui::AdjustSliderValue(static_cast<unsigned>(key), position, shift));
            ApplyBrushSettings();
            Invalidate();
            return true;
        }
        float* value = nullptr;
        switch (m_uiHost.Widgets().Focused() - app::widget::kSliderBase)
        {
        case 0:
            value = &m_state.brushSize;
            break;
        case 1:
            value = &m_state.brushOpacity;
            break;
        case 2:
            // 硬度按工具分开存：喷枪调的是它自己那份柔边程度。
            value = &m_state.HardnessSlot();
            break;
        case 3:
            value = &m_state.brushPressureSize;
            break;
        case 4:
            value = &m_state.brushPressureOpacity;
            break;
        case 5:
            value = &m_state.brushPressureCurve;
            break;
        case 6:
            value = &m_state.brushStabilizer;
            break;
        case 7:
            value = &m_state.brushTipTexture;
            break;
        case 8:
            value = &m_state.brushPaperTexture;
            break;
        case 9:
            value = &m_state.brushMixing;
            break;
        case 10:
            value = &m_state.brushDilution;
            break;
        case 11:
            value = &m_state.brushColorExtend;
            break;
        case 12:
            value = &m_state.fillTolerance;
            break;
        default:
            value = &m_state.brushStabilizer;
            break;
        }
        *value = ui::AdjustSliderValue(static_cast<unsigned>(key), *value, shift);
        ApplyBrushSettings();
        Invalidate();
        return true;
    }

    if (m_uiHost.Widgets().Focused() == app::widget::kSliderLayerOpacity &&
        ui::IsSliderAdjustKey(static_cast<unsigned>(key)) && !m_document.Layers().empty())
    {
        const bool shift = in.shift;
        const size_t activeIndex = static_cast<size_t>(
            std::clamp(m_document.ActiveLayer(), 0, static_cast<int>(m_document.Layers().size()) - 1));
        app::LayerItem& layer = m_document.Layers()[activeIndex];
        layer.opacity =
            ui::AdjustSliderValue(static_cast<unsigned>(key), layer.opacity, shift);
        RecordHistory(L"图层不透明度");
        Invalidate();
        return true;
    }

    if (m_uiHost.Widgets().Focused() == app::widget::kSliderTextSize &&
        ui::IsSliderAdjustKey(static_cast<unsigned>(key)))
    {
        // 滑杆位置是 0..1，字号要换回像素；改动同样即时重排。
        const bool shift = in.shift;
        const float position = app::TextSizeToPosition(m_state.textSize);
        m_state.textSize = app::TextSizeFromPosition(
            ui::AdjustSliderValue(static_cast<unsigned>(key), position, shift));
        ApplyTextToolSettingsToEdit();
        Invalidate();
        return true;
    }

    if (m_uiHost.Widgets().Focused() >= app::widget::kToolbarBase &&
        m_uiHost.Widgets().Focused() < app::widget::kToolbarBase + m_appUi.toolbarItems.size() &&
        (key == ui::key::Left || key == ui::key::Right))
    {
        MoveToolbarFocus(key == ui::key::Right ? 1 : -1);
        return true;
    }

    if (m_uiHost.Widgets().Focused() >= app::widget::kToolBase &&
        m_uiHost.Widgets().Focused() < app::widget::kToolBase + app::kToolCount &&
        (key == ui::key::Up || key == ui::key::Down))
    {
        MoveToolFocus(key == ui::key::Down ? 1 : -1);
        return true;
    }

    const int rowLayer = LayerIndexFromWidget(m_uiHost.Widgets().Focused());
    const int actionLayer =
        rowLayer >= 0 ? rowLayer : LayerRowActionIndex(m_uiHost.Widgets().Focused());
    if (actionLayer >= 0)
    {
        // Shift 方向键把选区从锚点扩到目标行，其余方向键保持单选。
        // 焦点在行内开关上时，方向键仍按所在行移动，把焦点带回行控件。
        const bool extend = in.shift;
        if (key == ui::key::Up || key == ui::key::Down)
        {
            MoveLayerFocus(key == ui::key::Down ? 1 : -1, extend);
            return true;
        }
        if (key == ui::key::PageUp || key == ui::key::PageDown)
        {
            MoveLayerFocusPage(key == ui::key::PageDown ? 1 : -1, extend);
            return true;
        }
        if (key == ui::key::Home || key == ui::key::End)
        {
            FocusLayerDisplay(key == ui::key::Home
                                  ? 0
                                  : static_cast<int>(VisibleLayerIndices().size()) - 1,
                              extend);
            return true;
        }
        if (rowLayer >= 0 && key == ui::key::Delete)
        {
            RemoveActiveLayer();
            return true;
        }
        if (rowLayer >= 0 && key == ui::key::Enter)
        {
            BeginLayerRename(rowLayer);
            return true;
        }
        if (rowLayer >= 0 && (key == ui::key::Left || key == ui::key::Right))
        {
            if (HandleLayerTreeKey(rowLayer, key == ui::key::Right))
            {
                return true;
            }
        }
    }

    // 形状编辑工具下 Delete 删除选中对象；对话框、检索框与图层行焦点优先。
    if (key == ui::key::Delete && !m_appUi.dialog.IsOpen() && !m_appUi.keymap.IsOpen() &&
        !m_appUi.palette.IsOpen() && ActiveTextField() == nullptr &&
        m_state.activeTool == app::kToolShapeEdit && SelectedShapeIndex() >= 0)
    {
        DeleteSelectedShape();
        return true;
    }

    const int historyStep = HistoryStepFromWidget(m_uiHost.Widgets().Focused());
    if (historyStep >= 0)
    {
        // 显示顺序最新在上：上移即走向更新的一步。
        if (key == ui::key::Up || key == ui::key::Down)
        {
            MoveHistoryFocus(key == ui::key::Up ? -1 : 1, false);
            return true;
        }
        if (key == ui::key::PageUp || key == ui::key::PageDown)
        {
            MoveHistoryFocus(key == ui::key::PageUp ? -1 : 1, true);
            return true;
        }
        if (key == ui::key::Home || key == ui::key::End)
        {
            JumpToHistory(key == ui::key::Home
                              ? static_cast<int>(m_historyCtrl.Size()) - 1
                              : 0);
            return true;
        }
    }

    if (key == ui::key::PageUp || key == ui::key::PageDown)
    {
        // 焦点落在属性面板里时，翻页键整屏滚动面板；列表之外的按键不再往下传。
        const ui::Area* properties =
            m_appUi.root != nullptr ? m_appUi.root->FindKey(area::kProperties) : nullptr;
        gfx::Rect widget;
        if (properties != nullptr && properties->FindWidget(m_uiHost.Widgets().Focused(), &widget))
        {
            m_appUi.layoutCtrl.LayoutPanelScroll(area::kProperties);
            const float page = m_appUi.propertiesPanel->Scroll().Viewport().Height();
            m_appUi.layoutCtrl.ScrollPanelBy(area::kProperties,
                                       (key == ui::key::PageDown ? 1.0f : -1.0f) * page);
            return true;
        }
    }

    if (m_uiHost.Widgets().Focused() == app::widget::kComboBlend &&
        (key == ui::key::Left || key == ui::key::Right || key == ui::key::Up ||
         key == ui::key::Down))
    {
        const int delta = (key == ui::key::Right || key == ui::key::Down) ? 1 : -1;
        SelectComboItem(m_appUi.blendCombo.Selected() + delta);
        return true;
    }

    if (ui::IsControlActivationKey(static_cast<unsigned>(key)) &&
        m_uiHost.Widgets().Focused() != ui::kNoWidget)
    {
        ActivateWidget(m_uiHost.Widgets().Focused(), { in.shift, in.control, in.alt });
        return true;
    }
    return false;
}
} // namespace app
