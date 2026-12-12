#include "ui/ColorPicker.h"

#include "gfx/TextRenderer.h"
#include "gfx/UiRenderer.h"
#include "ui/Control.h"
#include "ui/ControlDraw.h"
#include "ui/Theme.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <iterator>

namespace ui
{
namespace
{
    constexpr float kWidth = 248.0f;
    constexpr float kPadding = 12.0f;
    constexpr float kSvHeight = 150.0f;
    constexpr float kBarHeight = 18.0f;
    constexpr float kBarGap = 10.0f;
    constexpr float kAlphaGap = 8.0f;
    constexpr float kPreviewHeight = 22.0f;
    constexpr float kPreviewGap = 12.0f;
    constexpr float kWindowMargin = 8.0f;
    constexpr float kAnchorGap = 6.0f;

    gfx::Rect Expand(const gfx::Rect& rect, float margin)
    {
        return { rect.left - margin, rect.top - margin, rect.right + margin,
                 rect.bottom + margin };
    }

    gfx::Color HsvToRgb(float hue, float saturation, float value, float alpha)
    {
        const float h = (hue - std::floor(hue)) * 6.0f;
        const float c = value * saturation;
        const float x = c * (1.0f - std::abs(std::fmod(h, 2.0f) - 1.0f));
        float r = 0.0f;
        float g = 0.0f;
        float b = 0.0f;
        switch (static_cast<int>(h) % 6)
        {
        case 0:
            r = c;
            g = x;
            break;
        case 1:
            r = x;
            g = c;
            break;
        case 2:
            g = c;
            b = x;
            break;
        case 3:
            g = x;
            b = c;
            break;
        case 4:
            r = x;
            b = c;
            break;
        default:
            r = c;
            b = x;
            break;
        }
        const float m = value - c;
        return { r + m, g + m, b + m, alpha };
    }

    void RgbToHsv(const gfx::Color& color, float* hue, float* saturation, float* value)
    {
        const float maxValue = std::max({ color.r, color.g, color.b });
        const float minValue = std::min({ color.r, color.g, color.b });
        const float delta = maxValue - minValue;

        *value = maxValue;
        *saturation = maxValue > 0.0f ? delta / maxValue : 0.0f;
        if (delta <= 0.0001f)
        {
            *hue = 0.0f;
            return;
        }

        float h = 0.0f;
        if (maxValue == color.r)
        {
            h = (color.g - color.b) / delta;
            if (h < 0.0f)
            {
                h += 6.0f;
            }
        }
        else if (maxValue == color.g)
        {
            h = (color.b - color.r) / delta + 2.0f;
        }
        else
        {
            h = (color.r - color.g) / delta + 4.0f;
        }
        *hue = h / 6.0f;
    }

    float Clamp01(float value)
    {
        return std::clamp(value, 0.0f, 1.0f);
    }

    void DrawRing(gfx::UiRenderer& renderer, float centerX, float centerY, float radius,
                  float scale)
    {
        const float shadow = 1.5f * scale;
        renderer.StrokeRoundedRect(
            { centerX - radius - shadow, centerY - radius - shadow,
              centerX + radius + shadow, centerY + radius + shadow },
            radius + shadow, std::max(1.0f, 2.0f * scale), { 0.0f, 0.0f, 0.0f, 0.55f });
        renderer.StrokeRoundedRect(
            { centerX - radius, centerY - radius, centerX + radius, centerY + radius },
            radius, std::max(1.0f, 1.5f * scale), { 1.0f, 1.0f, 1.0f, 1.0f });
    }

    void DrawBarMarker(gfx::UiRenderer& renderer, float x, const gfx::Rect& bar, float scale)
    {
        const float halfWidth = 3.0f * scale;
        const float halfHeight = bar.Height() * 0.5f + 2.0f * scale;
        const float centerY = (bar.top + bar.bottom) * 0.5f;
        const gfx::Rect pill{ x - halfWidth, centerY - halfHeight, x + halfWidth,
                              centerY + halfHeight };
        renderer.FillRoundedRect(pill, halfWidth, { 1.0f, 1.0f, 1.0f, 1.0f });
        renderer.StrokeRoundedRect(pill, halfWidth, std::max(1.0f, scale),
                                   { 0.0f, 0.0f, 0.0f, 0.55f });
    }
}

void ColorPicker::SetColor(const gfx::Color& color)
{
    float hue = 0.0f;
    float saturation = 0.0f;
    float value = 0.0f;
    RgbToHsv(color, &hue, &saturation, &value);
    if (saturation > 0.0001f && value > 0.0001f)
    {
        m_hue = Clamp01(hue);
    }
    m_saturation = Clamp01(saturation);
    m_value = Clamp01(value);
    m_alpha = Clamp01(color.a);
}

gfx::Color ColorPicker::Color() const
{
    return HsvToRgb(m_hue, m_saturation, m_value, m_alpha);
}

void ColorPicker::Open(const gfx::Rect& anchor, float scale, const gfx::Rect& windowBounds,
                       Anchor mode)
{
    m_scale = scale > 0.0f ? scale : 1.0f;
    const float width = kWidth * m_scale;
    const float height =
        (kPadding * 2.0f + kSvHeight + kBarGap + kBarHeight + kAlphaGap + kBarHeight +
         kPreviewGap + kPreviewHeight) * m_scale;
    const float margin = kWindowMargin * m_scale;
    const float gap = kAnchorGap * m_scale;

    const float maxLeft = std::max(windowBounds.left + margin, windowBounds.right - margin - width);
    float left = 0.0f;
    float top = 0.0f;
    if (mode == Anchor::Cursor)
    {
        // 指针是锚点：弹层以指针为中心展开，方块、色相条、透明度条都摊在指针四周，
        // 手不用先往某个方向找。贴边时由下面的统一钳位整块推回窗口内。
        left = (anchor.left + anchor.right) * 0.5f - width * 0.5f;
        top = (anchor.top + anchor.bottom) * 0.5f - height * 0.5f;
    }
    else
    {
        left = std::clamp(anchor.right - width, windowBounds.left + margin, maxLeft);
        top = anchor.bottom + gap;
        if (top + height > windowBounds.bottom - margin)
        {
            top = anchor.top - gap - height;
        }
    }
    const float maxTop = std::max(windowBounds.top + margin, windowBounds.bottom - margin - height);
    left = std::clamp(left, windowBounds.left + margin, maxLeft);
    top = std::clamp(top, windowBounds.top + margin, maxTop);

    m_bounds = { left, top, left + width, top + height };

    const float pad = kPadding * m_scale;
    const float left2 = m_bounds.left + pad;
    const float right2 = m_bounds.right - pad;
    m_sv = { left2, m_bounds.top + pad, right2, m_bounds.top + pad + kSvHeight * m_scale };
    m_hueBar = { left2, m_sv.bottom + kBarGap * m_scale, right2,
                 m_sv.bottom + (kBarGap + kBarHeight) * m_scale };
    m_alphaBar = { left2, m_hueBar.bottom + kAlphaGap * m_scale, right2,
                   m_hueBar.bottom + (kAlphaGap + kBarHeight) * m_scale };
    m_preview = { left2, m_alphaBar.bottom + kPreviewGap * m_scale, right2,
                  m_alphaBar.bottom + (kPreviewGap + kPreviewHeight) * m_scale };
    m_focused = Region::SaturationValue;
    m_open = true;
}

void ColorPicker::Close()
{
    m_open = false;
    // 关掉弹层时拖动必然结束：留着它会让下一次 IsDragging() 误判成还在拖。
    m_dragRegion = Region::None;
}

ColorPicker::Region ColorPicker::HitTestRegion(float x, float y) const
{
    if (!m_open || !m_bounds.Contains(x, y))
    {
        return Region::None;
    }
    if (m_sv.Contains(x, y))
    {
        return Region::SaturationValue;
    }
    if (m_hueBar.Contains(x, y))
    {
        return Region::Hue;
    }
    if (m_alphaBar.Contains(x, y))
    {
        return Region::Alpha;
    }
    return Region::None;
}

gfx::Rect ColorPicker::RegionBounds(Region region) const
{
    switch (region)
    {
    case Region::SaturationValue:
        return m_sv;
    case Region::Hue:
        return m_hueBar;
    case Region::Alpha:
        return m_alphaBar;
    default:
        return {};
    }
}

bool ColorPicker::SetFromPoint(Region region, float x, float y)
{
    const gfx::Rect bounds = RegionBounds(region);
    if (bounds.IsEmpty())
    {
        return false;
    }

    const float tx = Clamp01((x - bounds.left) / std::max(bounds.Width(), 1.0f));
    const float ty = Clamp01((y - bounds.top) / std::max(bounds.Height(), 1.0f));
    return SetNormalized(region, tx, ty);
}

bool ColorPicker::SetNormalized(Region region, float tx, float ty)
{
    if (RegionBounds(region).IsEmpty())
    {
        return false;
    }
    tx = Clamp01(tx);
    ty = Clamp01(ty);

    float hue = m_hue;
    float saturation = m_saturation;
    float value = m_value;
    float alpha = m_alpha;
    switch (region)
    {
    case Region::SaturationValue:
        saturation = tx;
        value = 1.0f - ty;
        break;
    case Region::Hue:
        hue = tx;
        break;
    case Region::Alpha:
        alpha = tx;
        break;
    default:
        return false;
    }

    if (hue == m_hue && saturation == m_saturation && value == m_value && alpha == m_alpha)
    {
        return false;
    }
    m_hue = hue;
    m_saturation = saturation;
    m_value = value;
    m_alpha = alpha;
    return true;
}

bool ColorPicker::OnPointerDown(const PointerInput& in)
{
    const Region region = HitTestRegion(in.x, in.y);
    if (region == Region::None)
    {
        return false;
    }
    // 按下的那一下就要生效，与拖动中的语义完全一致：点一下条上的某处
    // 就是选那个值，不该要求先按住再挪一像素。
    m_dragRegion = region;
    m_focused = region;
    SetFromPoint(region, in.x, in.y);
    return true;
}

bool ColorPicker::OnPointerMove(const PointerInput& in)
{
    if (m_dragRegion == Region::None)
    {
        return false;
    }
    // 拖出弹层外照样算：坐标由 SetFromPoint 夹到区域内，拖到块外就是端点值。
    return SetFromPoint(m_dragRegion, in.x, in.y);
}

void ColorPicker::OnPointerUp()
{
    m_dragRegion = Region::None;
}

void ColorPicker::OnPointerCancel()
{
    m_dragRegion = Region::None;
}

ColorPicker::Region ColorPicker::NextRegion(int direction) const noexcept
{
    constexpr Region kOrder[] = { Region::SaturationValue, Region::Hue, Region::Alpha };
    constexpr int kCount = static_cast<int>(std::size(kOrder));

    int index = 0;
    for (int i = 0; i < kCount; ++i)
    {
        if (kOrder[i] == m_focused)
        {
            index = i;
            break;
        }
    }
    index = (index + (direction >= 0 ? 1 : kCount - 1)) % kCount;
    return kOrder[index];
}

bool ColorPicker::Nudge(Region region, float dx, float dy)
{
    switch (region)
    {
    case Region::SaturationValue:
        return SetNormalized(region, m_saturation + dx, (1.0f - m_value) + dy);
    case Region::Hue:
        return SetNormalized(region, m_hue + (dx != 0.0f ? dx : dy), 0.0f);
    case Region::Alpha:
        return SetNormalized(region, m_alpha + (dx != 0.0f ? dx : dy), 0.0f);
    default:
        return false;
    }
}

void ColorPicker::Draw(gfx::UiRenderer& renderer, gfx::TextRenderer& text,
                       const Theme& theme) const
{
    if (!m_open || m_bounds.IsEmpty())
    {
        return;
    }

    const float scale = m_scale;
    const float radius = 8.0f * scale;
    const float hairline = std::max(1.0f, scale);

    renderer.FillRoundedRect(Expand(m_bounds, scale), radius + scale,
                             { 0.0f, 0.0f, 0.0f, 0.35f });
    renderer.FillRoundedRect(m_bounds, radius, theme.menuBackground);
    renderer.StrokeRoundedRect(m_bounds, radius, hairline, theme.border);

    // 饱和度/明度方块：色相固定时 HSV = 明度 × (白→纯色)，两个方向各一条一维
    // 渐变。拆成两层而不是四个角一次给色：四角给色在三角形内部是仿射插值，
    // 带 s·v 交叉项的双线性对不齐，对角线上会露接缝。两层都裁进同一个圆角轮廓。
    const float svRadius = 2.0f * scale;
    const gfx::Color svWhite{ 1.0f, 1.0f, 1.0f, 1.0f };
    const gfx::Color svPure = HsvToRgb(m_hue, 1.0f, 1.0f, 1.0f);
    renderer.FillGradientRoundRect(m_sv, svRadius, svWhite, svPure, svWhite, svPure);
    renderer.FillGradientRoundRect(m_sv, svRadius, { 0.0f, 0.0f, 0.0f, 0.0f },
                                   { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f },
                                   { 0.0f, 0.0f, 0.0f, 1.0f });
    renderer.StrokeRoundedRect(m_sv, svRadius, hairline, theme.border);

    // 色相条：RGB 在色相上是六段折线，段内线性，按六段各铺一条渐变即可与
    // HsvToRgb 逐像素一致；整条铺一条会跨段插值，中间几个颜色是错的。
    // 每段共用整条滑轨的裁剪轮廓，末段伸出的半像素不会越过圆角边框。
    const float barRadius = 3.0f * scale;
    for (int segment = 0; segment < 6; ++segment)
    {
        const float t0 = static_cast<float>(segment) / 6.0f;
        const float t1 = static_cast<float>(segment + 1) / 6.0f;
        const float left = m_hueBar.left + m_hueBar.Width() * t0;
        const float right = m_hueBar.left + m_hueBar.Width() * t1;
        const gfx::Color from = HsvToRgb(t0, 1.0f, 1.0f, 1.0f);
        const gfx::Color to = HsvToRgb(t1, 1.0f, 1.0f, 1.0f);
        renderer.FillGradientRoundRect({ left, m_hueBar.top, right + 0.5f, m_hueBar.bottom },
                                       m_hueBar, barRadius, from, to, from, to);
    }
    renderer.StrokeRoundedRect(m_hueBar, barRadius, hairline, theme.border);

    // 不透明度条：底色恒定，只有 alpha 从 0 到 1，一条渐变压在棋盘上就够。
    DrawCheckerboard(renderer, m_alphaBar, 5.0f * scale);
    {
        const gfx::Color clear = HsvToRgb(m_hue, m_saturation, m_value, 0.0f);
        const gfx::Color solid = HsvToRgb(m_hue, m_saturation, m_value, 1.0f);
        renderer.FillGradientRoundRect(m_alphaBar, barRadius, clear, solid, clear, solid);
    }
    renderer.StrokeRoundedRect(m_alphaBar, barRadius, hairline, theme.border);

    const float svX = m_sv.left + m_saturation * m_sv.Width();
    const float svY = m_sv.top + (1.0f - m_value) * m_sv.Height();
    DrawRing(renderer, svX, svY, 6.0f * scale, scale);
    DrawBarMarker(renderer, m_hueBar.left + m_hue * m_hueBar.Width(), m_hueBar, scale);
    DrawBarMarker(renderer, m_alphaBar.left + m_alpha * m_alphaBar.Width(), m_alphaBar, scale);

    const gfx::Rect focusedBounds = RegionBounds(m_focused);
    if (!focusedBounds.IsEmpty() && theme.showFocusRing)
    {
        const float inset = 2.0f * scale;
        renderer.StrokeRoundedRect(
            { focusedBounds.left - inset, focusedBounds.top - inset,
              focusedBounds.right + inset, focusedBounds.bottom + inset },
            4.0f * scale, std::max(1.0f, 1.2f * scale), theme.focusRing);
    }

    const gfx::Rect swatch{ m_preview.left, m_preview.top,
                            m_preview.left + 60.0f * scale, m_preview.bottom };
    DrawCheckerboard(renderer, swatch, 5.0f * scale);
    renderer.FillRoundedRect(swatch, 3.0f * scale, Color());
    renderer.StrokeRoundedRect(swatch, 3.0f * scale, hairline, theme.border);

    const gfx::Color color = Color();
    const auto channel = [](float value) {
        return static_cast<int>(std::lround(Clamp01(value) * 255.0f));
    };
    const std::wstring hex = std::format(L"#{:02X}{:02X}{:02X}", channel(color.r),
                                         channel(color.g), channel(color.b));

    gfx::TextStyle valueStyle = theme.bodyStyle;
    valueStyle.color = theme.textPrimary;
    const gfx::Rect hexRow{ swatch.right + 10.0f * scale, m_preview.top,
                            m_preview.right, m_preview.bottom };
    text.DrawTextLeft(renderer, hexRow, 0.0f, hex, valueStyle);

    const std::wstring alpha = std::format(L"{:.0f}%", static_cast<double>(m_alpha) * 100.0);
    text.DrawTextRight(renderer, m_preview, 0.0f, alpha, theme.captionStyle);
}

// ---- Widget 统一事件签名 ----

CursorKind ColorPicker::CursorAt(float x, float y) const
{
    if (!m_open)
    {
        return CursorKind::Arrow;
    }
    switch (HitTestRegion(x, y))
    {
    case Region::SaturationValue:
        // 方块里是"取颜色"：用滴管光标提示取色，而不是普通十字。
        return CursorKind::Eyedropper;
    case Region::Hue:
    case Region::Alpha:
        return CursorKind::Cross;
    default:
        return CursorKind::Arrow;
    }
}

std::optional<CursorKind> ColorPicker::PopupCursorAt(float x, float y) const
{
    if (!m_open || !m_bounds.Contains(x, y))
    {
        return std::nullopt;
    }
    return CursorAt(x, y);
}

void ColorPicker::Draw(const WidgetDrawContext& context) const
{
    Draw(context.renderer, context.text, context.theme);
}

} // namespace ui
