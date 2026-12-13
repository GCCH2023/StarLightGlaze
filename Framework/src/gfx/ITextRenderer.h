#pragma once

#include "gfx/Types.h"

#include <string>
#include <string_view>

namespace gfx
{

class IRenderer;

struct TextStyle
{
    std::wstring family = L"Microsoft YaHei UI";
    float size = 13.0f; // DIP
    int weight = 400;   // DWRITE_FONT_WEIGHT
    Color color = { 1.0f, 1.0f, 1.0f, 1.0f };
};

// 文本绘制接口：度量、截断与按基线/对齐方式画一行文本。
// 光栅化与字形缓存留在实现里，界面只关心排版结果。
class ITextRenderer
{
public:
    virtual ~ITextRenderer() = default;

    virtual void SetDpiScale(float scale) = 0;
    virtual float DpiScale() const = 0;

    virtual float Ascent(const TextStyle& style) = 0;
    virtual float Descent(const TextStyle& style) = 0;
    virtual float LineHeight(const TextStyle& style) = 0;
    virtual float MeasureWidth(std::wstring_view text, const TextStyle& style) = 0;
    // 返回能放进 maxWidth 的一行文本；放不下时截尾并追加省略号。
    virtual std::wstring FitText(std::wstring_view text, float maxWidth,
                                 const TextStyle& style) = 0;

    // 以 (x, baselineY) 为基线原点绘制一行文本，返回文本结束处的 x。
    virtual float DrawText(IRenderer& renderer, float x, float baselineY,
                           std::wstring_view text, const TextStyle& style) = 0;
    virtual void DrawTextLeft(IRenderer& renderer, const Rect& bounds, float paddingLeft,
                              std::wstring_view text, const TextStyle& style) = 0;
    // 只在 bounds 内绘制一行左对齐文本，超出部分由 FitText 收成省略号。
    virtual void DrawTextClipped(IRenderer& renderer, const Rect& bounds, float paddingLeft,
                                 std::wstring_view text, const TextStyle& style) = 0;
    virtual void DrawTextRight(IRenderer& renderer, const Rect& bounds, float paddingRight,
                               std::wstring_view text, const TextStyle& style) = 0;
    virtual void DrawTextCentered(IRenderer& renderer, const Rect& bounds,
                                  std::wstring_view text, const TextStyle& style) = 0;

    virtual bool IsReady() const = 0;
};

} // namespace gfx
