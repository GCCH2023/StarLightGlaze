#include "ui/Splitter.h"

#include "gfx/UiRenderer.h"
#include "ui/Theme.h"
#include "ui/WindowHost.h"

#include <algorithm>

namespace ui
{

void Splitter::Attach(Area& root) noexcept
{
    m_root = &root;
    if (!IsDragging())
    {
        m_hover = {};
    }
}

SplitHandle Splitter::HitAt(float x, float y) const
{
    SplitHandle handle;
    if (m_root == nullptr)
    {
        return handle;
    }
    const float scale = m_root->Scale() > 0.0f ? m_root->Scale() : 1.0f;
    m_root->HitSplitter(x, y, kGrab * scale, &handle);
    return handle;
}

bool Splitter::OnPointerDown(const PointerInput& in)
{
    if (in.action != PointerAction::Down || in.button != PointerButton::Left || m_root == nullptr)
    {
        return false;
    }
    const SplitHandle handle = HitAt(in.x, in.y);
    if (!handle.Valid())
    {
        return false;
    }

    m_active = handle;
    m_hover = handle;
    m_drag.Begin(DragKind::Splitter, in.x, in.y, 0.0f);
    if (m_callbacks.started)
    {
        m_callbacks.started(handle);
    }
    Invalidate();
    return true;
}

bool Splitter::OnPointerMove(const PointerInput& in)
{
    if (IsDragging())
    {
        m_drag.Update(in.x, in.y);
        Area* node = m_root != nullptr ? m_root->Resolve(m_active.path) : nullptr;
        if (node == nullptr)
        {
            Finish(false);
            return true;
        }

        const float delta = node->Axis() == SplitAxis::Horizontal ? m_drag.DeltaX()
                                                                  : m_drag.DeltaY();
        if (delta != 0.0f)
        {
            const float scale = node->Scale() > 0.0f ? node->Scale() : 1.0f;
            node->MoveBoundary(m_active.boundary, delta, kMinExtent * scale);
            if (m_callbacks.moved)
            {
                m_callbacks.moved();
            }
        }
        return true;
    }

    const SplitHandle handle = HitAt(in.x, in.y);
    if (handle != m_hover)
    {
        m_hover = handle;
        Invalidate();
    }
    return handle.Valid();
}

void Splitter::OnPointerUp(const PointerInput& in)
{
    if (IsDragging() && in.action == PointerAction::Up)
    {
        Finish(true);
    }
}

void Splitter::OnPointerCancel()
{
    if (IsDragging())
    {
        Finish(false);
    }
}

void Splitter::PointerLeave()
{
    if (!m_hover.Valid())
    {
        return;
    }
    m_hover = {};
    Invalidate();
}

CursorKind Splitter::CursorAt(float x, float y) const
{
    const SplitHandle handle = IsDragging() ? m_active : HitAt(x, y);
    const Area* node = handle.Valid() && m_root != nullptr ? m_root->Resolve(handle.path)
                                                          : nullptr;
    if (node == nullptr)
    {
        return CursorKind::Arrow;
    }
    return node->Axis() == SplitAxis::Horizontal ? CursorKind::SizeWestEast
                                                 : CursorKind::SizeNorthSouth;
}

void Splitter::Draw(gfx::UiRenderer& renderer, const Theme& theme, float scale) const
{
    if (m_root == nullptr)
    {
        return;
    }
    const SplitHandle handle = IsDragging() ? m_active : m_hover;
    const Area* node = handle.Valid() ? m_root->Resolve(handle.path) : nullptr;
    const Area* first = node != nullptr ? node->ChildAt(handle.boundary) : nullptr;
    const Area* second = first != nullptr ? node->ChildAt(handle.boundary + 1) : nullptr;
    if (first == nullptr || second == nullptr)
    {
        return;
    }

    const gfx::Rect& bounds = node->Bounds();
    const float thickness = std::max(2.0f, 2.0f * scale);
    const float half = thickness * 0.5f;
    if (node->Axis() == SplitAxis::Horizontal)
    {
        const float edge = first->Bounds().right;
        renderer.FillRect({ edge - half, bounds.top, edge + half, bounds.bottom },
                          theme.accent);
    }
    else
    {
        const float edge = first->Bounds().bottom;
        renderer.FillRect({ bounds.left, edge - half, bounds.right, edge + half },
                          theme.accent);
    }
}

void Splitter::Draw(const WidgetDrawContext& context) const
{
    Draw(context.renderer, context.theme, context.scale);
}

void Splitter::Finish(bool committed)
{
    const bool wasDragging = IsDragging();
    m_drag.End();
    m_active = {};
    if (wasDragging && m_callbacks.finished)
    {
        m_callbacks.finished(committed);
    }
    Invalidate();
}

void Splitter::Invalidate() const
{
    if (m_callbacks.invalidate)
    {
        m_callbacks.invalidate();
    }
}

} // namespace ui
