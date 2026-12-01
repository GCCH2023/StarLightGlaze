#include "app/Application.h"

#include "app/ApplicationInternal.h"
#include "core/Log.h"
#include "core/Text.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <utility>
#include <vector>

namespace app
{

bool Application::HasSelection() const
{
    return m_selection != nullptr && !m_selection->Empty() &&
           m_selection->Width() == m_document.Width() &&
           m_selection->Height() == m_document.Height();
}

const paint::SelectionMask* Application::CurrentSelection() const
{
    return HasSelection() ? m_selection.get() : nullptr;
}

std::shared_ptr<paint::SelectionMask> Application::CreateSelectionMask() const
{
    auto mask = std::make_shared<paint::SelectionMask>();
    if (!mask->Reset(m_document.Width(), m_document.Height()))
    {
        return nullptr;
    }
    return mask;
}

void Application::RefreshSelectionOutline()
{
    m_selectionOutlineH.clear();
    m_selectionOutlineV.clear();
    if (m_selection != nullptr && !m_selection->Empty())
    {
        paint::BuildSelectionOutline(*m_selection, m_selectionOutlineH, m_selectionOutlineV);
    }
}

void Application::SetSelection(std::shared_ptr<paint::SelectionMask> selection,
                               bool recordHistory)
{
    // 空掩码与"没有选区"是同一种状态，不保留一个永远无用的整幅缓冲。
    if (selection != nullptr && selection->Empty())
    {
        selection.reset();
    }

    const bool changed =
        (m_selection == nullptr) != (selection == nullptr) ||
        (m_selection != nullptr && selection != nullptr && !m_selection->SameAs(*selection));

    if (changed)
    {
        ++m_contentRevision;
    }
    m_selection = std::move(selection);
    RefreshSelectionOutline();
    SyncSelectionAntsTimer();
    Invalidate();
    if (recordHistory && changed)
    {
        RecordHistory(L"选区");
    }
}

void Application::RestoreSelection(std::shared_ptr<paint::SelectionMask> selection)
{
    m_selection = std::move(selection);
    RefreshSelectionOutline();
    SyncSelectionAntsTimer();
}

void Application::SelectAllPixels()
{
    auto mask = CreateSelectionMask();
    if (mask == nullptr || !mask->SelectAll())
    {
        SLG_LOG_WARN("selection select all failed: {}x{}", m_document.Width(), m_document.Height());
        return;
    }
    SetSelection(std::move(mask), true);
    SLG_LOG_INFO("selection: select all {}x{}", m_document.Width(), m_document.Height());
}

void Application::DeselectSelection()
{
    if (!HasSelection())
    {
        return;
    }
    SetSelection(nullptr, true);
    SLG_LOG_INFO("selection: cleared");
}

void Application::InvertSelection()
{
    if (!HasSelection())
    {
        return;
    }
    auto mask = CreateSelectionMask();
    if (mask == nullptr || !mask->CopyFrom(*m_selection))
    {
        SLG_LOG_WARN("selection invert failed: no memory");
        return;
    }
    mask->Invert();
    const bool empty = mask->Empty();
    SetSelection(std::move(mask), true);
    SLG_LOG_INFO("selection: inverted (empty {})", empty);
}

void Application::ToggleSelectionOutline()
{
    m_selectionShowOutline = !m_selectionShowOutline;
    SyncSelectionAntsTimer();
    Invalidate();
    SLG_LOG_INFO("selection outline: {}", m_selectionShowOutline ? "shown" : "hidden");
}

void Application::BeginSelectionDrag(int x, int y)
{
    float documentX = 0.0f;
    float documentY = 0.0f;
    m_view.ScreenToDocument(static_cast<float>(x), static_cast<float>(y), m_document.Width(),
                            m_document.Height(), documentX, documentY);
    const bool add = m_windowHost->Modifiers().shift;
    const bool subtract = m_windowHost->Modifiers().alt;
    BeginSelectionAt(documentX, documentY, add, subtract);
}

void Application::BeginSelectionAt(float documentX, float documentY, bool add, bool subtract)
{
    if (m_document.Width() <= 0 || m_document.Height() <= 0)
    {
        return;
    }
    BeginToolSession(ToolSession::Selection);
    m_selectLasso = m_state.activeTool == app::kToolLasso;
    m_selectAdd = add;
    m_selectSubtract = subtract && !add;
    m_selectStartX = std::clamp(documentX, 0.0f, static_cast<float>(m_document.Width()));
    m_selectStartY = std::clamp(documentY, 0.0f, static_cast<float>(m_document.Height()));
    m_selectCurrentX = m_selectStartX;
    m_selectCurrentY = m_selectStartY;
    m_selectBase.reset();
    if ((m_selectAdd || m_selectSubtract) && HasSelection())
    {
        m_selectBase = m_selection;
    }
    m_selectPath.clear();
    if (m_selectLasso)
    {
        m_selectPath.push_back({ m_selectStartX, m_selectStartY });
    }
    // 套索一开始就要让走马灯转起来：此时还没有已落地的选区，定时器只能由预览驱动。
    SyncSelectionAntsTimer();
    Invalidate();
    SLG_LOG_INFO("selection drag started: {} at {:.1f}, {:.1f}", m_selectLasso ? "lasso" : "marquee",
                m_selectStartX, m_selectStartY);
}

void Application::UpdateSelectionDrag(int x, int y)
{
    float documentX = 0.0f;
    float documentY = 0.0f;
    m_view.ScreenToDocument(static_cast<float>(x), static_cast<float>(y), m_document.Width(),
                            m_document.Height(), documentX, documentY);
    UpdateSelectionAt(documentX, documentY);
}

void Application::UpdateSelectionAt(float documentX, float documentY)
{
    if (!ToolSessionActive(ToolSession::Selection))
    {
        return;
    }
    m_selectCurrentX = std::clamp(documentX, 0.0f, static_cast<float>(m_document.Width()));
    m_selectCurrentY = std::clamp(documentY, 0.0f, static_cast<float>(m_document.Height()));
    if (m_selectLasso)
    {
        // 高频鼠标事件不必每个都留：间距太近的点对轮廓没有贡献。
        const paint::SelectionPoint last = m_selectPath.empty()
                                               ? paint::SelectionPoint{ m_selectStartX,
                                                                        m_selectStartY }
                                               : m_selectPath.back();
        const float dx = m_selectCurrentX - last.x;
        const float dy = m_selectCurrentY - last.y;
        if (dx * dx + dy * dy >= 2.25f)
        {
            m_selectPath.push_back({ m_selectCurrentX, m_selectCurrentY });
        }
    }
    Invalidate();
}

void Application::EndSelectionDrag()
{
    EndSelection();
}

void Application::EndSelection()
{
    if (!ToolSessionActive(ToolSession::Selection))
    {
        return;
    }
    EndToolSession(ToolSession::Selection);

    auto shape = CreateSelectionMask();
    if (shape == nullptr)
    {
        SLG_LOG_WARN("selection skipped: no memory for {}x{}", m_document.Width(),
                    m_document.Height());
        m_selectBase.reset();
        m_selectPath.clear();
        m_selectLasso = false;
        m_selectAdd = false;
        m_selectSubtract = false;
        SyncSelectionAntsTimer();
        return;
    }

    if (m_selectLasso)
    {
        if (m_selectPath.size() >= 3)
        {
            shape->FillPolygon(m_selectPath.data(), m_selectPath.size());
        }
    }
    else
    {
        const int left = static_cast<int>(
            std::floor(std::min(m_selectStartX, m_selectCurrentX)));
        const int top = static_cast<int>(
            std::floor(std::min(m_selectStartY, m_selectCurrentY)));
        const int right = static_cast<int>(
            std::ceil(std::max(m_selectStartX, m_selectCurrentX)));
        const int bottom = static_cast<int>(
            std::ceil(std::max(m_selectStartY, m_selectCurrentY)));
        shape->FillRect(left, top, right, bottom);
    }

    std::shared_ptr<paint::SelectionMask> result = std::move(shape);
    if ((m_selectAdd || m_selectSubtract) && m_selectBase != nullptr)
    {
        auto combined = CreateSelectionMask();
        if (combined != nullptr && combined->CopyFrom(*m_selectBase))
        {
            if (m_selectAdd)
            {
                combined->UnionWith(*result);
            }
            else
            {
                combined->Subtract(*result);
            }
            result = std::move(combined);
        }
    }

    const bool empty = result->Empty();
    const gfx::Rect bounds = result->Bounds();
    const bool combineAdd = m_selectAdd;
    const bool combineSubtract = m_selectSubtract;
    const bool lasso = m_selectLasso;
    m_selectBase.reset();
    m_selectPath.clear();
    m_selectLasso = false;
    m_selectAdd = false;
    m_selectSubtract = false;

    // 单击且没有按住合并键时清掉选区：与常见选区工具的手感一致。
    SetSelection(empty ? nullptr : std::move(result), true);
    SLG_LOG_INFO("selection: {} {} ({:.0f},{:.0f} - {:.0f},{:.0f}, empty {})",
                lasso ? "lasso" : "marquee",
                combineSubtract ? "subtract" : (combineAdd ? "add" : "replace"), bounds.left,
                bounds.top, bounds.right, bounds.bottom, empty);
    Invalidate();
}

void Application::CancelSelectionDrag()
{
    if (!ToolSessionActive(ToolSession::Selection))
    {
        return;
    }
    EndToolSession(ToolSession::Selection);
    m_selectBase.reset();
    m_selectPath.clear();
    m_selectLasso = false;
    m_selectAdd = false;
    m_selectSubtract = false;
    // 取消后既是"没有套索在拖"，也可能已经没有已落地边界，两处都要让定时器停。
    SyncSelectionAntsTimer();
    Invalidate();
    SLG_LOG_INFO("selection drag cancelled");
}

namespace
{

// 选区边框的走马灯两色：沿 (x + y) 方向每 8 个屏幕像素完成一次黑白循环，
// 与画布缩放无关，所以放大缩小时条纹疏密不变、线宽也不抖。
constexpr gfx::Color kAntsLight{ 1.0f, 1.0f, 1.0f, 1.0f };
constexpr gfx::Color kAntsDark{ 0.0f, 0.0f, 0.0f, 1.0f };
// 走马灯每隔这么久前进一格：约每秒走 25 个屏幕像素。
constexpr uint32_t kSelectionAntsIntervalMs = 40;

} // namespace

float Application::SelectionStrokeWidth() const
{
    // 以文档像素为准：缩小时保底 1 个屏幕像素（否则缩到 10% 边框就没了），
    // 放大时最多 2 个，避免高倍缩放下压住画面。取整段固定值，缩放过程中不会忽粗忽细。
    return std::clamp(m_view.zoom, 1.0f, 2.0f);
}

void Application::DrawStrokeSegment(float fromX, float fromY, float toX, float toY, float width,
                                    const gfx::Color& color)
{
    const float dx = toX - fromX;
    const float dy = toY - fromY;
    const float length = std::sqrt(dx * dx + dy * dy);
    if (length < 0.01f || width <= 0.0f)
    {
        return;
    }
    // 以线段中点为中心、沿线段方向旋转的矩形：一段线就是一个图元，
    // 不再是沿路径撒一串小方块，所以不会出现间隔与粗细跳动。
    const float half = width * 0.5f;
    const float centerX = (fromX + toX) * 0.5f;
    const float centerY = (fromY + toY) * 0.5f;
    m_uiHost.Renderer().FillRotatedRoundRect({ centerX - length * 0.5f, centerY - half,
                                centerX + length * 0.5f, centerY + half },
                              std::atan2(dy, dx), 0.0f, color);
}

void Application::DrawSelectionStroke(float fromX, float fromY, float toX, float toY,
                                      const gfx::Color& color)
{
    DrawStrokeSegment(fromX, fromY, toX, toY, SelectionStrokeWidth(), color);
}

void Application::DrawGuideLine(float fromX, float fromY, float toX, float toY)
{
    DrawStrokeSegment(fromX, fromY, toX, toY, std::max(1.0f, m_uiHost.DpiScale()),
                      { 0.0f, 0.0f, 0.0f, 0.85f });
}

void Application::DrawGuideDashedLine(float fromX, float fromY, float toX, float toY)
{
    // 黑底 + 白短划：短划首尾相接，不再是按固定步长撒点，深浅画布上都不会断成一串碎点。
    DrawGuideLine(fromX, fromY, toX, toY);
    const float dx = toX - fromX;
    const float dy = toY - fromY;
    const float length = std::sqrt(dx * dx + dy * dy);
    if (length < 0.5f)
    {
        return;
    }
    const float ux = dx / length;
    const float uy = dy / length;
    const float width = std::max(1.0f, m_uiHost.DpiScale());
    const float dash = 6.0f * m_uiHost.DpiScale();
    const float period = dash * 2.0f;
    const gfx::Color white{ 0.97f, 0.97f, 0.97f, 1.0f };
    for (float start = 0.0f; start < length; start += period)
    {
        const float end = std::min(length, start + dash);
        DrawStrokeSegment(fromX + ux * start, fromY + uy * start, fromX + ux * end,
                          fromY + uy * end, width, white);
    }
}

int Application::SelectionAntsIndexAt(float screenX, float screenY) const
{
    // 图案只看屏幕坐标的整数部分：2 * (x + y) 每走 1 个像素跳两级，
    // 于是沿任何方向都是 4 像素亮、4 像素暗，缩放后疏密不变。
    return ((static_cast<int>(std::floor(screenX)) + static_cast<int>(std::floor(screenY))) * 2 -
            m_selectionAntsPhase) &
           15;
}

gfx::Color Application::SelectionAntsColor(float screenX, float screenY) const
{
    return SelectionAntsIndexAt(screenX, screenY) < 8 ? kAntsLight : kAntsDark;
}

void Application::DrawSelectionAntsSpan(float fromX, float fromY, float toX, float toY)
{
    const float dx = toX - fromX;
    const float dy = toY - fromY;
    const float length = std::sqrt(dx * dx + dy * dy);
    if (length < 0.5f)
    {
        return;
    }
    const float ux = dx / length;
    const float uy = dy / length;
    // 条纹固定 4 个屏幕像素一段：图案索引在一段之内落在同一半区，段内只用一种颜色，
    // 段与段首尾相接（各让出半个像素）就得到连续的黑白条纹。
    constexpr float kSegmentPixels = 4.0f;
    const int segments = std::max(1, static_cast<int>(std::ceil(length / kSegmentPixels)));
    const float unit = length / static_cast<float>(segments);
    for (int i = 0; i < segments; ++i)
    {
        const float start = static_cast<float>(i) * unit;
        const float end = (i + 1 == segments) ? length : static_cast<float>(i + 1) * unit;
        const float mid = (start + end) * 0.5f;
        DrawSelectionStroke(fromX + ux * (start - 0.5f), fromY + uy * (start - 0.5f),
                            fromX + ux * (end + 0.5f), fromY + uy * (end + 0.5f),
                            SelectionAntsColor(fromX + ux * mid, fromY + uy * mid));
    }
}

void Application::DrawSelectionAntsPolyline(const std::vector<paint::SelectionPoint>& screenPath,
                                            bool closed)
{
    if (screenPath.size() < 2)
    {
        return;
    }
    const auto colorOf = [](int index)
    {
        return index < 8 ? kAntsLight : kAntsDark;
    };
    // 套索采样点的间距只有一两个像素，按点逐段取色会画成一串碎短划。
    // 这里沿线段每 1 个屏幕像素采一次色，把同色的连续小段并成一条线再画：
    // 条纹长度与已落地的边界完全一致，顶点处也不会另起一段。
    const std::size_t count = screenPath.size();
    const std::size_t edges = closed ? count : count - 1;
    for (std::size_t i = 0; i < edges; ++i)
    {
        const paint::SelectionPoint& from = screenPath[i];
        const paint::SelectionPoint& to = screenPath[(i + 1) % count];
        const float dx = to.x - from.x;
        const float dy = to.y - from.y;
        const float length = std::sqrt(dx * dx + dy * dy);
        if (length < 0.01f)
        {
            continue;
        }
        const float ux = dx / length;
        const float uy = dy / length;
        int runIndex = SelectionAntsIndexAt(from.x + ux * 0.5f, from.y + uy * 0.5f);
        float runStart = 0.0f;
        for (float step = 1.0f; step < length; step += 1.0f)
        {
            const float sample = step + 0.5f;
            const int index = SelectionAntsIndexAt(from.x + ux * sample, from.y + uy * sample);
            if (index == runIndex)
            {
                continue;
            }
            // 相邻色带各让出半个像素互相压住，避免亚像素缝隙露出底色。
            DrawSelectionStroke(from.x + ux * std::max(0.0f, runStart - 0.5f),
                                from.y + uy * std::max(0.0f, runStart - 0.5f),
                                from.x + ux * (step + 0.5f), from.y + uy * (step + 0.5f),
                                colorOf(runIndex));
            runStart = step;
            runIndex = index;
        }
        DrawSelectionStroke(from.x + ux * std::max(0.0f, runStart - 0.5f),
                            from.y + uy * std::max(0.0f, runStart - 0.5f),
                            from.x + ux * (length + 0.5f), from.y + uy * (length + 0.5f),
                            colorOf(runIndex));
    }
}

bool Application::SelectionAntsWanted() const
{
    // 画布上所有选区线条都归「显示选区边界」管：开关一关，已落地的边界和
    // 拖动中的预览一起消失，不会出现"关了但拖着套索还在走马灯"的例外。
    if (!m_selectionShowOutline)
    {
        return false;
    }
    const bool settled = m_selection != nullptr && !m_selection->Empty();
    const bool lassoPreview = m_selectLasso && ToolSessionActive(ToolSession::Selection);
    return settled || lassoPreview;
}

void Application::AdvanceSelectionAnts()
{
    if (!SelectionAntsWanted())
    {
        SyncSelectionAntsTimer();
        return;
    }
    // 相位每格走 1 个屏幕像素，条纹就沿 (x + y) 方向匀速游走。
    m_selectionAntsPhase = (m_selectionAntsPhase + 1) & 15;
    Invalidate();
}

void Application::SyncSelectionAntsTimer()
{
    const bool needed = SelectionAntsWanted();
    if (needed == m_selectionAntsRunning)
    {
        return;
    }
    m_selectionAntsRunning = needed;
    if (needed)
    {
        m_windowHost->SetTimer(ui::TimerId::SelectionAnts, kSelectionAntsIntervalMs);
    }
    else
    {
        m_windowHost->KillTimer(ui::TimerId::SelectionAnts);
    }
}

void Application::DrawSelectionOverlay()
{
    const auto toScreen = [this](float docX, float docY, float& outX, float& outY)
    {
        m_view.DocumentToScreen(docX, docY, m_document.Width(), m_document.Height(), outX, outY);
    };
    // 已建成的选区边界走马灯；矩形拖动中的几何预览是实线，一眼能分出"还没落地"，
    // 套索预览则因为曲线密集，同样走马灯更好辨认。
    const auto drawAnts = [this, &toScreen](float docX0, float docY0, float docX1, float docY1)
    {
        float x0 = 0.0f;
        float y0 = 0.0f;
        float x1 = 0.0f;
        float y1 = 0.0f;
        toScreen(docX0, docY0, x0, y0);
        toScreen(docX1, docY1, x1, y1);
        DrawSelectionAntsSpan(x0, y0, x1, y1);
    };
    const auto drawSolid = [this, &toScreen](float docX0, float docY0, float docX1, float docY1)
    {
        float x0 = 0.0f;
        float y0 = 0.0f;
        float x1 = 0.0f;
        float y1 = 0.0f;
        toScreen(docX0, docY0, x0, y0);
        toScreen(docX1, docY1, x1, y1);
        DrawSelectionStroke(x0, y0, x1, y1, kAntsDark);
    };

    if (m_selectionShowOutline && m_selection != nullptr && !m_selection->Empty())
    {
        for (const paint::SelectionSpan& span : m_selectionOutlineH)
        {
            drawAnts(static_cast<float>(span.start), static_cast<float>(span.fixed),
                     static_cast<float>(span.end), static_cast<float>(span.fixed));
        }
        for (const paint::SelectionSpan& span : m_selectionOutlineV)
        {
            drawAnts(static_cast<float>(span.fixed), static_cast<float>(span.start),
                     static_cast<float>(span.fixed), static_cast<float>(span.end));
        }
    }

    // 开关关掉就到此为止：没落地的矩形/套索预览同样算选区线条，一起收起，
    // 画布上不留任何选区痕迹（与 SelectionAntsWanted 的判定保持一致）。
    if (!m_selectionShowOutline || !ToolSessionActive(ToolSession::Selection))
    {
        return;
    }
    if (m_selectLasso)
    {
        if (m_selectPath.size() < 2)
        {
            return;
        }
        // 套索预览也走马灯：曲线走向在深浅画布上都看得清，和已落地的边界同一套线型。
        // 采样点是文档坐标，先换成屏幕坐标再按色带合并，条纹疏密才会和缩放无关。
        m_selectScreenPath.clear();
        m_selectScreenPath.reserve(m_selectPath.size());
        for (const paint::SelectionPoint& point : m_selectPath)
        {
            float screenX = 0.0f;
            float screenY = 0.0f;
            toScreen(point.x, point.y, screenX, screenY);
            m_selectScreenPath.push_back({ screenX, screenY });
        }
        // 点数足够时补上闭合段，提示松手后按闭合多边形填充。
        DrawSelectionAntsPolyline(m_selectScreenPath, m_selectPath.size() >= 3);
        return;
    }

    if (std::abs(m_selectCurrentX - m_selectStartX) < 0.5f &&
        std::abs(m_selectCurrentY - m_selectStartY) < 0.5f)
    {
        return;
    }
    const float left = std::min(m_selectStartX, m_selectCurrentX);
    const float top = std::min(m_selectStartY, m_selectCurrentY);
    const float right = std::max(m_selectStartX, m_selectCurrentX);
    const float bottom = std::max(m_selectStartY, m_selectCurrentY);
    drawSolid(left, top, right, top);
    drawSolid(right, top, right, bottom);
    drawSolid(right, bottom, left, bottom);
    drawSolid(left, bottom, left, top);
}

} // namespace app
