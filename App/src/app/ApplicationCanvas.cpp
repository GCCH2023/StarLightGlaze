#include "app/Application.h"

#include "app/NavigatorPanel.h"

#include "app/ApplicationInternal.h"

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
// 抖动修正的"短绳"：平滑点最多落后指针这么多屏幕 DIP，
// 快速拖动时笔迹不会整段落在圆圈后面等松手才补上。
constexpr float kStabilizerLeashDips = 24.0f;

// 本次落笔实际生效的抖动修正强度。抖动修正是笔刷参数里的一行，
// 工具的参数表里没列这一行就不该生效——喷枪跟手落点，不做平滑。
float StrokeStabilizer(const ToolState& state, float level) noexcept
{
    return ToolUsesBrushSlot(state.activeTool, kSliderSlotStabilizer) ? level : 0.0f;
}
} // namespace

void Application::UpdateCanvasView()
{
    if (m_appUi.root == nullptr)
    {
        return;
    }

    const ui::Area* canvas = m_appUi.root->FindKey(area::kCanvas);
    if (canvas == nullptr || canvas->Bounds().IsEmpty())
    {
        // 画布被压没时必须清空视口，否则会继续按旧矩形绘制并裁剪，看起来像盖在面板上。
        m_canvasBounds = {};
        return;
    }

    const gfx::Rect next = canvas->Bounds();
    // 视口尺寸或位置一变就视为"新的视口"：位置也要比较，面板重排会让画布整体位移。
    const bool viewportChanged = next.left != m_canvasBounds.left ||
                                 next.top != m_canvasBounds.top ||
                                 next.Width() != m_canvasBounds.Width() ||
                                 next.Height() != m_canvasBounds.Height();
    m_canvasBounds = next;

    if (!m_viewInitialized)
    {
        FitCanvasView(m_canvasBounds);
        m_viewInitialized = m_view.IsReady();
    }
    else if (m_appUi.layoutCtrl.SplitterSession().IsDragging())
    {
        if (m_canvasFollowPanel)
        {
            // 视口在收放，文档必须整幅留在视口里：否则纸张会被单侧裁掉、
            // 紧贴到面板边缘，看起来像面板压住了画布。
            FitCanvasDuringSplitterDrag();
        }
        else
        {
            // 保持缩放不变，只把视图跟着视口中心挪，内容两侧对称地被裁。
            CenterCanvasDuringSplitterDrag();
        }
    }
    else if (m_viewAutoFit)
    {
        // 视图还归程序托管：只要视口变了就重新适配。
        // 启动时窗口可能先按初始尺寸布局、之后再套用记忆尺寸/最大化，
        // 那一帧的适配结果会偏左上，这里保证最终视口再适配一次。
        if (viewportChanged)
        {
            FitCanvasView(m_canvasBounds);
        }
    }
    else
    {
        m_view.ClampTo(m_canvasBounds, m_document.Width(), m_document.Height(), 48.0f * m_uiHost.DpiScale());
    }
    m_lastCanvasBounds = m_canvasBounds;
    m_state.zoom = m_view.zoom;
}

void Application::FitCanvasDuringSplitterDrag()
{
    if (!m_view.IsReady() || m_canvasBounds.IsEmpty() || m_document.Width() <= 0 || m_document.Height() <= 0)
    {
        return;
    }

    const float margin = 24.0f * m_uiHost.DpiScale();
    const float availableW = std::max(m_canvasBounds.Width() - margin * 2.0f, 1.0f);
    const float availableH = std::max(m_canvasBounds.Height() - margin * 2.0f, 1.0f);
    const float viewW = m_view.RotatedWidth(m_document.Width(), m_document.Height());
    const float viewH = m_view.RotatedHeight(m_document.Width(), m_document.Height());
    const float fitZoom = std::min(availableW / viewW, availableH / viewH);
    // 只缩不放：上限取拖动开始时的缩放，拖回去画面就能恢复原样。
    const float ceiling = m_appUi.splitterZoomBase > 0.0f ? m_appUi.splitterZoomBase : m_view.zoom;
    m_view.zoom = std::clamp(std::min(ceiling, fitZoom), kMinZoom, kMaxZoom);
    m_view.offsetX = m_canvasBounds.left + (m_canvasBounds.Width() - viewW * m_view.zoom) * 0.5f;
    m_view.offsetY = m_canvasBounds.top + (m_canvasBounds.Height() - viewH * m_view.zoom) * 0.5f;
}

void Application::CenterCanvasDuringSplitterDrag()
{
    if (!m_view.IsReady() || m_canvasBounds.IsEmpty() || m_lastCanvasBounds.IsEmpty())
    {
        return;
    }

    // 视口收放时按中心的位移平移，文档相对视口的位置保持不变：
    // 内容两侧对称地被裁/被露出，而不是只从靠面板的一侧被吃掉。
    const float dx =
        ((m_canvasBounds.left + m_canvasBounds.right) - (m_lastCanvasBounds.left +
                                                        m_lastCanvasBounds.right)) *
        0.5f;
    const float dy =
        ((m_canvasBounds.top + m_canvasBounds.bottom) - (m_lastCanvasBounds.top +
                                                        m_lastCanvasBounds.bottom)) *
        0.5f;
    if (dx != 0.0f || dy != 0.0f)
    {
        m_view.Pan(dx, dy);
    }
    m_view.ClampTo(m_canvasBounds, m_document.Width(), m_document.Height(), 48.0f * m_uiHost.DpiScale());
}

void Application::FitCanvasView(const gfx::Rect& viewport)
{
    m_view.Fit(viewport, m_document.Width(), m_document.Height(), 48.0f * m_uiHost.DpiScale(), kMinZoom,
               kMaxZoom);
    SLG_LOG_INFO("canvas fit: viewport {:.0f},{:.0f} {:.0f}x{:.0f} zoom {:.3f} offset "
                "{:.1f},{:.1f}",
                viewport.left, viewport.top, viewport.Width(), viewport.Height(), m_view.zoom,
                m_view.offsetX, m_view.offsetY);
}

bool Application::CanvasContains(int x, int y) const
{
    return !m_canvasBounds.IsEmpty() &&
           m_canvasBounds.Contains(static_cast<float>(x), static_cast<float>(y));
}

bool Application::PickCanvasColorAt(int x, int y)
{
    if (!m_view.IsReady() || m_canvasBounds.IsEmpty())
    {
        return false;
    }
    float docX = 0.0f;
    float docY = 0.0f;
    m_view.ScreenToDocument(static_cast<float>(x), static_cast<float>(y), m_document.Width(),
                            m_document.Height(), docX, docY);
    if (!std::isfinite(docX) || !std::isfinite(docY) || docX < 0.0f || docY < 0.0f ||
        docX >= static_cast<float>(m_document.Width()) ||
        docY >= static_cast<float>(m_document.Height()))
    {
        return false;
    }

    // 取的是画面上看到的颜色：所有可见层合成后压在文档背景上的结果。
    gfx::Color sampled;
    if (!SampleCompositedColor(static_cast<int>(std::floor(docX)),
                               static_cast<int>(std::floor(docY)), sampled))
    {
        return false;
    }
    // 只取 RGB：透明度仍由取色器/属性面板控制，避免吸到半透明像素后
    // 画笔意外变成半透明。
    m_state.brushColor.r = sampled.r;
    m_state.brushColor.g = sampled.g;
    m_state.brushColor.b = sampled.b;
    ApplyBrushSettings();
    if (m_appUi.colorPicker.IsOpen() && !m_appUi.newDoc.colorPick &&
        !m_appUi.background.colorPick)
    {
        m_appUi.colorPicker.SetColor(m_state.brushColor);
    }
    SLG_LOG_INFO("canvas color picked: {:.2f} {:.2f} {:.2f}", sampled.r, sampled.g,
                sampled.b);
    Invalidate();
    return true;
}

bool Application::CanBeginPenStroke(int x, int y) const
{
    // 任何浮层/拖拽/文本编辑都优先走原来的鼠标路径，pointer 只接管干净的画布落笔。
    if (m_appUi.dialog.IsOpen() || m_appUi.menu.IsOpen() || m_appUi.contextMenu.IsOpen() ||
        m_appUi.palette.IsOpen() || m_appUi.keymap.IsOpen() || m_appUi.colorPicker.IsOpen() ||
        m_appUi.blendCombo.IsOpen() || m_appUi.renameEdit.IsActive() || m_appUi.textSelection.Active())
    {
        return false;
    }
    if (ToolSessionActive(ToolSession::Stroke) || m_panning || m_appUi.navigatorPanel->Dragging() ||
        ToolSessionActive(ToolSession::Sampling) || LayerListPressed() ||
        m_appUi.layoutCtrl.SplitterSession().IsDragging() || m_appUi.layoutCtrl.DockActive() ||
        m_appUi.layoutCtrl.AnyPanelScrollDragging() ||
        m_appUi.panelInput.Active())
    {
        return false;
    }
    // 导航器浮层不接受落笔，点击/拖动交给鼠标消息处理。
    if (NavigatorContains(x, y))
    {
        return false;
    }
    if (m_windowHost->Modifiers().alt)
    {
        return false;
    }
    return CanvasContains(x, y) && IsBrushTool(m_state.activeTool);
}

bool Application::HandlePenPointer(const ui::PenPointerInput& in)
{
    const int x = static_cast<int>(in.x);
    const int y = static_cast<int>(in.y);
    if (in.action == ui::PenPointerAction::Cancel)
    {
        if (!m_penStrokeActive || in.pointerId != m_penPointerId)
        {
            return false;
        }
        SLG_LOG_INFO("pen stroke end: pressure {:.2f}-{:.2f} (cancelled)",
                    m_strokeMinPressure, m_strokeMaxPressure);
        EndStroke();
        m_penStrokeActive = false;
        m_penPointerId = 0;
        Invalidate();
        return true;
    }

    switch (in.action)
    {
    case ui::PenPointerAction::Down:
        if (!CanBeginPenStroke(x, y))
        {
            return false;
        }
        m_penStrokeActive = true;
        m_penPointerId = in.pointerId;
        m_penTiltX = in.tiltX;
        m_penTiltY = in.tiltY;
        BeginStroke(x, y, in.pressure);
        SLG_LOG_INFO("pen stroke: pressure {:.2f}, tilt {},{}", in.pressure, in.tiltX, in.tiltY);
        return true;
    case ui::PenPointerAction::Update:
        if (!m_penStrokeActive || in.pointerId != m_penPointerId)
        {
            return false;
        }
        ContinueStroke(x, y, in.pressure);
        return true;
    case ui::PenPointerAction::Up:
        if (!m_penStrokeActive || in.pointerId != m_penPointerId)
        {
            return false;
        }
        SLG_LOG_INFO("pen stroke end: pressure {:.2f}-{:.2f}", m_strokeMinPressure,
                    m_strokeMaxPressure);
        EndStroke();
        m_penStrokeActive = false;
        m_penPointerId = 0;
        Invalidate();
        return true;
    case ui::PenPointerAction::Cancel:
        break;
    }
    return false;
}

void Application::BeginStroke(int x, int y, float pressure)
{
    float documentX = 0.0f;
    float documentY = 0.0f;
    m_view.ScreenToDocument(static_cast<float>(x), static_cast<float>(y), m_document.Width(),
                            m_document.Height(), documentX, documentY);
    BeginStrokeAt(documentX, documentY, pressure);
}

void Application::BeginStrokeAt(float documentX, float documentY, float pressure)
{
    // 锁定或隐藏的图层不接受绘制；隐藏时连笔迹都看不到，直接不落笔。
    if (m_document.Layers().empty())
    {
        return;
    }
    const int active = std::clamp(m_document.ActiveLayer(), 0,
                                  static_cast<int>(m_document.Layers().size()) - 1);
    if (LayerEffectivelyLocked(active) || !LayerEffectivelyVisible(active))
    {
        return;
    }
    // 矢量层：橡皮按整条形状删除；其余画笔类工具先把形状固化成像素再照常落笔。
    if (m_document.Layers()[static_cast<size_t>(active)].kind == app::LayerKind::Vector)
    {
        if (m_state.activeTool == kToolEraser)
        {
            BeginVectorEraseAt(documentX, documentY);
            return;
        }
        BakeVectorLayer(active);
    }
    // 文字层一旦被画笔改写，就不再随排版参数重排，先固化成普通像素层。
    FlattenTextLayer(active);
    paint::BitmapLayer* pixels = EnsureActiveLayerPixels();
    if (pixels == nullptr)
    {
        // 组不可画；分配失败时也不落笔，否则这一笔会静默消失。
        SLG_LOG_WARN("stroke skipped: layer {} has no pixels", m_document.ActiveLayer());
        return;
    }

    // 落笔前的备份只覆盖这一笔将要落下的区域，范围随笔画增长；
    // 备份失败不影响作画，只是这一笔不进历史。
    m_strokeLayerId = m_document.Layers()[static_cast<size_t>(active)].id;
    m_strokeHasBounds = false;

    BeginToolSession(ToolSession::Stroke);
    m_strokeErase = m_state.activeTool == kToolEraser;
    m_strokeX = documentX;
    m_strokeY = documentY;
    m_strokePressure = std::clamp(pressure, 0.0f, 1.0f);
    m_strokeMinPressure = m_strokePressure;
    m_strokeMaxPressure = m_strokePressure;
    m_stabilizedX = documentX;
    m_stabilizedY = documentY;
    m_pointerX = documentX;
    m_pointerY = documentY;
    m_pickup = {};

    // 先扩出首笔的覆盖范围再落笔：备份里的像素必须是这一笔之前的内容。
    GrowStrokeBounds(documentX, documentY, documentX, documentY);
    m_strokeBackup = std::make_shared<paint::BitmapLayer>();
    if (!m_strokeBackup->GrowTo(m_strokeLeft, m_strokeTop, m_strokeRight, m_strokeBottom,
                                *pixels))
    {
        SLG_LOG_WARN("stroke backup failed: this stroke will not be undoable");
        m_strokeBackup.reset();
    }
    // 落笔：画笔、橡皮与喷枪走同一条路径，第一枚落点就压在按下的位置。
    // 喷枪与之的区别只在参数（硬度 0 的柔边）与间距，不是另一套喷射逻辑。
    pixels->Dab(m_strokeX, m_strokeY, m_brush, m_strokeErase, m_strokePressure, &m_brushTip,
                &m_paper, &m_pickup, m_strokeBackup.get(), CurrentSelection());
    Invalidate();
}

void Application::ContinueStroke(int x, int y, float pressure)
{
    float documentX = 0.0f;
    float documentY = 0.0f;
    m_view.ScreenToDocument(static_cast<float>(x), static_cast<float>(y), m_document.Width(),
                            m_document.Height(), documentX, documentY);
    ContinueStrokeAt(documentX, documentY, pressure);
}

void Application::ContinueStrokeAt(float documentX, float documentY, float pressure)
{
    if (m_vectorErasing)
    {
        ContinueVectorEraseAt(documentX, documentY);
        return;
    }
    m_strokePressure = std::clamp(pressure, 0.0f, 1.0f);
    m_strokeMinPressure = std::min(m_strokeMinPressure, m_strokePressure);
    m_strokeMaxPressure = std::max(m_strokeMaxPressure, m_strokePressure);
    m_pointerX = documentX;
    m_pointerY = documentY;

    // 抖动修正：等级越高跟随比例越小，笔迹分摊掉指针的抖动，
    // 代价是略微落后于指针，收笔时再由 EndStroke 补到真实终点。
    // 喷枪的参数表里没有这一行，StrokeStabilizer 会给 0，落点就是指针位置。
    const float stabilizer = StrokeStabilizer(m_state, m_stabilizerLevel);
    float targetX = documentX;
    float targetY = documentY;
    if (stabilizer > 0.01f)
    {
        const float follow = 1.0f / (1.0f + stabilizer * 0.9f);
        m_stabilizedX += (documentX - m_stabilizedX) * follow;
        m_stabilizedY += (documentY - m_stabilizedY) * follow;
        // 平滑点不能被指针甩开太远：快速拖动时每来一个移动事件只追一小步，
        // 按原来的比例追会越落越远，看起来像丢了整段笔画，松手才补上。
        // 这里拉一根短绳，把落后距离压到"一小段屏幕距离"且不超过笔刷半径的八成，
        // 笔迹端点始终落在圆圈里；慢速移动时平滑效果不变。
        const float zoom = m_view.IsReady() ? std::max(m_view.zoom, 1e-4f) : 1.0f;
        const float leash =
            std::min(kStabilizerLeashDips * m_uiHost.DpiScale() / zoom, m_brush.radius * 0.8f);
        const float gapX = documentX - m_stabilizedX;
        const float gapY = documentY - m_stabilizedY;
        const float gap = std::sqrt(gapX * gapX + gapY * gapY);
        if (gap > leash && gap > 0.0f)
        {
            const float pull = leash / gap;
            m_stabilizedX = documentX - gapX * pull;
            m_stabilizedY = documentY - gapY * pull;
        }
        targetX = m_stabilizedX;
        targetY = m_stabilizedY;
    }
    else
    {
        m_stabilizedX = documentX;
        m_stabilizedY = documentY;
    }

    // 新覆盖的区域同样先扩备份再落笔；笔迹没出旧范围时 GrowTo 直接返回。
    GrowStrokeBounds(m_strokeX, m_strokeY, targetX, targetY);
    if (paint::BitmapLayer* pixels = ActiveLayerPixels(); pixels != nullptr)
    {
        if (m_strokeBackup != nullptr &&
            !m_strokeBackup->GrowTo(m_strokeLeft, m_strokeTop, m_strokeRight, m_strokeBottom,
                                    *pixels))
        {
            SLG_LOG_WARN("stroke backup grow failed: this stroke will not be undoable");
            m_strokeBackup.reset();
        }
        // 落在当前图层自己的像素上：换层接着画，两层互不覆盖。
        pixels->StrokeTo(m_strokeX, m_strokeY, targetX, targetY, m_brush, m_strokeErase,
                         m_strokePressure, &m_brushTip, &m_paper, &m_pickup,
                         m_strokeBackup.get(), CurrentSelection());
    }
    m_strokeX = targetX;
    m_strokeY = targetY;
    Invalidate();
}

void Application::GrowStrokeBounds(float fromX, float fromY, float toX, float toY)
{
    // 线段按笔刷间距铺满圆点，覆盖范围就是两端点各自扩张 reach 后的外接矩形。
    const float reach = std::max(m_brush.radius, 0.5f) + 1.0f;
    const int left = std::clamp(static_cast<int>(std::floor(std::min(fromX, toX) - reach)), 0,
                                m_document.Width());
    const int top = std::clamp(static_cast<int>(std::floor(std::min(fromY, toY) - reach)), 0,
                               m_document.Height());
    const int right = std::clamp(static_cast<int>(std::ceil(std::max(fromX, toX) + reach)), 0,
                                 m_document.Width());
    const int bottom = std::clamp(static_cast<int>(std::ceil(std::max(fromY, toY) + reach)), 0,
                                  m_document.Height());
    if (right <= left || bottom <= top)
    {
        return;
    }
    if (!m_strokeHasBounds)
    {
        m_strokeLeft = left;
        m_strokeTop = top;
        m_strokeRight = right;
        m_strokeBottom = bottom;
        m_strokeHasBounds = true;
        return;
    }
    m_strokeLeft = std::min(m_strokeLeft, left);
    m_strokeTop = std::min(m_strokeTop, top);
    m_strokeRight = std::max(m_strokeRight, right);
    m_strokeBottom = std::max(m_strokeBottom, bottom);
}

void Application::EndStroke()
{
    if (m_vectorErasing)
    {
        EndVectorErase();
        return;
    }
    EndToolSession(ToolSession::Stroke);
    // 抖动修正让笔迹停在平滑点，收笔时把剩下的一小段补到指针真实位置。
    if (StrokeStabilizer(m_state, m_stabilizerLevel) > 0.01f)
    {
        const float dx = m_pointerX - m_strokeX;
        const float dy = m_pointerY - m_strokeY;
        if (dx * dx + dy * dy > 1e-4f)
        {
            GrowStrokeBounds(m_strokeX, m_strokeY, m_pointerX, m_pointerY);
            if (paint::BitmapLayer* pixels = ActiveLayerPixels(); pixels != nullptr)
            {
                if (m_strokeBackup != nullptr &&
                    !m_strokeBackup->GrowTo(m_strokeLeft, m_strokeTop, m_strokeRight,
                                            m_strokeBottom, *pixels))
                {
                    SLG_LOG_WARN("stroke backup grow failed: this stroke will not be undoable");
                    m_strokeBackup.reset();
                }
                pixels->StrokeTo(m_strokeX, m_strokeY, m_pointerX, m_pointerY, m_brush,
                                 m_strokeErase, m_strokePressure, &m_brushTip, &m_paper,
                                 &m_pickup, m_strokeBackup.get());
                m_strokeX = m_pointerX;
                m_strokeY = m_pointerY;
                Invalidate();
            }
        }
    }

    if (m_strokeBackup == nullptr || !m_strokeHasBounds)
    {
        m_strokeBackup.reset();
        m_strokeHasBounds = false;
        return;
    }

    const int index = LayerIndexOfId(m_strokeLayerId);
    paint::BitmapLayer* pixels = LayerPixels(index);
    if (pixels == nullptr)
    {
        m_strokeBackup.reset();
        m_strokeHasBounds = false;
        return;
    }

    PixelPatch patch;
    patch.layerId = m_strokeLayerId;
    patch.left = std::clamp(m_strokeLeft, 0, pixels->Width());
    patch.top = std::clamp(m_strokeTop, 0, pixels->Height());
    patch.right = std::clamp(m_strokeRight, 0, pixels->Width());
    patch.bottom = std::clamp(m_strokeBottom, 0, pixels->Height());
    if (patch.right > patch.left && patch.bottom > patch.top)
    {
        // 备份是局部缓冲：文档坐标先减掉它的原点，且必须完整覆盖这一片。
        const int beforeLeft = patch.left - m_strokeBackup->OriginX();
        const int beforeTop = patch.top - m_strokeBackup->OriginY();
        const int beforeRight = patch.right - m_strokeBackup->OriginX();
        const int beforeBottom = patch.bottom - m_strokeBackup->OriginY();
        if (beforeLeft >= 0 && beforeTop >= 0 && beforeRight <= m_strokeBackup->Width() &&
            beforeBottom <= m_strokeBackup->Height())
        {
            patch.before =
                m_strokeBackup->ReadArea(beforeLeft, beforeTop, beforeRight, beforeBottom);
            patch.after =
                pixels->ReadArea(patch.left, patch.top, patch.right, patch.bottom);
            // 笔刷没盖住任何像素（点在画布外、透明色）时不留空步。
            if (!patch.before.empty() && patch.before != patch.after)
            {
                std::vector<PixelPatch> patches;
                patches.push_back(std::move(patch));
                m_strokeBackup.reset();
                m_strokeHasBounds = false;
                RecordHistory(std::move(patches), L"笔触");
                return;
            }
        }
    }

    m_strokeBackup.reset();
    m_strokeHasBounds = false;
}

void Application::ZoomCanvas(int x, int y, float factor)
{
    m_view.ZoomAt(static_cast<float>(x), static_cast<float>(y), factor, kMinZoom, kMaxZoom);
    m_view.ClampTo(m_canvasBounds, m_document.Width(), m_document.Height(), 48.0f * m_uiHost.DpiScale());
    // 用户主动缩放后视图归用户控制，不再被视口变化重新适配。
    m_viewAutoFit = false;
    m_state.zoom = m_view.zoom;
    Invalidate();
}

void Application::SetCanvasTransform(int quarterTurns, bool mirrorX, bool mirrorY)
{
    // 旋转会让旋转后文档的宽高互换、原点含义改变；先记住文档中心在屏幕上的位置，
    // 变换后再按新尺寸反推 offset，画面看起来就是绕中心转动而不是跳走。
    float centerX = 0.0f;
    float centerY = 0.0f;
    const bool hasView = m_view.IsReady() && m_document.Width() > 0 && m_document.Height() > 0;
    if (hasView)
    {
        m_view.DocumentToScreen(static_cast<float>(m_document.Width()) * 0.5f,
                                static_cast<float>(m_document.Height()) * 0.5f, m_document.Width(),
                                m_document.Height(), centerX, centerY);
    }

    m_view.quarterTurns = ((quarterTurns % 4) + 4) % 4;
    m_view.mirrorX = mirrorX;
    m_view.mirrorY = mirrorY;

    if (hasView)
    {
        m_view.offsetX =
            centerX - m_view.RotatedWidth(m_document.Width(), m_document.Height()) * 0.5f * m_view.zoom;
        m_view.offsetY = centerY -
                         m_view.RotatedHeight(m_document.Width(), m_document.Height()) * 0.5f * m_view.zoom;
        m_view.ClampTo(m_canvasBounds, m_document.Width(), m_document.Height(), 48.0f * m_uiHost.DpiScale());
    }
    Invalidate();
}

bool Application::NavigatorFit(const gfx::Rect& inner, gfx::Rect& content, float& scale) const
{
    if (!m_view.IsReady() || m_document.Width() <= 0 || m_document.Height() <= 0 ||
        inner.Width() <= 0.0f || inner.Height() <= 0.0f)
    {
        return false;
    }
    const float viewWidth = m_view.RotatedWidth(m_document.Width(), m_document.Height());
    const float viewHeight = m_view.RotatedHeight(m_document.Width(), m_document.Height());
    if (viewWidth <= 0.0f || viewHeight <= 0.0f)
    {
        return false;
    }
    scale = std::min(inner.Width() / viewWidth, inner.Height() / viewHeight);
    if (scale <= 0.0f)
    {
        return false;
    }
    content = { inner.left + (inner.Width() - viewWidth * scale) * 0.5f,
                inner.top + (inner.Height() - viewHeight * scale) * 0.5f,
                inner.left + (inner.Width() + viewWidth * scale) * 0.5f,
                inner.top + (inner.Height() + viewHeight * scale) * 0.5f };
    return true;
}

bool Application::NavigatorLayout(gfx::Rect& box, gfx::Rect& content, float& scale) const
{
    content = {};
    scale = 0.0f;
    if (!m_state.showNavigator || !m_view.IsReady() || m_document.Width() <= 0 ||
        m_document.Height() <= 0)
    {
        return false;
    }

    gfx::Rect inner{};
    if (m_navigatorDocked)
    {
        const ui::Area* area =
            m_appUi.root != nullptr ? m_appUi.root->FindKey(area::kNavigator) : nullptr;
        if (area == nullptr)
        {
            return false;
        }
        box = area->Bounds();
        inner = area->Frame().content;
    }
    else
    {
        if (m_canvasBounds.IsEmpty() || m_appUi.navigatorPanel->Collapsed())
        {
            return false;
        }
        box = m_appUi.navigatorPanel->FloatBounds(m_canvasBounds, m_uiHost.DpiScale());
        const float pad = 6.0f * m_uiHost.DpiScale();
        inner = { box.left + pad, box.top + NavigatorPanel::kHeader * m_uiHost.DpiScale() + pad,
                  box.right - pad, box.bottom - pad };
    }
    return NavigatorFit(inner, content, scale);
}

bool Application::NavigatorContains(int x, int y) const
{
    if (!m_state.showNavigator)
    {
        return false;
    }
    if (m_navigatorDocked)
    {
        const ui::Area* area =
            m_appUi.root != nullptr ? m_appUi.root->FindKey(area::kNavigator) : nullptr;
        return area != nullptr &&
               area->Bounds().Contains(static_cast<float>(x), static_cast<float>(y));
    }
    if (m_canvasBounds.IsEmpty())
    {
        return false;
    }
    return m_appUi.navigatorPanel->FloatBounds(m_canvasBounds, m_uiHost.DpiScale())
        .Contains(static_cast<float>(x), static_cast<float>(y));
}

void Application::DrawNavigator()
{
    if (m_navigatorDocked || !m_state.showNavigator || m_canvasBounds.IsEmpty())
    {
        return;
    }

    const float scale = m_uiHost.DpiScale();
    const gfx::Rect box = m_appUi.navigatorPanel->FloatBounds(m_canvasBounds, m_uiHost.DpiScale());
    const float radius = std::max(4.0f * scale, m_uiHost.ThemeRef().cornerRadius);
    const float hairline = std::max(1.0f, scale);
    m_uiHost.Renderer().PushClip(m_canvasBounds);
    m_uiHost.Renderer().FillRoundedRect(
        { box.left, box.top + 2.0f * scale, box.right, box.bottom + 2.0f * scale }, radius,
        m_uiHost.ThemeRef().floatingShadow);
    m_uiHost.Renderer().FillRoundedRect(box, radius, m_uiHost.ThemeRef().floatingPanel);

    if (m_appUi.navigatorPanel->Collapsed())
    {
        m_uiHost.Renderer().StrokeRoundedRect(box, radius, hairline, m_uiHost.ThemeRef().border);
        // 折叠后只剩一个缩略图样式的按钮：外框加一小块亮色，位置一眼可辨。
        const gfx::Rect icon{ box.left + 12.0f * scale, box.top + 8.0f * scale,
                              box.right - 12.0f * scale, box.bottom - 8.0f * scale };
        m_uiHost.Renderer().StrokeRoundedRect(icon, 2.0f * scale, hairline, m_uiHost.ThemeRef().textSecondary);
        m_uiHost.Renderer().FillRoundedRect({ icon.left + 3.0f * scale, icon.top + 3.0f * scale,
                               icon.left + 9.0f * scale, icon.bottom - 3.0f * scale },
                             1.0f * scale, m_uiHost.ThemeRef().accent);
        m_uiHost.Renderer().PopClip();
        return;
    }

    const float header = NavigatorPanel::kHeader * scale;
    m_uiHost.Renderer().FillRect({ box.left, box.top, box.right, box.top + header },
                  m_uiHost.ThemeRef().panelRaised);
    m_uiHost.Renderer().StrokeRoundedRect(box, radius, hairline, m_uiHost.ThemeRef().border);
    gfx::TextStyle caption = m_uiHost.ThemeRef().captionStyle;
    caption.color = m_uiHost.ThemeRef().textSecondary;
    m_uiHost.Text().DrawTextLeft(m_uiHost.Renderer(), { box.left, box.top, box.right - 50.0f * scale, box.top + header },
                        8.0f * scale, L"导航器", caption);

    // 两个标题栏按钮：折叠（横线）与停靠（方框右侧压暗）。
    const float size = 18.0f * scale;
    const float gap = 2.0f * scale;
    const float rightPad = 6.0f * scale;
    const float buttonTop = box.top + (header - size) * 0.5f;
    const gfx::Rect dock{ box.right - rightPad - size, buttonTop, box.right - rightPad,
                          buttonTop + size };
    const gfx::Rect collapse{ dock.left - gap - size, buttonTop, dock.left - gap,
                              buttonTop + size };
    const float centerY = (collapse.top + collapse.bottom) * 0.5f;
    m_uiHost.Renderer().FillRect({ collapse.left + 4.0f * scale, centerY - hairline * 0.5f,
                    collapse.right - 4.0f * scale, centerY + hairline * 0.5f },
                  m_uiHost.ThemeRef().textSecondary);
    const gfx::Rect dockGlyph{ dock.left + 4.0f * scale, dock.top + 4.0f * scale,
                               dock.right - 4.0f * scale, dock.bottom - 4.0f * scale };
    m_uiHost.Renderer().StrokeRoundedRect(dockGlyph, 1.5f * scale, hairline, m_uiHost.ThemeRef().textSecondary);
    m_uiHost.Renderer().FillRect({ dockGlyph.left + dockGlyph.Width() * 0.62f, dockGlyph.top,
                    dockGlyph.right, dockGlyph.bottom },
                  m_uiHost.ThemeRef().textSecondary);

    const float pad = 6.0f * scale;
    const gfx::Rect inner{ box.left + pad, box.top + header + pad, box.right - pad,
                           box.bottom - pad };
    m_uiHost.Renderer().FillRect(inner, { 1.0f, 1.0f, 1.0f, 0.96f });
    gfx::Rect content{};
    float contentScale = 0.0f;
    if (NavigatorFit(inner, content, contentScale))
    {
        PaintNavigatorThumbnail(m_uiHost.Renderer(), content, inner, contentScale);
    }
    m_uiHost.Renderer().PopClip();
}

void Application::PaintNavigatorThumbnail(gfx::UiRenderer& renderer, const gfx::Rect& content,
                                          const gfx::Rect& clip, float scale) const
{
    renderer.PushClip(clip);
    // 叠图沿用图层缩略图；旋转/镜像的四角 UV 与画布一致，缩略图跟着转。
    const gfx::QuadUv uv = m_view.DocumentUv(m_document.Width(), m_document.Height());
    if (m_compositeRender)
    {
        // 合成路径下逐层缩略图无法还原混合模式，直接画整幅合成结果。
        if (m_compositeTexture != nullptr && m_compositeTexture->IsReady())
        {
            renderer.DrawImageQuadCornersPremultiplied(content, uv, { 1.0f, 1.0f, 1.0f, 1.0f },
                                                       m_compositeTexture->View());
        }
    }
    else
    {
        const int layerCount = static_cast<int>(m_document.Layers().size());
        for (int index = layerCount - 1; index >= 0; --index)
        {
            const app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(index)];
            if (layer.group || layer.pixels == nullptr || !LayerEffectivelyVisible(index))
            {
                continue;
            }
            ID3D11ShaderResourceView* view = LayerThumbnailView(layer.id);
            if (view == nullptr)
            {
                continue;
            }
            renderer.DrawImageQuadCorners(content, uv, { 1.0f, 1.0f, 1.0f, layer.opacity },
                                          view);
        }
    }

    // 视口矩形：画布可见区域映射到旋转后的文档坐标，再投到导航器的内容区。
    const gfx::Rect document = m_view.DocumentBounds(m_document.Width(), m_document.Height());
    const float visibleLeft = std::max(document.left, m_canvasBounds.left);
    const float visibleTop = std::max(document.top, m_canvasBounds.top);
    const float visibleRight = std::min(document.right, m_canvasBounds.right);
    const float visibleBottom = std::min(document.bottom, m_canvasBounds.bottom);
    if (visibleRight > visibleLeft && visibleBottom > visibleTop && m_view.zoom > 0.0f)
    {
        const float zoom = m_view.zoom;
        gfx::Rect viewport{
            content.left + (visibleLeft - document.left) / zoom * scale,
            content.top + (visibleTop - document.top) / zoom * scale,
            content.left + (visibleRight - document.left) / zoom * scale,
            content.top + (visibleBottom - document.top) / zoom * scale,
        };
        viewport.left = std::max(viewport.left, content.left);
        viewport.top = std::max(viewport.top, content.top);
        viewport.right = std::min(viewport.right, content.right);
        viewport.bottom = std::min(viewport.bottom, content.bottom);
        if (viewport.Width() > 0.0f && viewport.Height() > 0.0f)
        {
            const float thickness = std::max(1.0f, m_uiHost.DpiScale());
            renderer.FillRect(viewport, { 1.0f, 1.0f, 1.0f, 0.10f });
            renderer.StrokeRoundedRect(viewport, 0.0f, thickness,
                                       { 0.36f, 0.72f, 1.0f, 0.95f });
        }
    }
    renderer.PopClip();
}

void Application::PaintNavigatorContent(gfx::UiRenderer& renderer, const gfx::Rect& inner,
                                        float scale) const
{
    if (inner.IsEmpty())
    {
        return;
    }
    renderer.FillRect(inner, { 1.0f, 1.0f, 1.0f, 0.96f });
    gfx::Rect content{};
    float contentScale = 0.0f;
    if (NavigatorFit(inner, content, contentScale))
    {
        PaintNavigatorThumbnail(renderer, content, inner, contentScale);
    }
    (void)scale;
}

void Application::CenterViewOnNavigator(int x, int y)
{
    gfx::Rect box{};
    gfx::Rect content{};
    float scale = 0.0f;
    if (!NavigatorLayout(box, content, scale) || scale <= 0.0f || m_canvasBounds.IsEmpty())
    {
        return;
    }
    const float viewWidth = m_view.RotatedWidth(m_document.Width(), m_document.Height());
    const float viewHeight = m_view.RotatedHeight(m_document.Width(), m_document.Height());
    const float targetX =
        std::clamp((static_cast<float>(x) - content.left) / scale, 0.0f, viewWidth);
    const float targetY =
        std::clamp((static_cast<float>(y) - content.top) / scale, 0.0f, viewHeight);
    m_view.offsetX =
        m_canvasBounds.left + m_canvasBounds.Width() * 0.5f - targetX * m_view.zoom;
    m_view.offsetY =
        m_canvasBounds.top + m_canvasBounds.Height() * 0.5f - targetY * m_view.zoom;
    m_view.ClampTo(m_canvasBounds, m_document.Width(), m_document.Height(), 48.0f * m_uiHost.DpiScale());
    m_viewAutoFit = false;
    m_state.zoom = m_view.zoom;
    Invalidate();
}

void Application::DockNavigator()
{
    if (m_navigatorDocked && m_appUi.layoutCtrl.Visible(area::kNavigator))
    {
        return;
    }
    m_navigatorDocked = true;
    m_state.showNavigator = true;
    m_appUi.navigatorPanel->CancelPointer();
    if (!m_appUi.layoutCtrl.SetVisible(area::kNavigator, true))
    {
        SLG_LOG_WARN("navigator dock failed");
        return;
    }
    m_appUi.layoutCtrl.ClearMaximized();
    CommitLayoutChange();
    SLG_LOG_INFO("navigator docked");
}

void Application::FloatNavigator()
{
    m_navigatorDocked = false;
    m_state.showNavigator = true;
    m_appUi.navigatorPanel->CancelPointer();
    if (m_appUi.layoutCtrl.Maximized() == area::kNavigator)
    {
        m_appUi.layoutCtrl.ClearMaximized();
    }
    const bool removed = m_appUi.layoutCtrl.SetVisible(area::kNavigator, false);
    if (removed)
    {
        CommitLayoutChange();
    }
    else
    {
        SaveWorkspace();
        Invalidate();
    }
    SLG_LOG_INFO("navigator floating");
}

void Application::OnNavigatorClick(void* context, ui::WidgetId id)
{
    if (id == app::widget::kNavigatorFloat)
    {
        static_cast<Application*>(context)->FloatNavigator();
    }
}

void Application::OnNavigatorCenter(void* context, float x, float y)
{
    static_cast<Application*>(context)->CenterViewOnNavigator(static_cast<int>(x),
                                                              static_cast<int>(y));
}

void Application::DrawCanvasView()
{
    if (m_canvasBounds.IsEmpty() || !m_uiHost.D3D().IsReady())
    {
        return;
    }
    if (!HasDocument())
    {
        // 空白工作区：不画画布，改画欢迎页（新建 / 打开 / 最近文件）。
        DrawWelcomeScreen();
        return;
    }
    if (!m_view.IsReady())
    {
        return;
    }

    // 图层删掉之后瓦片缓存里可能还留着对应条目，顺手回收，免得显存随增删累积。
    if (m_layerTiles.size() > m_document.Layers().size())
    {
        for (auto it = m_layerTiles.begin(); it != m_layerTiles.end();)
        {
            it = LayerIndexOfId(it->first) < 0 ? m_layerTiles.erase(it) : std::next(it);
        }
    }

    const gfx::Rect document = m_view.DocumentBounds(m_document.Width(), m_document.Height());
    // 旋转/镜像后四角 UV 不再是轴对齐矩形，按逐角 UV 贴图。
    const gfx::QuadUv documentUv = m_view.DocumentUv(m_document.Width(), m_document.Height());
    const float scale = m_uiHost.DpiScale();
    const float shadow = 14.0f * scale;

    m_uiHost.Renderer().PushClip(m_canvasBounds);
    m_uiHost.Renderer().FillRoundedRect(
        { document.left - shadow, document.top - shadow,
          document.right + shadow, document.bottom + shadow },
        m_uiHost.ThemeRef().cornerRadius * scale, { 0.0f, 0.0f, 0.0f, 0.32f });
    DrawDocumentBackground(document);

    // 列表开头是最上层、末尾是最下层：倒着画，先落最下面的，再一层层盖上去。
    const bool composite = NeedsCpuComposite();
    if (composite != m_compositeRender)
    {
        // 两条路径都在消费图层像素的脏记录，切换后对方的缓存不可信，整体重建。
        m_compositeRender = composite;
        DiscardLayerTextures();
        InvalidateComposite();
    }

    if (composite)
    {
        // 非普通混合模式与下层像素相关，只能整幅合成后贴一张图。
        gfx::Texture2D* texture = CompositeTexture();
        if (texture != nullptr && texture->IsReady())
        {
            // 最近邻取样只给二值笔放大查看：像素画要清晰的像素块。普通画笔的柔边
            // 一旦被最近邻放大就会量化成台阶，看起来就是明显的锯齿。
            const bool pixelArt = m_state.activeTool == kToolBinPen && m_view.zoom >= 1.0f;
            const gfx::UiRenderer::TextureSampling sampling =
                pixelArt ? gfx::UiRenderer::TextureSampling::Nearest
                         : gfx::UiRenderer::TextureSampling::Linear;
            m_uiHost.Renderer().DrawImageQuadCornersPremultiplied(
                document, documentUv, { 1.0f, 1.0f, 1.0f, 1.0f }, texture->View(), sampling);
        }
    }
    else
    {
        // 有格子需要重建（换文档、撤销、渲染路径切换）时统一扫一遍内容，
        // 之后每层只传自己的脏矩形。全透明的格子不分配纹理。
        RebuildLayerTiles();
        const int layerCount = static_cast<int>(m_document.Layers().size());
        for (int index = layerCount - 1; index >= 0; --index)
        {
            const app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(index)];
            if (layer.group || layer.pixels == nullptr || !LayerEffectivelyVisible(index))
            {
                continue;
            }
            // 这一层自己记的脏矩形：别的层画过什么与它无关，各传各的格子。
            UpdateLayerTiles(layer);
            // 不透明度直接乘到取样颜色上，等价于 source-over 时乘在源 alpha 上。
            DrawLayerTiles(layer, layer.opacity);
        }
    }

    if (m_state.showGrid)
    {
        // 网格间距以文档像素为单位，由设置对话框配置；下限 1 避免死循环。
        float gridStep = static_cast<float>(std::max(1, m_state.gridSize));
        // 缩小时线距不足约 10 屏幕像素会糊成一片：按 2 的倍数合并网格线，
        // 合并后的线仍落在原网格尺寸的整数倍上，放大回去就恢复细网格。
        constexpr float kMinGridScreenSpacing = 10.0f;
        while (gridStep * m_view.zoom < kMinGridScreenSpacing && gridStep < 1.0e7f)
        {
            gridStep *= 2.0f;
        }
        const float lineWidth = std::max(1.0f, scale);
        const gfx::Color gridColor = m_uiHost.ThemeRef().gridLine;

        m_uiHost.Renderer().PushClip(document);
        // 网格线跟着画布一起转：端点走视图变换，90° 倍数下仍是横线或竖线。
        const auto drawGridLine = [&](float fromX, float fromY, float toX, float toY)
        {
            float x0 = 0.0f;
            float y0 = 0.0f;
            float x1 = 0.0f;
            float y1 = 0.0f;
            m_view.DocumentToScreen(fromX, fromY, m_document.Width(), m_document.Height(), x0, y0);
            m_view.DocumentToScreen(toX, toY, m_document.Width(), m_document.Height(), x1, y1);
            if (std::abs(x1 - x0) < 0.5f)
            {
                m_uiHost.Renderer().FillRect({ x0, std::min(y0, y1), x0 + lineWidth, std::max(y0, y1) },
                              gridColor);
            }
            else
            {
                m_uiHost.Renderer().FillRect({ std::min(x0, x1), y0, std::max(x0, x1), y0 + lineWidth },
                              gridColor);
            }
        };
        for (float docX = gridStep; docX < static_cast<float>(m_document.Width());
             docX += gridStep)
        {
            drawGridLine(docX, 0.0f, docX, static_cast<float>(m_document.Height()));
        }
        for (float docY = gridStep; docY < static_cast<float>(m_document.Height());
             docY += gridStep)
        {
            drawGridLine(0.0f, docY, static_cast<float>(m_document.Width()), docY);
        }
        m_uiHost.Renderer().PopClip();
    }

    if ((m_state.showPixelGrid || m_state.activeTool == kToolBinPen) &&
        m_view.zoom >= static_cast<float>(m_state.pixelGridThreshold))
    {
        // 逐像素网格：视图菜单可手动开启；二值笔用于像素画，选中时自动开启。
        // 单个像素放大到足够大才画，与上面的常规网格相互独立，可以同时显示。
        float docX0 = 0.0f;
        float docY0 = 0.0f;
        float docX1 = 0.0f;
        float docY1 = 0.0f;
        m_view.ScreenToDocument(m_canvasBounds.left, m_canvasBounds.top, m_document.Width(),
                                m_document.Height(), docX0, docY0);
        m_view.ScreenToDocument(m_canvasBounds.right, m_canvasBounds.bottom, m_document.Width(),
                                m_document.Height(), docX1, docY1);
        // 90° 倍数旋转下屏幕矩形仍对应文档里的轴对齐矩形，取两角即可得可视范围。
        const float left = std::max(0.0f, std::min(docX0, docX1));
        const float top = std::max(0.0f, std::min(docY0, docY1));
        const float right =
            std::min(static_cast<float>(m_document.Width()), std::max(docX0, docX1));
        const float bottom =
            std::min(static_cast<float>(m_document.Height()), std::max(docY0, docY1));
        if (right > left && bottom > top)
        {
            const gfx::Color pixelGridColor = m_uiHost.ThemeRef().gridLine;
            const auto drawPixelLine = [&](float fromX, float fromY, float toX, float toY)
            {
                float x0 = 0.0f;
                float y0 = 0.0f;
                float x1 = 0.0f;
                float y1 = 0.0f;
                m_view.DocumentToScreen(fromX, fromY, m_document.Width(), m_document.Height(),
                                        x0, y0);
                m_view.DocumentToScreen(toX, toY, m_document.Width(), m_document.Height(), x1,
                                        y1);
                // 线宽固定 1 物理像素，放大后不会把相邻像素块吃掉。
                if (std::abs(x1 - x0) < 0.5f)
                {
                    m_uiHost.Renderer().FillRect(
                        { x0, std::min(y0, y1), x0 + 1.0f, std::max(y0, y1) },
                        pixelGridColor);
                }
                else
                {
                    m_uiHost.Renderer().FillRect(
                        { std::min(x0, x1), y0, std::max(x0, x1), y0 + 1.0f },
                        pixelGridColor);
                }
            };
            m_uiHost.Renderer().PushClip(document);
            const int firstX = static_cast<int>(std::ceil(left));
            const int lastX = static_cast<int>(std::floor(right));
            for (int x = firstX; x <= lastX; ++x)
            {
                drawPixelLine(static_cast<float>(x), top, static_cast<float>(x), bottom);
            }
            const int firstY = static_cast<int>(std::ceil(top));
            const int lastY = static_cast<int>(std::floor(bottom));
            for (int y = firstY; y <= lastY; ++y)
            {
                drawPixelLine(left, static_cast<float>(y), right, static_cast<float>(y));
            }
            m_uiHost.Renderer().PopClip();
        }
    }

    DrawSelectionOverlay();
    DrawShapeEditOverlay();
    DrawShapeOverlay();
    DrawCurveOverlay();
    DrawPolylineOverlay();
    DrawNavigator();

    // 调直径时圆环固定在按下点（圆心不动、半径跟着光标），其它时候跟着光标走。
    const bool sizing = m_brushSizeDrag;
    const bool ringTool =
        IsBrushTool(m_state.activeTool) || m_state.activeTool == kToolLine ||
        m_state.activeTool == kToolRect || m_state.activeTool == kToolEllipse ||
        m_state.activeTool == kToolCurve || m_state.activeTool == kToolPolyline;
    if (sizing ||
        (m_cursorInCanvas && !NavigatorContains(m_cursorX, m_cursorY) && ringTool))
    {
        const float radius = m_brush.radius * m_view.zoom;
        const float centerX =
            sizing ? static_cast<float>(m_brushSizeDragX) : static_cast<float>(m_cursorX);
        const float centerY =
            sizing ? static_cast<float>(m_brushSizeDragY) : static_cast<float>(m_cursorY);
        // 调直径时圆圈就是唯一的反馈，半径再小也要画出来，光标才总是贴得住圆周。
        if (radius >= 2.0f || sizing)
        {
            const gfx::Rect ring{ centerX - radius, centerY - radius,
                                  centerX + radius, centerY + radius };
            const float thickness = std::max(1.0f, scale);
            m_uiHost.Renderer().StrokeRoundedRect(
                { ring.left - thickness, ring.top - thickness,
                  ring.right + thickness, ring.bottom + thickness },
                radius + thickness, thickness, { 0.0f, 0.0f, 0.0f, 0.45f });
            m_uiHost.Renderer().StrokeRoundedRect(ring, radius, thickness, { 1.0f, 1.0f, 1.0f, 0.85f });
        }
        if (sizing)
        {
            DrawBrushSizeLabel(centerX, centerY, radius, scale);
        }
    }
    m_uiHost.Renderer().PopClip();
}

// 拖动调直径时的读数：贴在圆周右下外侧，随圆心走，不挡圆环也不挡光标。
void Application::DrawBrushSizeLabel(float centerX, float centerY, float radius, float scale)
{
    const int diameter = static_cast<int>(std::lround(m_brush.radius * 2.0f));
    const std::wstring label = std::to_wstring(diameter) + L" px";

    const ui::Theme& theme = m_uiHost.ThemeRef();
    gfx::TextStyle style = theme.captionStyle;
    // 底色固定成半透明黑、文字固定白：这块读数要压在任意画布像素上，
    // 跟着主题走会在浅色主题里变成黑底黑字。
    style.color = { 1.0f, 1.0f, 1.0f, 0.95f };

    const float padX = 6.0f * scale;
    const float padY = 3.0f * scale;
    const float width = m_uiHost.Text().MeasureWidth(label, style) + padX * 2.0f;
    const float height = m_uiHost.Text().LineHeight(style) + padY * 2.0f;
    // 45° 方向贴着圆周外侧；半径很小时仍与圆心拉开一点，免得压住光标。
    const float offset = std::max(radius, 8.0f * scale) * 0.7071f + 6.0f * scale;
    float left = centerX + offset;
    float top = centerY + offset;
    // 画布边缘处夹回可视范围，读数不会被裁掉半截。
    left = std::clamp(left, m_canvasBounds.left,
                      std::max(m_canvasBounds.left, m_canvasBounds.right - width));
    top = std::clamp(top, m_canvasBounds.top,
                     std::max(m_canvasBounds.top, m_canvasBounds.bottom - height));

    const gfx::Rect bounds{ left, top, left + width, top + height };
    const float corner = 4.0f * scale;
    m_uiHost.Renderer().FillRoundedRect(bounds, corner, { 0.0f, 0.0f, 0.0f, 0.62f });
    m_uiHost.Renderer().StrokeRoundedRect(bounds, corner, std::max(1.0f, scale),
                                          { 1.0f, 1.0f, 1.0f, 0.25f });
    m_uiHost.Text().DrawTextLeft(m_uiHost.Renderer(), bounds, padX, label, style);
}

void Application::DrawDocumentBackground(const gfx::Rect& document)
{
    if (m_document.Background().a < 1.0f)
    {
        // 交替方格表示透明区域：格子对齐文档原点，只覆盖纸张与当前视口的交集。
        const gfx::Rect visible{
            std::max(document.left, m_canvasBounds.left),
            std::max(document.top, m_canvasBounds.top),
            std::min(document.right, m_canvasBounds.right),
            std::min(document.bottom, m_canvasBounds.bottom) };
        if (!visible.IsEmpty())
        {
            const float area = std::max(visible.Width() * visible.Height(), 1.0f);
            // 缩小时自动放大格子，把每帧的填充次数控制在几千次。
            const float cell = std::max(12.0f * m_uiHost.DpiScale(), std::sqrt(area / 4096.0f));
            const gfx::Color light{ 0.86f, 0.86f, 0.87f, 1.0f };
            const gfx::Color dark{ 0.72f, 0.73f, 0.75f, 1.0f };
            const int firstColumn =
                static_cast<int>(std::floor((visible.left - document.left) / cell));
            const int lastColumn =
                static_cast<int>(std::ceil((visible.right - document.left) / cell));
            const int firstRow = static_cast<int>(std::floor((visible.top - document.top) / cell));
            const int lastRow = static_cast<int>(std::ceil((visible.bottom - document.top) / cell));
            for (int row = firstRow; row < lastRow; ++row)
            {
                for (int column = firstColumn; column < lastColumn; ++column)
                {
                    const gfx::Rect tile{
                        std::max(document.left + static_cast<float>(column) * cell, visible.left),
                        std::max(document.top + static_cast<float>(row) * cell, visible.top),
                        std::min(document.left + static_cast<float>(column + 1) * cell,
                                 visible.right),
                        std::min(document.top + static_cast<float>(row + 1) * cell,
                                 visible.bottom) };
                    if (!tile.IsEmpty())
                    {
                        m_uiHost.Renderer().FillRect(tile, (row + column) % 2 == 0 ? light : dark);
                    }
                }
            }
        }
    }
    if (m_document.Background().a > 0.0f)
    {
        m_uiHost.Renderer().FillRect(document, m_document.Background());
    }
}

void Application::ApplyBrushSettings()
{
    // 位置→半径与半径→位置的换算各只有一处（StrokeRadiusForTool 与 SetBrushRadius），
    // StepBrushSize、Ctrl+Alt 拖直径、属性面板都走同一条曲线。
    // 半径按工具自己的量程换算：二值笔只在 1~10px 直径这一档，
    // 其余工具走全范围。
    m_brush.radius = StrokeRadiusForTool(m_state.activeTool, m_state.SizeSlot());
    m_brush.opacity = std::clamp(m_state.brushOpacity, 0.05f, 1.0f);
    // 二值笔没有独立管线，只换三个算子；这一个开关决定 Dab/StrokeTo 走哪条分支。
    m_brush.binary = m_state.activeTool == kToolBinPen;
    // 硬度按工具取：喷枪是它自己那份（默认 0，柔边），其余工具用画笔的。
    // 二值笔的"硬度"就是硬掩码本身，取值不参与计算，给满值让语义直观。
    m_brush.hardness =
        m_brush.binary ? 1.0f : std::clamp(m_state.HardnessSlot(), 0.0f, 1.0f);
    // 间距是相邻落点的距离占直径的比例：Brush 里按直径换算，喷枪靠它把柔边叠出来。
    // 与硬度一样按工具取，喷枪调过的间距不会带到画笔上。
    // 二值笔的间距不是用户参数（按尺寸在 0.2 / 0.06 两档之间插值），固定取中间值；
    // 共用画笔那份会让用户把它的线调到断续，与二值笔"实心线"的手感相反。
    m_brush.spacing = m_brush.binary
                          ? kBinPenSpacing
                          : std::clamp(m_state.SpacingSlot(), kBrushSpacingMin, kBrushSpacingMax);
    m_brush.color = m_state.brushColor;
    m_brush.pressureSize = std::clamp(m_state.brushPressureSize, 0.0f, 1.0f);
    m_brush.pressureOpacity = std::clamp(m_state.brushPressureOpacity, 0.0f, 1.0f);
    // 滑杆中点对应指数 1（线性），两端为 1/4 与 4 倍，等比分布便于两端细调。
    m_brush.pressureCurve =
        std::exp2((std::clamp(m_state.brushPressureCurve, 0.0f, 1.0f) - 0.5f) * 4.0f);
    m_stabilizerLevel = std::clamp(m_state.brushStabilizer, 0.0f, 1.0f) * 16.0f;
    m_brush.tipTexture = std::clamp(m_state.brushTipTexture, 0.0f, 1.0f);
    m_brush.paperTexture = std::clamp(m_state.brushPaperTexture, 0.0f, 1.0f);
    m_brush.mixing = std::clamp(m_state.brushMixing, 0.0f, 1.0f);
    m_brush.dilution = std::clamp(m_state.brushDilution, 0.0f, 1.0f);
    m_brush.colorExtend = std::clamp(m_state.brushColorExtend, 0.0f, 1.0f);
    m_state.brushRadius = m_brush.radius;
    m_state.brushOpacity = m_brush.opacity;
    // 二值笔的硬度与间距是派生的固定值，不是用户参数，写回会改掉画笔那一份。
    if (!m_brush.binary)
    {
        m_state.HardnessSlot() = m_brush.hardness;
        m_state.SpacingSlot() = m_brush.spacing;
    }
    m_state.brushPressureSize = m_brush.pressureSize;
    m_state.brushPressureOpacity = m_brush.pressureOpacity;
    m_state.brushTipTexture = m_brush.tipTexture;
    m_state.brushPaperTexture = m_brush.paperTexture;
    m_state.brushMixing = m_brush.mixing;
    m_state.brushDilution = m_brush.dilution;
    m_state.brushColorExtend = m_brush.colorExtend;
}

void Application::SetBrushRadius(float radius)
{
    // 半径是唯一事实来源，滑杆位置由同一条曲线反算回去，几处入口不会对不上。
    // 量程按当前工具取：二值笔只有 1~10px，反算出的位置才不会落到别的档位。
    const BrushRadiusRange range = BrushRadiusRangeFor(m_state.activeTool);
    const float target = std::clamp(radius, range.min, range.max);
    if (std::abs(target - m_brush.radius) < 1e-3f)
    {
        return;
    }

    m_brush.radius = target;
    const float unit = (target - range.min) / (range.max - range.min);
    // 位置写回当前工具那一份：二值笔的刻度与画笔不同，共用会把画笔尺寸一起改掉。
    m_state.SizeSlot() = std::clamp(kBrushSizeCurve.ToPosition(unit), 0.0f, 1.0f);
    ApplyBrushSettings();
    Invalidate();
}

void Application::StepBrushSize(float ratio)
{
    if (!(ratio > 0.0f))
    {
        return;
    }

    // 在半径空间等比步进：2px 附近不会一步跳到 16px，80px 附近也不会磨半天。
    const float before = m_brush.radius;
    SetBrushRadius(before * ratio);
    if (std::abs(m_brush.radius - before) >= 1e-4f)
    {
        SLG_LOG_INFO("brush size: {:.1f} px", static_cast<double>(m_brush.radius));
    }
}


} // namespace app
