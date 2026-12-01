#include "ui/DropIndicator.h"

#include "gfx/UiRenderer.h"
#include "ui/Theme.h"

#include <algorithm>

namespace ui
{

void DropIndicator::SetRowSlot(int slot, const gfx::Rect& viewport, float rowPitch, float scroll,
                               float scale)
{
    m_scale = scale > 0.0f ? scale : 1.0f;
    if (viewport.IsEmpty() || rowPitch <= 0.0f)
    {
        Clear();
        return;
    }

    const float thickness = std::max(2.0f, 2.0f * m_scale);
    const float y = std::clamp(viewport.top + static_cast<float>(slot) * rowPitch - scroll,
                               viewport.top, viewport.bottom);
    m_line = { viewport.left, y - thickness * 0.5f, viewport.right, y + thickness * 0.5f };
    m_mode = Mode::Line;
}

void DropIndicator::SetDockRegion(const gfx::Rect& bounds, bool horizontal, bool before,
                                  float scale)
{
    m_scale = scale > 0.0f ? scale : 1.0f;
    if (bounds.IsEmpty())
    {
        Clear();
        return;
    }

    const float bar = 4.0f * m_scale;
    if (horizontal)
    {
        const float mid = (bounds.left + bounds.right) * 0.5f;
        m_region = before ? gfx::Rect{ bounds.left, bounds.top, mid, bounds.bottom }
                          : gfx::Rect{ mid, bounds.top, bounds.right, bounds.bottom };
        m_edge = { mid - bar * 0.5f, bounds.top, mid + bar * 0.5f, bounds.bottom };
    }
    else
    {
        const float mid = (bounds.top + bounds.bottom) * 0.5f;
        m_region = before ? gfx::Rect{ bounds.left, bounds.top, bounds.right, mid }
                          : gfx::Rect{ bounds.left, mid, bounds.right, bounds.bottom };
        m_edge = { bounds.left, mid - bar * 0.5f, bounds.right, mid + bar * 0.5f };
    }
    m_mode = Mode::Region;
}

void DropIndicator::SetLine(const gfx::Rect& line, float scale)
{
    m_scale = scale > 0.0f ? scale : 1.0f;
    if (line.IsEmpty())
    {
        Clear();
        return;
    }
    m_line = line;
    m_mode = Mode::Line;
}

void DropIndicator::Clear()
{
    m_mode = Mode::None;
    m_line = {};
    m_region = {};
    m_edge = {};
}

void DropIndicator::Draw(gfx::UiRenderer& renderer, const Theme& theme) const
{
    if (m_mode == Mode::Line && !m_line.IsEmpty())
    {
        const float radius = m_line.Height() * 0.5f;
        renderer.FillRoundedRect(m_line, radius, theme.accent);

        const float capSize = std::max(6.0f, 6.0f * m_scale);
        const float centerY = (m_line.top + m_line.bottom) * 0.5f;
        renderer.FillRoundedRect({ m_line.left, centerY - capSize * 0.5f,
                                   m_line.left + capSize, centerY + capSize * 0.5f },
                                 capSize * 0.5f, theme.accent);
        renderer.FillRoundedRect(
            { m_line.right - capSize, centerY - capSize * 0.5f, m_line.right,
              centerY + capSize * 0.5f },
            capSize * 0.5f, theme.accent);
        return;
    }

    if (m_mode == Mode::Region && !m_region.IsEmpty())
    {
        const float radius = 4.0f * m_scale;
        gfx::Color tint = theme.accent;
        tint.a *= 0.16f;
        renderer.FillRoundedRect(m_region, radius, tint);
        renderer.StrokeRoundedRect(m_region, radius, std::max(1.0f, m_scale), theme.accent);
        renderer.FillRect(m_edge, theme.accent);
    }
}

} // namespace ui
