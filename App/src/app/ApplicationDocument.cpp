#include "app/Application.h"

#include "app/ApplicationInternal.h"

#include "app/AppMetrics.h"
#include "app/DocumentFile.h"
#include "app/DocumentLifecycle.h"
#include "app/DocumentTransform.h"
#include "app/FilePicker.h"
#include "app/ImageExport.h"
#include "ui/ListPanel.h"
#include "ui/PropertiesPanel.h"
#include "app/StatusBarPanel.h"
#include "app/ToolGradient.h"
#include "ui/IconListPanel.h"
#include "app/ToolShape.h"
#include "app/ToolShapeEdit.h"
#include "core/Config.h"
#include "core/Log.h"
#include "core/Text.h"
#include "ui/Control.h"
#include "ui/ExtentAllocator.h"
#include "ui/LayoutMetrics.h"
#include "ui/ListView.h"
#include "ui/SectionStack.h"
#include "ui/TextEdit.h"
#include "ui/ValueScale.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <filesystem>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <new>
#include <stdexcept>
#include <vector>

namespace app
{

namespace
{
// 标签条里单个文档标签的最小宽度（96 DPI 逻辑像素）：
// 低于这个宽度标题只剩一两个字，改为横向滚动更可读。
constexpr float kDocumentTabMinWidth = 148.0f;
} // namespace

void Application::ShowAboutDialog()
{
    if (!m_windowHost->NativeWindow())
    {
        return;
    }
    CommitLayerRename();
    CloseColorPicker();

    const gfx::Rect windowBounds = m_windowHost->ClientBounds();
    m_appUi.popups.Open(&m_appUi.dialog, [&]
    {
        m_appUi.dialog.Open(L"关于",
                      {
                          std::format(L"StarLightGlaze {}", kAppVersion),
                          L"自绘 GUI 框架与绘图应用",
                          L"Copyright © 2026 StarLightGlaze",
                      },
                      {
                          { L"确定", static_cast<int>(Command::DialogConfirm), true },
                      },
                      m_uiHost.DpiScale(), m_uiHost.ThemeRef(), m_uiHost.Text(), windowBounds);
    });
    m_appUi.newDoc.open = false;
    ResetTooltip();
    Invalidate();
    SLG_LOG_INFO("dialog opened: about");
}

void Application::ShowSettingsDialog()
{
    if (!m_windowHost->NativeWindow())
    {
        return;
    }
    CommitLayerRename();
    CloseColorPicker();

    // 打开时把当前有效状态拷进快照，之后对话框里的修改只作用于快照。
    SettingsDialogState::Values values;
    values.showGrid = m_state.showGrid;
    values.gridSize = m_state.gridSize;
    values.showPixelGrid = m_state.showPixelGrid;
    values.pixelGridThreshold = m_state.pixelGridThreshold;
    values.canvasFollowPanel = m_canvasFollowPanel;
    values.darkTheme = m_appUi.themeKind == ui::ThemeKind::Dark;
    values.toolPanel = m_appUi.layoutCtrl.Visible(area::kToolPanel);
    values.propertiesPanel = m_appUi.layoutCtrl.Visible(area::kProperties);
    values.layersPanel = m_appUi.layoutCtrl.Visible(area::kSidePanel);
    values.historyPanel = m_appUi.layoutCtrl.Visible(area::kHistory);
    values.colorPanel = m_appUi.layoutCtrl.Visible(area::kColor);
    values.showNavigator = m_navigatorDocked ? m_appUi.layoutCtrl.Visible(area::kNavigator)
                                             : m_state.showNavigator;

    const gfx::Rect windowBounds = m_windowHost->ClientBounds();
    m_appUi.settings.Begin(values);
    const DialogSpec spec = SettingsDialogSpec();
    m_appUi.popups.Open(&m_appUi.dialog, [&]
    {
        m_appUi.dialog.Open(spec.title, spec.lines, spec.buttons, m_uiHost.DpiScale(),
                            m_uiHost.ThemeRef(), m_uiHost.Text(), windowBounds,
                            m_appUi.settings.Pages(), m_appUi.settings.page);
    });
    ResetTooltip();
    Invalidate();
    SLG_LOG_INFO("dialog opened: settings");
}

void Application::ApplySettingsDialog()
{
    // 输入框可能还停在未规范化的文本上，先收尾再读值。
    m_appUi.settings.Commit();
    const SettingsDialogState::Values& value = m_appUi.settings.value;

    const bool gridChanged = m_state.showGrid != value.showGrid;
    m_state.showGrid = value.showGrid;
    m_state.gridSize = m_appUi.settings.GridSize();
    m_state.showPixelGrid = value.showPixelGrid;
    m_state.pixelGridThreshold = m_appUi.settings.PixelGridThreshold();
    m_canvasFollowPanel = value.canvasFollowPanel;

    // 主题只换配色；持久化统一放到末尾一次完成。
    SetTheme(value.darkTheme ? ui::ThemeKind::Dark : ui::ThemeKind::Light, false);

    // 面板显隐走统一出口：变化时重建布局并写回工作区。
    SetPanelVisible(area::kToolPanel, value.toolPanel);
    SetPanelVisible(area::kProperties, value.propertiesPanel);
    SetPanelVisible(area::kSidePanel, value.layersPanel);
    SetPanelVisible(area::kHistory, value.historyPanel);
    SetPanelVisible(area::kColor, value.colorPanel);
    if (m_navigatorDocked)
    {
        SetPanelVisible(area::kNavigator, value.showNavigator);
    }
    else if (m_state.showNavigator != value.showNavigator)
    {
        // 浮出形态不在布局树里，直接改状态并收起可能残留的拖动。
        m_state.showNavigator = value.showNavigator;
        m_appUi.navigatorPanel->CancelPointer();
    }

    // 常规网格的显隐会影响画布布局，其余选项只影响绘制。
    if (gridChanged)
    {
        BuildLayout();
    }
    SaveWorkspace();
    Invalidate();
    SLG_LOG_INFO("settings applied: grid {} pixelGrid {} threshold {} follow {} dark {}",
                m_state.showGrid ? "on" : "off", m_state.showPixelGrid ? "on" : "off",
                m_state.pixelGridThreshold, m_canvasFollowPanel ? "on" : "off",
                value.darkTheme ? "on" : "off");
}

void Application::ResetDocumentLayers(int layerCount)
{
    // 图层表本身归 DocumentLifecycle；面板滚动与多选是界面状态，留在这里。
    app::ResetDefaultLayers(m_document, layerCount);
    m_state.layerSelection.Clear();
    m_appUi.layersPanel->Scroll().SetOffset(0.0f);
}

bool Application::CreateDocument(int width, int height, const gfx::Color& background,
                                 std::wstring name, int resolution, int resolutionUnit,
                                 const uint8_t* initialPixels, int layerCount,
                                 std::wstring* error)
{
    if (error != nullptr)
    {
        error->clear();
    }
    if (!m_windowHost->NativeWindow() || !m_uiHost.D3D().IsReady())
    {
        return false;
    }
    if (!ValidateDocumentSize(width, height))
    {
        if (error != nullptr)
        {
            *error = L"图像尺寸超出范围，请改用更小的尺寸";
        }
        SLG_LOG_ERROR("document size rejected: {}x{}", width, height);
        return false;
    }
    if (m_documentSessions.size() >= app::widget::kDocumentSlots)
    {
        if (error != nullptr)
        {
            *error = L"打开的文档数量已达上限";
        }
        SLG_LOG_WARN("document create rejected: open document limit reached");
        return false;
    }
    // 新文档的初始位图按整幅 RGBA8 预留：惰性分配意味着第一笔就会吃满这份内存，
    // 先按最坏情况判定，避免开到一半才发现内存不够。
    const std::size_t reserve = static_cast<std::size_t>(width) *
                                static_cast<std::size_t>(height) * 4u *
                                static_cast<std::size_t>(std::max(layerCount, 1));
    if (!DocumentBudgetAllows(reserve))
    {
        if (error != nullptr)
        {
            *error = L"文档内存已达上限，请先关闭部分文档";
        }
        SLG_LOG_WARN("document create rejected: memory budget ({} + {} > {} bytes)",
                    TotalDocumentPixelBytes(), reserve, m_documentMemoryBudget);
        return false;
    }

    DocumentSession session;
    session.document = Document(width, height);
    session.state = m_state;
    session.state.ClearTransientState();
    session.generation = m_nextDocumentGeneration++;
    session.contentRevision = 1;
    app::ResetDefaultLayers(session.document, layerCount);
    app::InitializeDocumentMetadata(session.document, background, std::move(name), resolution,
                                    resolutionUnit);
    if (initialPixels != nullptr)
    {
        auto pixels = std::make_shared<paint::BitmapLayer>();
        if (!pixels->Reset(width, height))
        {
            SLG_LOG_ERROR("document bitmap allocation failed: {}x{}", width, height);
            return false;
        }
        std::memcpy(pixels->WritablePixels(), initialPixels,
                    static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
        const int active = session.document.ActiveLayer();
        session.document.Layers()[static_cast<size_t>(active)].pixels = std::move(pixels);
    }

    if (!ActivateDocumentSession(std::move(session)))
    {
        return false;
    }
    ResetHistory();
    BuildLayout();
    Invalidate();
    SLG_LOG_INFO("document created: {} ({}x{}, {} {}, background {:.2f} {:.2f} {:.2f} {:.2f})",
                core::ToUtf8(m_document.Name()), width, height, resolution,
                resolutionUnit == 0 ? "ppi" : "ppcm", background.r, background.g,
                background.b, background.a);
    return true;
}

void Application::PrepareDocumentActivation()
{
    SettleDocumentEdits();
    if (ToolSessionActive(ToolSession::Stroke))
    {
        EndStroke();
    }
    if (Gradient().Busy())
    {
        EndGradient();
    }
    if (Shape().Busy())
    {
        EndShape();
    }
    if (ShapeEdit().Dragging())
    {
        EndShapeEdit();
    }
    if (ToolSessionActive(ToolSession::Selection))
    {
        EndSelectionDrag();
    }
    if (m_vectorErasing)
    {
        EndVectorErase();
    }
    ToolContext context(*this);
    for (auto& tool : m_tools)
    {
        if (tool != nullptr)
        {
            tool->Cancel(context);
        }
    }
    ClearToolSession();
    ClearShapeSelection();
    EndDragSession();
    m_appUi.panelInput.Cancel();
    DismissPopups();
    m_panning = false;
    m_penStrokeActive = false;
    m_penPointerId = 0;
    m_pickup = {};
    m_stabilizedX = 0.0f;
    m_stabilizedY = 0.0f;
    m_pointerX = 0.0f;
    m_pointerY = 0.0f;
    m_penTiltX = 0;
    m_penTiltY = 0;
    m_panOrigin = {};
    m_cursorInCanvas = false;
    m_appUi.layoutCtrl.SplitterSession().PointerLeave();
    m_canvasBounds = {};
    m_lastCanvasBounds = {};
    m_state.ClearTransientState();
    m_uiHost.Widgets().ClearTransient();
    if (m_windowHost->HasCapture())
    {
        m_windowHost->Capture(false);
    }
    DetachProcessingTask();
}

void Application::StoreActiveDocument()
{
    if (m_activeDocument < 0 ||
        m_activeDocument >= static_cast<int>(m_documentSessions.size()))
    {
        return;
    }
    DocumentSession& slot = m_documentSessions[static_cast<size_t>(m_activeDocument)];
    slot.document = std::move(m_document);
    slot.state = std::move(m_state);
    slot.history = std::move(m_historyCtrl);
    slot.view = std::move(m_view);
    slot.selection = std::move(m_selection);
    slot.selectionOutlineH = std::move(m_selectionOutlineH);
    slot.selectionOutlineV = std::move(m_selectionOutlineV);
    slot.selectionShowOutline = m_selectionShowOutline;
    slot.viewInitialized = m_viewInitialized;
    slot.viewAutoFit = m_viewAutoFit;
    slot.generation = m_documentGeneration;
    slot.contentRevision = m_contentRevision;
}

bool Application::LoadActiveDocument()
{
    DocumentSession& slot = m_documentSessions[static_cast<size_t>(m_activeDocument)];
    if (!RestoreEvictedPixels(slot))
    {
        return false;
    }
    m_document = std::move(slot.document);
    m_state = std::move(slot.state);
    m_historyCtrl = std::move(slot.history);
    m_view = std::move(slot.view);
    m_selection = std::move(slot.selection);
    m_selectionOutlineH = std::move(slot.selectionOutlineH);
    m_selectionOutlineV = std::move(slot.selectionOutlineV);
    m_selectionShowOutline = slot.selectionShowOutline;
    SyncSelectionAntsTimer();
    m_viewInitialized = slot.viewInitialized;
    m_viewAutoFit = slot.viewAutoFit;
    m_documentGeneration = slot.generation;
    m_contentRevision = slot.contentRevision;
    m_state.ClearTransientState();
    m_uiHost.Widgets().ClearTransient();
    m_historyCtrl.SetHandlers([this]() { return CaptureSnapshot(); },
                              [this](const EditorSnapshot& snapshot)
                              { RestoreSnapshot(snapshot); },
                              [this](const std::vector<PixelPatch>& patches, bool redo)
                              { ApplyPixelPatches(patches, redo); });
    if (m_historyCtrl.Size() == 0)
    {
        // 换出时历史被清空：以读回的像素作为新基线，避免出现没有起点的空栈。
        ResetHistory();
    }
    m_appUi.layersPanel->Scroll().SetOffset(0.0f);
    m_appUi.propertiesPanel->Scroll().SetOffset(0.0f);
    m_appUi.historyPanel->Scroll().SetOffset(0.0f);
    m_vectorScratch.Clear();
    DiscardDocumentCaches();
    ApplyBrushSettings();
    UpdateDocumentTitle();
    // 切换完成、活动下标已更新后再回收：刚存下的那份此刻才算"非活动"。
    EnforceDocumentMemoryBudget();
    BuildLayout();
    m_uiHost.Widgets().SetFocused(LayerWidget(m_document.ActiveLayer()));
    Invalidate();
    return true;
}

bool Application::ActivateDocumentSession(DocumentSession&& session)
{
    if (m_documentSessions.size() >= app::widget::kDocumentSlots)
    {
        return false;
    }
    PrepareDocumentActivation();
    StoreActiveDocument();
    const int index = static_cast<int>(m_documentSessions.size());
    m_documentSessions.push_back(std::move(session));
    m_activeDocument = index;
    return LoadActiveDocument();
}

bool Application::ActivateDocument(int index)
{
    if (index < 0 || index >= static_cast<int>(m_documentSessions.size()))
    {
        return false;
    }
    if (index == m_activeDocument)
    {
        return true;
    }
    const int previous = m_activeDocument;
    PrepareDocumentActivation();
    StoreActiveDocument();
    m_activeDocument = index;
    if (!LoadActiveDocument())
    {
        m_activeDocument = previous;
        LoadActiveDocument();
        ShowFileError(L"无法读回文档像素，已保留当前标签");
        return false;
    }
    SLG_LOG_INFO("document activated: {}", core::ToUtf8(m_document.Name()));
    return true;
}

void Application::DiscardDocumentCaches()
{
    DiscardLayerTextures();
    m_layerThumbnails.clear();
    m_layerThumbnailRevision.clear();
    m_layerThumbnailCache.clear();
    m_lastThumbnailCellCount = 0;
    m_compositeImage = {};
    InvalidateComposite();
    m_compositeConfiguration = 0;
    m_compositeRender = false;
}

const Document& Application::DocumentAt(int index) const
{
    if (index == m_activeDocument)
    {
        return m_document;
    }
    return m_documentSessions[static_cast<size_t>(index)].document;
}

bool Application::HasDirtyDocuments() const
{
    for (int index = 0; index < static_cast<int>(m_documentSessions.size()); ++index)
    {
        if (DocumentAt(index).IsDirty())
        {
            return true;
        }
    }
    return false;
}

std::size_t Application::TotalDocumentPixelBytes() const
{
    // 活动文档在 m_document 里，其余在槽位里（活动的那个槽位被 move 空了），
    // 两边相加不会重复计数。
    std::size_t bytes = app::DocumentPixelBytes(m_document);
    for (const DocumentSession& session : m_documentSessions)
    {
        bytes += app::DocumentPixelBytes(session.document);
    }
    return bytes;
}

bool Application::DocumentBudgetAllows(std::size_t reserve) const
{
    const std::size_t usage = TotalDocumentPixelBytes();
    return reserve <= m_documentMemoryBudget && usage <= m_documentMemoryBudget - reserve;
}

void Application::EnforceDocumentMemoryBudget()
{
    if (TotalDocumentPixelBytes() <= m_documentMemoryBudget)
    {
        return;
    }
    // 只换出"干净且没有撤销记录"的文档：历史快照按指针持有图层像素缓冲，
    // 有步骤就释放不掉；脏文档的改动只在内存里，换出前必须先存盘。
    // 换出的是像素，层结构、形状与文字参数留在内存，切回时只需读回位图。
    for (int index = 0; index < static_cast<int>(m_documentSessions.size()); ++index)
    {
        if (TotalDocumentPixelBytes() <= m_documentMemoryBudget)
        {
            break;
        }
        if (index == m_activeDocument)
        {
            continue;
        }
        DocumentSession& slot = m_documentSessions[static_cast<size_t>(index)];
        if (!slot.evictedCachePath.empty() || slot.document.IsDirty() || slot.history.CanUndo() ||
            slot.history.CanRedo())
        {
            continue;
        }
        const std::size_t bytes = app::DocumentPixelBytes(slot.document);
        if (bytes == 0)
        {
            continue;
        }
        const std::wstring path = DocumentIO::PixelCachePath(slot.generation);
        std::wstring error;
        if (!DocumentIO::SavePixelCache(path, slot.document, error))
        {
            SLG_LOG_WARN("document pixels evict failed: {} ({})",
                        core::ToUtf8(slot.document.Name()), core::ToUtf8(error));
            continue;
        }
        for (LayerItem& layer : slot.document.Layers())
        {
            layer.pixels.reset();
        }
        // 历史里的基线快照按指针引用同一批像素，只有把栈也清掉才算真正释放；
        // 换出前提已保证没有可撤销步骤，切回时会以读回的像素重建基线。
        slot.history = HistoryController{};
        slot.evictedCachePath = path;
        SLG_LOG_INFO("document pixels evicted: {} ({} bytes)",
                    core::ToUtf8(slot.document.Name()), bytes);
    }
}

bool Application::RestoreEvictedPixels(DocumentSession& session)
{
    if (session.evictedCachePath.empty())
    {
        return true;
    }
    std::wstring error;
    if (!DocumentIO::LoadPixelCache(session.evictedCachePath, session.document, error))
    {
        SLG_LOG_ERROR("document pixels restore failed: {} ({})",
                     core::ToUtf8(session.document.Name()), core::ToUtf8(error));
        return false;
    }
    DocumentIO::DeletePixelCache(session.evictedCachePath);
    session.evictedCachePath.clear();
    SLG_LOG_INFO("document pixels restored: {}", core::ToUtf8(session.document.Name()));
    return true;
}

int Application::FindDocumentByPath(const std::wstring& path) const
{
    for (int index = 0; index < static_cast<int>(m_documentSessions.size()); ++index)
    {
        const std::wstring& opened = DocumentAt(index).Path();
        if (!opened.empty() &&
            CompareStringOrdinal(opened.c_str(), static_cast<int>(opened.size()), path.c_str(),
                                 static_cast<int>(path.size()), TRUE) == CSTR_EQUAL)
        {
            return index;
        }
    }
    return -1;
}

bool Application::CloseActiveDocument()
{
    if (m_documentSessions.size() <= 1)
    {
        return false;
    }
    const int next = m_activeDocument + 1 < static_cast<int>(m_documentSessions.size())
                         ? m_activeDocument + 1
                         : m_activeDocument - 1;
    if (!RestoreEvictedPixels(m_documentSessions[static_cast<size_t>(next)]))
    {
        ShowFileError(L"无法读回下一个文档的像素，标签未关闭");
        return false;
    }
    const std::wstring closedName = m_document.Name();
    PrepareDocumentActivation();
    DocumentIO::DeletePixelCache(
        m_documentSessions[static_cast<size_t>(m_activeDocument)].evictedCachePath);
    m_documentSessions.erase(m_documentSessions.begin() + m_activeDocument);
    m_activeDocument = std::min(m_activeDocument,
                                static_cast<int>(m_documentSessions.size()) - 1);
    LoadActiveDocument();
    if (!HasDirtyDocuments())
    {
        DiscardRecoveryFile();
    }
    else
    {
        WriteRecoveryFile();
    }
    SLG_LOG_INFO("document closed: {}", core::ToUtf8(closedName));
    return true;
}

void Application::RequestCloseDocument(int index)
{
    if (index < 0 || index >= static_cast<int>(m_documentSessions.size()) ||
        !ActivateDocument(index))
    {
        return;
    }
    SettleDocumentEdits();
    if (!ConfirmDiscardChanges(PendingDocumentAction::CloseDocument, {}))
    {
        return;
    }
    if (m_documentSessions.size() <= 1)
    {
        // 关闭最后一个文档不退出程序：清空会话，回到空白工作区。
        EnterEmptyWorkspace();
        return;
    }
    CloseActiveDocument();
}

void Application::EnterEmptyWorkspace()
{
    if (m_documentSessions.empty())
    {
        return;
    }
    PrepareDocumentActivation();
    for (const DocumentSession& session : m_documentSessions)
    {
        DocumentIO::DeletePixelCache(session.evictedCachePath);
    }
    m_documentSessions.clear();
    m_activeDocument = 0;
    m_closeDiscardedGenerations.clear();
    // 暂存文档换成干净的默认文档：编辑路径仍有一份合法尺寸与图层，
    // 但不再持有刚关闭文档的像素，避免白占内存预算。
    m_document = Document(kDocumentWidth, kDocumentHeight);
    m_document.SetName(app::kUntitledDocumentName);
    app::ResetDefaultLayers(m_document, app::kInitialLayerCount);
    m_historyCtrl.Reset();
    m_state.ClearTransientState();
    m_state.layerSelection.Clear();
    m_selection.reset();
    m_selectionOutlineH.clear();
    m_selectionOutlineV.clear();
    SyncSelectionAntsTimer();
    m_view = {};
    m_viewInitialized = false;
    m_viewAutoFit = true;
    m_vectorScratch.Clear();
    m_documentGeneration = m_nextDocumentGeneration++;
    m_contentRevision = 0;
    DiscardDocumentCaches();
    DiscardRecoveryFile();
    UpdateDocumentTitle();
    UpdateRuntimeText();
    m_appUi.documentTabs.SetItems({});
    BuildLayout();
    Invalidate();
    SLG_LOG_INFO("all documents closed: empty workspace");
}

void Application::CloseOtherDocuments()
{
    if (m_documentSessions.size() <= 1)
    {
        return;
    }
    SettleDocumentEdits();
    // 用 generation 记住"要保留哪一份"：逐个关闭会让下标漂移，
    // 而 generation 在整个会话生命周期内唯一。
    m_closeBatchPending = true;
    m_closeBatchKeepGeneration =
        m_documentSessions[static_cast<size_t>(m_activeDocument)].generation;
    CloseRemainingDocuments();
}

void Application::CloseAllDocuments()
{
    if (m_documentSessions.empty())
    {
        return;
    }
    SettleDocumentEdits();
    // 有未保存改动时会弹确认框打断循环：记下批量关闭状态，
    // 用户给出答复后由 ExecuteDocumentAction 接着关剩下的标签。
    m_closeBatchPending = true;
    m_closeBatchKeepGeneration = 0;
    CloseRemainingDocuments();
}

void Application::CloseRemainingDocuments()
{
    while (!m_documentSessions.empty())
    {
        const bool keepOne = m_closeBatchKeepGeneration != 0;
        if (keepOne)
        {
            // "关闭其他"：保留的那份不能被确认/关闭，先切到要关的标签。
            if (m_documentSessions.size() <= 1)
            {
                break;
            }
            SettleDocumentEdits();
            if (m_documentSessions[static_cast<size_t>(m_activeDocument)].generation ==
                m_closeBatchKeepGeneration)
            {
                int other = -1;
                for (int index = 0; index < static_cast<int>(m_documentSessions.size());
                     ++index)
                {
                    if (m_documentSessions[static_cast<size_t>(index)].generation !=
                        m_closeBatchKeepGeneration)
                    {
                        other = index;
                        break;
                    }
                }
                if (other < 0 || !ActivateDocument(other))
                {
                    break;
                }
            }
        }
        else
        {
            SettleDocumentEdits();
        }
        if (!ConfirmDiscardChanges(PendingDocumentAction::CloseDocument, {}))
        {
            // 确认框接管：用户决定后继续；取消时由 CancelCloseBatch 收尾。
            return;
        }
        if (!keepOne && m_documentSessions.size() <= 1)
        {
            EnterEmptyWorkspace();
            break;
        }
        if (!CloseActiveDocument())
        {
            // 读回下一个文档失败：保留现状，停止批量关闭。
            break;
        }
    }

    // 批量关闭收尾：把保留的文档切回前台。
    if (m_closeBatchKeepGeneration != 0)
    {
        const int keep = IndexOfDocument(m_closeBatchKeepGeneration);
        if (keep >= 0 && keep != m_activeDocument)
        {
            ActivateDocument(keep);
        }
    }
    m_closeBatchPending = false;
    m_closeBatchKeepGeneration = 0;
}

void Application::CancelCloseBatch()
{
    if (!m_closeBatchPending)
    {
        return;
    }
    const uint64_t keep = m_closeBatchKeepGeneration;
    m_closeBatchPending = false;
    m_closeBatchKeepGeneration = 0;
    if (keep != 0)
    {
        const int index = IndexOfDocument(keep);
        if (index >= 0)
        {
            ActivateDocument(index);
        }
    }
}

int Application::IndexOfDocument(uint64_t generation) const
{
    for (int index = 0; index < static_cast<int>(m_documentSessions.size()); ++index)
    {
        if (m_documentSessions[static_cast<size_t>(index)].generation == generation)
        {
            return index;
        }
    }
    return -1;
}

void Application::CycleDocument(int direction)
{
    const int count = static_cast<int>(m_documentSessions.size());
    if (count <= 1)
    {
        return;
    }
    ActivateDocument((m_activeDocument + direction + count) % count);
}

void Application::SyncDocumentTabs()
{
    if (m_appUi.root == nullptr || !m_uiHost.Text().IsReady())
    {
        return;
    }
    const ui::Area* header = m_appUi.root->FindKey(area::kHeader);
    if (header == nullptr)
    {
        return;
    }
    const ui::layout::HeaderBands bands =
        ui::layout::HeaderBandsFor(header->Bounds(), m_uiHost.DpiScale(), m_uiHost.ThemeRef().padding * m_uiHost.DpiScale());
    std::vector<ui::TabItem> items;
    items.reserve(m_documentSessions.size());
    for (int index = 0; index < static_cast<int>(m_documentSessions.size()); ++index)
    {
        const Document& document = DocumentAt(index);
        const std::wstring prefix = document.IsDirty() ? L"* " : L"";
        items.push_back({ prefix + document.Name(), true, true });
    }
    m_appUi.documentTabs.SetItems(std::move(items));
    if (!m_documentSessions.empty())
    {
        m_appUi.documentTabs.SetSelected(m_activeDocument);
    }
    m_appUi.documentTabs.SetMinTabWidth(kDocumentTabMinWidth);
    m_appUi.documentTabs.Layout(bands.titleText, m_uiHost.DpiScale());
}

void Application::ResetDocumentSessionsForSmoke()
{
    PrepareDocumentActivation();
    if (m_appUi.dialog.IsOpen())
    {
        CloseDialog();
    }
    // 换出缓存只服务本次进程：会话被整体替换时把对应文件一并清掉。
    for (const DocumentSession& session : m_documentSessions)
    {
        DocumentIO::DeletePixelCache(session.evictedCachePath);
    }
    m_documentSessions.clear();
    m_documentSessions.emplace_back();
    m_activeDocument = 0;
    m_documentGeneration = 1;
    m_nextDocumentGeneration = 2;
    m_contentRevision = 0;
    m_closeDiscardedGenerations.clear();
    m_document = Document(kDocumentWidth, kDocumentHeight);
    m_document.SetName(app::kUntitledDocumentName);
    app::ResetDefaultLayers(m_document, app::kInitialLayerCount);
    m_state = EditorState{};
    m_historyCtrl.Reset();
    m_view = {};
    m_viewInitialized = false;
    m_viewAutoFit = true;
    m_selection.reset();
    m_selectionOutlineH.clear();
    m_selectionOutlineV.clear();
    m_selectionShowOutline = true;
    SyncSelectionAntsTimer();
    m_vectorScratch.Clear();
    m_pickup = {};
    m_penPointerId = 0;
    m_appUi.layoutCtrl.SplitterSession().PointerLeave();
    m_lastCanvasBounds = {};
    m_appUi.documentTabs.SetItems({});
    DiscardDocumentCaches();
    ApplyBrushSettings();
    UpdateDocumentTitle();
    BuildLayout();
    Invalidate();
}

bool Application::TransformDocument(int width, int height, DocumentTransform transform,
                                    paint::CanvasAnchor anchor, int cropLeft, int cropTop,
                                    std::wstring historyLabel)
{
    if (!m_windowHost->NativeWindow() || m_processingTask)
    {
        return false;
    }
    if (!ValidateDocumentSize(width, height))
    {
        SLG_LOG_ERROR("document transform rejected: {}x{}", width, height);
        return false;
    }
    // 未提交的文字编辑先落定：变换会重建像素，编辑框不能再继续改旧内容。
    if (m_appUi.textEditLayer >= 0)
    {
        CommitTextEdit();
    }
    if (DocumentEditInProgress())
    {
        return false;
    }

    DocumentTaskStamp stamp;
    DocumentTransformSnapshot snapshot;
    std::wstring error;
    try
    {
        CaptureDocumentTaskStamp(m_document, m_documentGeneration, m_contentRevision, m_selection,
                                 stamp);
        if (!CaptureDocumentTransform(m_document, width, height, transform, anchor, snapshot,
                                      error, cropLeft, cropTop))
        {
            SLG_LOG_WARN("document transform capture rejected: {}", core::ToUtf8(error));
            return false;
        }
    }
    catch (const std::bad_alloc&)
    {
        SLG_LOG_WARN("document transform capture rejected: out of memory");
        return false;
    }

    auto result = std::make_shared<DocumentTransformResult>();
    core::TaskHandle handle = SubmitTask(
        [snapshot, result](const core::CancellationToken& token,
                           const core::TaskProgressCallback& progress)
        {
            if (!ComputeDocumentTransform(snapshot, token, *result, progress))
            {
                throw std::runtime_error(core::ToUtf8(result->error));
            }
        },
        [this, stamp, result, historyLabel = std::move(historyLabel)](
            const core::TaskCompletion& completion)
        {
            if (!FinishProcessingTask(completion.handle))
            {
                return;
            }
            CompleteDocumentTransformTask(stamp, *result, completion, historyLabel);
        });
    if (!handle.IsValid())
    {
        return false;
    }
    BeginProcessingTask(L"图像变换", std::move(handle));
    return true;
}

void Application::CompleteDocumentTransformTask(const DocumentTaskStamp& stamp,
                                                const DocumentTransformResult& result,
                                                const core::TaskCompletion& completion,
                                                const std::wstring& historyLabel)
{
    if (completion.status == core::TaskStatus::Canceled)
    {
        SLG_LOG_INFO("document transform canceled");
        return;
    }
    if (completion.status == core::TaskStatus::Failed)
    {
        std::wstring message = result.error.empty() ? L"图像变换失败" : result.error;
        SLG_LOG_ERROR("document transform failed: {}", core::ToUtf8(message));
        ShowFileError(message);
        return;
    }
    if (completion.status != core::TaskStatus::Succeeded)
    {
        return;
    }
    if (DocumentEditInProgress() ||
        !IsDocumentTaskStampCurrent(m_document, m_documentGeneration, m_contentRevision,
                                    m_selection, stamp))
    {
        SLG_LOG_INFO("document transform result discarded: document changed");
        ShowFileError(L"文档已在图像变换处理期间修改，结果未应用");
        return;
    }
    if (!CommitDocumentTransform(m_document, result))
    {
        SLG_LOG_ERROR("document transform commit rejected");
        ShowFileError(L"图像变换结果无法应用到当前文档");
        return;
    }
    FinishDocumentTransform(stamp.width, stamp.height, historyLabel);
    SLG_LOG_INFO("document transform committed: {}x{} -> {}x{}", stamp.width, stamp.height,
                m_document.Width(), m_document.Height());
}

void Application::FinishDocumentTransform(int oldWidth, int oldHeight,
                                           const std::wstring& historyLabel)
{
    // 变换会改尺寸或翻转坐标，旧选区不再对应任何内容，一并清掉。
    m_selection.reset();
    RefreshSelectionOutline();
    SyncSelectionAntsTimer();
    // 纹理、缩略图与整幅合成都是按旧尺寸/旧像素缓存的，整批作废。
    DiscardLayerTextures();
    m_layerThumbnailRevision.clear();
    m_layerThumbnailCache.clear();
    InvalidateComposite();
    if (m_document.Width() != oldWidth || m_document.Height() != oldHeight)
    {
        m_viewInitialized = false;
        m_viewAutoFit = true;
    }
    RecordHistory(historyLabel);
    BuildLayout();
    Invalidate();
}

bool Application::ResizeDocumentImage(int width, int height, std::wstring& error)
{
    if (!ValidateDocumentSize(width, height, &error))
    {
        return false;
    }
    if (DocumentSizeUnchanged(width, height))
    {
        return true;
    }
    if (!TransformDocument(width, height, DocumentTransform::Resample))
    {
        error = L"无法启动图像大小调整任务";
        return false;
    }
    return true;
}

bool Application::ResizeDocumentCanvas(int width, int height, paint::CanvasAnchor anchor,
                                       std::wstring& error)
{
    if (!ValidateDocumentSize(width, height, &error))
    {
        return false;
    }
    if (DocumentSizeUnchanged(width, height))
    {
        return true;
    }
    if (!TransformDocument(width, height, DocumentTransform::Canvas, anchor))
    {
        error = L"无法启动画布大小调整任务";
        return false;
    }
    return true;
}

bool Application::DocumentSizeUnchanged(int width, int height) const
{
    return width == m_document.Width() && height == m_document.Height();
}

bool Application::RotateDocument(bool clockwise)
{
    // 旋转 90° 后宽高互换。
    return TransformDocument(m_document.Height(), m_document.Width(),
                             clockwise ? DocumentTransform::RotateClockwise
                                       : DocumentTransform::RotateCounterClockwise);
}

bool Application::RotateDocument180()
{
    return TransformDocument(m_document.Width(), m_document.Height(), DocumentTransform::Rotate180);
}

bool Application::FlipDocument(bool horizontal)
{
    return TransformDocument(m_document.Width(), m_document.Height(),
                             horizontal ? DocumentTransform::FlipHorizontal
                                        : DocumentTransform::FlipVertical);
}

void Application::CropDocumentToSelection()
{
    const paint::SelectionMask* selection = CurrentSelection();
    if (selection == nullptr)
    {
        return;
    }
    const gfx::Rect& bounds = selection->Bounds();
    const int left = static_cast<int>(std::floor(bounds.left));
    const int top = static_cast<int>(std::floor(bounds.top));
    const int width = static_cast<int>(std::ceil(bounds.right)) - left;
    const int height = static_cast<int>(std::ceil(bounds.bottom)) - top;
    if (width <= 0 || height <= 0)
    {
        return;
    }
    // 选区覆盖整幅文档时没有可裁的部分，避免白记一步历史。
    if (left == 0 && top == 0 && width == m_document.Width() &&
        height == m_document.Height())
    {
        SLG_LOG_INFO("crop skipped: selection covers whole document");
        return;
    }
    if (!TransformDocument(width, height, DocumentTransform::Crop,
                           paint::CanvasAnchor::TopLeft, left, top, L"裁剪到选区"))
    {
        ShowFileError(L"无法启动裁剪任务");
    }
}

bool Application::DocumentContentBounds(int& left, int& top, int& width, int& height) const
{
    const int documentWidth = m_document.Width();
    const int documentHeight = m_document.Height();
    left = documentWidth;
    top = documentHeight;
    int right = 0;
    int bottom = 0;

    const auto& layers = m_document.Layers();
    const int count = static_cast<int>(layers.size());
    for (int index = 0; index < count; ++index)
    {
        const LayerItem& layer = layers[static_cast<size_t>(index)];
        if (layer.group || layer.pixels == nullptr || !LayerEffectivelyVisible(index))
        {
            continue;
        }
        const paint::BitmapLayer& pixels = *layer.pixels;
        const uint8_t* base = pixels.Pixels();
        if (base == nullptr)
        {
            continue;
        }
        const int layerWidth = std::min(pixels.Width(), documentWidth);
        const int layerHeight = std::min(pixels.Height(), documentHeight);
        for (int y = 0; y < layerHeight; ++y)
        {
            const uint8_t* row = base + static_cast<size_t>(y) * pixels.RowPitch();
            const auto alphaAt = [row](int x)
            { return row[static_cast<size_t>(x) * 4 + 3]; };
            int first = 0;
            while (first < layerWidth && alphaAt(first) == 0)
            {
                ++first;
            }
            if (first >= layerWidth)
            {
                continue;
            }
            int last = layerWidth - 1;
            while (last > first && alphaAt(last) == 0)
            {
                --last;
            }
            left = std::min(left, first);
            top = std::min(top, y);
            right = std::max(right, last + 1);
            bottom = std::max(bottom, y + 1);
        }
    }

    width = right - left;
    height = bottom - top;
    return right > left && bottom > top;
}

void Application::CropDocumentToContent()
{
    int left = 0;
    int top = 0;
    int width = 0;
    int height = 0;
    if (!DocumentContentBounds(left, top, width, height))
    {
        SLG_LOG_INFO("crop to content skipped: document is empty");
        return;
    }
    // 内容已经铺满画布时没有可裁的部分，避免白记一步历史。
    if (left == 0 && top == 0 && width == m_document.Width() &&
        height == m_document.Height())
    {
        SLG_LOG_INFO("crop to content skipped: content covers whole document");
        return;
    }
    if (!TransformDocument(width, height, DocumentTransform::Crop,
                           paint::CanvasAnchor::TopLeft, left, top, L"裁剪到内容边界"))
    {
        ShowFileError(L"无法启动裁剪任务");
    }
}

void Application::ShowImageSizeDialog()
{
    if (!m_windowHost->NativeWindow() || m_processingTask)
    {
        return;
    }
    CommitLayerRename();
    CloseColorPicker();

    const gfx::Rect windowBounds = m_windowHost->ClientBounds();

    m_appUi.imageSize.Begin(m_document.Width(), m_document.Height());

    m_appUi.popups.Open(&m_appUi.dialog, [&]
    {
        m_appUi.dialog.Open(L"图像大小", { L"重采样整幅文档，各图层的内容与相对位置保持不变。" },
                      {
                          { L"取消", static_cast<int>(Command::DialogCancel), false },
                          { L"确定", static_cast<int>(Command::DialogConfirm), true },
                      },
                      m_uiHost.DpiScale(), m_uiHost.ThemeRef(), m_uiHost.Text(), windowBounds,
                      {
                          { L"宽度", &m_appUi.imageSize.width.Edit(), true },
                          { L"高度", &m_appUi.imageSize.height.Edit(), true },
                          { L"保持比例", nullptr, false, {}, { L"是", L"否" },
                            &m_appUi.imageSize.aspect },
                          { L"当前尺寸", nullptr, false, {} },
                      });
    });
    m_appUi.imageSize.open = true;
    UpdateImageSizeSummary();
    m_appUi.dialog.FocusField(kImageSizeRowWidth);
    m_appUi.imageSize.width.Edit().SelectAll();
    ResetTooltip();
    Invalidate();
    SLG_LOG_INFO("dialog opened: image size");
}

void Application::ShowCanvasSizeDialog()
{
    if (!m_windowHost->NativeWindow() || m_processingTask)
    {
        return;
    }
    CommitLayerRename();
    CloseColorPicker();

    const gfx::Rect windowBounds = m_windowHost->ClientBounds();

    m_appUi.canvasSize.Begin(m_document.Width(), m_document.Height());

    m_appUi.popups.Open(&m_appUi.dialog, [&]
    {
        m_appUi.dialog.Open(L"画布大小", { L"改变画布范围，图层内容保持原有像素大小。" },
                      {
                          { L"取消", static_cast<int>(Command::DialogCancel), false },
                          { L"确定", static_cast<int>(Command::DialogConfirm), true },
                      },
                      m_uiHost.DpiScale(), m_uiHost.ThemeRef(), m_uiHost.Text(), windowBounds,
                      {
                          { L"宽度", &m_appUi.canvasSize.width.Edit(), true },
                          { L"高度", &m_appUi.canvasSize.height.Edit(), true },
                          { L"定位", nullptr, false, {},
                            { L"左上", L"上中", L"右上", L"左中", L"居中", L"右中", L"左下",
                              L"下中", L"右下" },
                            &m_appUi.canvasSize.anchor },
                          { L"当前尺寸", nullptr, false, {} },
                      });
    });
    m_appUi.canvasSize.open = true;
    UpdateCanvasSizeSummary();
    m_appUi.dialog.FocusField(kCanvasSizeRowWidth);
    m_appUi.canvasSize.width.Edit().SelectAll();
    ResetTooltip();
    Invalidate();
    SLG_LOG_INFO("dialog opened: canvas size");
}

void Application::ShowBackgroundColorDialog()
{
    if (!m_windowHost->NativeWindow() || m_processingTask)
    {
        return;
    }
    CommitLayerRename();
    CloseColorPicker();

    const gfx::Rect windowBounds = m_windowHost->ClientBounds();

    m_appUi.background.Begin(m_document.Background(), m_state.brushColor);

    m_appUi.popups.Open(&m_appUi.dialog, [&]
    {
        m_appUi.dialog.Open(L"背景色", { L"修改整幅图像的背景色，透明区域在导出时保留 alpha。" },
                      {
                          { L"取消", static_cast<int>(Command::DialogCancel), false },
                          { L"确定", static_cast<int>(Command::DialogConfirm), true },
                      },
                      m_uiHost.DpiScale(), m_uiHost.ThemeRef(), m_uiHost.Text(), windowBounds,
                      m_appUi.background.Fields());
    });
    m_appUi.background.open = true;
    m_appUi.dialog.FocusField(kBackgroundRowColor);
    ResetTooltip();
    Invalidate();
    SLG_LOG_INFO("dialog opened: background color");
}

void Application::UpdateImageSizeSummary()
{
    m_appUi.imageSize.UpdateSummary(m_appUi.dialog, static_cast<size_t>(kImageSizeRowCurrent),
                              m_document.Width(), m_document.Height());
}

void Application::UpdateCanvasSizeSummary()
{
    m_appUi.canvasSize.UpdateSummary(m_appUi.dialog, static_cast<size_t>(kCanvasSizeRowCurrent),
                               m_document.Width(), m_document.Height());
}

void Application::SyncImageSizeAspect(int sourceRow)
{
    m_appUi.imageSize.SyncAspect(sourceRow, kImageSizeRowWidth);
}

bool Application::ApplyImageSizeDialog()
{
    if (!m_appUi.imageSize.open)
    {
        return false;
    }
    m_appUi.imageSize.error.clear();
    std::wstring error;
    const ImageSizeDialogState::Request request = m_appUi.imageSize.ReadRequest();
    if (!ResizeDocumentImage(request.width, request.height, error))
    {
        return ReportSizeDialogFailure(m_appUi.imageSize.error, std::move(error), L"image size",
                                       &Application::UpdateImageSizeSummary);
    }
    return true;
}

bool Application::ApplyCanvasSizeDialog()
{
    if (!m_appUi.canvasSize.open)
    {
        return false;
    }
    m_appUi.canvasSize.error.clear();
    std::wstring error;
    const CanvasSizeDialogState::Request request = m_appUi.canvasSize.ReadRequest();
    if (!ResizeDocumentCanvas(request.width, request.height, request.anchor, error))
    {
        return ReportSizeDialogFailure(m_appUi.canvasSize.error, std::move(error), L"canvas size",
                                       &Application::UpdateCanvasSizeSummary);
    }
    return true;
}

bool Application::ApplyBackgroundColorDialog()
{
    if (!m_appUi.background.open)
    {
        return false;
    }
    const gfx::Color color = m_appUi.background.SwatchColor();
    const gfx::Color& current = m_document.Background();
    if (color.r != current.r || color.g != current.g || color.b != current.b ||
        color.a != current.a)
    {
        m_document.SetBackground(color);
        // 背景随文档保存，也属于文档内容：记一步历史，Ctrl+Z 能回到旧底色。
        RecordHistory(L"背景色");
    }
    Invalidate();
    return true;
}

bool Application::ReportSizeDialogFailure(std::wstring& slot, std::wstring message,
                                          const wchar_t* logLabel,
                                          void (Application::*refreshSummary)())
{
    slot = std::move(message);
    (this->*refreshSummary)();
    SLG_LOG_WARN("{} rejected: {}", core::ToUtf8(logLabel), core::ToUtf8(slot));
    Invalidate();
    return false;
}

void Application::UpdateDocumentTitle()
{
    if (!HasDocument())
    {
        // 空白工作区：标题回到应用名，不显示暂存文档的名字。
        m_windowTitle = app::kWindowTitle;
        if (m_windowHost->NativeWindow())
        {
            m_windowHost->SetTitle(m_windowTitle);
        }
        SyncDocumentTabs();
        return;
    }
    m_windowTitle = std::format(L"{}{} - {}", m_document.IsDirty() ? L"* " : L"",
                                m_document.Name(), std::wstring(app::kWindowTitle));
    if (m_windowHost->NativeWindow())
    {
        m_windowHost->SetTitle(m_windowTitle);
    }
    SyncDocumentTabs();
}

void Application::MarkDocumentDirty()
{
    ++m_contentRevision;
    if (m_document.IsDirty())
    {
        return;
    }
    m_document.MarkDirty();
    UpdateDocumentTitle();
}

void Application::ShowFileError(std::wstring_view message)
{
    SLG_LOG_ERROR("image file error: {}", core::ToUtf8(std::wstring(message)));
    if (!message.empty())
    {
        m_windowHost->ShowMessage(message, L"StarLightGlaze");
    }
}

void Application::LoadRecentFiles()
{
    m_docIO.LoadRecent();
}

void Application::SaveRecentFiles() const
{
    m_docIO.SaveRecent();
}

void Application::RecordRecentFile(std::wstring_view path)
{
    m_docIO.RecordRecent(path);
    SaveRecentFiles();
}

void Application::RemoveRecentFile(std::wstring_view path)
{
    if (std::find(m_docIO.RecentFiles().begin(), m_docIO.RecentFiles().end(),
                  std::wstring(path)) == m_docIO.RecentFiles().end())
    {
        return;
    }
    m_docIO.RemoveRecent(path);
    SaveRecentFiles();
}

void Application::OpenRecentFile(std::wstring path)
{
    if (path.empty())
    {
        return;
    }
    // 路径自持：错误提示可能弹出系统对话框，期间外部缓冲随时可能失效。
    if (!std::filesystem::exists(std::filesystem::path(path)))
    {
        RemoveRecentFile(path);
        SLG_LOG_WARN("recent file missing: {}", core::ToUtf8(path));
        ShowFileError(L"最近使用的文件已不存在，已从列表移除：\n" + path);
        return;
    }

    std::wstring error;
    if (!OpenDocumentPath(path, error))
    {
        ShowFileError(L"无法打开文件：\n" + path + L"\n" + error);
        return;
    }
    RecordRecentFile(path);
}

std::vector<ui::MenuEntry> Application::BuildRecentFileEntries() const
{
    const std::vector<std::wstring>& recent = m_docIO.RecentFiles();
    std::vector<ui::MenuEntry> entries;
    if (recent.empty())
    {
        entries.push_back(MenuItem(L"（无最近文件）", L"", Command::None, false));
        return entries;
    }
    for (std::size_t i = 0; i < recent.size(); ++i)
    {
        const std::filesystem::path file(recent[i]);
        std::wstring label = file.filename().wstring();
        for (std::size_t j = 0; j < recent.size(); ++j)
        {
            if (i != j && std::filesystem::path(recent[j]).filename() == file.filename())
            {
                const std::wstring parent = file.parent_path().filename().wstring();
                if (!parent.empty())
                {
                    label += L" (" + parent + L")";
                }
                break;
            }
        }
        entries.push_back(
            MenuItem(label, L"", Command::OpenRecent, true, false, 0, recent[i]));
    }
    return entries;
}

bool Application::LoadImageFile(const std::wstring& path, std::wstring& error)
{
    paint::ImageData image;
    const paint::ImageCodec* codec = nullptr;
    if (!DocumentIO::DecodeImage(path, image, codec, error))
    {
        return false;
    }

    const std::wstring name = std::filesystem::path(path).stem().wstring();
    // 打开的图像落在唯一可编辑图层，背景设为透明：擦除露出棋盘格，导出保留 alpha。
    if (!CreateDocument(image.width, image.height, { 0.0f, 0.0f, 0.0f, 0.0f }, name, 300,
                        0, image.pixels.data(), app::kInitialLayerCount, &error))
    {
        return false;
    }
    app::BindDocumentSource(m_document, path, codec->Info().id, false);
    UpdateDocumentTitle();
    SLG_LOG_INFO("image opened: {} ({}x{}, codec {})", core::ToUtf8(path), image.width,
                image.height, core::ToUtf8(codec->Info().id));
    return true;
}

bool Application::WriteImageFile(const std::wstring& path, const paint::ImageCodec& codec,
                                 std::wstring& error)
{
    ImageExportSnapshot snapshot;
    if (!CaptureImageExport(m_document, path, codec, snapshot, error))
    {
        return false;
    }
    return WriteImageExport(snapshot, {}, error);
}

bool Application::PickSaveTarget(unsigned defaultFilterIndex,
                                 const paint::ImageCodec* preferred, std::wstring& path,
                                 const paint::ImageCodec*& codec, bool& canceled,
                                 std::wstring& error)
{
    canceled = false;
    error.clear();
    codec = nullptr;
    const std::wstring suggested = SuggestedSaveFileName(m_document.Name(), defaultFilterIndex);
    app::PickedImageFile picked;
    std::string ioError;
    if (!app::PickSaveImage(m_windowHost->NativeWindow(), defaultFilterIndex, suggested, picked, ioError))
    {
        if (ioError.empty())
        {
            canceled = true;
        }
        else
        {
            error = core::ToUtf16(ioError);
        }
        return false;
    }
    return ResolveSaveTarget(picked.path, defaultFilterIndex, picked.filterIndex, preferred,
                             std::filesystem::path(suggested).stem().wstring(), path, codec,
                             error);
}

void Application::OpenDocumentFile()
{
    app::PickedImageFile picked;
    std::string ioError;
    if (!app::PickOpenDocument(m_windowHost->NativeWindow(), picked, ioError))
    {
        if (!ioError.empty())
        {
            ShowFileError(core::ToUtf16(ioError));
        }
        return;
    }
    std::wstring error;
    if (!OpenDocumentPath(picked.path, error))
    {
        ShowFileError(error);
        return;
    }
    RecordRecentFile(picked.path);
}

bool Application::SaveDocumentFile()
{
    // 已经落成原生文档：直接覆盖同一个文件，不再经过文件选择框。
    if (!m_document.Path().empty() && m_document.FormatId() == kDocumentFormatId)
    {
        std::wstring error;
        if (WriteDocumentToPath(m_document.Path(), error))
        {
            return true;
        }
        ShowFileError(error);
        return false;
    }
    // 未命名文档或当前来源是图像：保存一律落到原生文档，转交另存为。
    return SaveDocumentAs();
}

bool Application::SaveDocumentAs()
{
    if (!m_windowHost->NativeWindow())
    {
        return false;
    }
    app::PickedImageFile picked;
    std::string ioError;
    // 文档名单独拼扩展名，避免误用图像过滤器给出的首选格式。
    const std::wstring documentName =
        SanitizeFileStem(m_document.Name()) + kDocumentFileExtension;
    if (!app::PickSaveDocument(m_windowHost->NativeWindow(), documentName, picked, ioError))
    {
        if (!ioError.empty())
        {
            ShowFileError(core::ToUtf16(ioError));
        }
        return false;
    }
    std::wstring path = picked.path;
    if (!IsDocumentFilePath(path))
    {
        path += kDocumentFileExtension;
    }
    const int existing = FindDocumentByPath(path);
    if (existing >= 0 && existing != m_activeDocument)
    {
        ShowFileError(L"该文件已在另一个文档标签中打开，请先切换到那个文档");
        return false;
    }
    std::wstring error;
    if (!WriteDocumentToPath(path, error))
    {
        ShowFileError(error);
        return false;
    }
    return true;
}

void Application::SaveAllDocuments()
{
    if (!m_windowHost->NativeWindow() || m_documentSessions.empty())
    {
        return;
    }
    SettleDocumentEdits();
    // 先按 generation 收集待保存项：保存过程中会切换活动文档，下标不再可靠。
    const uint64_t keep =
        m_documentSessions[static_cast<size_t>(m_activeDocument)].generation;
    std::vector<uint64_t> pending;
    for (int index = 0; index < static_cast<int>(m_documentSessions.size()); ++index)
    {
        if (DocumentAt(index).IsDirty())
        {
            pending.push_back(m_documentSessions[static_cast<size_t>(index)].generation);
        }
    }
    for (uint64_t generation : pending)
    {
        int index = -1;
        for (int i = 0; i < static_cast<int>(m_documentSessions.size()); ++i)
        {
            if (m_documentSessions[static_cast<size_t>(i)].generation == generation)
            {
                index = i;
                break;
            }
        }
        if (index < 0 || !ActivateDocument(index))
        {
            break;
        }
        // 没有路径（或来源是图像）时，SaveDocumentFile 自己转交另存为。
        if (!SaveDocumentFile())
        {
            break;
        }
    }
    // 保存不是导航操作，结束后回到原来的文档。
    for (int i = 0; i < static_cast<int>(m_documentSessions.size()); ++i)
    {
        if (m_documentSessions[static_cast<size_t>(i)].generation == keep)
        {
            ActivateDocument(i);
            break;
        }
    }
}

bool Application::WriteDocumentToPath(const std::wstring& path, std::wstring& error)
{
    if (!m_docIO.SaveNative(path, DocumentIO::Capture(m_document), error))
    {
        return false;
    }
    // 另存后文档名跟随文件名，标题与后续保存路径都以新来源为准。
    app::BindDocumentSource(m_document, path, kDocumentFormatId, false, true);
    UpdateDocumentTitle();
    BuildLayout();
    RecordRecentFile(path);
    // 正式文件已经包含当前文档的最新内容；只有所有标签都已保存时，
    // 恢复容器才可以整体删除。
    const bool hasDirtyDocuments = HasDirtyDocuments();
    if (!hasDirtyDocuments)
    {
        DiscardRecoveryFile();
    }
    else
    {
        WriteRecoveryFile();
    }
    SLG_LOG_INFO("document saved: {}", core::ToUtf8(path));
    return true;
}

bool Application::OpenDocumentPath(const std::wstring& path, std::wstring& error)
{
    if (const int existing = FindDocumentByPath(path); existing >= 0)
    {
        if (!ActivateDocument(existing))
        {
            error = L"无法读回已打开文档的像素";
            return false;
        }
        return true;
    }
    if (!DocumentIO::IsNativePath(path))
    {
        return LoadImageFile(path, error);
    }

    DocumentFileData data;
    if (!m_docIO.LoadNative(path, data, error))
    {
        return false;
    }
    if (!ApplyDocumentData(std::move(data), path, false, error))
    {
        return false;
    }
    SLG_LOG_INFO("document opened: {} ({}x{}, {} layers)", core::ToUtf8(path), m_document.Width(),
                m_document.Height(), m_document.Layers().size());
    return true;
}

bool Application::ApplyDocumentData(DocumentFileData data, const std::wstring& path, bool dirty,
                                    std::wstring& error)
{
    error.clear();
    if (!m_windowHost->NativeWindow() || !m_uiHost.D3D().IsReady())
    {
        error = L"渲染器尚未就绪，无法打开文档";
        return false;
    }
    if (!ValidateDocumentFileData(data, error))
    {
        return false;
    }
    if (m_documentSessions.size() >= app::widget::kDocumentSlots)
    {
        error = L"打开文档数量已达上限";
        return false;
    }
    // 打开的文件同样先按它自带的像素总量判定预算，超了就原样拒绝，不建会话。
    const std::size_t reserve = app::DocumentFilePixelBytes(data);
    if (!DocumentBudgetAllows(reserve))
    {
        error = L"文档内存已达上限，请先关闭部分文档";
        SLG_LOG_WARN("document open rejected: memory budget ({} + {} > {} bytes)",
                    TotalDocumentPixelBytes(), reserve, m_documentMemoryBudget);
        return false;
    }

    DocumentSession session;
    session.document = Document(data.width, data.height);
    session.state = m_state;
    session.state.ClearTransientState();
    session.generation = m_nextDocumentGeneration++;
    session.contentRevision = dirty ? 1 : 0;
    app::InitializeDocumentMetadata(session.document, data.background,
                                    data.name.empty() ? std::wstring(L"未命名") : data.name,
                                    data.resolution, data.resolutionUnit);
    const std::wstring name = session.document.Name();
    const int active = app::AdoptDocumentLayers(session.document, std::move(data), path, dirty);
    session.state.layerSelection.Clear();
    session.state.layerSelection.Select(session.document.Layers()[static_cast<size_t>(active)].id,
                                       ui::SelectionModel::Mode::Replace, {});
    if (!ActivateDocumentSession(std::move(session)))
    {
        error = L"打开文档数量已达上限";
        return false;
    }
    ResetHistory();
    BuildLayout();
    Invalidate();
    SLG_LOG_INFO("document applied: {} ({}x{}, {} layers, dirty {})", core::ToUtf8(name),
                m_document.Width(), m_document.Height(), m_document.Layers().size(), dirty);
    return true;
}

void Application::SettleDocumentEdits()
{
    CommitLayerRename();
    if (m_appUi.textEditLayer >= 0)
    {
        CommitTextEdit();
    }
    CloseColorPicker();
}

void Application::ShowUnsavedChangesDialog(PendingDocumentAction action, std::wstring path)
{
    if (!m_windowHost->NativeWindow() || m_appUi.dialog.IsOpen())
    {
        return;
    }
    const gfx::Rect windowBounds = m_windowHost->ClientBounds();

    CancelImeComposition();
    m_appUi.pending.dialog = PendingDialog::UnsavedChanges;
    m_appUi.pending.action = action;
    m_appUi.pending.path = std::move(path);
    const DialogSpec spec = UnsavedChangesDialogSpec(m_document.Name());
    m_appUi.popups.Open(&m_appUi.dialog, [&]
    {
        m_appUi.dialog.Open(spec.title, spec.lines, spec.buttons, m_uiHost.DpiScale(), m_uiHost.ThemeRef(), m_uiHost.Text(),
                      windowBounds);
    });
    ResetTooltip();
    Invalidate();
    SLG_LOG_INFO("dialog opened: unsaved changes");
}

bool Application::ConfirmDiscardChanges(PendingDocumentAction action, std::wstring path)
{
    if (!m_document.IsDirty())
    {
        return true;
    }
    // 未保存修改必须先过确认框，由用户决定保存、放弃还是取消。
    ShowUnsavedChangesDialog(action, std::move(path));
    return false;
}

void Application::RequestNewDocument()
{
    if (!m_windowHost->NativeWindow())
    {
        return;
    }
    if (m_appUi.dialog.IsOpen() && m_appUi.pending.dialog == PendingDialog::None)
    {
        CloseDialog();
    }
    SettleDocumentEdits();
    ShowNewDocumentDialog();
}

void Application::RequestNewDocumentWithLastSettings()
{
    if (!m_windowHost->NativeWindow())
    {
        return;
    }
    // 这个入口只服务空白工作区；已有文档时仍走完整的新建对话框。
    if (HasDocument())
    {
        RequestNewDocument();
        return;
    }
    if (m_appUi.dialog.IsOpen() && m_appUi.pending.dialog == PendingDialog::None)
    {
        CloseDialog();
    }
    SettleDocumentEdits();

    // 尺寸、分辨率跨会话记在文档默认值里，背景则跟着新建表单的持久化字段走。
    const EditorState::DocumentDefaults& defaults = m_state.documentDefaults;
    // 名称序号与新建对话框共用，避免一键新建出来的文档都叫同一个名字。
    const std::wstring name = std::format(L"未命名 {}", ++m_appUi.newDoc.serial);
    std::wstring error;
    if (!CreateDocument(defaults.width, defaults.height, m_appUi.newDoc.SwatchColor(), name,
                        defaults.resolution, defaults.resolutionUnit, nullptr,
                        app::kInitialLayerCount, &error))
    {
        ShowFileError(error.empty() ? L"无法按上次设置创建图像" : error);
    }
}

void Application::RequestOpenDocument()
{
    if (!m_windowHost->NativeWindow())
    {
        return;
    }
    if (m_appUi.dialog.IsOpen() && m_appUi.pending.dialog == PendingDialog::None)
    {
        CloseDialog();
    }
    SettleDocumentEdits();
    OpenDocumentFile();
}

void Application::RequestOpenRecent(std::wstring path)
{
    if (!m_windowHost->NativeWindow() || path.empty())
    {
        return;
    }
    if (m_appUi.dialog.IsOpen() && m_appUi.pending.dialog == PendingDialog::None)
    {
        CloseDialog();
    }
    SettleDocumentEdits();
    OpenRecentFile(std::move(path));
}

void Application::RequestCloseWindow(bool continuing)
{
    if (!m_windowHost->NativeWindow())
    {
        return;
    }
    if (m_appUi.dialog.IsOpen())
    {
        if (m_appUi.pending.dialog != PendingDialog::None)
        {
            return;
        }
        if (!continuing)
        {
            CloseDialog();
        }
    }
    SettleDocumentEdits();
    while (m_documentSessions.size() > 1)
    {
        const bool discarded = m_closeDiscardedGenerations.contains(m_documentGeneration);
        if (m_document.IsDirty() && !discarded &&
            !ConfirmDiscardChanges(PendingDocumentAction::CloseWindow, {}))
        {
            return;
        }
        if (!CloseActiveDocument())
        {
            return;
        }
    }
    const bool discarded = m_closeDiscardedGenerations.contains(m_documentGeneration);
    if (m_document.IsDirty() && !discarded &&
        !ConfirmDiscardChanges(PendingDocumentAction::CloseWindow, {}))
    {
        return;
    }
    m_closeDiscardedGenerations.clear();
    DiscardRecoveryFile();
    SaveWorkspace();
    ShutdownTasks();
    m_windowHost->Destroy();
}

void Application::ExecuteDocumentAction(PendingDocumentAction action, std::wstring path)
{
    switch (action)
    {
    case PendingDocumentAction::NewDocument:
        ShowNewDocumentDialog();
        break;
    case PendingDocumentAction::OpenDocument:
        OpenDocumentFile();
        break;
    case PendingDocumentAction::OpenRecent:
        OpenRecentFile(std::move(path));
        break;
    case PendingDocumentAction::CloseDocument:
    {
        bool closed = true;
        if (m_documentSessions.size() > 1)
        {
            closed = CloseActiveDocument();
        }
        else
        {
            EnterEmptyWorkspace();
        }
        if (m_closeBatchPending)
        {
            // 批量关闭被确认框打断：接着关剩下的标签。
            if (closed)
            {
                CloseRemainingDocuments();
            }
            else
            {
                CancelCloseBatch();
            }
        }
        break;
    }
    case PendingDocumentAction::CloseWindow:
        RequestCloseWindow(true);
        break;
    case PendingDocumentAction::None:
        break;
    }
}

bool Application::WriteRecoveryFile()
{
    if (!m_windowHost->NativeWindow())
    {
        return false;
    }
    std::vector<RecoveryDocument> documents;
    documents.reserve(m_documentSessions.size());
    for (int index = 0; index < static_cast<int>(m_documentSessions.size()); ++index)
    {
        const Document& document = DocumentAt(index);
        if (!document.IsDirty())
        {
            continue;
        }
        const uint64_t generation = index == m_activeDocument
                                        ? m_documentGeneration
                                        : m_documentSessions[static_cast<size_t>(index)].generation;
        documents.push_back({ generation, DocumentIO::Capture(document) });
    }
    if (documents.empty())
    {
        return false;
    }

    std::wstring error;
    if (!m_docIO.SaveRecovery(documents, error))
    {
        SLG_LOG_WARN("recovery save failed: {}", core::ToUtf8(error));
        return false;
    }
    SLG_LOG_INFO("recovery saved: {} ({} documents)", core::ToUtf8(DocumentIO::RecoveryPath()),
                documents.size());
    return true;
}

void Application::DiscardRecoveryFile()
{
    m_docIO.DiscardRecovery();
}

void Application::OfferRecoveryDocument()
{
    if (!m_windowHost->NativeWindow())
    {
        return;
    }
    if (!m_docIO.HasRecovery())
    {
        return;
    }
    const gfx::Rect windowBounds = m_windowHost->ClientBounds();

    m_appUi.pending.dialog = PendingDialog::RecoverDocument;
    const DialogSpec spec = RecoveryDialogSpec();
    m_appUi.popups.Open(&m_appUi.dialog, [&]
    {
        m_appUi.dialog.Open(spec.title, spec.lines, spec.buttons, m_uiHost.DpiScale(), m_uiHost.ThemeRef(), m_uiHost.Text(),
                      windowBounds);
    });
    ResetTooltip();
    Invalidate();
    SLG_LOG_INFO("dialog opened: recovery offer");
}

bool Application::RestoreRecoveryDocument(std::wstring& error)
{
    std::vector<DocumentFileData> documents;
    if (!m_docIO.LoadRecovery(documents, error))
    {
        return false;
    }
    if (documents.empty())
    {
        error = L"恢复数据为空";
        return false;
    }

    bool discardPlaceholder = m_documentSessions.size() == 1 && m_activeDocument == 0 &&
                                    !m_document.IsDirty() && m_document.Path().empty() &&
                                    m_document.Layers().size() == app::kInitialLayerCount &&
                                    m_historyCtrl.Size() == 1;
    const size_t availableSlots = app::widget::kDocumentSlots -
                                  static_cast<size_t>(m_documentSessions.size()) +
                                  (discardPlaceholder ? 1u : 0u);
    if (documents.size() > availableSlots)
    {
        error = L"恢复文档数量超过可打开上限";
        return false;
    }
    std::size_t recoveryBytes = 0;
    for (const DocumentFileData& document : documents)
    {
        if (!ValidateDocumentFileData(document, error))
        {
            return false;
        }
        const std::size_t bytes = app::DocumentFilePixelBytes(document);
        if (bytes > m_documentMemoryBudget - recoveryBytes)
        {
            error = L"恢复文档的内存总量超过上限";
            return false;
        }
        recoveryBytes += bytes;
    }
    const std::size_t retainedBytes = TotalDocumentPixelBytes() -
                                      (discardPlaceholder ? app::DocumentPixelBytes(m_document) : 0u);
    if (retainedBytes > m_documentMemoryBudget - recoveryBytes)
    {
        error = L"恢复文档的内存总量超过上限";
        return false;
    }

    if (discardPlaceholder)
    {
        PrepareDocumentActivation();
        m_documentSessions.clear();
        m_document = Document(kDocumentWidth, kDocumentHeight);
        m_document.SetName(app::kUntitledDocumentName);
        app::ResetDefaultLayers(m_document, app::kInitialLayerCount);
        m_state = EditorState{};
        m_historyCtrl.Reset();
        m_view = {};
        m_viewInitialized = false;
        m_viewAutoFit = true;
        m_selection.reset();
        m_selectionOutlineH.clear();
        m_selectionOutlineV.clear();
        m_documentSessions.emplace_back();
        SyncSelectionAntsTimer();
        m_activeDocument = 0;
        m_documentGeneration = m_nextDocumentGeneration++;
        m_contentRevision = 0;
    }

    // 恢复出来的是未命名文档：保存时走另存为，不覆盖任何已有文件。
    for (DocumentFileData& document : documents)
    {
        if (!ApplyDocumentData(std::move(document), {}, true, error))
        {
            return false;
        }
        if (discardPlaceholder)
        {
            m_documentSessions.erase(m_documentSessions.begin());
            --m_activeDocument;
            discardPlaceholder = false;
            BuildLayout();
        }
    }
    SLG_LOG_INFO("recovery restored: {} documents", documents.size());
    return true;
}


void Application::ExportImageFile(std::wstring_view formatId)
{
    if (m_exportTask)
    {
        ShowFileError(L"已有图像导出任务正在进行，请稍候");
        return;
    }
    const auto& registry = paint::ImageCodecRegistry::Instance();
    const paint::ImageCodec* preferred =
        formatId.empty() ? nullptr : registry.ById(formatId);
    if (preferred != nullptr && !preferred->Info().canEncode)
    {
        preferred = nullptr;
    }

    // 菜单指定的格式决定默认过滤器；无指定时（命令面板）保持第一项。
    unsigned defaultIndex = 1;
    if (preferred != nullptr)
    {
        const std::vector<paint::FileFilter> filters = registry.SaveFilters();
        for (std::size_t i = 0; i < filters.size(); ++i)
        {
            if (filters[i].label == preferred->Info().name)
            {
                defaultIndex = static_cast<unsigned>(i + 1);
                break;
            }
        }
    }

    std::wstring path;
    const paint::ImageCodec* codec = nullptr;
    bool canceled = false;
    std::wstring error;
    if (!PickSaveTarget(defaultIndex, preferred, path, codec, canceled, error))
    {
        if (!canceled)
        {
            ShowFileError(error);
        }
        return;
    }
    if (!QueueImageExport(path, *codec, error))
    {
        ShowFileError(error);
    }
}

bool Application::CreateNewDocument()
{
    if (!m_appUi.newDoc.open)
    {
        return false;
    }
    m_appUi.newDoc.error.clear();
    NormalizeDialogFields();

    NewDocumentForm::Request request;
    std::wstring reason;
    if (!m_appUi.newDoc.ReadRequest(request, reason))
    {
        return ReportNewDocumentFailure(std::move(reason));
    }
    if (!CreateDocument(request.width, request.height, request.background,
                        std::move(request.name), request.resolution, request.resolutionUnit,
                        nullptr, app::kInitialLayerCount, &reason))
    {
        return ReportNewDocumentFailure(std::move(reason));
    }
    // 记住这次成功新建用的尺寸与分辨率：下次新建、以及重启后都按它预填。
    // 取文档的实际像素尺寸，而不是表单里的显示值——表单单位可能是毫米。
    // 背景不在这里记录：它本身就是表单字段，已由 core::Settings 直接绑定。
    EditorState::DocumentDefaults& defaults = m_state.documentDefaults;
    defaults.width = m_document.Width();
    defaults.height = m_document.Height();
    defaults.resolution = m_document.Resolution();
    defaults.resolutionUnit = m_document.ResolutionUnit();
    return true;
}

bool Application::ReportNewDocumentFailure(std::wstring message)
{
    m_appUi.newDoc.error = std::move(message);
    UpdateNewDocumentSummary();
    SLG_LOG_WARN("new document rejected: {}", core::ToUtf8(m_appUi.newDoc.error));
    Invalidate();
    return false;
}

void Application::ShowNewDocumentDialog()
{
    if (!m_windowHost->NativeWindow())
    {
        return;
    }
    CommitLayerRename();
    CloseColorPicker();

    const gfx::Rect windowBounds = m_windowHost->ClientBounds();

    // 有文档时沿用当前文档的尺寸（连续新建不必重填）；没有文档时用上次新建留下的值。
    // 这两条以前都退到固定的 1920×1080，改过的尺寸关掉程序就没了。
    const EditorState::DocumentDefaults& defaults = m_state.documentDefaults;
    if (HasDocument())
    {
        m_appUi.newDoc.Begin(m_document.Width(), m_document.Height(), m_document.Resolution(),
                             m_document.ResolutionUnit());
    }
    else
    {
        m_appUi.newDoc.Begin(defaults.width, defaults.height, defaults.resolution,
                             defaults.resolutionUnit);
    }

    const DialogSpec spec = NewDocumentDialogSpec();
    m_appUi.popups.Open(&m_appUi.dialog, [&]
    {
        m_appUi.dialog.Open(spec.title, spec.lines, spec.buttons, m_uiHost.DpiScale(), m_uiHost.ThemeRef(), m_uiHost.Text(),
                      windowBounds, m_appUi.newDoc.Fields());
    });
    m_appUi.newDoc.open = true;
    UpdateNewDocumentSummary();
    m_appUi.dialog.FocusField(kNewDocRowName);
    m_appUi.newDoc.name.SelectAll();
    ResetTooltip();
    Invalidate();
    SLG_LOG_INFO("dialog opened: new document");
}

double Application::NewDocumentPixelsPerMm() const
{
    return m_appUi.newDoc.PixelsPerMm();
}

void Application::ConvertNewDocumentUnit(int oldUnit)
{
    m_appUi.newDoc.ConvertUnit(oldUnit);
}

void Application::ApplyNewDocumentPreset(int preset)
{
    m_appUi.newDoc.ApplyPreset(preset);
}

void Application::NewDocumentPixelSize(int& width, int& height) const
{
    m_appUi.newDoc.PixelSize(width, height);
}

void Application::UpdateNewDocumentSummary()
{
    m_appUi.newDoc.UpdateSummary(m_appUi.dialog, static_cast<size_t>(kNewDocRowPixelSize),
                           static_cast<size_t>(kNewDocRowPrintSize));
}

void Application::OnDialogFieldEdited()
{
    const int focusedField = m_appUi.dialog.FocusedField();
    if (m_appUi.newDoc.open)
    {
        if (focusedField == kNewDocRowWidth || focusedField == kNewDocRowHeight)
        {
            // 手改尺寸后不再对应任何预设。
            m_appUi.newDoc.preset = 0;
        }
        m_appUi.newDoc.error.clear();
        UpdateNewDocumentSummary();
        return;
    }
    if (m_appUi.imageSize.open)
    {
        m_appUi.imageSize.error.clear();
        SyncImageSizeAspect(focusedField);
        UpdateImageSizeSummary();
        return;
    }
    if (m_appUi.canvasSize.open)
    {
        m_appUi.canvasSize.error.clear();
        UpdateCanvasSizeSummary();
    }
    if (m_appUi.filter.IsBrightness() || m_appUi.filter.IsHue() || m_appUi.filter.IsBlur() ||
        m_appUi.filter.IsOutline())
    {
        m_appUi.filter.error.clear();
        UpdateFilterSummary();
    }
}

gfx::Color Application::NewDocumentSwatchColor() const
{
    return m_appUi.newDoc.SwatchColor();
}

void Application::OpenDialogColorPicker()
{
    // 同一时刻只有一份文档对话框，按打开的表单决定色块所在行与结果去向。
    const bool backgroundDialog = m_appUi.background.open;
    const bool outlineDialog = m_appUi.filter.IsOutline();
    const int row = backgroundDialog ? kBackgroundRowColor
                                    : outlineDialog ? kOutlineRowColor : kNewDocRowBackground;
    gfx::Rect swatch{};
    if (!m_appUi.dialog.IsOpen() ||
        !m_appUi.dialog.FieldTrailingBounds(static_cast<size_t>(row), &swatch))
    {
        return;
    }
    if (m_appUi.colorPicker.IsOpen())
    {
        CloseColorPicker();
        return;
    }

    const gfx::Rect windowBounds = m_windowHost->ClientBounds();
    if (backgroundDialog)
    {
        m_appUi.background.colorPick = true;
        m_appUi.colorPicker.SetColor(m_appUi.background.SwatchColor());
    }
    else if (outlineDialog)
    {
        m_appUi.filter.outlineColorPick = true;
        m_appUi.colorPicker.SetColor(m_appUi.filter.outlineColor);
    }
    else
    {
        m_appUi.newDoc.colorPick = true;
        m_appUi.colorPicker.SetColor(NewDocumentSwatchColor());
    }
    m_appUi.popups.Open(&m_appUi.colorPicker, [&] { m_appUi.colorPicker.Open(swatch, m_uiHost.DpiScale(), windowBounds); });
    Invalidate();
}

void Application::SelectDialogChoice(int row, bool trailing, int item)
{
    const int count = m_appUi.dialog.ChoiceCount();
    if (row < 0 || item < 0 || item >= count)
    {
        m_appUi.dialog.CloseChoice();
        return;
    }

    m_appUi.dialog.CloseChoice();

    // 两个新对话框的行序与新建文档不同，先按当前对话框分流，免得命中错的行。
    if (m_appUi.imageSize.open)
    {
        if (!trailing && row == kImageSizeRowAspect)
        {
            m_appUi.imageSize.aspect = std::clamp(item, 0, 1);
            if (m_appUi.imageSize.aspect == 0)
            {
                // 切回保持比例：以宽度为准，把高度对齐。
                SyncImageSizeAspect(kImageSizeRowWidth);
            }
        }
        m_appUi.imageSize.error.clear();
        UpdateImageSizeSummary();
        Invalidate();
        return;
    }
    if (m_appUi.canvasSize.open)
    {
        if (!trailing && row == kCanvasSizeRowAnchor)
        {
            m_appUi.canvasSize.anchor = std::clamp(item, 0, 8);
        }
        m_appUi.canvasSize.error.clear();
        UpdateCanvasSizeSummary();
        Invalidate();
        return;
    }

    if (m_appUi.background.open)
    {
        if (!trailing && row == kBackgroundRowColor)
        {
            m_appUi.background.background = item;
            if (item == kNewDocBackgroundCustom)
            {
                OpenDialogColorPicker();
            }
        }
        Invalidate();
        return;
    }

    if (m_appUi.filter.IsOutline())
    {
        if (!trailing && row == kOutlineRowPosition)
        {
            m_appUi.filter.outlinePosition = std::clamp(item, 0, 2);
        }
        else if (!trailing && row == kOutlineRowScope)
        {
            m_appUi.filter.outlineScope = std::clamp(item, 0, 1);
        }
        m_appUi.filter.error.clear();
        UpdateFilterSummary();
        Invalidate();
        return;
    }

    if (!trailing && row == kNewDocRowPreset)
    {
        m_appUi.newDoc.preset = item;
        ApplyNewDocumentPreset(item);
    }
    else if (trailing && (row == kNewDocRowWidth || row == kNewDocRowHeight))
    {
        const int oldUnit = m_appUi.newDoc.unit;
        m_appUi.newDoc.unit = item;
        ConvertNewDocumentUnit(oldUnit);
    }
    else if (trailing && row == kNewDocRowResolution)
    {
        m_appUi.newDoc.resolutionUnit = item;
    }
    else if (!trailing && row == kNewDocRowBackground)
    {
        m_appUi.newDoc.background = item;
        if (item == kNewDocBackgroundCustom)
        {
            OpenDialogColorPicker();
        }
    }
    m_appUi.newDoc.error.clear();
    UpdateNewDocumentSummary();
    Invalidate();
}

void Application::CloseDialog()
{
    if (!m_appUi.dialog.IsOpen())
    {
        return;
    }
    CancelImeComposition();
    NormalizeDialogFields();
    if (m_appUi.newDoc.colorPick || m_appUi.background.colorPick ||
        m_appUi.filter.outlineColorPick)
    {
        CloseColorPicker();
    }
    SLG_LOG_INFO("dialog closed");
    if (m_appUi.settings.open)
    {
        // 记住关闭时停留的页签，下次打开设置仍然回到这一页。
        m_appUi.settings.page = m_appUi.dialog.ActivePage();
    }
    m_appUi.dialog.Close();
    EndTextSelection(false);
    // 文档与滤镜表单统一复位。
    m_appUi.newDoc.Reset();
    m_appUi.imageSize.Reset();
    m_appUi.canvasSize.Reset();
    m_appUi.background.Reset();
    m_appUi.filter.Reset();
    m_appUi.settings.Reset();
    m_appUi.pending.Clear();
    StopCaretBlink();
    Invalidate();
}

void Application::NormalizeDialogFields()
{
    switch (ActiveDocumentDialog(m_appUi.newDoc, m_appUi.imageSize, m_appUi.canvasSize))
    {
    case DocumentDialogKind::NewDocument:
        m_appUi.newDoc.Commit();
        UpdateNewDocumentSummary();
        return;
    case DocumentDialogKind::ImageSize:
        m_appUi.imageSize.Commit();
        UpdateImageSizeSummary();
        return;
    case DocumentDialogKind::CanvasSize:
        m_appUi.canvasSize.Commit();
        UpdateCanvasSizeSummary();
        return;
    case DocumentDialogKind::None:
        break;
    }
    if (m_appUi.settings.open)
    {
        m_appUi.settings.Commit();
        return;
    }
    if (m_appUi.filter.IsOpen())
    {
        m_appUi.filter.Commit();
        UpdateFilterSummary();
    }
}


} // namespace app
