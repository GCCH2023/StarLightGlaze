#include "app/Application.h"

#include "app/ToolClick.h"
#include "app/ToolCurve.h"
#include "app/ToolGradient.h"
#include "app/ToolPointer.h"
#include "app/ToolPolyline.h"
#include "app/ToolShape.h"
#include "app/ToolShapeEdit.h"
#include "app/Tools.h"

#include <array>
#include <memory>

namespace app
{
namespace
{

// 工具构造器：每行对应 kTools 的一支工具，顺序必须一致。
// 新增工具在这里补一行即可，宿主按下时只按当前工具下标取构造器。
// 返回类型显式写成 unique_ptr<Tool>，无捕获 lambda 才能转成函数指针。
using ToolFactory = std::unique_ptr<Tool> (*)();

const std::array<ToolFactory, static_cast<size_t>(kToolCount)> kToolFactories = {
    []() -> std::unique_ptr<Tool> { return std::make_unique<StrokeTool>(); },                    // 画笔
    []() -> std::unique_ptr<Tool> { return std::make_unique<StrokeTool>(); },                    // 橡皮
    []() -> std::unique_ptr<Tool> { return std::make_unique<SelectionTool>(); },                 // 选区
    []() -> std::unique_ptr<Tool> { return std::make_unique<SelectionTool>(); },                 // 套索
    []() -> std::unique_ptr<Tool> { return std::make_unique<EyedropperTool>(); },                // 吸管
    []() -> std::unique_ptr<Tool> { return std::make_unique<Tool>(); },                          // 变换
    []() -> std::unique_ptr<Tool> { return std::make_unique<GradientTool>(); },                  // 渐变
    []() -> std::unique_ptr<Tool> { return std::make_unique<ClickTool>(ClickKind::Text); },      // 文字
    []() -> std::unique_ptr<Tool> { return std::make_unique<ClickTool>(ClickKind::MagicWand); }, // 魔棒
    []() -> std::unique_ptr<Tool> { return std::make_unique<ClickTool>(ClickKind::Bucket); },    // 油漆桶
    // 三个绘制类形状各持一个实例：工具 id 定死在构造参数里，
    // 轮廓与历史标签都按它算，不用回头问宿主"现在是哪个工具"。
    []() -> std::unique_ptr<Tool> { return std::make_unique<ShapeTool>(kToolLine); },            // 直线
    []() -> std::unique_ptr<Tool> { return std::make_unique<ShapeTool>(kToolRect); },            // 矩形
    []() -> std::unique_ptr<Tool> { return std::make_unique<ShapeTool>(kToolEllipse); },         // 椭圆
    []() -> std::unique_ptr<Tool> { return std::make_unique<CurveTool>(); },                     // 曲线
    // 形状编辑不是"画新对象"，它改的是已有矢量对象的几何，
    // 所以单独一个类：拖动会话要备份整层像素、按脏区重画、结算时补齐几何历史。
    []() -> std::unique_ptr<Tool> { return std::make_unique<ShapeEditTool>(); },                 // 形状编辑
    []() -> std::unique_ptr<Tool> { return std::make_unique<PolylineTool>(); },                  // 折线
    // 喷枪按下同样是一笔，喷雾的颗粒与持续落色由宿主的笔画状态机处理。
    []() -> std::unique_ptr<Tool> { return std::make_unique<StrokeTool>(); },                    // 喷枪
    // 二值笔也只换落笔算子（硬掩码、整像素落点、固定间距），命中与拖动与画笔一致。
    []() -> std::unique_ptr<Tool> { return std::make_unique<StrokeTool>(); },                    // 二值笔
};

static_assert(std::size(kToolFactories) == static_cast<size_t>(kToolCount),
              "工具构造器与 kTools 个数不一致");

std::unique_ptr<Tool> MakeTool(int index)
{
    return kToolFactories[static_cast<size_t>(index)]();
}

} // namespace

void Application::CreateTools()
{
    for (int index = 0; index < kToolCount; ++index)
    {
        m_tools[static_cast<size_t>(index)] = MakeTool(index);
    }
}

CurveTool& Application::Curve() noexcept
{
    return static_cast<CurveTool&>(*m_tools[static_cast<size_t>(kToolCurve)]);
}

PolylineTool& Application::Polyline() noexcept
{
    return static_cast<PolylineTool&>(*m_tools[static_cast<size_t>(kToolPolyline)]);
}

GradientTool& Application::Gradient() noexcept
{
    return static_cast<GradientTool&>(*m_tools[static_cast<size_t>(kToolGradient)]);
}

ShapeTool& Application::Shape() noexcept
{
    // 当前工具是形状类时就用它自己的实例：自检会直接改 activeTool 再走文档坐标入口。
    if (IsShapeTool(m_state.activeTool))
    {
        return static_cast<ShapeTool&>(CurrentTool());
    }
    // 换了工具但旧会话还没收尾：按三个实例找正在会话的那一个。
    for (const int index : { kToolLine, kToolRect, kToolEllipse })
    {
        auto& shape = static_cast<ShapeTool&>(*m_tools[static_cast<size_t>(index)]);
        if (shape.Busy())
        {
            return shape;
        }
    }
    return static_cast<ShapeTool&>(*m_tools[static_cast<size_t>(kToolLine)]);
}

ShapeEditTool& Application::ShapeEdit() noexcept
{
    return static_cast<ShapeEditTool&>(*m_tools[static_cast<size_t>(kToolShapeEdit)]);
}

const ShapeEditTool& Application::ShapeEdit() const noexcept
{
    return static_cast<const ShapeEditTool&>(*m_tools[static_cast<size_t>(kToolShapeEdit)]);
}

void Application::BeginShapeAt(float documentX, float documentY, bool constrain)
{
    ToolContext context(*this);
    Shape().Begin(context, documentX, documentY, constrain);
}

void Application::UpdateShapeAt(float documentX, float documentY, bool constrain)
{
    ToolContext context(*this);
    Shape().Update(context, documentX, documentY, constrain);
}

void Application::EndShape()
{
    ToolContext context(*this);
    Shape().Release(context);
}

void Application::CancelShape()
{
    ToolContext context(*this);
    Shape().Cancel(context);
}

void Application::BeginGradientAt(float documentX, float documentY)
{
    ToolContext context(*this);
    Gradient().Press(context, documentX, documentY);
}

void Application::UpdateGradientAt(float documentX, float documentY)
{
    ToolContext context(*this);
    Gradient().Drag(context, documentX, documentY, false);
}

void Application::EndGradient()
{
    ToolContext context(*this);
    Gradient().Release(context);
}

void Application::CancelActiveTool()
{
    ToolContext context(*this);
    CurrentTool().Cancel(context);
}

void Application::FinishCurveTool()
{
    ToolContext context(*this);
    Curve().Finish(context);
}

void Application::FinishPolylineTool(bool close)
{
    ToolContext context(*this);
    Polyline().Finish(context, close);
}

bool Application::ToolPress(float documentX, float documentY)
{
    ToolContext context(*this);
    return CurrentTool().Press(context, documentX, documentY);
}

void Application::ToolDrag(float documentX, float documentY, bool constrain)
{
    ToolContext context(*this);
    CurrentTool().Drag(context, documentX, documentY, constrain);
}

void Application::ToolMove(float documentX, float documentY)
{
    ToolContext context(*this);
    CurrentTool().Move(context, documentX, documentY);
}

void Application::ToolRelease()
{
    ToolContext context(*this);
    CurrentTool().Release(context);
}

void Application::BeginToolSession(ToolSession session)
{
    m_sessionTool = &CurrentTool();
    m_sessionTool->SetSession(session);
}

void Application::EndToolSession(ToolSession session)
{
    if (m_sessionTool != nullptr && m_sessionTool->Session() == session)
    {
        m_sessionTool->SetSession(ToolSession::None);
        m_sessionTool = nullptr;
    }
}

bool Application::ToolSessionActive(ToolSession session) const noexcept
{
    return m_sessionTool != nullptr && m_sessionTool->Session() == session;
}

bool Application::AnyToolSessionActive() const noexcept
{
    return m_sessionTool != nullptr && m_sessionTool->Session() != ToolSession::None;
}

bool Application::DocumentEditInProgress() const noexcept
{
    return m_penStrokeActive || m_appUi.textEditLayer >= 0 || m_appUi.renameEdit.IsActive() ||
           LayerListPressed() || m_appUi.layoutCtrl.SplitterSession().IsDragging() || AnyToolSessionActive() ||
           CurrentTool().Busy();
}

void Application::ClearToolSession()
{
    if (m_sessionTool != nullptr)
    {
        m_sessionTool->SetSession(ToolSession::None);
        m_sessionTool = nullptr;
    }
}

} // namespace app
