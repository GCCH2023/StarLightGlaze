#pragma once

#include "ui/Glyphs.h"
#include "ui/Widgets.h"

#include <array>
#include <iterator>
#include <span>
#include <string_view>

namespace app
{

// ---- 工具表 ----
//
// 一个工具的「表格类」信息只在这里出现一次：标题、图标、单键快捷键、画布光标、
// 属性面板要显示哪些参数行、第一节叫什么名字。工具列、命令表、属性面板都从这张表读，
// 不再各维护一份名单。
//
// 新增工具：在 kTools 里加一行，再补它自己的落笔/移动/抬起行为。
// 删除工具：删掉那一行（下标常量与表序断言会同时报错，按提示收拾即可）。

// 笔刷参数槽位表：下标与 AppMetrics.h 的 kSliderLabels 对应。
// 每个工具只展示真正会用到的行，改了却不起作用的参数不再出现在面板里。
// 槽位号写在末尾是为了不打乱既有槽位与配置键的对应，行序只由这张表决定。
// 「间距」的槽位号在这里定义、AppMetrics.h 的 kSliderSlotSpacing 引它：
// AppMetrics.h 依赖 Tools.h，反过来引不了，只能让槽位号单向流动。
inline constexpr int kBrushSlotSpacing = 13;
inline constexpr int kBrushRowsAll[] = { 0, 1, 2, kBrushSlotSpacing, 3, 4, 5, 6, 7, 8, 9, 10, 11 };
// 橡皮不取色：混色与色延伸只改笔迹颜色，对擦除没有作用，因此不列出；
// 稀释压低的是这一笔的覆盖度，擦除时同样生效，所以保留。
inline constexpr int kEraserRows[] = { 0, 1, 2, kBrushSlotSpacing, 3, 4, 5, 6, 7, 8, 10 };
// 魔棒与油漆桶只用到颜色匹配范围，其余笔刷参数与它们无关。
inline constexpr int kFillRows[] = { 12 };
// 形状按当前笔刷参数描边：笔压与抖动只作用于手绘笔迹，不列出。
inline constexpr int kShapeRows[] = { 0, 1, 2, kBrushSlotSpacing, 7, 8, 9, 10, 11 };
// 喷枪与画笔共用落笔引擎，差别只在参数默认值与柔边：没有抖动修正，容差只属于填充类工具。
inline constexpr int kAirbrushRows[] = { 0, 1, 2, kBrushSlotSpacing, 3, 4, 5, 7, 8, 9, 10, 11 };
// 二值笔只保留「大小」：它把经过的像素直接填成前景色，不透明度、笔压、
// 纹理、混色都会引入半透明过渡，与像素画的要求相反，因此都不列出也不生效。
// 间距不列也不让它生效——二值笔间距由尺寸档位定死，不是用户参数。
inline constexpr int kBinPenRows[] = { 0 };

// 属性面板第一节的标题。多数工具叫「笔刷」，只有真正换了一套参数的才另起名字。
inline constexpr const wchar_t* kBrushSectionTitle = L"笔刷";
inline constexpr const wchar_t* kEraserSectionTitle = L"橡皮";
inline constexpr const wchar_t* kMagicWandSectionTitle = L"魔棒";
inline constexpr const wchar_t* kBucketSectionTitle = L"油漆桶";
inline constexpr const wchar_t* kShapeSectionTitle = L"形状";
inline constexpr const wchar_t* kAirbrushSectionTitle = L"喷枪";
inline constexpr const wchar_t* kBinPenSectionTitle = L"二值笔";

struct ToolSpec
{
    // 稳定标识：命令名（tool.brush）与工作区配置用它。改名会让旧配置失效。
    std::wstring_view id;
    const wchar_t* title;
    ui::Glyph glyph;
    // 属性面板显示的参数槽位；空表示这个工具没有笔刷节。
    std::span<const int> rows;
    // 曲线在参数行之后多一行「折线化平滑度」，其它工具没有这一行。
    bool curveSmooth = false;
    const wchar_t* section = kBrushSectionTitle;
    // 单键快捷键；0 表示没有。命令表按这里注册，界面上不再另写一份。
    wchar_t shortcut = 0;
    // 落在画布上时的光标。多数工具用十字看清坐标，只有画笔与吸管特殊。
    ui::CursorKind cursor = ui::CursorKind::Cross;
};

// 表序同时就是工具命令的顺序：Command::ToolBrush 起连续排列，命令号减 ToolBrush
// 即工具下标（断言见 ApplicationCommands.cpp）。加工具时在末尾追加一行，
// 再到 Command.h 的 ToolAirbrush 后面补一个枚举值即可。
inline constexpr ToolSpec kTools[] = {
    // id            标题         图形                    参数行         曲线平滑 第一节                  快捷键  光标
    { L"brush",      L"画笔",     ui::Glyph::Pen,         kBrushRowsAll, false, kBrushSectionTitle,     L'B', ui::CursorKind::Brush },
    { L"eraser",     L"橡皮",     ui::Glyph::ChiselBlock, kEraserRows,   false, kEraserSectionTitle,    L'E' },
    // id 沿用 "select"：命令键仍是 tool.select，改名会让旧快捷键配置失效。
    { L"select",     L"选区",     ui::Glyph::DashedFrame, {},            false, kBrushSectionTitle,     L'M' },
    { L"lasso",      L"套索",     ui::Glyph::Loop,        {},            false, kBrushSectionTitle,     L'L' },
    { L"eyedropper", L"吸管",     ui::Glyph::Dropper,     {},            false, kBrushSectionTitle,     L'I', ui::CursorKind::Eyedropper },
    { L"transform",  L"变换",     ui::Glyph::HandleFrame, {},            false, kBrushSectionTitle,     L'V' },
    { L"gradient",   L"渐变",     ui::Glyph::Ramp,        {},            false, kBrushSectionTitle,     L'G' },
    { L"text",       L"文字",     ui::Glyph::LetterT,     {},            false, kBrushSectionTitle,     L'T' },
    { L"magicWand",  L"魔棒",     ui::Glyph::Wand,        kFillRows,     false, kMagicWandSectionTitle, L'W' },
    { L"bucket",     L"油漆桶",   ui::Glyph::PourBlock,   kFillRows,     false, kBucketSectionTitle,    L'F' },
    { L"line",       L"直线",     ui::Glyph::Segment,     kShapeRows,    false, kShapeSectionTitle,     L'S' },
    { L"rect",       L"矩形",     ui::Glyph::Frame,       kShapeRows,    false, kShapeSectionTitle,     L'R' },
    { L"ellipse",    L"椭圆",     ui::Glyph::Oval,        kShapeRows,    false, kShapeSectionTitle,     L'O' },
    { L"curve",      L"曲线",     ui::Glyph::Bezier,      kShapeRows,    true,  kShapeSectionTitle,     L'Q' },
    { L"shapeEdit",  L"形状编辑", ui::Glyph::NodePath,    {},            false, kShapeSectionTitle,     L'A' },
    { L"polyline",   L"折线",     ui::Glyph::VertexChain, kShapeRows,    false, kShapeSectionTitle,     L'P' },
    { L"airbrush",   L"喷枪",     ui::Glyph::Spray,       kAirbrushRows, false, kAirbrushSectionTitle,  L'K', ui::CursorKind::Brush },
    { L"binpen",     L"二值笔",   ui::Glyph::HardSquare,  kBinPenRows,   false, kBinPenSectionTitle,    L'N' },
};

inline constexpr int kToolCount = static_cast<int>(std::size(kTools));

// 工具下标：现有的分派代码按名字引用工具。表序若被改动，下面这组断言立刻报错，
// 不会出现「名字还叫画笔、实际指到了橡皮」这种静默错位。
inline constexpr int kToolBrush = 0;
inline constexpr int kToolEraser = 1;
inline constexpr int kToolMarquee = 2;
inline constexpr int kToolLasso = 3;
inline constexpr int kToolEyedropper = 4;
inline constexpr int kToolTransform = 5;
inline constexpr int kToolGradient = 6;
inline constexpr int kToolText = 7;
inline constexpr int kToolMagicWand = 8;
inline constexpr int kToolBucket = 9;
inline constexpr int kToolLine = 10;
inline constexpr int kToolRect = 11;
inline constexpr int kToolEllipse = 12;
inline constexpr int kToolCurve = 13;
inline constexpr int kToolShapeEdit = 14;
inline constexpr int kToolPolyline = 15;
inline constexpr int kToolAirbrush = 16;
inline constexpr int kToolBinPen = 17;

// 按笔刷参数落笔的工具：画笔、橡皮、喷枪、二值笔。
// 「画布上能否起笔」「Alt 临时取色」「Ctrl+Alt 拖直径」「笔刷圆圈」都读这一条，
// 新增一个落笔类工具只改这里，不必四处找 if。
inline constexpr bool IsBrushTool(int tool) noexcept
{
    return tool == kToolBrush || tool == kToolEraser || tool == kToolAirbrush ||
           tool == kToolBinPen;
}

inline constexpr bool IsShapeTool(int tool) noexcept
{
    return tool == kToolLine || tool == kToolRect || tool == kToolEllipse;
}

// 工具标题：历史步标签、偏好设置里的名字都读它，不再各写一份中文字面量。
inline constexpr const wchar_t* ToolTitleAt(int tool) noexcept
{
    return tool >= 0 && tool < kToolCount ? kTools[static_cast<size_t>(tool)].title : L"编辑";
}

static_assert(kToolCount == 18, "工具个数变了：同步上面那组下标常量");
static_assert(kTools[kToolBrush].id == L"brush");
static_assert(kTools[kToolEraser].id == L"eraser");
static_assert(kTools[kToolMarquee].id == L"select");
static_assert(kTools[kToolLasso].id == L"lasso");
static_assert(kTools[kToolEyedropper].id == L"eyedropper");
static_assert(kTools[kToolTransform].id == L"transform");
static_assert(kTools[kToolGradient].id == L"gradient");
static_assert(kTools[kToolText].id == L"text");
static_assert(kTools[kToolMagicWand].id == L"magicWand");
static_assert(kTools[kToolBucket].id == L"bucket");
static_assert(kTools[kToolLine].id == L"line");
static_assert(kTools[kToolRect].id == L"rect");
static_assert(kTools[kToolEllipse].id == L"ellipse");
static_assert(kTools[kToolCurve].id == L"curve");
static_assert(kTools[kToolShapeEdit].id == L"shapeEdit");
static_assert(kTools[kToolPolyline].id == L"polyline");
static_assert(kTools[kToolAirbrush].id == L"airbrush");
static_assert(kTools[kToolBinPen].id == L"binpen");

// 工具标题的扁平视图：给「按序号取标题」的调用点用，不必再抄一份名单。
inline constexpr auto kToolTitles = []
{
    std::array<const wchar_t*, static_cast<size_t>(kToolCount)> titles{};
    for (int index = 0; index < kToolCount; ++index)
    {
        titles[static_cast<size_t>(index)] = kTools[index].title;
    }
    return titles;
}();

// 属性面板要显示的笔刷参数行。越界或工具没有参数时返回空表。
struct BrushRowList
{
    const int* slots = nullptr;
    int count = 0;
    bool curveSmooth = false;
};

inline constexpr BrushRowList BrushRowsForTool(int tool) noexcept
{
    if (tool < 0 || tool >= kToolCount)
    {
        return {};
    }
    const ToolSpec& spec = kTools[tool];
    return { spec.rows.data(), static_cast<int>(spec.rows.size()), spec.curveSmooth };
}

inline constexpr const wchar_t* ToolSectionTitleForTool(int tool) noexcept
{
    return tool >= 0 && tool < kToolCount ? kTools[tool].section : kBrushSectionTitle;
}

// 工具是否真的用某个笔刷参数槽位。参数行里没列出来的槽位不只是不显示，
// 落笔时也不能生效——否则面板上藏起来的数值会悄悄改变笔迹。
inline constexpr bool ToolUsesBrushSlot(int tool, int slot) noexcept
{
    if (tool < 0 || tool >= kToolCount)
    {
        return false;
    }
    for (const int used : kTools[tool].rows)
    {
        if (used == slot)
        {
            return true;
        }
    }
    return false;
}

inline constexpr ui::Glyph GlyphForTool(int tool) noexcept
{
    return tool >= 0 && tool < kToolCount ? kTools[tool].glyph : ui::Glyph::DashedFrame;
}

// 画布光标：读工具表里的 cursor；越界时退回普通箭头。
inline constexpr ui::CursorKind CursorForTool(int tool) noexcept
{
    return tool >= 0 && tool < kToolCount ? kTools[tool].cursor : ui::CursorKind::Arrow;
}

} // namespace app
