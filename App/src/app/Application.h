#pragma once

#include "app/AppMetrics.h"
#include "app/AppUi.h"
#include "app/AreaKind.h"
#include "ui/ColorPanel.h"
#include "app/Command.h"
#include "app/Document.h"
#include "app/DocumentFile.h"
#include "app/DocumentTransform.h"
#include "app/DocumentIO.h"
#include "app/DocumentSession.h"
#include "app/EditorState.h"
#include "app/HistoryController.h"
#include "app/ImageProcessing.h"
#include "app/LayoutPolicy.h"
#include "app/LayerTree.h"
#include "app/PropertyDocument.h"
#include "app/Tool.h"
#include "app/WidgetIds.h"
#include "core/Settings.h"
#include "core/TaskSystem.h"
#include "gfx/TextRenderer.h"
#include "gfx/Texture2D.h"
#include "gfx/UiRenderer.h"
#include "paint/BitmapLayer.h"
#include "paint/Brush.h"
#include "paint/ImageCodec.h"
#include "paint/ImageFilter.h"
#include "paint/ImageTransform.h"
#include "paint/CanvasView.h"
#include "paint/SelectionMask.h"
#include "ui/Area.h"
#include "ui/ComApartment.h"
#include "ui/CommandPalette.h"
#include "ui/FocusManager.h"
#include "ui/LayoutTree.h"
#include "ui/ListView.h"
#include "ui/Menu.h"
#include "ui/NumberField.h"
#include "ui/PanelDock.h"
#include "ui/ScrollView.h"
#include "ui/Splitter.h"
#include "ui/TextField.h"
#include "ui/TextInputSession.h"
#include "ui/TextInputTarget.h"
#include "ui/Theme.h"
#include "ui/UiHost.h"
#include "ui/WidgetTree.h"
#include "ui/WindowHost.h"

#include <array>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ui
{
class IconListPanel;
class ListPanel;
class PropertiesPanel;
} // namespace ui

namespace app
{

class ColorChipPanel;
class NavigatorPanel;
class StatusBarPanel;

class CurveTool;
class PolylineTool;
class GradientTool;
class ShapeTool;
class ShapeEditTool;

class Application final : private ui::WindowHostDelegate
{
public:
    Application();
    ~Application();

    Application(const Application&) = delete;
    Application& operator=(const Application&) = delete;

    bool Initialize(const std::wstring& title, bool visible);
    int Run();

private:
    // 工具通过 ToolContext 取文档、视图与落笔能力；这是它唯一的入口，
    // 加工具不需要再往这里添友元。
    friend class ToolContext;

    void OnSize(uint32_t width, uint32_t height) override;
    void OnDpiChanged(uint32_t dpi, const gfx::Rect& suggestedBounds) override;
    void OnPaint() override;
    void OnCloseRequested() override;
    void OnActivationChanged(bool active) override;
    void OnFocusChanged(bool focused) override;
    void OnDestroy() override;
    void OnTimer(ui::TimerId timer) override;
    void OnTaskWake() override;
    ui::WindowChromeHit ChromeHitTest(int clientX, int clientY) const override;
    ui::CursorKind CursorAt(int clientX, int clientY) const override;
    bool OnPointerMove(const ui::PointerInput& in) override;
    bool OnPointerLeave() override;
    bool OnPointerDown(const ui::PointerInput& in) override;
    bool OnPointerUp(const ui::PointerInput& in) override;
    void OnPointerCancel() override;
    void OnCaptureLost() override;
    void OnCaptureReleased() override;
    bool OnPenPointer(const ui::PenPointerInput& in) override;
    bool OnKeyDown(const ui::KeyInput& in) override;
    bool OnKeyUp(const ui::KeyInput& in) override;
    bool OnChar(wchar_t ch) override;
    // 是否已有打开的文档；空白工作区下为 false，画布与面板据此降级。
    bool HasDocument() const noexcept { return !m_documentSessions.empty(); }
    bool HasTextInput() const override;
    gfx::Rect TextCaretBounds() const override;
    void OnImeCompositionStarted() override;
    void OnImeCompositionUpdated(std::wstring_view composition) override;
    void OnImeCompositionResult(std::wstring_view result) override;
    void OnImeCompositionEnded() override;

    // 指针分派的应用层第一优先：返回 true 表示业务已经认领，框架不再做通用处理。
    bool HandlePointerMove(const ui::PointerInput& in);
    bool HandlePointerLeave();
    bool HandleLeftButtonDown(const ui::PointerInput& in);
    bool HandleLeftButtonUp(const ui::PointerInput& in);
    void HandleRightButtonDown(const ui::PointerInput& in);
    void HandleMiddleButtonDown(const ui::PointerInput& in);
    void HandleMiddleButtonUp();
    void HandleMouseWheel(const ui::PointerInput& in);
    void HandlePointerCaptureChanged();
    // 左键按下按命中族拆开：每段只管一族，返回 true 表示这一下已经被它吃掉。
    // 顺序即优先级，与原先 case 内的排布一致，不得随意调整。
    bool HandleTextSessionClick(int x, int y, ui::WidgetId hit, bool shiftDown);
    bool HandlePanelPrimaryClick(int x, int y, ui::WidgetId hit);
    bool HandleNavigatorPrimaryClick(int x, int y, ui::WidgetId hit);
    bool HandleCanvasPrimaryClick(int x, int y);
    bool HandleLayerRowPrimaryClick(int x, int y, ui::WidgetId hit);
    // WM_KEYDOWN 按阶段拆开，顺序即优先级：手势未结束前按键只归手势。
    bool HandleGestureKey(unsigned key);
    bool HandleTextInputKey(const ui::KeyInput& in);
    bool HandleMenuKey(const ui::KeyInput& in);
    bool HandlePanelWidgetKey(const ui::KeyInput& in);

    bool CreateMainWindow(const ui::WindowCreateOptions& options);
    void DestroyMainWindow();
    void ShowMainWindow(bool visible);
    // 工作区状态（窗口几何、面板尺寸、分节折叠等）在启动时读入、关闭时写回。
    void LoadWorkspace();
    void SaveWorkspace() const;
    void BuildLayout();
    // 区域布局编辑：最大化单个区域、面板显隐、恢复默认布局。
    ui::AreaKey AreaKindAt(int x, int y) const;
    // 切换指定区域的最大化；重复对同一区域调用即还原。
    void ToggleAreaMaximized(ui::AreaKey kind);
    // 由快捷键/菜单触发：context 为右键菜单的目标区域，无效时取鼠标所在区域。
    void ToggleAreaMaximizedFromInput(ui::AreaKey context);
    void ResetLayout();
    void TogglePanelVisible(ui::AreaKey kind);
    // ---- 布局树访问：状态与规则在 ui::LayoutHost；只读查询由调用方直连 ----
    // 面板显隐要同步导航器形态并重建几何，仍是宿主职责。
    void SetPanelVisible(ui::AreaKey kind, bool visible);
    // 命令作用的区域：右键菜单以弹出时的目标为准，快捷键则取鼠标所在区域。
    ui::AreaKey ResolveActionArea(ui::AreaKey context) const;
    void SplitArea(ui::AreaKey target, ui::SplitAxis axis);
    // ---- 面板拖拽重排 ----
    // 标题命中、双击判定与落点解析都由 ui::LayoutHost 内的 PanelDock 负责。
    void BeginPanelDrag(ui::AreaKey kind, int x, int y);
    void UpdatePanelDrag(int x, int y);
    void EndPanelDrag(bool commit);
    void DrawPanelDragOverlay();
    // 布局树改动后统一收尾：重建、清掉失效句柄、写盘、重绘。
    void CommitLayoutChange();

    // ---- 撤销/重做 ----
    // 快照与补丁的形态、栈的裁剪策略都在 HistoryController；宿主只负责
    // 抓取当前文档、还原快照与贴像素这三件具体动作。
    EditorSnapshot CaptureSnapshot() const;
    void RestoreSnapshot(const EditorSnapshot& snapshot);
    // 改动成功后压入新状态；与当前状态相同则忽略，并丢弃重做分支。
    // 带像素补丁时，即使结构没变（一笔画完）也照样记一步。
    // label 是历史面板上显示的一行文字，调用方按操作类型给出。
    void RecordHistory(std::wstring label = L"编辑");
    void RecordHistory(std::vector<PixelPatch> patches, std::wstring label = L"编辑");
    // 把补丁里的一块区域贴回去；redo 为 true 贴 after，否则贴 before。
    void ApplyPixelPatches(const std::vector<PixelPatch>& patches, bool redo);
    // 以当前状态作为历史起点（启动、重置）。
    void ResetHistory();
    bool Undo();
    bool Redo();
    bool CanUndo() const;
    bool CanRedo() const;

    // 一帧的设备起止交给 UiHost；这里只编排场景、面板与浮层的顺序。
    void RenderFrame();
    void ComposeFrame();
    void UpdateDpiScale(uint32_t dpi);

    void Invalidate();
    void ActivateWidget(ui::WidgetId id);
    void ActivateWidget(ui::WidgetId id, const ui::KeyModifiers& modifiers);
    void CycleFocus(int direction);
    // Tab 换焦点后把目标控件滚进可见区：行在图层列表里滚列表，属性控件滚属性面板。
    void EnsureFocusVisible();
    void MoveToolbarFocus(int direction);
    void MoveToolFocus(int direction);
    // extend 为 true 时把 Shift 连选一路扩到目标行。
    void MoveLayerFocus(int direction, bool extend = false);
    void MoveLayerFocusPage(int direction, bool extend = false);
    // 选中显示行并同步高亮、滚动与焦点。
    void FocusLayerDisplay(int display, bool extend = false);

    void UpdateCanvasView();
    void FitCanvasView(const gfx::Rect& viewport);
    // 拖动分割条期间让整幅文档留在视口内并居中（只缩不放）。
    void FitCanvasDuringSplitterDrag();
    // 拖动分割条期间保持缩放不变，只按视口中心位移平移。
    void CenterCanvasDuringSplitterDrag();
    void ToggleCanvasFollowPanel();
    void DrawCanvasView();
    // 空文档时的欢迎页：标题、新建/按上次设置新建/打开三个入口，以及最近打开的文件列表。
    // 布局由 BuildWelcomeLayout 统一产出，绘制与命中读同一份矩形，
    // 不会出现"画在一处、点在另一处"。
    struct WelcomeLayout
    {
        gfx::Rect card;
        gfx::Rect titleRect;
        gfx::Rect subtitleRect;
        gfx::Rect newAction;
        gfx::Rect quickNewAction;
        gfx::Rect openAction;
        gfx::Rect sectionHeader;
        gfx::Rect emptyHint;
        std::vector<gfx::Rect> rows;
    };
    WelcomeLayout BuildWelcomeLayout() const;
    void DrawWelcomeScreen();
    bool HandleWelcomePrimaryClick(int x, int y);
    // 悬停项编码：0 无，1 新建，2 按上次设置新建，3 打开，4+i 表示第 i 个最近文件。
    int WelcomeHoverAt(int x, int y) const;
    bool CanvasContains(int x, int y) const;
    bool HandlePenPointer(const ui::PenPointerInput& in);
    bool CanBeginPenStroke(int x, int y) const;
    void BeginStroke(int x, int y, float pressure = 1.0f);
    void ContinueStroke(int x, int y, float pressure = 1.0f);
    // 文档坐标版本：落笔逻辑本身与屏幕/视图无关，消息路径与自检共用这一对入口。
    void BeginStrokeAt(float documentX, float documentY, float pressure = 1.0f);
    void ContinueStrokeAt(float documentX, float documentY, float pressure = 1.0f);
    // 笔画收尾：把覆盖范围与落笔前的备份折算成一步像素补丁，压入历史。
    void EndStroke();
    void GrowStrokeBounds(float fromX, float fromY, float toX, float toY);
    // 渐变工具：按下记起点，拖动实时预览（先把上一帧覆盖区从备份还原），
    // 松开时把最终覆盖范围折算成一步像素补丁。会话状态在 GradientTool 里，
    // 下面三个入口只按文档坐标转发，自检与消息路径共用。
    void BeginGradientAt(float documentX, float documentY);
    void UpdateGradientAt(float documentX, float documentY);
    void EndGradient();
    // 形状工具（直线/矩形/椭圆）：拖动期间只画几何预览，松开时按当前笔刷参数
    // 沿路径一次性描边。会话状态在 ShapeTool 里，下面四个入口只按文档坐标转发，
    // 自检与消息路径共用。
    void BeginShapeAt(float documentX, float documentY, bool constrain);
    void UpdateShapeAt(float documentX, float documentY, bool constrain);
    void EndShape();
    void CancelShape();
    void DrawShapeOverlay();
    // ---- 画布工具 ----
    // 按 kTools 表逐项构造工具对象：每个画布工具都有自己的类与实例。
    void CreateTools();
    Tool& CurrentTool() noexcept { return *m_tools[static_cast<size_t>(m_state.activeTool)]; }
    const Tool& CurrentTool() const noexcept
    {
        return *m_tools[static_cast<size_t>(m_state.activeTool)];
    }
    // 曲线工具只在画叠加层与状态栏时被读到，它自己的状态不对外写。
    CurveTool& Curve() noexcept;
    PolylineTool& Polyline() noexcept;
    GradientTool& Gradient() noexcept;
    // 三个形状工具共用一个名字：当前工具是形状类就用它自己的实例，
    // 否则找正在会话的那一个（换工具途中仍需结算旧会话）。
    ShapeTool& Shape() noexcept;
    // 形状编辑只有一个实例：拖动会话（备份、原始几何、脏区）都在它里面。
    ShapeEditTool& ShapeEdit() noexcept;
    const ShapeEditTool& ShapeEdit() const noexcept;
    // 切换工具、关闭、捕获被抢走：让当前工具把进行中的会话丢掉。
    void CancelActiveTool();
    // 曲线收尾：右键、Enter、切换工具都走这里，已放下的锚点照样落笔。
    void FinishCurveTool();
    // 折线收尾：close 为 true 时首尾相连成多边形。
    void FinishPolylineTool(bool close);
    // 指针转发：坐标已换算成文档像素。Press 返回 true 表示这一下被工具认领。
    bool ToolPress(float documentX, float documentY);
    void ToolDrag(float documentX, float documentY, bool constrain);
    void ToolMove(float documentX, float documentY);
    void ToolRelease();
    // ---- 指针会话 ----
    // 笔画、选区、取色的会话状态住在当前工具对象里；宿主只记最近一次认领它的工具。
    // 指针移动、捕获与取消都按会话类型判断，不再另存三个布尔量。
    bool ToolSessionActive(ToolSession session) const noexcept;
    bool AnyToolSessionActive() const noexcept;
    bool DocumentEditInProgress() const noexcept;
    void BeginToolSession(ToolSession session);
    void EndToolSession(ToolSession session);
    void ClearToolSession();
    // 曲线在画布上叠的锚点与切线；停在这里方便对照工具状态。
    void DrawCurveOverlay();
    void DrawPolylineOverlay();
    // 把一条形状的路径按当前笔刷描进目标层并记一步历史；曲线与拖动类形状共用。
    bool CommitShapeStroke(uint32_t layerId, const app::VectorShape& shape, std::wstring label);
    // 矢量层：形状追加到对象列表后照常描边缓存；橡皮按整条形状删除，
    // 每删一条就按剩余形状重画整层；画笔类工具落笔前先把形状固化成像素。
    bool AddVectorLayer();
    bool RasterizeActiveLayer();
    bool CanRasterizeActiveLayer() const;
    void BakeVectorLayer(int index);
    void BakeActiveVectorLayer();
    void RebuildVectorLayerPixels(app::LayerItem& layer);
    // 只重画一块矩形：清该区、按对象顺序重放与之相交的形状、再整块写回。
    // 交互拖动每帧只改一小片，按整幅重画会把笔刷开销摊到全画布上。
    void RebuildVectorLayerPixelsIn(app::LayerItem& layer, int left, int top, int right,
                                    int bottom);
    bool VectorEraseAt(float documentX, float documentY);
    void BeginVectorEraseAt(float documentX, float documentY);
    void ContinueVectorEraseAt(float documentX, float documentY);
    void EndVectorErase();
    void ExpandVectorEraseBounds(const app::VectorShape& shape);
    // 形状编辑：命中端点或路径后开始拖动，几何改动即时重画缓存；Esc 放弃，松开记一步。
    void BeginShapeEditAt(float documentX, float documentY, bool constrain);
    // grabPoint >= 0 表示拖曲线节点：0 锚点、1 出切线、2 入切线。
    void StartShapeEditDrag(int layerIndex, int shapeIndex, bool movingWhole, bool grabEnd,
                            float documentX, float documentY, int grabPoint = -1,
                            int grabPart = 0);
    void UpdateShapeEditAt(float documentX, float documentY, bool constrain);
    void EndShapeEdit();
    void CancelShapeEdit();
    void DrawShapeEditOverlay();
    // 曲线节点增删：双击路径在最近处插入节点；Delete 删中间节点，首尾保留。
    bool InsertCurveNodeAt(int shapeIndex, float documentX, float documentY);
    bool DeleteCurveNodeAt(int shapeIndex, int pointIndex);
    // 折线节点增删：双击任意段插入顶点；只剩两个顶点前可删除任意顶点。
    bool InsertPolylineNodeAt(int shapeIndex, float documentX, float documentY);
    bool DeletePolylineNodeAt(int shapeIndex, int pointIndex);
    int SelectedShapeIndex() const;
    // 选中的是曲线对象时，属性面板多出平滑度一行。
    bool SelectedShapeIsCurve() const;
    // 选中的是矩形或折线时，属性面板多出圆角半径一行。
    bool SelectedShapeHasCorners() const;
    void ClearShapeSelection();
    // 撤销/重做换掉了形状几何：位置没变就继续认这个对象，免得重新点一遍。
    void RefreshShapeSelection();
    bool ShapeEditHitAt(float documentX, float documentY) const;
    // 选中形状的描边属性：按下备份、拖动即时重画、松手记一步（会话在 ShapeEditTool）；
    // 颜色点按应用前景色，整条形状一步历史。
    void BeginShapePropertyEdit();
    void UpdateShapeSizeDrag(float position);
    // 曲线的折线化平滑度拖动；非曲线对象上原地返回。
    void UpdateShapeSmoothDrag(float position);
    // 矩形/折线的圆角半径拖动；其他对象上原地返回。
    void UpdateShapeCornerDrag(float position);
    // 2D 挤出厚度拖动。
    void UpdateShapeThicknessDrag(float position);
    void EndShapePropertyEdit();
    void ApplyShapeColor();
    // Delete：删除选中的形状对象，像素缓存重画并记一步历史。
    void DeleteSelectedShape();
    // 形状改动的历史结算：像素有变化记补丁，否则只记结构（几何本身也要能撤销）。
    void SettleShapeHistory(const paint::BitmapLayer& backup, uint32_t layerId, bool hasBounds,
                            int left, int top, int right, int bottom, std::wstring label);
    // 魔棒：从点击处按容差取连通同色区域，直接换成/并入/减去选区。
    void SelectByColorAt(float documentX, float documentY, bool add, bool subtract);
    // 油漆桶：把点击处的连通同色区域涂成前景色，受选区裁剪，记一步像素历史。
    bool FillRegionAt(float documentX, float documentY);
    void ZoomCanvas(int x, int y, float factor);
    // 设置画布旋转/镜像，保持文档中心在屏幕上的位置不变。
    void SetCanvasTransform(int quarterTurns, bool mirrorX, bool mirrorY);
    // 导航器：画布上的浮动卡片或停靠面板，点击/拖动把视图中心移到对应位置。
    // 两种形态共用同一套缩略图绘制与坐标映射，只有几何来源不同。
    bool NavigatorLayout(gfx::Rect& box, gfx::Rect& content, float& scale) const;
    bool NavigatorContains(int x, int y) const;
    void DrawNavigator();
    void CenterViewOnNavigator(int x, int y);
    // 缩略图内容区：在给定区域内按文档长宽比居中缩放。
    bool NavigatorFit(const gfx::Rect& inner, gfx::Rect& content, float& scale) const;
    // 在内容区里画图层叠图与视口框；clip 为调用方的裁剪范围。
    void PaintNavigatorThumbnail(gfx::UiRenderer& renderer, const gfx::Rect& content,
                                 const gfx::Rect& clip, float scale) const;
    // 停靠形态的入口：内容区与裁剪都由面板分帧给出。
    void PaintNavigatorContent(gfx::UiRenderer& renderer, const gfx::Rect& inner,
                               float scale) const;
    // 停靠/浮出切换；两者都改布局树，成功后各自重建并落盘。
    void DockNavigator();
    void FloatNavigator();
    // 停靠形态"浮出"按钮的点按：控件只报 id，动作仍是这里。
    static void OnNavigatorClick(void* context, ui::WidgetId id);
    // 缩略图上按下/拖动：内容坐标转成视野中心。
    static void OnNavigatorCenter(void* context, float x, float y);

    void ApplyBrushSettings();
    // 半径是唯一事实来源：滑杆、键盘步进与 Ctrl+Alt 拖动都经这一处夹紧并反算滑杆位置。
    void SetBrushRadius(float radius);
    // 半径按比例步进（ratio>1 变大），夹在 kMinBrushRadius..kMaxBrushRadius，
    // 并反算回滑杆位置，保证快捷键与滑杆始终指同一个值。
    void StepBrushSize(float ratio);
    // Ctrl+Alt+左键拖动调笔刷直径：按下点固定为圆心，光标到圆心的距离就是半径，
    // 圆环因此不跟光标平移，而是随光标拉伸。
    bool BeginBrushSizeDrag(int x, int y);
    bool UpdateBrushSizeDrag(int x, int y);
    void EndBrushSizeDrag();

    // ---- 面板滚动 ----
    // 滚动模型与拖拽生命周期在 ui::LayoutHost；这里只保留键盘导航用的区域清单。
    static constexpr ui::AreaKey kScrollAreas[] = {
        area::kSidePanel,
        area::kHistory,
        area::kProperties,
        area::kColor,
    };

    // ---- 面板输入 ----
    // 面板内容自己接手的拖动（如色轮）：会话、坐标换算与取消生命周期归框架。
    // 颜色面板的数据推送与编辑回调：宿主状态 → model，回调把结果写回宿主状态。
    ui::ColorPanelModel BuildColorPanelModel() const;
    void ApplyColorPanelEdit(float hue, float saturation, float value, float alpha);
    // 属性面板的完整描述：当前工具的参数行、选中形状的属性、图层与文字/渐变选项。
    // 面板只认「分节 + 行」，所以换工具、加参数都只改这一处。
    ui::PropertyDocument BuildPropertyDocument() const;
    // 属性面板行与分节标题的一次点击：面板报 id，动作在这里分派。
    static void OnPropertiesPanelClick(void* context, ui::WidgetId id);
    // 把各面板需要的动态数据一次性推下去（颜色/属性/色块/工具/状态栏/图层能力）。
    // 面板一律只读自己收到的 model，不再把框架递来的 UiState 强转回宿主状态。
    void PushPanelModels();

    // ---- 颜色面板 ----
    // 面板的视图开关与色板数量：量高、绘制、拖拽三处必须用同一份。
    ui::ColorViews CurrentColorViews() const;
    // 视图开关：只切换视图是否存在，不改颜色本身。
    void ToggleColorView(ui::WidgetId id);
    // 面板内的一次点击（视图开关、色板格子）：面板报 id，动作在这里分派。
    static void OnColorPanelClick(void* context, ui::WidgetId id);
    // 色块面板的交换按钮点按。
    static void OnColorChipClick(void* context, ui::WidgetId id);
    // 工具面板按钮的一次点击：面板报 id，选中工具仍是这里。
    static void OnToolPanelClick(void* context, ui::WidgetId id);
    // ---- 历史面板 ----
    // 行按"最新在上"排列，行 id 带步序号，裁掉旧步后其余行仍指向同一步。
    std::vector<ui::ListRow> BuildHistoryRows() const;
    // 历史面板标题栏按钮（撤销/重做）的点按。
    static void OnHistoryPanelClick(void* context, ui::WidgetId id);
    int HistoryStepFromWidget(ui::WidgetId id) const;
    ui::WidgetId HistoryWidget(int step) const;
    // 跳到某一步：连续撤销/重做，不改动历史栈本身。
    void JumpToHistory(int step);
    // 键盘在历史列表里上下移动，page 为真时按视口整屏步进。
    void MoveHistoryFocus(int direction, bool page);
    bool AddLayer();
    bool RemoveActiveLayer();
    // 把当前图层包进一个新组（编辑/命令面板，Ctrl+G）。
    bool CreateLayerGroup();

    // ---- 图层编辑 ----
    bool DuplicateLayer();
    bool MergeLayerDown();
    bool MergeVisibleLayers();
    bool FlattenImage();
    bool CanDuplicateLayer() const;
    bool CanMergeLayerDown() const;
    bool CanMergeVisibleLayers() const;
    bool CanFlattenImage() const;
    // 清空当前图层的内容（像素、文字、矢量形状），保留图层本身并记一步历史。
    bool ClearActiveLayer();
    bool CanClearActiveLayer() const;
    // 剪贴蒙版：把当前层剪贴到下方第一个非组图层；已剪贴时再执行一次是释放。
    bool ToggleClipMask();
    bool CanToggleClipMask() const;
    // 当前层是否处于剪贴状态：菜单勾选与图层面板标记都读它。
    bool ActiveLayerClipped() const;
    // 图层被删/被合并后，断掉指向不存在基底的剪贴关系，避免留下悬空引用。
    void PruneClipLinks();
    // 图层剪贴板：与系统文本剪贴板无关，只保存一份图层元数据与像素副本。
    bool CopyActiveLayer();
    bool CutActiveLayer();
    bool PasteLayer();
    bool CanCopyActiveLayer() const;
    bool CanCutActiveLayer() const;
    bool CanPasteLayer() const;

    // ---- 图层像素 ----
    // 像素按需分配：没画过东西的图层不持有位图，读取时按"整层全透明"处理。
    // 组同样没有像素，返回空。
    paint::BitmapLayer* LayerPixels(int index);
    const paint::BitmapLayer* LayerPixels(int index) const;
    paint::BitmapLayer* ActiveLayerPixels();
    const paint::BitmapLayer* ActiveLayerPixels() const;
    // 按当前文档尺寸给该层分配像素；尺寸没变则原样返回已有的。
    // 组会被清掉像素并返回 true（组本来就是容器）。
    bool EnsureLayerPixels(app::LayerItem& layer);
    // 落笔目标：当前层还没分配就先分配。返回空表示分配失败或当前层是组。
    paint::BitmapLayer* EnsureActiveLayerPixels();
    // 已分配位图的图层数与总字节数：日志与自检用它确认空闲文档不占内存。
    int AllocatedLayerCount() const;
    size_t AllocatedPixelBytes() const;
    // ---- 画布瓦片 ----
    // 每层不再申请整幅纹理，而是按 kLayerTileExtent² 的格子按需分配：
    // 只给真正有像素的格子建纹理，之后只上传脏矩形与格子的交集。
    void RebuildLayerTiles();
    void UpdateLayerTiles(const app::LayerItem& layer);
    void ReloadLayerTiles(const app::LayerItem& layer);
    void DrawLayerTiles(const app::LayerItem& layer, float opacity);
    void DiscardLayerTileSet(uint32_t layerId);
    int LayerTileCount() const;
    size_t LayerTileBytes() const;
    size_t StrokeBackupBytes() const;
    // 丢弃某层的纹理缓存（删层、改尺寸时）；下一帧按内容重建格子。
    void DiscardLayerTexture(uint32_t layerId);
    void DiscardLayerTextures();
    // 有可见的非普通混合模式时，GPU 逐层贴图无法表达与下层像素相关的混合，
    // 必须整幅 CPU 合成；普通层（含不透明度）仍走逐层贴图。
    bool NeedsCpuComposite() const;
    // 合成配置指纹：文档尺寸、层序、可见性、混合模式与不透明度。
    // 配置变了整体重算；配置没变时只按各层像素版本重算脏区。
    uint64_t CompositeConfiguration() const;
    // 取整幅合成纹理，需要时先增量更新；不可用时返回空。
    gfx::Texture2D* CompositeTexture();
    // 让合成缓存作废（设备/文档尺寸变化等）。
    void InvalidateComposite();

    // ---- 图层缩略图 ----
    // 每层一张 kThumbnailExtent² 的小纹理，内容按像素版本号增量重算。
    // 返回 true 表示"有哪些层带缩略图"这件事变了（新建/回收），行需要重建；
    // 只是内容变了不算，纹理对象原地更新，行握着的指针仍然有效。
    bool RefreshLayerThumbnails();
    // dirty 为空表示整幅重算；否则只重算缩略图里与脏区相交的格子。
    bool UpdateLayerThumbnail(const app::LayerItem& layer, const gfx::Rect& dirty);
    ID3D11ShaderResourceView* LayerThumbnailView(uint32_t layerId) const;
    // 最近一次缩略图刷新实际重采样的格子数：自检用它确认小改动没有整幅重算。
    int LastThumbnailCellCount() const noexcept { return m_lastThumbnailCellCount; }
    // 合成可见层到一张 RGBA8 位图（导出、缩略图）。栈序：列表末尾在最下面。
    paint::ImageData CompositeVisibleLayers() const;
    // 画布取色：按可见层的合成结果取值，与画面上看到的一致。
    bool SampleCompositedColor(int pixelX, int pixelY, gfx::Color& out) const;

    // ---- 图层树 ----
    // 显示顺序：存储顺序是深度优先，折叠的组其子树不显示。
    std::vector<int> VisibleLayerIndices() const;
    // 由 parent 链推导缩进层级。
    int LayerDepth(int index) const;
    // 子项数量（含嵌套组及其子树）。
    int LayerDescendantCount(int index) const;
    bool LayerIsInside(int index, uint32_t groupId) const;
    // 可见性/锁定沿父链累积：组关掉后子项也不显示，组锁住后子项也不可画。
    bool LayerEffectivelyVisible(int index) const;
    bool LayerEffectivelyLocked(int index) const;
    int LayerIndexOfId(uint32_t id) const;
    // 图层下标 ↔ 显示行下标；不可见或越界返回 -1。
    int LayerToDisplay(int layerIndex) const;
    int DisplayToLayer(int display) const;
    // 显示插入槽位（0..行数）换算成存储插入下标（0..条目数）。
    int LayerIndexForDisplaySlot(int slot) const;
    // 点中展开箭头时切换折叠；不是组则返回 false。
    bool ToggleLayerGroupAt(int displayIndex);
    // 键盘左右键：展开/折叠组，或从子项跳到父项。返回 true 表示已消费按键。
    bool HandleLayerTreeKey(int layerIndex, bool expand);
    // 命中展开箭头时返回显示行下标，否则 -1。
    int LayerArrowAt(int x, int y) const;

    // 图层列表的行模型：id 取图层自身 id，重排后行控件仍然指向同一图层。
    std::vector<ui::ListRow> BuildLayerRows() const;
    // 图层面板标题栏按钮（分组、新建、矢量层、删除、剪贴）的点按。
    static void OnLayerPanelClick(void* context, ui::WidgetId id);
    // 行控件 id ↔ 图层下标；不是图层行时返回 -1。
    int LayerIndexFromWidget(ui::WidgetId id) const;
    // 行内开关（可见性/锁）对应的图层下标；不是开关控件时返回 -1。
    int LayerRowActionIndex(ui::WidgetId id) const;
    ui::WidgetId LayerWidget(int index) const;

    // ---- 图层多选 ----
    // 当前可见行的 id 顺序，Shift 连选按它算区间。
    std::vector<uint32_t> VisibleLayerIds() const;
    bool IsLayerSelected(int index) const;
    void SelectLayer(int layerIndex, ui::SelectionModel::Mode mode);
    // 选中单个图层（新增、分组、撤销后同步）；不重建布局。
    void SelectOnlyLayer(int layerIndex);
    // 拖拽集合：按下的行没被选中就只拖它；否则拖所有选中项的顶层块
    // （选中组和它的子项同时被选中时，子项随组走，不单独成块）。
    std::vector<int> LayerDragBlocks(int pressedIndex) const;
    bool LayerHasSelectedAncestor(int index) const;
    void ApplyLayerReorder(const std::vector<int>& layers, int from, int slot);
    void ResetLayerDrag();
    bool LayerListPressed() const;
    bool LayerListDragging() const;

    void BuildCommands();
    std::wstring ShortcutText(int command) const;
    std::wstring CommandName(int command) const;
    bool HandleShortcut(const ui::KeyInput& in);
    void SelectTool(int tool);
    std::vector<ui::ToolbarItem> BuildToolbarItems() const;
    // 每帧刷新的状态栏与滑块文本，绘制前调用。
    void UpdateRuntimeText();

    // 菜单模型只由「打开的是哪一个菜单」决定，交互状态全部在 ui::MenuBar 里。
    std::vector<ui::MenuEntry> BuildMenuEntries(int openMenu) const;
    // 区域右键菜单：最大化/还原、隐藏该面板、其它面板开关与重置布局。
    std::vector<ui::MenuEntry> BuildAreaContextEntries(ui::AreaKey kind) const;
    // 图层行右键菜单：作用于右键选中的图层，矢量层多出“栅格化图层”。
    std::vector<ui::MenuEntry> BuildLayerContextEntries() const;
    // 画布右键不弹菜单，改为吸取该点的可见颜色。
    bool PickCanvasColorAt(int x, int y);
    void OpenAreaContextMenu(int x, int y);
    void OpenContextMenuEntries(int x, int y, std::vector<ui::MenuEntry> entries);
    // 只用于「命令开始前的浮层收敛」：菜单的开关、切换与点外部收起都在控件内部，
    // 这里不做任何判断。
    void CloseMenu();
    // tag 是菜单条目的可选参数（稳定格式 id、文件路径等）。按值持有：
    // 分发时会先关闭菜单，条目所属的容器随即销毁，引用型参数会悬空。
    void ExecuteMenuCommand(int command, std::wstring tag = {}, ui::KeyModifiers modifiers = {});
    // 命令分派按域拆开：各域返回自己是否处理了这条命令，未命中的交给下一个域。
    // 处理成功的分支负责自己关闭菜单，未命中统一落到顶层的日志与收尾。
    bool ExecuteFileCommand(Command command, const std::wstring& tag);
    bool ExecuteImageCommand(Command command);
    bool ExecuteDialogCommand(Command command);
    bool ExecuteEditLayerCommand(Command command);
    bool ExecuteToolCommand(Command command, ui::KeyModifiers modifiers);
    bool ExecuteViewCommand(Command command);
    bool ExecuteLayoutCommand(Command command);
    bool ExecuteColorCommand(Command command);
    bool ExecuteAppCommand(Command command);

    // 命令面板：模糊检索注册表里的命令并直接执行。
    void OpenCommandPalette();
    void CloseCommandPalette();
    void ToggleCommandPalette();
    std::vector<ui::CommandPaletteItem> SearchCommandPalette(std::wstring_view query) const;
    void ExecutePaletteCommand(int command);

    // 快捷键设置浮层：列表 + 捕获改绑，状态由 ui::KeymapPanel 自己维护。
    void OpenKeymapPanel();
    void CloseKeymapPanel();
    void ToggleKeymapPanel();
    void SyncKeymapViewport();
    std::vector<ui::KeymapRow> SearchKeymapRows(std::wstring_view query) const;
    ui::KeymapEditResult ApplyKeymapChord(int command, const ui::KeyChord& chord);
    ui::KeymapEditResult ClearKeymapBinding(int command);
    ui::KeymapEditResult ResetKeymapBinding(int command);
    ui::KeymapEditResult ResetAllKeymapBindings();
    bool IsKeymapToggleChord(const ui::KeyChord& chord) const;
    // 面板可能在自己的事件里关闭（Esc、点击外部），这里统一收尾并重绘。
    void AfterKeymapInput();

    void OpenCombo();
    void CloseCombo();
    void SelectComboItem(int index);

    void ConfigurePopups();
    void DrawPopups();
    bool HasTransientPopup() const;
    void DismissPopups();
    // 客户区尺寸或 DPI 变化后按锚点重贴所有已打开的浮层；windowBounds 由调用方给出，
    // 便于在不真正改变窗口的情况下验证几何。无参版本取当前客户区，用于滚动等场景。
    void RelayoutPopups(const gfx::Rect& windowBounds);
    void RelayoutPopups();

    // 颜色行有两个槽位：前景参与落笔，背景只做暂存与交换。
    gfx::Color TargetColor() const noexcept;
    void SetTargetColor(const gfx::Color& color);
    void SwapColors();
    void ResetColors();
    // 色板：把当前槽位颜色收进最近一格，或把某格应用到当前槽位。
    void AddPaletteColor();
    void ApplyPaletteColor(int index);
    void RemovePaletteColor(int index);

    void OpenColorPicker();
    void CloseColorPicker();
    // 指针处取色（快捷键 C）：在指针位置弹出取色器，改的是前景色。
    // 再按一次 C、Esc、点击取色器外、或在取色器里松开鼠标，都会收起。
    void ToggleQuickColorPicker();
    void OpenQuickColorPickerAt(float x, float y);
    bool QuickColorPick() const noexcept { return m_appUi.quickColorPick; }
    // 弹层指针：落在某条色条上就由取色器自己接管这一串鼠标消息。返回是否认领，
    // 没认领时调用方按「点在弹层外」处理。
    bool BeginColorPickerPointer(int x, int y);
    void UpdateColorPickerPointer(int x, int y);
    // 结束弹层拖动；指针处取色的模板下顺带收起取色器（选完即用）。
    void EndColorPickerPointer();
    void CancelColorPickerPointer();
    void ApplyColorToBrush();
    void RelayoutColorPicker(const gfx::Rect& windowBounds);

    void ShowAboutDialog();
    // 统一设置对话框：目前只有视图选项，确定时写回并持久化。
    void ShowSettingsDialog();
    void ApplySettingsDialog();
    void ShowNewDocumentDialog();
    void CloseDialog();
    void NormalizeDialogFields();

    // ---- 输入框右键菜单 ----
    // 落点在当前编辑框内才展开；对话框里会先把焦点切到命中的文本行。
    bool OpenTextMenu(int x, int y);
    // 右键菜单控件（面板/图层/标签/输入框共用）；状态与交互全在控件里。
    void CloseContextMenu();
    bool ExecuteTextCommand(int command);
    bool ActiveFieldIsNumeric() const;
    bool ActiveFieldAllowsSign() const;

    // ---- 当前文档 ----
    // 表单尺寸按当前显示单位换算成像素；摘要行与创建共用同一份换算。
    void NewDocumentPixelSize(int& width, int& height) const;
    // 创建一份全新文档并追加为标签页；initialPixels 非空时整幅写入 RGBA8。
    // layerCount 只供测试构造多图层场景；产品路径一律用默认的单图层。
    // error 非空时写入具体拒绝原因（尺寸、数量上限、内存预算）。
    bool CreateDocument(int width, int height, const gfx::Color& background,
                        std::wstring name, int resolution, int resolutionUnit,
                        const uint8_t* initialPixels = nullptr,
                        int layerCount = app::kInitialLayerCount,
                        std::wstring* error = nullptr);
    // 活动文档投影与后台槽位之间只移动，不复制：图层像素是共享指针。
    void StoreActiveDocument();
    bool LoadActiveDocument();
    bool ActivateDocumentSession(DocumentSession&& session);
    bool ActivateDocument(int index);
    void PrepareDocumentActivation();
    void DiscardDocumentCaches();
    const Document& DocumentAt(int index) const;
    bool HasDirtyDocuments() const;
    int FindDocumentByPath(const std::wstring& path) const;
    bool CloseActiveDocument();
    void RequestCloseDocument(int index);
    // 关闭最后一个文档后不退出窗口：清空会话回到空白工作区。
    void EnterEmptyWorkspace();
    // 关闭除当前文档外的所有标签；逐个走正常的未保存确认，用户取消即停下。
    void CloseOtherDocuments();
    // 关闭全部标签，但窗口不退出：关完回到空白工作区。
    void CloseAllDocuments();
    // 逐个确认并关闭活动文档；确认框打断后由 ExecuteDocumentAction 续跑。
    // m_closeBatchKeepGeneration 非 0 时保留该文档，只关其他标签。
    void CloseRemainingDocuments();
    // 确认框里选择取消：结束批量关闭，并把保留的文档切回前台。
    void CancelCloseBatch();
    int IndexOfDocument(uint64_t generation) const;
    void CycleDocument(int direction);
    void SyncDocumentTabs();
    // 自检里替换文档集合，避免旧用例把大量会话留在内存中。
    void ResetDocumentSessionsForSmoke();
    // ---- 文档内存预算 ----
    // 所有打开文档驻留的图层位图字节数（惰性未分配的层按 0 计）。
    std::size_t TotalDocumentPixelBytes() const;
    // 现有驻留 + reserve 是否仍在预算内；新建/打开前调用，超预算直接拒绝。
    bool DocumentBudgetAllows(std::size_t reserve) const;
    // 超预算时把"干净且无撤销记录"的非活动文档的图层位图换出到缓存文件。
    void EnforceDocumentMemoryBudget();
    // 切回文档前把换出的位图读回；成功后缓存文件即删除。
    bool RestoreEvictedPixels(DocumentSession& session);
    // 读取新建文档表单后创建；失败时保持原文档不变并保留对话框里的错误提示。
    bool CreateNewDocument();
    // 新建文档失败的统一出口：写入错误、刷新摘要、记日志并重绘，始终返回 false。
    bool ReportNewDocumentFailure(std::wstring message);
    void ResetDocumentLayers(int layerCount = app::kInitialLayerCount);
    // 纸张底色：不透明时直接填充，含 alpha 时先铺交替方格再叠色。
    void DrawDocumentBackground(const gfx::Rect& document);
    // 拖动调直径时的直径读数，锚在圆周右下外侧。
    void DrawBrushSizeLabel(float centerX, float centerY, float radius, float scale);

    // ---- 图像与画布 ----
    // 采集整份文档的深拷贝快照并提交后台变换；结果在 UI 线程校验后整体替换。
    // 返回 true 只表示任务已入队，像素、历史与界面收尾在完成回调中落位。
    bool TransformDocument(int width, int height, DocumentTransform transform,
                           paint::CanvasAnchor anchor = paint::CanvasAnchor::Center,
                           int cropLeft = 0, int cropTop = 0,
                           std::wstring historyLabel = L"图像变换");
    // 变换落位后的收尾：旧选区、纹理/缩略图/合成缓存、视图适配、历史与界面。
    // oldWidth/oldHeight 是变换前的尺寸，用来判断是否需要重新适配视图。
    void FinishDocumentTransform(int oldWidth, int oldHeight,
                                 const std::wstring& historyLabel);
    // 按当前选区包围盒裁切整幅文档；没有选区时不做任何事。
    void CropDocumentToSelection();
    // 按所有可见图层非透明像素的并集边界裁切；没有内容时不做任何事。
    void CropDocumentToContent();
    // 可见图层非透明像素的并集边界，返回 false 表示整幅透明。
    bool DocumentContentBounds(int& left, int& top, int& width, int& height) const;
    // 重采样到新尺寸；尺寸不变视为成功但不记历史。
    bool ResizeDocumentImage(int width, int height, std::wstring& error);
    // 按锚点重设画布尺寸，旧内容在画布内移动，多出来的区域透明。
    bool ResizeDocumentCanvas(int width, int height, paint::CanvasAnchor anchor,
                              std::wstring& error);
    // 目标尺寸与当前文档一致：两个尺寸流程都在校验后据此短路为"成功且无改动"。
    bool DocumentSizeUnchanged(int width, int height) const;
    // 文档像素级的旋转/翻转（与只影响显示的画布变换不同）。
    bool RotateDocument(bool clockwise);
    bool RotateDocument180();
    bool FlipDocument(bool horizontal);
    void ShowImageSizeDialog();
    void ShowCanvasSizeDialog();
    void ShowBackgroundColorDialog();
    bool ApplyImageSizeDialog();
    bool ApplyCanvasSizeDialog();
    bool ApplyBackgroundColorDialog();
    void UpdateImageSizeSummary();
    void UpdateCanvasSizeSummary();
    // 尺寸对话框失败的统一出口：写入错误、刷新摘要、记日志并重绘，始终返回 false。
    bool ReportSizeDialogFailure(std::wstring& slot, std::wstring message,
                                 const wchar_t* logLabel,
                                 void (Application::*refreshSummary)());
    // 保持比例时按被编辑的一侧同步另一侧。
    void SyncImageSizeAspect(int sourceRow);

    // ---- 滤镜 ----
    // 当前图层能否作为滤镜目标：必须是已分配像素、未锁定的普通图层。
    bool CanFilterActiveLayer() const;
    // 当前图层能否作为“图像描边”目标：允许空白图层（提交时再分配像素），
    // 但至少要有一层可见像素提供轮廓。
    bool CanImageOutline() const;
    // 对当前图层整层提交一次后台滤镜；成功入队后由完成回调记像素历史。
    bool ApplyLayerFilter(const paint::FilterSettings& settings, std::wstring& error);
    bool ApplyLayerFilter(const paint::FilterSettings& settings, FilterScope scope,
                          std::wstring& error);
    // 反相没有参数，菜单点击后立即执行。
    void InvertActiveLayer();
    void ShowBrightnessContrastDialog();
    void ShowHueSaturationDialog();
    void ShowGaussianBlurDialog();
    void ShowOutlineDialog();
    void ShowImageOutlineDialog();
    // 当前打开的滤镜对话框按表单值执行；失败时把原因写进摘要行并保留对话框。
    bool ApplyFilterDialog();
    void UpdateFilterSummary();

    // ---- 选区 ----
    // 选区掩码与文档同尺寸；空掩码视为没有选区，绘制与滤镜不受限制。
    bool HasSelection() const;
    // 可选区返回掩码，否则返回空；尺寸与文档对不上时同样视为没有选区。
    const paint::SelectionMask* CurrentSelection() const;
    std::shared_ptr<paint::SelectionMask> CreateSelectionMask() const;
    // 更换选区并刷新轮廓缓存；recordHistory 为 true 时把这次变化记进历史。
    void SetSelection(std::shared_ptr<paint::SelectionMask> selection, bool recordHistory);
    // 换文档/撤销还原后直接恢复掩码并重建轮廓，不碰历史。
    void RestoreSelection(std::shared_ptr<paint::SelectionMask> selection);
    void RefreshSelectionOutline();
    void SelectAllPixels();
    void DeselectSelection();
    void InvertSelection();
    void ToggleSelectionOutline();
    // 工具拖拽：屏幕坐标入口与文档坐标入口，消息路径与自检共用后者。
    void BeginSelectionDrag(int x, int y);
    void UpdateSelectionDrag(int x, int y);
    void EndSelectionDrag();
    void BeginSelectionAt(float documentX, float documentY, bool add, bool subtract);
    void UpdateSelectionAt(float documentX, float documentY);
    void EndSelection();
    void CancelSelectionDrag();
    // 画布上的选区边界与拖动预览。
    void DrawSelectionOverlay();
    // 边框宽度：以文档像素为准，缩小时保底 1 个屏幕像素，放大时随画布一起变粗。
    float SelectionStrokeWidth() const;
    // 任意角度的一段实心线，width 为屏幕像素宽度；边框与辅助线共用这一个图元。
    void DrawStrokeSegment(float fromX, float fromY, float toX, float toY, float width,
                           const gfx::Color& color);
    // 沿屏幕坐标画一段实心线段（任意角度），线宽取 SelectionStrokeWidth()。
    void DrawSelectionStroke(float fromX, float fromY, float toX, float toY,
                             const gfx::Color& color);
    // 走马灯条纹：按屏幕坐标逐像素取色，段与段首尾相接，拖动中与松手后共用同一套线型。
    void DrawSelectionAntsSpan(float fromX, float fromY, float toX, float toY);
    // 沿折线画走马灯（screenPath 为屏幕坐标）：按色带整段合并，顶点处不会碎成短划。
    void DrawSelectionAntsPolyline(const std::vector<paint::SelectionPoint>& screenPath,
                                   bool closed);
    // 某屏幕点上的条纹图案索引，沿 (x + y) 方向每 8 像素循环一次。
    int SelectionAntsIndexAt(float screenX, float screenY) const;
    // 图案索引对应的条纹颜色（0~7 亮、8~15 暗）。
    gfx::Color SelectionAntsColor(float screenX, float screenY) const;
    // 走马灯是否该转：已落地的边界可见，或正在拖套索预览。
    bool SelectionAntsWanted() const;
    // 走马灯相位推进一格；没有可动画的边界时停掉定时器。
    void AdvanceSelectionAnts();
    // 按是否需要动画，启动或停止走马灯定时器。
    void SyncSelectionAntsTimer();
    // 形状编辑等处的辅助线：黑底 + 白短划，线宽固定为界面像素，不随画布缩放变化。
    void DrawGuideLine(float fromX, float fromY, float toX, float toY);
    void DrawGuideDashedLine(float fromX, float fromY, float toX, float toY);

    // ---- 异步任务 ----
    core::TaskHandle SubmitTask(
        std::function<void(const core::CancellationToken&)> work,
        std::function<void(const core::TaskCompletion&)> completion);
    core::TaskHandle SubmitTask(
        std::function<void(const core::CancellationToken&,
                           const core::TaskProgressCallback&)> work,
        std::function<void(const core::TaskCompletion&)> completion);
    void PumpTaskCompletions();
    void ShutdownTasks();
    void WaitForProcessingTask();
    void BeginProcessingTask(std::wstring label, core::TaskHandle handle);
    bool FinishProcessingTask(const core::TaskHandle& handle);
    void CancelProcessingTask();
    // 状态栏取消按钮的点按：控件只报 id，动作仍是这里。
    static void OnStatusBarClick(void* context, ui::WidgetId id);
    void DetachProcessingTask();
    void CompleteLayerFilterTask(const DocumentTaskStamp& stamp, LayerFilterResult result,
                                 const core::TaskCompletion& completion);
    void CompleteDocumentTransformTask(const DocumentTaskStamp& stamp,
                                       const DocumentTransformResult& result,
                                       const core::TaskCompletion& completion,
                                       const std::wstring& historyLabel);

    // ---- 图像文件 ----
    // 纯逻辑入口：不弹对话框，供菜单命令与自检共用；失败时 error 给出原因。
    bool LoadImageFile(const std::wstring& path, std::wstring& error);
    bool WriteImageFile(const std::wstring& path, const paint::ImageCodec& codec,
                        std::wstring& error);
    bool QueueImageExport(const std::wstring& path, const paint::ImageCodec& codec,
                          std::wstring& error);
    // 另存为：返回 false 时 canceled 区分「用户取消」与「出错」。
    // preferred 非空表示导出子菜单已指定格式：预设过滤器并纠正不匹配的扩展名。
    bool PickSaveTarget(unsigned defaultFilterIndex, const paint::ImageCodec* preferred,
                        std::wstring& path, const paint::ImageCodec*& codec, bool& canceled,
                        std::wstring& error);
    void OpenDocumentFile();
    // 保存：默认落到原生文档；当前来源是图像或未命名时转到另存为。
    // 返回 true 表示确实写盘成功，调用方可以继续后续操作。
    bool SaveDocumentFile();
    bool SaveDocumentAs();
    // 依次保存所有有未保存改动的文档：有路径的直接覆盖，未命名的逐个另存为；
    // 任一步取消或失败即停止，已保存的部分保留。
    void SaveAllDocuments();
    bool WriteDocumentToPath(const std::wstring& path, std::wstring& error);
    // 打开：扩展名或文件头命中 .slg 时读原生文档，否则走图像解码。
    bool OpenDocumentPath(const std::wstring& path, std::wstring& error);
    // 把读出的文档装回编辑器；dirty 供恢复文档沿用未保存标记。
    // 数据的读写在 DocumentIO，这里只负责界面侧的重建与选择状态。
    bool ApplyDocumentData(DocumentFileData data, const std::wstring& path, bool dirty,
                           std::wstring& error);
    void ExportImageFile(std::wstring_view formatId = {});
    void UpdateDocumentTitle();
    void MarkDocumentDirty();
    void ShowFileError(std::wstring_view message);
    // 最近文件：独立 ini 读写，打开/另存为成功后置顶，失效路径点击时移除。
    void LoadRecentFiles();
    void SaveRecentFiles() const;
    void RecordRecentFile(std::wstring_view path);
    void RemoveRecentFile(std::wstring_view path);
    void OpenRecentFile(std::wstring path);
    std::vector<ui::MenuEntry> BuildRecentFileEntries() const;

    // ---- 未保存改动确认与崩溃恢复 ----
    // 关窗/切文档前把进行中的改名与文字编辑落定，避免确认框看不到最新改动。
    void SettleDocumentEdits();
    void RequestNewDocument();
    // 空白工作区的一键新建：沿用上次新建的尺寸、分辨率与背景，不再弹表单。
    void RequestNewDocumentWithLastSettings();
    void RequestOpenDocument();
    void RequestOpenRecent(std::wstring path);
    void RequestCloseWindow(bool continuing = false);
    bool ConfirmDiscardChanges(PendingDocumentAction action, std::wstring path);
    void ShowUnsavedChangesDialog(PendingDocumentAction action, std::wstring path);
    // 确认丢弃后继续原操作；路径参数在关闭对话框前取出。
    void ExecuteDocumentAction(PendingDocumentAction action, std::wstring path);
    // 自动恢复文件：有改动时定期写，保存成功或正常退出时删除。
    void OfferRecoveryDocument();
    bool RestoreRecoveryDocument(std::wstring& error);
    bool WriteRecoveryFile();
    void DiscardRecoveryFile();

    // ---- 新建文档表单 ----
    // 像素/毫米换算基准：随打印分辨率与分辨率单位变化。
    double NewDocumentPixelsPerMm() const;
    // 切换显示单位：先按旧单位读成像素，再换算成新单位写回。
    void ConvertNewDocumentUnit(int oldUnit);
    void ApplyNewDocumentPreset(int preset);
    // 刷新「像素大小」「打印尺寸」两行只读信息。
    void UpdateNewDocumentSummary();
    void OnDialogFieldEdited();
    gfx::Color NewDocumentSwatchColor() const;
    // 对话框行尾色块的取色器：按当前打开的表单决定锚点与结果去向。
    void OpenDialogColorPicker();
    // 表单里的下拉弹层由 Dialog 维护交互，这里只提交选中的业务值。
    void SelectDialogChoice(int row, bool trailing, int item);
    bool HandleColorPickerKey(const ui::KeyInput& in);

    void BeginLayerRename(int index);
    void CommitLayerRename();
    void CommitLayerRename(uint32_t layerId, std::wstring_view name);
    void CancelLayerRename();
    void CancelLayerRename(uint32_t layerId);
    void EndLayerRename();
    bool SyncLayerRenameEdit();
    void StartCaretBlink();
    void StopCaretBlink();

    // ---- 画布文字工具 ----
    struct CanvasTextFrame
    {
        gfx::TextStyle documentStyle;
        gfx::TextStyle screenStyle;
        float originX = 0.0f;
        float originY = 0.0f;
        float stepX = 0.0f;
        float stepY = 0.0f;
        float downX = 0.0f;
        float downY = 0.0f;
        float zoom = 0.0f;
        float angle = 0.0f;
        float ascent = 0.0f;
        float lineHeight = 0.0f;
    };

    class CanvasTextInput final : public ui::TextInputTarget
    {
    public:
        explicit CanvasTextInput(Application& app) noexcept : m_app(app) {}

        bool IsInputActive() const noexcept override;
        ui::TextField* InputField() noexcept override;
        const ui::TextField* InputField() const noexcept override;
        gfx::Rect InputBounds() const noexcept override;
        gfx::Rect InputCaretBounds() const override;
        bool OnChar(wchar_t ch) override;
        bool BeginComposition() override;
        bool UpdateComposition(std::wstring_view composition) override;
        bool CommitComposition(std::wstring_view text) override;
        void ClearComposition() override;
        void OnTextChanged() override;

    private:
        Application& m_app;
    };

    // 点击画布：命中已有的文字层就在原位编辑，否则在点击处新建一个文字层。
    void BeginTextEditAt(float documentX, float documentY);
    // 把输入框内容同步到排版参数并重新光栅化；每次输入都走这里，不写历史。
    void SyncTextEdit();
    // 回车或点击别处：把这次编辑压成一步历史并结束会话。
    void CommitTextEdit();
    // Esc：丢弃本次编辑，恢复原像素与参数；新建的图层整层撤掉。
    void CancelTextEdit();
    void EndTextEdit();
    // 文档坐标处最上层的文字图层下标；没有返回 -1。
    int TextLayerAt(float documentX, float documentY);
    // 文字块在屏幕上的范围，兼作点击命中与输入法定位。
    gfx::Rect TextEditBounds() const;
    // 屏幕点换算成输入框里的文本偏移（文档像素；画布可能旋转/镜像）。
    float CanvasTextOffsetAt(int x, int y);
    // 文字层即将被画笔等像素操作覆盖：先摘掉排版参数，转成普通像素层。
    void FlattenTextLayer(int index);
    void DrawTextEditOverlay();
    // 属性面板改了字体/字号等：写进当前编辑中的文字层并立即重排。
    void ApplyTextToolSettingsToEdit();
    // 输入框测量用的样式：sizeScale=1 得到文档像素，=zoom 得到屏幕像素。
    gfx::TextStyle CanvasTextStyle(const paint::TextLayerSettings& settings,
                                   float sizeScale) const;
    bool BuildCanvasTextFrame(CanvasTextFrame& frame);
    gfx::Rect CanvasTextCaretBounds(const CanvasTextFrame& frame);

    // ---- 文本选择 ----
    // 按下/拖动/松手三段式：锚点固定、活动端跟随鼠标，覆盖全部输入场景。
    bool BeginTextSelection(int x, int y, bool shift);
    bool UpdateTextSelection(int x);
    void EndTextSelection(bool releaseCapture);
    // 各输入框共用的编辑键：方向、行首行尾、删除、按词移动、剪贴板与全选。
    bool HandleTextEditKey(unsigned key, bool shift, bool control, bool numericOnly,
                           bool allowSign = false);

    // ---- 输入法组合 ----
    // 活动输入框由 ui::TextInputSession 统一解析，应用只保留业务同步回调。
    ui::TextField* ActiveTextField();
    const ui::TextField* ActiveTextField() const;
    bool BeginImeComposition();
    bool UpdateImeComposition(std::wstring_view composition);
    bool CommitImeComposition(std::wstring_view text);
    void CancelImeComposition();

    // 图层行拖拽：越过阈值才进入拖动，返回 true 表示已经在拖。
    bool UpdateLayerDrag(int x, int y);
    // 结束当前拖拽会话并清掉载荷；正常释放捕获时保留连击历史。
    void EndDragSession(bool retainClickHistory = false);
    void DrawChromeOverlay();

    std::wstring TooltipText(ui::WidgetId id) const;
    bool TooltipSuppressed() const;
    void UpdateTooltip(ui::WidgetId id);
    void ResetTooltip();
    void DrawTooltip();

    // 属性面板的滑杆回调：命中与换算在面板里，这里只按 id 落值、收尾记历史。
    void OnSliderBegin(ui::WidgetId id);
    void OnSliderEdit(ui::WidgetId id, float position);
    void OnSliderEnd(ui::WidgetId id, bool cancelled);
    void ToggleGrid();
    void TogglePixelGrid();
    // persist 为 true 时同步写回工作区；启动阶段还没创建窗口，也允许调用。
    void SetTheme(ui::ThemeKind kind, bool persist);

    // 启动时的默认文档尺寸；运行中的尺寸由下面的成员保存。
    // 与新建表单的默认值共用同一组常量，避免两处各写一遍数字。
    static constexpr int kDocumentWidth = kDefaultDocumentWidth;
    static constexpr int kDocumentHeight = kDefaultDocumentHeight;
    // 新建文档表单的行序，选择弹层与摘要刷新都按它定位。
    static constexpr int kNewDocRowName = 0;
    static constexpr int kNewDocRowPreset = 1;
    static constexpr int kNewDocRowWidth = 2;
    static constexpr int kNewDocRowHeight = 3;
    static constexpr int kNewDocRowResolution = 4;
    static constexpr int kNewDocRowBackground = 5;
    static constexpr int kNewDocRowPixelSize = 6;
    static constexpr int kNewDocRowPrintSize = 7;
    // 图像大小与画布大小对话框的行序，摘要刷新与选择弹层按它定位。
    static constexpr int kImageSizeRowWidth = 0;
    static constexpr int kImageSizeRowHeight = 1;
    static constexpr int kImageSizeRowAspect = 2;
    static constexpr int kImageSizeRowCurrent = 3;
    static constexpr int kCanvasSizeRowWidth = 0;
    static constexpr int kCanvasSizeRowHeight = 1;
    static constexpr int kCanvasSizeRowAnchor = 2;
    static constexpr int kCanvasSizeRowCurrent = 3;
    // 「背景色」对话框只有一行背景选项，行尾是颜色预览块。
    static constexpr int kBackgroundRowColor = 0;
    // 滤镜对话框的行序（参数行 + 摘要行）。
    static constexpr int kBrightnessRowBrightness = 0;
    static constexpr int kBrightnessRowContrast = 1;
    static constexpr int kBrightnessRowSummary = 2;
    static constexpr int kHueRowHue = 0;
    static constexpr int kHueRowSaturation = 1;
    static constexpr int kHueRowSummary = 2;
    static constexpr int kBlurRowRadius = 0;
    static constexpr int kBlurRowSummary = 1;
    // 描边：范围、宽度、位置、颜色、不透明度、摘要。
    static constexpr int kOutlineRowScope = 0;
    static constexpr int kOutlineRowWidth = 1;
    static constexpr int kOutlineRowPosition = 2;
    static constexpr int kOutlineRowColor = 3;
    static constexpr int kOutlineRowOpacity = 4;
    static constexpr int kOutlineRowSummary = 5;
    static constexpr float kMinZoom = 0.02f;
    static constexpr float kMaxZoom = 64.0f;
    // 半径下限 0.5px 对应直径 1px：Dab 对亚像素半径做落点像素实心填充，
    // 1px 画笔也能画出连续细线。
    static constexpr float kMinBrushRadius = 0.5f;
    static constexpr float kMaxBrushRadius = 80.0f;
    // 二值笔的半径量程：直径 1~10px（下限钳位 + 滑杆上限），
    // 对应半径 0.5~5px。像素笔在大尺寸下没有意义，超出这一档只会画出巨大色块。
    static constexpr float kBinPenRadiusMin = 0.5f;
    static constexpr float kBinPenRadiusMax = 5.0f;
    // 半径量程按工具取：位置↔半径的两处换算（滑杆→半径、拖直径→位置）都读这一份，
    // 否则二值笔的滑杆位置与落笔半径会各算一套，改完工具就错位。
    struct BrushRadiusRange
    {
        float min;
        float max;
    };
    static constexpr BrushRadiusRange BrushRadiusRangeFor(int tool) noexcept
    {
        static_assert(kBinPenRadiusMax > kBinPenRadiusMin, "二值笔量程端点必须递增");
        return tool == app::kToolBinPen ? BrushRadiusRange{ kBinPenRadiusMin, kBinPenRadiusMax }
                                        : BrushRadiusRange{ kMinBrushRadius, kMaxBrushRadius };
    }
    // 滑杆位置 → 半径：同一条尺寸曲线，只换端点，两种工具的位置语义因此一致。
    static float StrokeRadiusForTool(int tool, float position) noexcept;
    // 矩形/折线圆角半径的滑杆上限（文档像素）。
    static constexpr float kMaxCornerRadius = 64.0f;
    // 2D 挤出厚度的滑杆上限（文档像素，沿路径两侧各挤出这个距离）。
    static constexpr float kMaxShapeThickness = 64.0f;
    // 滑杆位置（[0,1]）→ 描边参数。笔刷大小、属性面板的形状粗细、圆角与挤出厚度
    // 都走这三条换算：同一个位置，新建与改旧形状必须得到同一个值。
    static float StrokeRadiusAt(float position) noexcept;
    static float CornerRadiusAt(float position) noexcept;
    static float ThicknessAt(float position) noexcept;
    // 标题行按下后移动超过这个距离才进入拖拽，避免误触。
    static constexpr float kPanelDragThreshold = 4.0f;
    // 目标区域边缘这一比例范围内松手会新建分割，中心区则做同轴重排。
    static constexpr float kDropEdgeRatio = 0.25f;
    static constexpr float kDropEdgeMin = 24.0f;
    static constexpr float kDropEdgeMax = 96.0f;
    static constexpr uint32_t kAutosaveIntervalMs = 30000;

    // 控件状态、焦点、命中测试与指针通用分派归框架；应用只登记根树与语义回调。
    // 窗口宿主把系统消息交给框架（UiHost），框架再把业务事件转回应用。
    ui::UiHost m_uiHost;
    std::unique_ptr<ui::WindowHost> m_windowHost =
        ui::CreateWin32WindowHost(m_uiHost.AsDelegate());
    // 每层一组按需分配的 GPU 瓦片，按图层 id 索引：重排图层不会让瓦片指错层。
    // 键的低 32 位是列、高 32 位是行；格子边长 kLayerTileExtent。
    static constexpr int kLayerTileExtent = 512;
    std::unordered_map<uint32_t, std::unordered_map<uint64_t, std::unique_ptr<gfx::Texture2D>>>
        m_layerTiles;
    // 整批丢弃（撤销、换文档、渲染路径切换）后要按当前内容重建；
    // 单层丢弃只登记 id，重建时同样先扫内容，空格子不分配纹理。
    bool m_layerTilesReloadAll = false;
    std::unordered_set<uint32_t> m_layerTileReload;
    // 非普通混合模式生效时的整幅合成缓存：CPU 位图 + 纹理，只维护脏区。
    paint::ImageData m_compositeImage;
    std::unique_ptr<gfx::Texture2D> m_compositeTexture;
    std::unordered_map<uint32_t, uint32_t> m_compositeRevision;
    uint64_t m_compositeConfiguration = 0;
    bool m_compositeValid = false;
    // 上一帧画布走的渲染路径；切换时两条路径的缓存脏记录互不可信，需要整体重建。
    bool m_compositeRender = false;
    // 图层缩略图：小方图，同样是按 id 索引；版本号用来判断需不需要重算。
    static constexpr int kThumbnailExtent = 64;
    std::unordered_map<uint32_t, std::unique_ptr<gfx::Texture2D>> m_layerThumbnails;
    std::unordered_map<uint32_t, uint32_t> m_layerThumbnailRevision;
    // 缩略图的 CPU 副本：局部重采样要在旧内容上改，再只上传变化的那一块。
    // sourceWidth/Height 用来识别换文档后尺寸变化，尺寸对不上时必须整幅重算。
    struct ThumbnailCache
    {
        std::vector<uint8_t> pixels;
        int sourceWidth = 0;
        int sourceHeight = 0;
    };
    std::unordered_map<uint32_t, ThumbnailCache> m_layerThumbnailCache;
    int m_lastThumbnailCellCount = 0;
    // 应用状态：交互字段由框架按基类引用读取，编辑器数据只经面板注入暴露。
    EditorState m_state;
    CommandRegistry m_commands;
    // 设置存储：绑定在 LoadWorkspace 里登记，与工作区共用同一份配置文件。
    // 保存发生在 const 方法里（面板尺寸变化等随时可落盘），故为 mutable。
    mutable core::Settings m_settings;

    // ---- 当前文档 ----
    // 活动文档直接投影到这些成员，现有编辑路径无需感知会话容器；后台标签页
    // 只持有移动后的 Document/状态/历史，切回时再移动回活动投影。
    Document m_document{ kDocumentWidth, kDocumentHeight };
    uint64_t m_documentGeneration = 1;
    uint64_t m_contentRevision = 0;
    std::vector<DocumentSession> m_documentSessions;
    int m_activeDocument = 0;
    // 驻留像素总预算：多文档时非活动文档的位图也在内存里，超过后拒绝再开新文档。
    // 做成成员而不是直接用常量，自检才能把它压到当前占用来验证拒绝路径。
    std::size_t m_documentMemoryBudget = app::kDocumentMemoryBudget;
    uint64_t m_nextDocumentGeneration = 2;
    std::unordered_set<uint64_t> m_closeDiscardedGenerations;
    // 批量关闭（关闭全部 / 关闭其他）被未保存确认框打断后的续跑状态。
    bool m_closeBatchPending = false;
    // 0 表示关闭全部；非 0 表示保留该 generation 的文档，只关其他标签。
    uint64_t m_closeBatchKeepGeneration = 0;
    // 自绘标题栏与系统窗口标题共用这份文本。
    std::wstring m_windowTitle = app::kWindowTitle;
    // 文档落盘/读盘：原生格式、图像编解码、恢复文件与最近文件。
    DocumentIO m_docIO;
    std::optional<ui::ComApartment> m_comApartment;

    paint::Brush m_brush;
    // 程序化生成的笔尖与纸纹，启动时生成一次，所有笔画共用。
    paint::TextureMap m_brushTip;
    paint::TextureMap m_paper;
    paint::CanvasView m_view;
    // 文字图层光栅化：DirectWrite 字体集合与字形缓存，首用时懒初始化。
    paint::TextRasterizer m_textRaster;
    gfx::Rect m_canvasBounds;
    bool m_viewInitialized = false;
    // 上一帧的画布视口：拖动分割条时按中心位移平移视图。
    gfx::Rect m_lastCanvasBounds;
    // 视图仍由程序托管（还没被用户平移/缩放）：视口一变就重新适配居中。
    // 用状态而非时机判断，窗口尺寸在启动后任何时刻变化都能重新居中。
    bool m_viewAutoFit = true;
    // 拖动面板分割条时是否让画布缩放适配（true）；关闭时保持缩放、只按视口中心裁切。
    bool m_canvasFollowPanel = true;
    bool m_strokeErase = false;
    float m_strokeX = 0.0f;
    float m_strokeY = 0.0f;
    // 落笔采样：鼠标固定满压，数位笔按 pressure/1024 归一化；范围用于日志与后续笔压映射。
    float m_strokePressure = 1.0f;
    float m_strokeMinPressure = 1.0f;
    float m_strokeMaxPressure = 1.0f;
    // 抖动修正：0 关闭；大于 0 时落笔点在指针附近平滑追随，收笔补到真实终点。
    float m_stabilizerLevel = 0.0f;
    // 混色取色：起笔时记下，延续到收笔，下一笔重新取。
    paint::PickupColor m_pickup;
    float m_stabilizedX = 0.0f;
    float m_stabilizedY = 0.0f;
    float m_pointerX = 0.0f;
    float m_pointerY = 0.0f;
    // 数位笔/触摸直接走 WM_POINTER 落笔，期间忽略鼠标提升出来的重复消息。
    bool m_penStrokeActive = false;
    uint32_t m_penPointerId = 0;
    int m_penTiltX = 0;
    int m_penTiltY = 0;
    bool m_panning = false;
    // 导航器是否停靠进布局树；浮出卡片的位置与折叠状态由 NavigatorPanel 自己保管。
    bool m_navigatorDocked = false;
    gfx::Point m_panOrigin{};
    int m_cursorX = 0;
    int m_cursorY = 0;
    bool m_cursorInCanvas = false;
    // Ctrl+Alt+左键拖动调直径：按下点是圆心，光标到圆心的距离就是新半径。
    // 这里记圆心、按下时的半径（Esc 回滚用）与“是否已越过起手死区”。
    bool m_brushSizeDrag = false;
    bool m_brushSizeDragMoved = false;
    int m_brushSizeDragX = 0;
    int m_brushSizeDragY = 0;
    float m_brushSizeDragRadius = 0.0f;
    // 画布右键取色按住期间为真：只在按住这段时间把光标切换成滴管。
    bool m_rightSampling = false;
    // 欢迎页当前悬停项，编码见 WelcomeHoverAt；只在无文档时有意义。
    int m_welcomeHover = 0;

    // 应用侧的界面定义与控件状态集中在 AppUi，Application 只读取与编排。
    app::AppUi m_appUi;
    CanvasTextInput m_canvasTextInput{ *this };
    ui::TextInputSession m_textInput{ m_appUi.popups, &m_canvasTextInput };

    // 编辑历史：快照栈 + 当前位置，撤销向前回溯，重做向后回放。
    HistoryController m_historyCtrl;
    // 进行中的笔画：落在哪一层、覆盖到哪、落笔前的按范围备份。
    // 备份只保存这一笔覆盖过的区域，随笔画增长；历史里同样只留包围盒那一片。
    uint32_t m_strokeLayerId = 0;
    bool m_strokeHasBounds = false;
    int m_strokeLeft = 0;
    int m_strokeTop = 0;
    int m_strokeRight = 0;
    int m_strokeBottom = 0;
    std::shared_ptr<paint::BitmapLayer> m_strokeBackup;
    // 画布工具：下标与 Tools.h 的 kTools 表一一对应。
    // 会话状态归工具自己保管；宿主只按当前工具转发指针与键盘，
    // 并负责捕获鼠标、重绘与切换工具时的收尾。
    std::array<std::unique_ptr<Tool>, kToolCount> m_tools;
    // 最近一次开会话的工具；会话结束时清空。换工具先 Cancel，指针不会悬空。
    Tool* m_sessionTool = nullptr;
    // 矢量橡皮：备份整层像素，删除对象后按剩余形状重画缓存，松开时只记改动区域。
    bool m_vectorErasing = false;
    uint32_t m_vectorEraseLayerId = 0;
    std::shared_ptr<paint::BitmapLayer> m_vectorEraseBackup;
    bool m_vectorEraseHasBounds = false;
    int m_vectorEraseLeft = 0;
    int m_vectorEraseTop = 0;
    int m_vectorEraseRight = 0;
    int m_vectorEraseBottom = 0;
    // 形状编辑：选中对象按图层 id + 下标 + 几何副本三重校验，撤销后下标指向别的对象就自动失效。
    // 拖动期间几何即时改、缓存即时重画，松开时按改动范围记一步历史。
    int m_shapeEditSelected = -1;
    uint32_t m_shapeEditSelectedLayer = 0;
    VectorShape m_shapeEditSelectedShape;
    // 选中的曲线节点：Delete 只删它，不删整条形状。
    int m_shapeEditSelectedPoint = -1;
    // 形状编辑双击：上一次按下的时刻与位置（文档坐标），双击路径插入节点。
    uint64_t m_shapeEditPressTick = 0;
    float m_shapeEditPressX = 0.0f;
    float m_shapeEditPressY = 0.0f;
    // 矢量层局部重画的暂存位图：按文档尺寸只分配一次，之后每帧只清脏区。
    paint::BitmapLayer m_vectorScratch;
    // 选区：当前掩码、轮廓缓存与边框显示开关。
    std::shared_ptr<paint::SelectionMask> m_selection;
    std::vector<paint::SelectionSpan> m_selectionOutlineH;
    std::vector<paint::SelectionSpan> m_selectionOutlineV;
    bool m_selectionShowOutline = true;
    // 走马灯相位与定时器状态：相位每推进一格，条纹沿 (+x, +y) 方向移动 1 个屏幕像素。
    int m_selectionAntsPhase = 0;
    bool m_selectionAntsRunning = false;
    // 进行中的选区拖拽：起点/当前点（文档坐标）、套索采样路径与合并方式。
    // 预览只画几何形状，松手时才生成掩码，拖动期间不必反复分配整幅缓冲。
    bool m_selectLasso = false;
    bool m_selectAdd = false;
    bool m_selectSubtract = false;
    float m_selectStartX = 0.0f;
    float m_selectStartY = 0.0f;
    float m_selectCurrentX = 0.0f;
    float m_selectCurrentY = 0.0f;
    std::vector<paint::SelectionPoint> m_selectPath;
    // 套索预览的屏幕坐标副本：每帧重填同一个缓冲，避免逐帧分配。
    std::vector<paint::SelectionPoint> m_selectScreenPath;
    std::shared_ptr<paint::SelectionMask> m_selectBase;

    // 图层剪贴板：只存一份深拷贝，跨文档粘贴时按左上角对齐裁切。
    LayerClipboard m_layerClipboard;

    // 上次退出时保存的窗口几何；超出当前显示器工作区时回退到默认尺寸。
    bool m_hasSavedGeometry = false;
    gfx::Rect m_savedWindowRect{};
    bool m_startMaximized = false;

    struct ProcessingStatus
    {
        std::wstring label;
        float progress = 0.0f;
        bool cancelRequested = false;
    };

    std::optional<core::TaskHandle> m_exportTask;
    std::optional<core::TaskHandle> m_processingTask;
    ProcessingStatus m_processingStatus;
    core::TaskSystem m_tasks;
};

} // namespace app
