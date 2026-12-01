#include "paint/Gradient.h"

#include "paint/SelectionMask.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace paint
{
namespace
{

uint8_t ToByte(float value) noexcept
{
    return static_cast<uint8_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
}

// 直通 alpha 的 source-over：与 BlendRow 的 Normal 路径同一套公式。
void CompositeOver(uint8_t* pixel, const float color[3], float alpha) noexcept
{
    const float backdropAlpha = static_cast<float>(pixel[3]) / 255.0f;
    const float outAlpha = alpha + backdropAlpha * (1.0f - alpha);
    if (outAlpha <= 0.0001f)
    {
        return;
    }
    const float inverse = 1.0f / outAlpha;
    for (int channel = 0; channel < 3; ++channel)
    {
        const float backdrop = static_cast<float>(pixel[channel]) / 255.0f;
        const float blended =
            (color[channel] * alpha + backdrop * backdropAlpha * (1.0f - alpha)) * inverse;
        pixel[channel] = ToByte(blended);
    }
    pixel[3] = ToByte(outAlpha);
}

// 一帧渐变展开后的参数：整幅绘制与增量预览共用，保证两条路径的距离公式一模一样。
struct GradientField
{
    bool valid = false;
    GradientShape shape = GradientShape::Linear;
    int width = 0;
    int height = 0;
    float startX = 0.0f;
    float startY = 0.0f;
    float dx = 0.0f;
    float dy = 0.0f;
    float lengthSq = 0.0f;
    float inverseLengthSq = 0.0f;
    float inverseLength = 0.0f;
    float color[3] = { 0.0f, 0.0f, 0.0f };
    float alpha = 0.0f;
};

GradientField MakeGradientField(const GradientSpec& spec, int width, int height)
{
    GradientField field;
    field.width = width;
    field.height = height;
    field.shape = spec.shape;
    field.startX = spec.startX;
    field.startY = spec.startY;
    field.dx = spec.endX - spec.startX;
    field.dy = spec.endY - spec.startY;
    const float lengthSq = field.dx * field.dx + field.dy * field.dy;
    // 起止点几乎重合时没有方向可言，按空操作处理，拖动预览才不会残留一帧。
    if (lengthSq < 1e-6f)
    {
        return field;
    }
    field.lengthSq = lengthSq;
    field.inverseLengthSq = 1.0f / lengthSq;
    field.inverseLength = 1.0f / std::sqrt(lengthSq);
    field.color[0] = std::clamp(spec.color.r, 0.0f, 1.0f);
    field.color[1] = std::clamp(spec.color.g, 0.0f, 1.0f);
    field.color[2] = std::clamp(spec.color.b, 0.0f, 1.0f);
    field.alpha = std::clamp(spec.color.a, 0.0f, 1.0f);
    if (field.alpha <= 0.0f)
    {
        return field;
    }
    field.valid = true;
    return field;
}

float DistanceAt(const GradientField& field, int px, int py) noexcept
{
    const float offsetX = static_cast<float>(px) + 0.5f - field.startX;
    const float offsetY = static_cast<float>(py) + 0.5f - field.startY;
    // 线性渐变按投影距离推进：起点之前保持满色，终点之后完全透明。
    return field.shape == GradientShape::Radial
               ? std::sqrt(offsetX * offsetX + offsetY * offsetY) * field.inverseLength
               : (offsetX * field.dx + offsetY * field.dy) * field.inverseLengthSq;
}

// 一行里新渐变把像素分成三段：满色（distance <= 0）、渐变带、透明（distance >= 1）。
// 径向没有满色段。区间都是右下开区间，满色段一定包含在内容段里。
struct RowCoverage
{
    int opaqueLeft = 0;
    int opaqueRight = 0;
    int fullLeft = 0;
    int fullRight = 0;
};

// 边界都向外让一个像素：多算一格只是重复合成，少算一格才会留下上一帧的颜色。
RowCoverage LinearRowCoverage(const GradientField& field, int y)
{
    RowCoverage row;
    const float offsetY = static_cast<float>(y) + 0.5f - field.startY;
    // distance(x) = slope * x + intercept，与 DistanceAt 的展开式一致。
    const float slope = field.dx * field.inverseLengthSq;
    const float intercept =
        ((0.5f - field.startX) * field.dx + offsetY * field.dy) * field.inverseLengthSq;
    const int width = field.width;
    if (slope > 0.0f)
    {
        // 满色在左，透明在右。
        row.fullLeft = 0;
        row.fullRight =
            std::clamp(static_cast<int>(std::ceil(-intercept / slope)) - 1, 0, width);
        row.opaqueLeft = 0;
        row.opaqueRight =
            std::clamp(static_cast<int>(std::ceil((1.0f - intercept) / slope)) + 1, 0, width);
        row.opaqueRight = std::max(row.opaqueRight, row.fullRight);
    }
    else if (slope < 0.0f)
    {
        // 满色在右，透明在左。
        row.opaqueLeft =
            std::clamp(static_cast<int>(std::floor((1.0f - intercept) / slope)), 0, width);
        row.opaqueRight = width;
        row.fullLeft =
            std::clamp(static_cast<int>(std::floor(-intercept / slope)) + 2, 0, width);
        row.fullRight = width;
        row.opaqueLeft = std::min(row.opaqueLeft, row.fullLeft);
    }
    else
    {
        // 整行 distance 恒定，没有边界要留余量。
        if (intercept < 0.0f)
        {
            row.opaqueLeft = 0;
            row.opaqueRight = width;
            row.fullLeft = 0;
            row.fullRight = width;
        }
        else if (intercept < 1.0f)
        {
            row.opaqueLeft = 0;
            row.opaqueRight = width;
        }
    }
    return row;
}

RowCoverage RadialRowCoverage(const GradientField& field, int y)
{
    RowCoverage row;
    const float offsetY = static_cast<float>(y) + 0.5f - field.startY;
    // 到圆心的距离小于半径的像素才落色：解 (x+0.5-sx)^2 + offsetY^2 < length^2。
    const float remaining = field.lengthSq - offsetY * offsetY;
    if (remaining <= 0.0f)
    {
        return row;
    }
    const float half = std::sqrt(remaining);
    row.opaqueLeft =
        std::clamp(static_cast<int>(std::ceil(field.startX - half - 0.5f)) - 1, 0, field.width);
    row.opaqueRight = std::clamp(static_cast<int>(std::ceil(field.startX + half - 0.5f)) + 1, 0,
                                 field.width);
    row.opaqueRight = std::max(row.opaqueRight, row.opaqueLeft);
    return row;
}

RowCoverage RowCoverageAt(const GradientField& field, int y)
{
    if (!field.valid)
    {
        return {};
    }
    return field.shape == GradientShape::Radial ? RadialRowCoverage(field, y)
                                                : LinearRowCoverage(field, y);
}

} // namespace

gfx::Rect DrawGradient(BitmapLayer& layer, const GradientSpec& spec,
                       const SelectionMask* selection)
{
    const int width = layer.Width();
    const int height = layer.Height();
    if (width <= 0 || height <= 0 || layer.Pixels() == nullptr)
    {
        return {};
    }

    const GradientField field = MakeGradientField(spec, width, height);
    if (!field.valid)
    {
        return {};
    }

    int left = 0;
    int top = 0;
    int right = width;
    int bottom = height;
    if (spec.shape == GradientShape::Radial)
    {
        // 径向只在半径覆盖的方形内产生颜色，外面的像素完全不受影响。
        const float radius = std::sqrt(field.lengthSq);
        left = std::clamp(static_cast<int>(std::floor(spec.startX - radius)), 0, width);
        top = std::clamp(static_cast<int>(std::floor(spec.startY - radius)), 0, height);
        right = std::clamp(static_cast<int>(std::ceil(spec.startX + radius)), 0, width);
        bottom = std::clamp(static_cast<int>(std::ceil(spec.startY + radius)), 0, height);
        if (right <= left || bottom <= top)
        {
            return {};
        }
    }

    uint8_t* pixels = layer.WritablePixels();
    const size_t pitch = layer.RowPitch();

    for (int py = top; py < bottom; ++py)
    {
        uint8_t* row = pixels + static_cast<size_t>(py) * pitch;
        for (int px = left; px < right; ++px)
        {
            const float distance = DistanceAt(field, px, py);
            if (distance >= 1.0f)
            {
                continue;
            }
            const float alpha = field.alpha * (1.0f - std::max(distance, 0.0f)) *
                                (selection != nullptr ? selection->CoverageAt(px, py) : 1.0f);
            if (alpha <= 0.0f)
            {
                continue;
            }
            CompositeOver(row + static_cast<size_t>(px) * 4, field.color, alpha);
        }
    }

    layer.MarkDirtyArea(left, top, right, bottom);
    return { static_cast<float>(left), static_cast<float>(top), static_cast<float>(right),
             static_cast<float>(bottom) };
}

GradientPreviewResult UpdateGradientPreview(BitmapLayer& layer, const BitmapLayer& backup,
                                            const GradientSpec& preview,
                                            const GradientSpec& current,
                                            const SelectionMask* selection)
{
    GradientPreviewResult result;
    const int width = layer.Width();
    const int height = layer.Height();
    if (width <= 0 || height <= 0 || layer.Pixels() == nullptr)
    {
        return result;
    }
    // 尺寸对不上说明备份不是这一层：没有可信的落笔前状态，宁可不动也不猜。
    if (backup.Width() != width || backup.Height() != height || backup.Pixels() == nullptr)
    {
        return result;
    }

    const GradientField next = MakeGradientField(current, width, height);
    const GradientField previous = MakeGradientField(preview, width, height);
    // 颜色、alpha 或形状变了时，两帧都满色的像素也要重算；几何相同不代表结果相同。
    const bool recolored =
        previous.valid != next.valid || previous.shape != next.shape ||
        previous.color[0] != next.color[0] || previous.color[1] != next.color[1] ||
        previous.color[2] != next.color[2] || previous.alpha != next.alpha;

    const uint8_t* source = backup.Pixels();
    const size_t sourcePitch = backup.RowPitch();
    uint8_t* target = layer.WritablePixels();
    const size_t targetPitch = layer.RowPitch();

    int dirtyLeft = width;
    int dirtyTop = height;
    int dirtyRight = 0;
    int dirtyBottom = 0;
    int boundsLeft = width;
    int boundsTop = height;
    int boundsRight = 0;
    int boundsBottom = 0;
    int rewritten = 0;

    for (int y = 0; y < height; ++y)
    {
        const RowCoverage oldRow = RowCoverageAt(previous, y);
        const RowCoverage newRow = RowCoverageAt(next, y);
        if (newRow.opaqueRight > newRow.opaqueLeft)
        {
            boundsLeft = std::min(boundsLeft, newRow.opaqueLeft);
            boundsTop = std::min(boundsTop, y);
            boundsRight = std::max(boundsRight, newRow.opaqueRight);
            boundsBottom = std::max(boundsBottom, y + 1);
        }

        // 行内所有属性的变化点：两帧的内容段端点与满色段端点。
        int cuts[10] = { 0,
                         width,
                         oldRow.opaqueLeft,
                         oldRow.opaqueRight,
                         newRow.opaqueLeft,
                         newRow.opaqueRight,
                         oldRow.fullLeft,
                         oldRow.fullRight,
                         newRow.fullLeft,
                         newRow.fullRight };
        std::sort(cuts, cuts + 10);
        for (int i = 0; i + 1 < 10; ++i)
        {
            const int left = cuts[i];
            const int right = cuts[i + 1];
            if (right <= left)
            {
                continue;
            }
            // 端点之间属性恒定，取段首判断即可。
            const bool oldOpaque =
                left >= oldRow.opaqueLeft && left < oldRow.opaqueRight;
            const bool newOpaque =
                left >= newRow.opaqueLeft && left < newRow.opaqueRight;
            if (!oldOpaque && !newOpaque)
            {
                continue;
            }
            // 两帧都满色时结果相同（同色同 alpha），可以整段跳过。
            if (!recolored && left >= oldRow.fullLeft && left < oldRow.fullRight &&
                left >= newRow.fullLeft && left < newRow.fullRight)
            {
                continue;
            }

            // 这一段要变：先从落笔前状态拷回，再按新一帧重新合成，避免叠色。
            std::memcpy(target + static_cast<size_t>(y) * targetPitch +
                            static_cast<size_t>(left) * 4,
                        source + static_cast<size_t>(y) * sourcePitch +
                            static_cast<size_t>(left) * 4,
                        static_cast<size_t>(right - left) * 4);
            if (next.valid)
            {
                uint8_t* pixel = target + static_cast<size_t>(y) * targetPitch +
                                 static_cast<size_t>(left) * 4;
                for (int x = left; x < right; ++x, pixel += 4)
                {
                    const float distance = DistanceAt(next, x, y);
                    if (distance >= 1.0f)
                    {
                        continue;
                    }
                    const float alpha =
                        next.alpha * (1.0f - std::max(distance, 0.0f)) *
                        (selection != nullptr ? selection->CoverageAt(x, y) : 1.0f);
                    if (alpha <= 0.0f)
                    {
                        continue;
                    }
                    CompositeOver(pixel, next.color, alpha);
                }
            }
            rewritten += right - left;
            dirtyLeft = std::min(dirtyLeft, left);
            dirtyTop = std::min(dirtyTop, y);
            dirtyRight = std::max(dirtyRight, right);
            dirtyBottom = std::max(dirtyBottom, y + 1);
        }
    }

    if (dirtyRight > dirtyLeft)
    {
        layer.MarkDirtyArea(dirtyLeft, dirtyTop, dirtyRight, dirtyBottom);
    }
    result.rewrittenPixels = rewritten;
    if (boundsRight > boundsLeft)
    {
        result.bounds = { static_cast<float>(boundsLeft), static_cast<float>(boundsTop),
                          static_cast<float>(boundsRight), static_cast<float>(boundsBottom) };
    }
    return result;
}

} // namespace paint
