#pragma once

#include "gfx/Texture2D.h"
#include "gfx/Types.h"
#include "ui/DragSession.h"
#include "ui/DropIndicator.h"
#include "ui/Input.h"
#include "ui/Widgets.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace gfx
{
class IRenderer;
class ITextRenderer;
class TextRenderer;
class UiRenderer;
}

namespace ui
{

struct Theme;

// 列对齐。数字列靠右、名称列靠左，混排时一眼能分段。
enum class ListColumnAlign
{
    Left,
    Right,
    Center,
};

// 列定义属于视图（宽度随窗口变化），单元格内容属于行：同一份列宽不随行重复，
// 调用方也不必每行都算一遍像素。
struct ListColumn
{
    // 宽度，DIP；0 表示弹性列，与其余弹性列平分剩余空间。
    float width = 0.0f;
    // 与右侧相邻列的间距，DIP；最后一列的间距不参与排版。
    float gap = 8.0f;
    ListColumnAlign align = ListColumnAlign::Left;
    // 用主题的等宽样式（反汇编、字节、地址一类需要上下对齐的列）。
    bool mono = false;
};

// 行内单个单元格。颜色透明表示沿用列默认色（主题正文色，压暗行再统一乘 alpha）。
struct ListCell
{
    std::wstring text;
    gfx::Color color{};
};

// 列表行：只描述内容，不持有交互状态。
// id 由模型提供，重排、增删后仍然指向同一行；行列索引只用来定位，不当身份用。
struct ListRow
{
    uint32_t id = 0;
    std::wstring text;
    // 右侧次要文本（数值、单位之类），留空则不画。
    std::wstring trailing;
    // 多列内容：非空时**取代** text/trailing，按视图的列定义逐格排布。
    // 单段文本的表继续用 text/trailing，两种形态互不干扰。
    std::vector<ListCell> cells;
    // 树形层级：depth 决定缩进，expandable 决定是否画展开箭头。
    // 展开/折叠只影响可见行，行本身始终留在模型里，由调用方给出扁平后的行序列。
    int depth = 0;
    bool expandable = false;
    bool expanded = false;
    // 左侧色块。
    bool swatch = false;
    gfx::Color swatchColor{};
    // 色块位置改画内容缩略图（位图纹理）；为空则退回 swatchColor 的纯色块。
    // 尺寸随行高固定，纹理自己负责等比与留边，行不参与缩放决策。
    // 句柄只借这一刻的纹理，生命周期归宿主。
    gfx::TextureHandle thumbnail = nullptr;
    // 组行：色块位置改画文件夹图标，与普通行区分。
    bool folder = false;
    // 行内开关：可见性与锁定。可见性关闭时整行变暗。
    bool visible = true;
    bool locked = false;
    bool selected = false;
    bool dimmed = false;
};

// 列表几何：未叠加滚动偏移，绘制与命中时统一加/减 offset。
struct ListMetrics
{
    gfx::Rect viewport;
    gfx::Rect track;
    float rowHeight = 0.0f;
    float rowPitch = 0.0f;
    float contentHeight = 0.0f;
    // 行内容左内边距、每级缩进、展开箭头槽位宽度；绘制与命中共用同一份。
    float inset = 0.0f;
    float indentStep = 0.0f;
    float arrowWidth = 0.0f;
    // 生成该几何时的 DPI 缩放，行内开关按它换算尺寸。
    float scale = 1.0f;
    bool IsEmpty() const noexcept { return viewport.IsEmpty(); }
};

// 竖向列表控件：行模型、几何、绘制、命中与可配置的行交互。
// 悬停/按下/焦点仍由 UiState 按控件 id 保存；点击、双击和拖拽会话由列表自己维护。
class ListView final
{
public:
    struct InteractionCallbacks
    {
        std::function<void(uint32_t rowId)> activated;
        std::function<void(uint32_t rowId)> doubleClicked;
        std::function<void(uint32_t rowId)> dragStarted;
        std::function<void(uint32_t rowId, int slot)> dropped;
        std::function<void(bool captured)> captureChanged;
        std::function<void()> invalidate;
    };

    // 行控件的 id 空间：kRowBase + 行 id，与行号无关。
    // 行 id 由模型给（本项目用 PRG 物理偏移），上限 kMaxRowId 必须覆盖 4MB PRG 的
    // 全部字节偏移（0x7FFFF），否则超出部分的行会静默失去交互——画得出来、点不中。
    // 0 保留为"无身份"，所以偏移 0 的调用方要自行折算（+1）。
    static constexpr WidgetId kRowBase = 0x00010000;
    static constexpr uint32_t kMaxRowId = 0x000FFFFF;
    // 行内动作控件的 id 空间：另起高段，按行 id 推导，与行区不重叠。
    // 三段顺序 Row < Toggle < Lock 被外部的 `id < kRowLockBase` / `id >= kRowLockBase`
    // 依赖，改顺序会让眼睛与锁互换——两者长得不一样，互换不会崩，只会做错事。
    static constexpr WidgetId kRowToggleBase = 0x20000000;
    static constexpr WidgetId kRowLockBase = 0x40000000;

    static WidgetId RowWidget(uint32_t id) noexcept;
    static bool IsRowWidget(WidgetId id) noexcept;
    static uint32_t RowIdOf(WidgetId id) noexcept;
    static WidgetId RowToggleWidget(uint32_t id) noexcept;
    static WidgetId RowLockWidget(uint32_t id) noexcept;
    static bool IsRowActionWidget(WidgetId id) noexcept;
    static uint32_t ActionRowId(WidgetId id) noexcept;

    void SetRows(std::vector<ListRow> rows) { m_rows = std::move(rows); }
    const std::vector<ListRow>& Rows() const noexcept { return m_rows; }
    int RowCount() const noexcept { return static_cast<int>(m_rows.size()); }
    const ListRow* Row(int index) const noexcept;
    // 可变行访问：只用于改行内视觉状态（selected）——选中要每帧可见，
    // 为一次选中重建整张表在几万行的视图上不可接受。
    // **不要**通过它改 id：行的身份由调用方的模型决定（本项目用 PRG 物理偏移），
    // 在控件里改 id 会让命中测试指向另一行，而画面毫无变化。
    ListRow* MutableRow(int index) noexcept;

    // 列定义：空表示单段文本模式。切换列数不需要动行数据，只影响 cells 的排版。
    void SetColumns(std::vector<ListColumn> columns) { m_columns = std::move(columns); }
    const std::vector<ListColumn>& Columns() const noexcept { return m_columns; }

    // 行内可见性/锁定开关。需要行尾开关的表打开它，纯文本表不需要：
    // 关掉之后它们不只是"少画两个图标"——`TextGeometry` 不再为它们让出右侧 60 像素，
    // 而是把文字区一直铺到行的内边距。这两件事必须在同一处决定，否则文字会
    // 停在半空，看上去只是"右边空了一截"。
    void SetRowActions(bool enabled) { m_rowActions = enabled; }
    bool RowActions() const noexcept { return m_rowActions; }

    // 行高（DIP）。0 表示沿用 `layout::kListRow`（宽松行高）。
    // 树形导航这类"一屏要塞几十行"的表要更紧凑，而行高只影响几何——命中、
    // 箭头、文字区全部读 `ListMetrics`，所以改这一处不会有第二套算法。
    // 行间距仍由 `layout::kListRowGap` 决定：只调行高时行与行不会粘在一起。
    void SetRowHeight(float dip) { m_rowHeight = dip; }
    float RowHeight() const noexcept { return m_rowHeight; }

    // 单元格矩形（屏幕坐标，未叠加滚动偏移），按当前列定义切分给定区域。
    // 绘制与命中用同一份：分开算的后果是点到的列和看到的列不是同一列。
    void CellBounds(const gfx::Rect& area, float scale, std::vector<gfx::Rect>& out) const;
    // 行内文字区（已扣掉缩进、箭头槽位、色块与行内开关），未叠加滚动偏移。
    // 多列排版以它为可用区，与 Draw 用的是同一份计算。
    gfx::Rect LabelBounds(const ListMetrics& metrics, int index) const;

    // area 为列表可用区（已排除面板标题行），函数内部再留出内边距与滚动条宽度。
    ListMetrics Measure(const gfx::Rect& area, float scale, const Theme& theme) const;

    // 未滚动的行矩形；越界返回空矩形。
    gfx::Rect RowBounds(const ListMetrics& metrics, int index) const;
    // 展开箭头的矩形（未滚动）；不可展开的行返回空矩形。
    gfx::Rect ArrowBounds(const ListMetrics& metrics, int index) const;
    // 行内开关的矩形（未滚动）：右侧固定为锁定、其左为可见性。
    gfx::Rect ToggleBounds(const ListMetrics& metrics, int index) const;
    gfx::Rect LockBounds(const ListMetrics& metrics, int index) const;
    // 命中接口统一吃**屏幕坐标 + 当前滚动偏移**：视口越界用屏幕坐标判断，
    // 定位行用内容坐标（screen + offset）。两者搞混的后果是滚过一屏后
    // 只有第一屏的行能被点中。
    int IndexAt(const ListMetrics& metrics, float x, float y, float scrollOffset) const;
    // 命中的是展开箭头时返回行下标，否则返回 -1。命中区比箭头本身略宽，便于点中。
    int ArrowAt(const ListMetrics& metrics, float x, float y, float scrollOffset) const;
    int IndexOfId(uint32_t id) const;
    WidgetId WidgetAt(const ListMetrics& metrics, float x, float y, float scrollOffset) const;

    void ConfigureInteraction(InteractionCallbacks callbacks)
    {
        m_interaction = std::move(callbacks);
    }
    // 系统双击时窗与范围由宿主采集，控件不访问平台 API。
    void SetDoubleClickWindow(uint32_t windowMs, float spanX, float spanY) noexcept;

    bool PointerDown(WidgetId rowWidget, const PointerInput& in, uint32_t messageTime,
                     float thresholdPx);
    // 返回 true 表示已越过阈值并进入拖拽；阈值前只更新会话，不抢占指针路由。
    bool PointerMove(float x, float y, const ListMetrics& metrics, float scrollOffset);
    bool PointerUp(float x, float y, const ListMetrics& metrics, float scrollOffset);
    void CancelInteraction();
    bool IsPressed() const noexcept { return m_pressedRowId != 0; }
    bool IsDragging() const noexcept { return m_drag.IsDragging(); }

    // 显示行插入槽位（0..行数），由屏幕坐标、滚动偏移与同一份几何共同换算。
    int SlotAt(float y, const ListMetrics& metrics, float scrollOffset) const noexcept;
    void DrawDropIndicator(gfx::IRenderer& renderer, const Theme& theme,
                           const ListMetrics& metrics, float scrollOffset,
                           float scale) const;

    void Draw(gfx::IRenderer& renderer, gfx::ITextRenderer& text, const Theme& theme,
              const UiState& state, const ListMetrics& metrics, float scrollOffset, float scale,
              std::wstring_view emptyText) const;

private:
    // 一行文字区的三个关键横坐标：图标起点、文字起点、文字区矩形。
    // Draw 与 LabelBounds 都取这一份，避免"画的地方"和"量的地方"分叉。
    struct RowTextGeometry
    {
        float iconLeft = 0.0f;
        float labelLeft = 0.0f;
        gfx::Rect label;
    };

    RowTextGeometry TextGeometry(const ListMetrics& metrics, int index,
                                 float scrollOffset) const;

    // label 是已扣掉滚动偏移的行内可用区（屏幕坐标），metrics 只用来取视口做裁剪恢复。
    void DrawCells(gfx::IRenderer& renderer, gfx::ITextRenderer& text, const Theme& theme,
                   const ListMetrics& metrics, const gfx::Rect& label, const ListRow& row) const;

    void EndPointerSession() noexcept;

    InteractionCallbacks m_interaction;
    DragSession m_drag;
    mutable DropIndicator m_dropIndicator;
    uint32_t m_pressedRowId = 0;
    uint32_t m_lastClickRowId = 0;
    uint32_t m_lastClickTime = 0;
    gfx::Point m_lastClickPoint{};
    int m_dropSlot = -1;
    uint32_t m_doubleClickTime = 500;
    float m_doubleClickSpanX = 4.0f;
    float m_doubleClickSpanY = 4.0f;
    bool m_pointerCaptured = false;
    bool m_hasLastClick = false;

    std::vector<ListRow> m_rows;
    std::vector<ListColumn> m_columns;
    bool m_rowActions = true;
    // 行高覆盖值（DIP），0 表示用 `layout::kListRow`。
    float m_rowHeight = 0.0f;
};

} // namespace ui
