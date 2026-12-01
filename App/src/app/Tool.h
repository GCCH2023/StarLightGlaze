#pragma once

#include "app/Layer.h"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace app
{

class Application;
class Document;

} // namespace app

namespace paint
{

struct Brush;
class SelectionMask;
class BitmapLayer;

} // namespace paint

namespace app
{

// 画布工具能用的宿主能力：工具不直接摸 Application 的成员。
//
// 每需要一项新能力就在这类上开一个转发，实现放在 Tool.cpp。这样 Application
// 只认识 ToolContext 一个友元，加一个工具既不用改 Application.h 的接口面，
// 也不需要把应用内部字段摊给工具看。
class ToolContext
{
public:
    // 构造即采样修饰键：一份能力面对应"这一次按下"，工具不必自己问键盘，
    // 也不会出现同一次落笔里前后读到的按键状态不一致。
    explicit ToolContext(Application& app) noexcept;

    // ---- 文档 ----
    Document& Doc();
    const Document& Doc() const;
    int ActiveLayer() const;
    // 图层是否被锁定或隐藏：锁定的层不接受落笔。
    bool LayerLocked(int index) const;
    bool LayerVisible(int index) const;
    // 文字层在像素落笔前先固化成普通层，否则描边会盖在排版参数上。
    void FlattenText(int index);
    // 保证当前层可写并返回可画布面；不可写时返回空。
    paint::BitmapLayer* WritableLayerPixels();
    // 当前图层 id：拖动期间图层会重排，工具记住 id 比记住下标稳。
    uint32_t ActiveLayerId() const;
    // 渐变没有可再编辑的几何：落到矢量层上先固化成像素。
    void BakeVectorLayer(int index);

    // ---- 像素与结算 ----
    // 落笔前整层备份：实时预览每帧都要回到落笔前，没有备份就不该开笔。
    std::shared_ptr<paint::BitmapLayer> BackupLayerPixels();
    // 按 id 取像素：图层被删或尺寸换了都返回空，调用方按"这一笔作废"处理。
    paint::BitmapLayer* LayerPixelsById(uint32_t layerId);
    // 按区域结算一步历史：取备份与当前像素做补丁，区域内没有变化时不留空步。
    // 左闭右开，越界部分会被夹到图层内，整块落在外面就什么都不记。
    void RecordPixelRegion(uint32_t layerId, int left, int top, int right, int bottom,
                           const paint::BitmapLayer& backup, std::wstring label);

    // ---- 形状编辑 ----
    // 按 id 找图层下标；图层被删或换掉时返回 -1。
    int LayerIndexById(uint32_t layerId) const;
    // 矢量层只重画指定区域的像素：形状拖动每帧只碰新旧位置那一块。
    void RebuildVectorLayer(int layerIndex, int left, int top, int right, int bottom);
    // 拖动改的是对象几何，宿主的选中缓存要跟着走，面板才继续认为在编辑同一个对象。
    void NoteShapeGeometry(const VectorShape& shape);
    // 放弃选中：几何已被别的操作换掉时，这一步不再代表原来那次拖动。
    void DropShapeSelection();
    // 结算一次形状编辑：像素与备份有差异就记补丁，否则记一条纯几何历史
    // （选区把改动裁掉时，几何本身仍要能撤销）。左闭右开，范围会被夹进图层。
    void RecordShapeEdit(uint32_t layerId, const paint::BitmapLayer& backup, bool hasBounds,
                         int left, int top, int right, int bottom, std::wstring label);

    // ---- 一次性动作 ----
    // 有些工具按下就做完全部工作（不拖动、不预览），宿主的这些动作只被它们调用。
    // 魔棒：按颜色连通区域换选区；加选/减选由调用方按修饰键给定。
    void SelectByColorAt(float documentX, float documentY, bool add, bool subtract);
    // 油漆桶：按容差填充连通区域，写入当前层并记一步历史。层不可写时返回 false。
    bool FillRegionAt(float documentX, float documentY);
    // 文字：点已有文字层就地改字，点空白处新建一层文字。
    void BeginTextEditAt(float documentX, float documentY);

    // ---- 会话起点 ----
    // 会话的拖动与结算仍由宿主按自己的状态机推进；工具只负责"这一下认不认"。
    // 画笔/橡皮：开始一笔。
    void BeginStroke(float documentX, float documentY);
    // 临时取色：吸管与 Alt+画笔共用；按住期间宿主继续取色，不产生笔迹。
    void BeginColorSampling(float documentX, float documentY);
    // 选框/套索：开始选区拖动；add/subtract 来自按下那一刻的修饰键。
    void BeginSelection(float documentX, float documentY, bool add, bool subtract);
    // 形状编辑：宿主持有形状命中与会话，这里只按文档坐标转进去。
    void BeginShapeEdit(float documentX, float documentY, bool constrain);

    // ---- 修饰键 ----
    // 按下那一刻的 Shift / Alt。形状类工具用的是 Drag 的 constrain 参数，
    // 一次性工具只能从这里取（按下即结算，没有第二次机会）。
    bool ShiftDown() const noexcept { return m_shift; }
    bool AltDown() const noexcept { return m_alt; }
    uint64_t TickCount() const;
    uint32_t DoubleClickTime() const;
    gfx::Point DoubleClickSize() const;

    // ---- 视图与参数 ----
    // 视图缩放。工具的距离阈值按屏幕像素定义，换算成文档像素要除以它。
    float Zoom() const;
    // 描边参数：形状类工具沿用当前笔刷设置。
    const paint::Brush& Brush() const;
    // 前景色：渐变这类不按笔刷描边的工具取它当落色。
    gfx::Color BrushColor() const;
    // 渐变形状（直线/径向）当前设置。
    bool GradientRadial() const;
    // 选区掩码；没有选区时为空指针。形状对象会持有它的引用，
    // 掩码本身不可变，落笔时存一份引用就够。
    std::shared_ptr<paint::SelectionMask> Selection() const;
    // 曲线工具的折线化平滑度预设 [0,1]。
    float CurveSmoothness() const;

    // ---- 滑杆换算 ----
    // 滑杆位置 [0,1] → 描边参数。量程与曲线都归宿主，工具不自己拍一份：
    // 属性面板、笔刷大小与形状属性拖动必须给出同一个值。
    float StrokeRadiusAt(float position) const;
    float CornerRadiusAt(float position) const;
    float ThicknessAt(float position) const;

    // ---- 收尾 ----
    // 把一条形状按当前笔刷描进目标层并记一步历史。
    void CommitShape(uint32_t layerId, const VectorShape& shape, std::wstring label);
    void Redraw();

private:
    Application& m_app;
    bool m_shift = false;
    bool m_alt = false;
};

// 工具会话：一次按下之后仍要继续的长时间操作。状态住在工具对象里，
// 宿主只按会话类型决定鼠标移动、捕获与取消，不再自己保存笔画/选区/取色标志。
enum class ToolSession
{
    None,
    Stroke,
    Selection,
    Sampling,
};

// 画布工具：自己保管会话状态，宿主按当前工具转发指针与键盘。
//
// 坐标约定：docX / docY 已经是文档像素，工具不做视图换算。
// 责任约定：宿主负责捕获鼠标与重绘；工具只回答"认不认领这一下""要不要收尾"。
//           工具之间不互相调用，切换工具时宿主先 Cancel 旧工具。
class Tool
{
public:
    virtual ~Tool() = default;

    // 画布左键按下。返回 true 表示认领这一下，宿主不再继续分派。
    virtual bool Press(ToolContext& /*context*/, float /*documentX*/, float /*documentY*/)
    {
        return false;
    }
    // 按住拖动。constrain 为 Shift 按下，由工具自己决定要不要吸附。
    virtual void Drag(ToolContext& /*context*/, float /*documentX*/, float /*documentY*/,
                      bool /*constrain*/)
    {
    }
    // 不按键的移动：折线的橡皮筋这类跟随光标的预览。
    virtual void Move(ToolContext& /*context*/, float /*documentX*/, float /*documentY*/) {}
    // 松开左键。
    virtual void Release(ToolContext& /*context*/) {}
    // Esc、切换工具、鼠标捕获被抢走：丢弃进行中的会话，不写历史、不改像素。
    virtual void Cancel(ToolContext& /*context*/) {}
    // 正在拖动或已有落下的点：宿主据此决定是否拦下快捷键。
    virtual bool Busy() const noexcept { return false; }

    // 当前会话类型；None 表示没有进行中的长时间操作。
    ToolSession Session() const noexcept { return m_session; }
    // 会话起止由宿主调用：工具只声明本事，不负责记"是否在会话中"。
    void SetSession(ToolSession session) noexcept { m_session = session; }

private:
    ToolSession m_session = ToolSession::None;
};

// 两点距离的平方：工具判断"两次按下是否落在原处"用，避免开方。
inline float SquaredDistance(float ax, float ay, float bx, float by) noexcept
{
    const float dx = ax - bx;
    const float dy = ay - by;
    return dx * dx + dy * dy;
}

} // namespace app
