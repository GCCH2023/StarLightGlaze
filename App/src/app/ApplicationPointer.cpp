#include "app/Application.h"

#include "app/MenuBuilder.h"
#include "app/NavigatorPanel.h"
#include "app/ToolCurve.h"
#include "app/ToolGradient.h"
#include "app/ToolPolyline.h"
#include "app/ToolShape.h"
#include "app/ToolShapeEdit.h"

#include "app/ApplicationInternal.h"

#include "ui/LayoutMetrics.h"
#include "ui/ListPanel.h"
#include "ui/ListView.h"

#include <algorithm>
#include <cmath>

namespace app
{

namespace
{

// Ctrl+Alt 拖动调直径：按下点是圆心，光标到圆心的距离就是新半径，
// 圆规式的一对一手感——屏幕上看到的圆周永远穿过光标，不用猜拖了多少。
// 起手死区按 DIP 计，高分屏上不会因为手一抖就立刻改掉半径。
constexpr float kBrushDragDeadZoneDips = 4.0f;

} // namespace

bool Application::HandlePointerMove(const ui::PointerInput& in)
{
    const int x = static_cast<int>(in.x);
    const int y = static_cast<int>(in.y);
    m_cursorX = x;
    m_cursorY = y;
    if (m_penStrokeActive)
    {
        // 笔触期间忽略指针提升出来的重复鼠标移动。
        return true;
    }

    // 调直径期间独占移动：不落到画笔、面板 hover 或滚轮分支上。
    if (UpdateBrushSizeDrag(x, y))
    {
        return true;
    }

    if (m_appUi.contextMenu.IsOpen())
    {
        m_appUi.popups.PointerMove(in);
        return true;
    }

    if (m_appUi.renameEdit.IsActive())
    {
        m_appUi.popups.PointerMove(in);
        m_uiHost.SetHovered(ui::kNoWidget);
        return true;
    }

    if (UpdateTextSelection(x))
    {
        return true;
    }

    if (m_appUi.popups.PointerMove(in))
    {
        return true;
    }

    if (m_appUi.layoutCtrl.DockActive())
    {
        UpdatePanelDrag(x, y);
        return true;
    }

    if (m_appUi.layoutCtrl.SplitterSession().IsDragging())
    {
        m_appUi.layoutCtrl.SplitterSession().OnPointerMove(in);
        return true;
    }

    if (m_panning)
    {
        m_view.Pan(static_cast<float>(x - m_panOrigin.x),
                   static_cast<float>(y - m_panOrigin.y));
        m_panOrigin = { x, y };
        // 手动平移即接管视图。
        m_viewAutoFit = false;
        Invalidate();
        return true;
    }

    if (m_appUi.navigatorPanel->Busy())
    {
        const NavigatorPanel::Step step = m_appUi.navigatorPanel->PointerMove(
            static_cast<float>(x), static_cast<float>(y), m_canvasBounds, m_uiHost.DpiScale());
        if (step.centerView)
        {
            CenterViewOnNavigator(x, y);
        }
        else if (step.redraw)
        {
            Invalidate();
        }
        return true;
    }

    if (m_appUi.panelInput.Active())
    {
        m_appUi.panelInput.Move(*m_uiHost.Widgets().State(), in.shift, in.x, in.y);
        return true;
    }

    ui::AreaKey scrollArea = area::kSidePanel;
    if (m_appUi.layoutCtrl.FindDraggingScrollPanel(&scrollArea))
    {
        m_appUi.layoutCtrl.UpdatePanelScrollDrag(scrollArea, x, y);
        return true;
    }

    if (LayerListPressed())
    {
        // 未越过阈值时继续往下走，保持按下期间的 hover 与光标行为不变。
        if (UpdateLayerDrag(x, y))
        {
            m_cursorInCanvas = false;
            Invalidate();
            return true;
        }
    }

    if (ToolSessionActive(ToolSession::Sampling))
    {
        // Alt 按住期间拖动就是连续取色，不产生笔迹。
        PickCanvasColorAt(x, y);
        return true;
    }

    if (Gradient().Busy())
    {
        float documentX = 0.0f;
        float documentY = 0.0f;
        m_view.ScreenToDocument(static_cast<float>(x), static_cast<float>(y),
                                m_document.Width(), m_document.Height(), documentX, documentY);
        // 渐变不吃 Shift：拖动方向就是渐变方向，约束留给形状类工具。
        ToolDrag(documentX, documentY, false);
        return true;
    }

    if (Shape().Busy())
    {
        float documentX = 0.0f;
        float documentY = 0.0f;
        m_view.ScreenToDocument(static_cast<float>(x), static_cast<float>(y),
                                m_document.Width(), m_document.Height(), documentX, documentY);
        // Shift 由工具自己吸收：直线吸附 45°，矩形与椭圆变正。
        ToolDrag(documentX, documentY, in.shift);
        return true;
    }

    if (Curve().Busy() && Curve().HandleDragging())
    {
        float documentX = 0.0f;
        float documentY = 0.0f;
        m_view.ScreenToDocument(static_cast<float>(x), static_cast<float>(y),
                                m_document.Width(), m_document.Height(), documentX, documentY);
        ToolDrag(documentX, documentY, in.shift);
        return true;
    }

    if (Polyline().Busy())
    {
        // 未按键时也要更新橡皮筋；不提前返回，面板 hover 继续照常处理。
        float documentX = 0.0f;
        float documentY = 0.0f;
        m_view.ScreenToDocument(static_cast<float>(x), static_cast<float>(y),
                                m_document.Width(), m_document.Height(), documentX, documentY);
        ToolMove(documentX, documentY);
    }

    if (ShapeEdit().Dragging())
    {
        float documentX = 0.0f;
        float documentY = 0.0f;
        m_view.ScreenToDocument(static_cast<float>(x), static_cast<float>(y),
                                m_document.Width(), m_document.Height(), documentX, documentY);
        UpdateShapeEditAt(documentX, documentY, in.shift);
        return true;
    }

    if (ToolSessionActive(ToolSession::Selection))
    {
        UpdateSelectionDrag(x, y);
        return true;
    }

    if (ToolSessionActive(ToolSession::Stroke))
    {
        ContinueStroke(x, y);
        return true;
    }

    if (m_appUi.documentTabs.OnPointerMove(in))
    {
        const ui::WidgetId hover =
            m_appUi.documentTabs.HitTest(in.x, in.y, *m_uiHost.Widgets().State());
        m_cursorInCanvas = false;
        m_uiHost.SetHovered(hover);
        UpdateTooltip(hover);
        return true;
    }

    if (m_appUi.layoutCtrl.SplitterSession().OnPointerMove(in))
    {
        m_cursorInCanvas = false;
        ResetTooltip();
        m_uiHost.SetHovered(ui::kNoWidget);
        return true;
    }

    const bool inCanvas = CanvasContains(x, y);
    if (inCanvas != m_cursorInCanvas)
    {
        m_cursorInCanvas = inCanvas;
        Invalidate();
    }
    else if (inCanvas)
    {
        Invalidate();
    }
    // 空白工作区没有画布可画，鼠标移动只用来更新欢迎页的高亮项。
    if (!HasDocument())
    {
        const int hover = inCanvas ? WelcomeHoverAt(x, y) : 0;
        if (hover != m_welcomeHover)
        {
            m_welcomeHover = hover;
            Invalidate();
        }
    }
    // 其余情况交给框架：命中、悬停与提示由 UiHost 统一处理。
    return false;
}

bool Application::HandlePointerLeave()
{
    if (m_cursorInCanvas)
    {
        m_cursorInCanvas = false;
        Invalidate();
    }
    m_rightSampling = false;
    m_appUi.popups.PointerLeave();
    m_appUi.layoutCtrl.SplitterSession().PointerLeave();
    ResetTooltip();
    // 悬停清除由框架统一收尾。
    return false;
}

bool Application::HandleLeftButtonDown(const ui::PointerInput& in)
{
    if (m_penStrokeActive)
    {
        return true;
    }
    if (m_appUi.menu.BarFocused())
    {
        m_appUi.menu.FocusBar(-1);
    }
    const int x = static_cast<int>(in.x);
    const int y = static_cast<int>(in.y);
    ResetTooltip();

    // 右键菜单先结算：它打开时独占整次点击，连文字会话也不该被它打断。
    if (m_appUi.contextMenu.IsOpen())
    {
        ResetLayerDrag();
        m_appUi.popups.PointerDown(in);
        return true;
    }

    const ui::WidgetId hit = m_uiHost.HitTestAt(static_cast<float>(x), static_cast<float>(y));
    if (LayerIndexFromWidget(hit) < 0)
    {
        ResetLayerDrag();
    }
    const bool shiftDown = in.shift;

    // 以下按优先级从高到低依次询问：谁先认领这一下，后面的都不再执行。
    if (HandleTextSessionClick(x, y, hit, shiftDown))
    {
        return true;
    }
    if (m_appUi.popups.PointerDown(in))
    {
        return true;
    }
    if (m_appUi.documentTabs.OnPointerDown(in))
    {
        m_uiHost.Widgets().SetPressed(ui::kNoWidget);
        m_uiHost.Widgets().SetFocused(hit);
        return true;
    }
    if (HandlePanelPrimaryClick(x, y, hit))
    {
        return true;
    }
    if (HandleNavigatorPrimaryClick(x, y, hit))
    {
        return true;
    }
    // 欢迎页优先于画布：无文档时画布本身不响应，这里的命中就是最终结果。
    if (HandleWelcomePrimaryClick(x, y))
    {
        return true;
    }
    // 调直径排在落笔之前：Ctrl+Alt 一旦成立就独占这一次按下，不画也不取色。
    if (BeginBrushSizeDrag(x, y))
    {
        return true;
    }
    if (HandleCanvasPrimaryClick(x, y))
    {
        return true;
    }
    if (HandleLayerRowPrimaryClick(x, y, hit))
    {
        return true;
    }

    // 通用控件按下交给框架：命中、按压、焦点与捕获由 UiHost 统一维护。
    return false;
}

bool Application::HandleLeftButtonUp(const ui::PointerInput& in)
{
    if (m_brushSizeDrag)
    {
        // 直径手势先结算：松手位置不影响结果，值已经在拖动过程中写好了。
        EndBrushSizeDrag();
        return true;
    }
    if (m_penStrokeActive)
    {
        return true;
    }
    if (m_appUi.contextMenu.HasPressed() || m_appUi.popups.PointerOwner() == &m_appUi.contextMenu)
    {
        m_appUi.popups.PointerUp(in);
        return true;
    }
    if (m_appUi.renameEdit.IsActive() || m_appUi.popups.PointerOwner() == &m_appUi.renameEdit)
    {
        m_appUi.popups.PointerUp(in);
        return true;
    }
    if (m_appUi.textSelection.Active())
    {
        EndTextSelection(true);
        Invalidate();
        return true;
    }
    if (m_appUi.popups.PointerUp(in))
    {
        return true;
    }

    if (m_appUi.documentTabs.IsPressed())
    {
        m_appUi.documentTabs.OnPointerUp(in);
        return true;
    }

    if (m_appUi.layoutCtrl.SplitterSession().IsDragging())
    {
        m_appUi.layoutCtrl.SplitterSession().OnPointerUp(in);
        m_uiHost.Widgets().SetPressed(ui::kNoWidget);
        m_windowHost->Capture(false);
        return true;
    }

    // 面板拖拽的状态机在 PanelDock 里，不参与下面那张“按种类提交载荷”的表，
    // 但收尾方式一样：提交、放掉捕获、重绘。
    if (m_appUi.layoutCtrl.DockActive())
    {
        EndPanelDrag(true);
        m_uiHost.Widgets().SetPressed(ui::kNoWidget);
        m_windowHost->Capture(false);
        Invalidate();
        return true;
    }

    if (LayerListPressed())
    {
        const ui::Area* layers = m_appUi.root != nullptr ? m_appUi.root->FindKey(area::kSidePanel) : nullptr;
        if (layers != nullptr)
        {
            const ui::ListMetrics metrics =
                m_appUi.layersPanel->Metrics(layers->Bounds(), m_uiHost.DpiScale(), m_uiHost.ThemeRef());
            m_appUi.layersPanel->List().PointerUp(static_cast<float>(in.x), static_cast<float>(in.y),
                                            metrics, m_appUi.layersPanel->Scroll().Offset());
        }
        else
        {
            ResetLayerDrag();
        }
        m_uiHost.Widgets().SetPressed(ui::kNoWidget);
        Invalidate();
        return true;
    }

    if (m_appUi.panelInput.Active())
    {
        m_appUi.panelInput.End(*m_uiHost.Widgets().State(), in.shift, in.x, in.y);
        m_uiHost.Widgets().SetPressed(ui::kNoWidget);
        m_windowHost->Capture(false);
        Invalidate();
        return true;
    }

    ui::AreaKey scrollArea = area::kSidePanel;
    if (m_appUi.layoutCtrl.FindDraggingScrollPanel(&scrollArea))
    {
        m_appUi.layoutCtrl.EndPanelScrollDrag(scrollArea);
        m_uiHost.Widgets().SetPressed(ui::kNoWidget);
        m_windowHost->Capture(false);
        Invalidate();
        return true;
    }

    if (ToolSessionActive(ToolSession::Sampling))
    {
        EndToolSession(ToolSession::Sampling);
        m_windowHost->Capture(false);
        Invalidate();
        return true;
    }

    if (m_appUi.navigatorPanel->Busy())
    {
        // 面板在这里收尾：吸附角、折叠展开都由它自己结算。
        const NavigatorPanel::Step step =
            m_appUi.navigatorPanel->PointerUp(m_canvasBounds, m_uiHost.DpiScale());
        m_windowHost->Capture(false);
        if (step.changed)
        {
            SaveWorkspace();
        }
        Invalidate();
        return true;
    }

    if (ToolSessionActive(ToolSession::Selection))
    {
        EndSelectionDrag();
        m_windowHost->Capture(false);
        Invalidate();
        return true;
    }

    if (Shape().Busy())
    {
        // 松开即落笔：整段拖动合成一步历史。
        ToolRelease();
        m_windowHost->Capture(false);
        Invalidate();
        return true;
    }

    if (Curve().Busy() && Curve().HandleDragging())
    {
        // 松手只结束这一次切线拖动，整条曲线等 Enter / 双击 / 点回端点再落笔。
        ToolRelease();
        m_windowHost->Capture(false);
        Invalidate();
        return true;
    }

    if (Polyline().Busy())
    {
        // 松开只结束这一下，折线继续等下一次点击；捕获随按下/松开成对释放。
        m_windowHost->Capture(false);
        Invalidate();
        return true;
    }

    if (ShapeEdit().Dragging())
    {
        // 几何与缓存已经随拖动更新，松开时按改动范围结算一步历史。
        EndShapeEdit();
        m_windowHost->Capture(false);
        Invalidate();
        return true;
    }

    if (Gradient().Busy())
    {
        // 松开即结算：整段拖动只记一步历史。
        ToolRelease();
        m_windowHost->Capture(false);
        Invalidate();
        return true;
    }

    if (ToolSessionActive(ToolSession::Stroke))
    {
        // 抬笔即结算：一笔进历史一步，之后 Ctrl+Z 撤掉的是整笔。
        EndStroke();
        m_windowHost->Capture(false);
        Invalidate();
        return true;
    }

    // 通用释放交给框架：同一控件上的按下/抬起由 UiHost 折算成一次激活。
    ResetLayerDrag();
    return false;
}

void Application::HandleRightButtonDown(const ui::PointerInput& in)
{
    ResetLayerDrag();
    if (m_appUi.contextMenu.IsOpen())
    {
        m_appUi.contextMenu.Close();
        return;
    }
    if (OpenTextMenu(static_cast<int>(in.x), static_cast<int>(in.y)))
    {
        return;
    }
    if (m_appUi.keymap.IsOpen())
    {
        SyncKeymapViewport();
        m_appUi.keymap.OnPointerDown({ static_cast<float>(in.x), static_cast<float>(in.y), false,
                                 0.0f, ui::PointerButton::Right, ui::PointerAction::Down });
        AfterKeymapInput();
        return;
    }
    if (m_appUi.dialog.IsOpen())
    {
        return;
    }
    const int x = static_cast<int>(in.x);
    const int y = static_cast<int>(in.y);
    if (HasTransientPopup())
    {
        DismissPopups();
        return;
    }
    if (m_appUi.documentTabs.OnPointerDown({ static_cast<float>(x), static_cast<float>(y), false,
                                      0.0f, ui::PointerButton::Right, ui::PointerAction::Down }))
    {
        return;
    }
    // 色板格子右键即移除；其余面板区域仍弹布局菜单。
    const ui::WidgetId paletteHit =
        m_uiHost.HitTestAt(static_cast<float>(x), static_cast<float>(y));
    if (paletteHit >= app::widget::kPaletteBase &&
        paletteHit < app::widget::kPaletteBase +
                         static_cast<ui::WidgetId>(ui::kPaletteCapacity))
    {
        RemovePaletteColor(static_cast<int>(paletteHit - app::widget::kPaletteBase));
        return;
    }
    // 图层行（含行内眼睛/锁）右键：行已在多选里就保留多选，否则只选该行。
    const int contextRow = LayerIndexFromWidget(paletteHit) >= 0
                               ? LayerIndexFromWidget(paletteHit)
                               : LayerRowActionIndex(paletteHit);
    if (contextRow >= 0)
    {
        if (!IsLayerSelected(contextRow))
        {
            SelectOnlyLayer(contextRow);
        }
        OpenContextMenuEntries(x, y, BuildLayerContextEntries());
        return;
    }
    if (CanvasContains(x, y))
    {
        // 曲线或折线绘制中右键收尾；其余情况右键是取色。
        if (Curve().Busy())
        {
            FinishCurveTool();
            Invalidate();
            return;
        }
        if (Polyline().Busy())
        {
            FinishPolylineTool(false);
            Invalidate();
            return;
        }
        // 画布右键是取色，不再弹上下文菜单；视图类命令走菜单栏/工具栏。
        // 取到色后进入右键取色态：按住期间光标显示为滴管，抬起恢复原工具光标。
        if (PickCanvasColorAt(x, y))
        {
            m_rightSampling = true;
            m_windowHost->RefreshCursor();
        }
    }
    else
    {
        // 面板区域右键：区域布局菜单（最大化、显隐、重置）。
        OpenAreaContextMenu(x, y);
    }
    return;
}

void Application::HandleMiddleButtonDown(const ui::PointerInput& in)
{
    if (m_appUi.dialog.IsOpen())
    {
        return;
    }
    if (HasTransientPopup())
    {
        DismissPopups();
        return;
    }
    const int x = static_cast<int>(in.x);
    const int y = static_cast<int>(in.y);
    if (CanvasContains(x, y))
    {
        m_panning = true;
        m_panOrigin = { x, y };
        m_windowHost->Capture(true);
        return;
    }
    return;
}

void Application::HandleMiddleButtonUp()
{
    if (m_panning)
    {
        m_panning = false;
        m_windowHost->Capture(false);
        Invalidate();
    }
    return;
}

void Application::HandleMouseWheel(const ui::PointerInput& in)
{
    if (m_appUi.popups.Wheel(in.wheelDelta))
    {
        return;
    }
    gfx::Point point{ static_cast<int>(in.x), static_cast<int>(in.y) };
    const float steps = in.wheelDelta;

    if (m_appUi.documentTabs.OnPointerMove(in))
    {
        return;
    }

    if (m_appUi.root != nullptr)
    {
        // 滚轮命中与每格步长都由布局宿主按策略换算。
        if (m_appUi.layoutCtrl.ScrollPanelAt(in.x, in.y, steps))
        {
            return;
        }
    }

    if (CanvasContains(point.x, point.y))
    {
        ZoomCanvas(point.x, point.y, std::pow(1.1f, steps));
        return;
    }
    return;
}

void Application::HandlePointerCaptureChanged()
{
    const bool wasActive = m_uiHost.Widgets().Pressed() != ui::kNoWidget ||
                           m_brushSizeDrag ||
                           ToolSessionActive(ToolSession::Stroke) || Gradient().Busy() ||
                           Shape().Busy() || ShapeEdit().Dragging() ||
                           ShapeEdit().PropertyEditing() ||
                           ToolSessionActive(ToolSession::Selection) || m_panning ||
                           m_appUi.navigatorPanel->Busy() ||
                           ToolSessionActive(ToolSession::Sampling) ||
                           m_appUi.panelInput.Active() ||
                           m_appUi.layoutCtrl.AnyPanelScrollDragging() ||
                           LayerListPressed() || m_appUi.layoutCtrl.SplitterSession().IsDragging() ||
                           m_appUi.menu.HasPressed() || m_appUi.contextMenu.HasPressed() ||
                           m_appUi.blendCombo.HasPointerCapture() || m_appUi.dialog.HasPointerCapture() ||
                           m_appUi.colorPicker.IsDragging() ||
                           m_appUi.textSelection.Active() || m_appUi.renameEdit.HasPointerCapture();
    m_uiHost.Widgets().SetPressed(ui::kNoWidget);
    // 捕获被抢走时这一笔已经画在画布上了，照样结算成一步历史；
    // 直接置 false 会让画上的笔迹无法撤销。
    if (ToolSessionActive(ToolSession::Stroke) || m_strokeBackup != nullptr)
    {
        EndStroke();
    }
    // 渐变已经在预览里画上图层了，捕获被抢走时同样结算，不留无法撤销的像素。
    if (Gradient().Busy())
    {
        ToolRelease();
    }
    // 选区预览没有写进掩码，捕获被抢走时直接作废。
    if (ToolSessionActive(ToolSession::Selection))
    {
        CancelSelectionDrag();
    }
    // 形状拖动同样没有写像素，捕获被抢走时丢掉预览即可。
    if (Shape().Busy())
    {
        CancelActiveTool();
    }
    // 曲线拖动只影响切线，捕获被抢走时结束拖动、把整条曲线留在屏幕上。
    if (Curve().HandleDragging())
    {
        ToolRelease();
    }
    // 形状编辑已经改了几何并重画缓存，捕获被抢走时同样结算，不留无法撤销的改动。
    if (ShapeEdit().Dragging())
    {
        EndShapeEdit();
    }
    // 描边粗细拖动中已经重画了像素，捕获被抢走时同样结算成一步历史。
    if (ShapeEdit().PropertyEditing())
    {
        EndShapePropertyEdit();
    }
    m_panning = false;
    // 直径已经写进笔刷了，捕获被抢走时只清手势状态，不回滚数值。
    m_brushSizeDrag = false;
    m_brushSizeDragMoved = false;
    m_appUi.navigatorPanel->CancelPointer();
    // 会话已在上面按类型结算或作废，这里兜底清掉可能残留的取色会话。
    ClearToolSession();
    // 面板内容（色轮、滑杆等）自己收尾：取消回调里把拖动状态清掉。
    m_appUi.panelInput.Cancel();
    m_appUi.layoutCtrl.EndAllPanelScrollDrags();
    // 捕获被抢走时当前拖拽一并作废，不提交任何载荷。
    EndDragSession(true);
    m_appUi.documentTabs.OnPointerCancel();
    m_appUi.popups.CancelPointer();
    EndTextSelection(false);
    if (wasActive)
    {
        Invalidate();
    }
    return;
}

// 文本选择与画布文字编辑：这两个会话都可能被这一下点断，必须早于所有面板分支。
bool Application::HandleTextSessionClick(int x, int y, ui::WidgetId hit, bool shiftDown)
{
    if (!m_appUi.renameEdit.IsActive() && BeginTextSelection(x, y, shiftDown))
    {
        return true;
    }

    // 画布文字编辑：点到文本块之外就提交，后面的点击按常规面板/工具逻辑继续处理。
    // 属性面板的文字控件例外：保留会话，改动直接作用在正在编辑的文字层上。
    const bool textPropertyHit =
        hit == app::widget::kSectionText ||
        hit == app::widget::kSliderTextSize ||
        hit == app::widget::kTextFontRow || hit == app::widget::kTextAlignRow ||
        hit == app::widget::kCheckTextBold || hit == app::widget::kCheckTextItalic;
    if (m_appUi.textEditLayer >= 0 && !textPropertyHit)
    {
        CommitTextEdit();
    }
    return false;
}

// 布局与面板：分隔条、标题条重排、菜单栏、面板自接指针、格线开关与滚动条。
bool Application::HandlePanelPrimaryClick(int x, int y, ui::WidgetId hit)
{
    if (m_appUi.layoutCtrl.SplitterSession().OnPointerDown({ static_cast<float>(x), static_cast<float>(y),
                                  m_windowHost->Modifiers().shift, 0.0f,
                                  ui::PointerButton::Left, ui::PointerAction::Down }))
    {
        m_windowHost->Capture(true);
        return true;
    }

    // 标题行没有独立控件，落在空白处时检查是否按在面板标题条上，准备拖拽重排。
    if (hit == ui::kNoWidget)
    {
        const ui::AreaKey title = m_appUi.layoutCtrl.TitleAt(static_cast<float>(x),
                                                       static_cast<float>(y));
        if (title != area::kRoot)
        {
            // 双击标题条切换该面板的最大化，做法与图层重命名一致（窗口类未注册 CS_DBLCLKS）。
            if (m_appUi.layoutCtrl.TitleDoubleClicked(title, static_cast<float>(x),
                                                static_cast<float>(y),
                                                m_windowHost->MessageTime()))
            {
                ToggleAreaMaximized(title);
                return true;
            }
            // 最大化时只有一块面板，重排没有意义，单击不进入拖拽。
            if (m_appUi.layoutCtrl.Maximized() == area::kRoot)
            {
                BeginPanelDrag(title, x, y);
            }
            return true;
        }
    }

    // 面板内容可以自己接手指针拖动（色轮等）：先问它，它不要才落到通用控件分支。
    // 坐标换算与命中项同一口径，面板不必再知道滚动偏移。
    if (m_appUi.panelInput.Begin(m_appUi.panelAreas, *m_uiHost.Widgets().State(), m_windowHost->Modifiers().shift,
                           static_cast<float>(x), static_cast<float>(y)))
    {
        m_uiHost.Widgets().SetPressed(hit);
        m_uiHost.Widgets().SetFocused(hit);
        m_windowHost->Capture(true);
        Invalidate();
        return true;
    }
    if (hit == app::widget::kCheckGrid)
    {
        ToggleGrid();
        return true;
    }
    ui::AreaKey scrollArea = area::kSidePanel;
    if (m_appUi.layoutCtrl.FindScrollPanel(hit, &scrollArea))
    {
        m_appUi.layoutCtrl.BeginPanelScrollDrag(scrollArea, x, y);
        const ui::ScrollablePanel* target = m_appUi.layoutCtrl.ScrollPanelOf(scrollArea);
        if (target != nullptr && target->Scroll().IsDragging())
        {
            m_windowHost->Capture(true);
        }
        return true;
    }
    return false;
}

// 导航器：停靠形态按下即拖视角，浮出形态的命中与拖动都交给面板结算。
bool Application::HandleNavigatorPrimaryClick(int x, int y, ui::WidgetId hit)
{
    // 导航器：浮动卡片与停靠面板都盖在画布/面板之上，先于落笔处理。
    if (hit == app::widget::kNavigatorView)
    {
        // 停靠形态：按下内容区即开始拖动视角，抬起由导航器分支收尾。
        m_uiHost.Widgets().SetPressed(ui::kNoWidget);
        m_uiHost.Widgets().SetFocused(ui::kNoWidget);
        m_appUi.navigatorPanel->BeginContentDrag();
        CenterViewOnNavigator(x, y);
        m_windowHost->Capture(true);
        return true;
    }
    {
        // 浮出形态：命中、折叠与拖动都由面板结算，这里只执行它要求的事。
        const NavigatorPanel::Step step = m_appUi.navigatorPanel->PointerDown(
            static_cast<float>(x), static_cast<float>(y), m_canvasBounds, m_uiHost.DpiScale());
        if (step.consumed)
        {
            if (step.dock)
            {
                DockNavigator();
                return true;
            }
            if (step.capture)
            {
                m_uiHost.Widgets().SetPressed(ui::kNoWidget);
                m_uiHost.Widgets().SetFocused(ui::kNoWidget);
                m_windowHost->Capture(true);
            }
            if (step.centerView)
            {
                CenterViewOnNavigator(x, y);
            }
            if (step.changed)
            {
                SaveWorkspace();
                Invalidate();
            }
            return true;
        }
    }
    return false;
}

// 直径手势：Ctrl+Alt+左键。只认画布上的画笔/橡皮，其它组合保持原样
// （尤其是 Alt+左键的临时取色，没有 Ctrl 就不会被这里截走）。
bool Application::BeginBrushSizeDrag(int x, int y)
{
    if (!HasDocument() || !CanvasContains(x, y))
    {
        return false;
    }
    const ui::KeyModifiers modifiers = m_windowHost->Modifiers();
    if (!modifiers.control || !modifiers.alt)
    {
        return false;
    }
    // 只有按笔刷半径描边的工具才有“直径”可调；形状类工具再用笔刷描边，
    // 但它们的按下要开始拖画，不能拿来调直径。
    if (m_state.activeTool != kToolBrush && m_state.activeTool != kToolEraser &&
        m_state.activeTool != kToolAirbrush)
    {
        return false;
    }

    m_brushSizeDrag = true;
    m_brushSizeDragMoved = false;
    m_brushSizeDragX = x;
    m_brushSizeDragY = y;
    m_brushSizeDragRadius = m_brush.radius;
    m_uiHost.Widgets().SetPressed(ui::kNoWidget);
    m_uiHost.Widgets().SetFocused(ui::kNoWidget);
    m_windowHost->Capture(true);
    Invalidate();
    return true;
}

bool Application::UpdateBrushSizeDrag(int x, int y)
{
    if (!m_brushSizeDrag)
    {
        return false;
    }

    // 拖出画布也继续调：这里自己维护“是否在画布内”，松手后圆环不会留在旧位置。
    m_cursorInCanvas = CanvasContains(x, y);

    const float scale = std::max(1.0f, m_uiHost.DpiScale());
    const float dx = static_cast<float>(x - m_brushSizeDragX);
    const float dy = static_cast<float>(y - m_brushSizeDragY);
    const float distance = std::sqrt(dx * dx + dy * dy);
    if (!m_brushSizeDragMoved)
    {
        if (distance < kBrushDragDeadZoneDips * scale)
        {
            return true;
        }
        m_brushSizeDragMoved = true;
    }

    // 半径就是光标到圆心的距离，再按缩放折算回文档像素：
    // 圆环在屏幕上的半径 = radius × zoom = 这段距离，光标因此始终落在圆周上。
    // 旋转与镜像都是等距变换，距离不用管画布朝向。
    const float zoom = m_view.IsReady() ? std::max(m_view.zoom, 1e-4f) : 1.0f;
    SetBrushRadius(distance / zoom);
    return true;
}

void Application::EndBrushSizeDrag()
{
    if (!m_brushSizeDrag)
    {
        return;
    }
    m_brushSizeDrag = false;
    m_brushSizeDragMoved = false;
    m_windowHost->Capture(false);
    Invalidate();
}

// 画布落笔：取色优先，其后按当前工具分派。每支自己决定要不要捕获鼠标。
bool Application::HandleCanvasPrimaryClick(int x, int y)
{
    if (!HasDocument() || !CanvasContains(x, y))
    {
        return false;
    }

    // 先问当前工具：坐标只换算一次，认不认领由工具自己决定。
    // 所有画布工具都已登记成对象，宿主不再按 activeTool 逐种分派。
    float toolX = 0.0f;
    float toolY = 0.0f;
    m_view.ScreenToDocument(static_cast<float>(x), static_cast<float>(y), m_document.Width(),
                            m_document.Height(), toolX, toolY);
    if (ToolPress(toolX, toolY))
    {
        m_uiHost.Widgets().SetPressed(ui::kNoWidget);
        m_uiHost.Widgets().SetFocused(ui::kNoWidget);
        // 会话型工具要捕获鼠标：笔画、取色与选区仍由宿主的状态机推进，
        // 其余工具自己用 Busy() 回答是否在会话中。
        if (CurrentTool().Busy() || AnyToolSessionActive())
        {
            m_windowHost->Capture(true);
        }
        return true;
    }
    return false;
}

// 图层行：展开箭头切换折叠，其余行交互交给列表控件，业务只接收稳定行 id。
bool Application::HandleLayerRowPrimaryClick(int x, int y, ui::WidgetId hit)
{
    if (const int arrowRow = LayerArrowAt(x, y); arrowRow >= 0)
    {
        ResetLayerDrag();
        ToggleLayerGroupAt(arrowRow);
        return true;
    }

    const int layerIndex = LayerIndexFromWidget(hit);
    if (layerIndex < 0)
    {
        return false;
    }
    ui::ListView& list = m_appUi.layersPanel->List();
    if (!list.PointerDown(hit, { static_cast<float>(x), static_cast<float>(y), false, 0.0f,
                               ui::PointerButton::Left, ui::PointerAction::Down },
                          m_windowHost->MessageTime(), kPanelDragThreshold * m_uiHost.DpiScale()))
    {
        return false;
    }
    m_uiHost.Widgets().SetFocused(hit);
    m_uiHost.Widgets().SetPressed(list.IsPressed() ? hit : ui::kNoWidget);
    return true;
}

// 列表控件自己判断阈值与槽位；应用只提供当前几何和滚动偏移。
bool Application::UpdateLayerDrag(int x, int y)
{
    if (m_appUi.root == nullptr)
    {
        ResetLayerDrag();
        return false;
    }
    const ui::Area* layers = m_appUi.root->FindKey(area::kSidePanel);
    if (layers == nullptr)
    {
        ResetLayerDrag();
        return false;
    }
    const ui::ListMetrics metrics =
        m_appUi.layersPanel->Metrics(layers->Bounds(), m_uiHost.DpiScale(), m_uiHost.ThemeRef());
    return m_appUi.layersPanel->List().PointerMove(static_cast<float>(x), static_cast<float>(y),
                                             metrics, m_appUi.layersPanel->Scroll().Offset());
}

void Application::EndDragSession(bool retainClickHistory)
{
    m_appUi.layoutCtrl.SplitterSession().OnPointerCancel();
    m_appUi.layoutCtrl.CancelDockDrag();
    if (!retainClickHistory || LayerListPressed())
    {
        ResetLayerDrag();
    }
}
} // namespace app
