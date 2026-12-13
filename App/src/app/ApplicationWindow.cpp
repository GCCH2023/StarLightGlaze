#include "app/Application.h"

#include "app/ApplicationInternal.h"
#include "app/MenuBuilder.h"
#include "core/Log.h"
#include "ui/LayoutMetrics.h"

#include <algorithm>
#include <format>
#include <iterator>
#include <vector>

namespace app
{

// 窗口生命周期域：启动编排、窗口创建与销毁、显示切换以及 DPI 变化。
// 系统消息、消息循环和窗口句柄由 ui::WindowHost 持有。
bool Application::Initialize(const std::wstring& title, bool visible)
{
    m_comApartment.emplace(ui::ComApartmentModel::SingleThreaded);
    if (!m_comApartment->IsReady())
    {
        SLG_LOG_ERROR("COM apartment initialization failed");
        return false;
    }
    paint::RegisterBuiltinImageCodecs();
    DocumentIO::PurgePixelCache();
    m_brushTip = paint::MakeBrushTipTexture(256, 0x5A17C3u);
    m_paper = paint::MakePaperTexture(512, 0x9E3D61u);

    m_uiHost.SetTheme(ui::MakeDarkTheme());
    m_appUi.themeKind = ui::ThemeKind::Dark;
    m_state.maxLayers = app::kMaxLayerCount;
    m_document.Layers().reserve(app::kMaxLayerCount);
    for (uint32_t number = 1; number <= app::kInitialLayerCount; ++number)
    {
        m_document.Layers().push_back({ number, std::format(L"图层 {}", number) });
    }
    m_document.SetActiveLayer(0);
    m_document.SetNextLayerNumber(app::kInitialLayerCount + 1);
    m_appUi.blendCombo.SetItems(std::vector<std::wstring>(
        std::begin(app::kBlendModeNames), std::end(app::kBlendModeNames)));
    BuildCommands();
    m_appUi.documentTabs.Configure(app::widget::kDocumentTabBase, app::widget::kDocumentCloseBase, {
        [this](int index) { ActivateDocument(index); },
        [this](int index) { RequestCloseDocument(index); },
        [this](int index, float x, float y)
        {
            if (ActivateDocument(index))
            {
                OpenContextMenuEntries(static_cast<int>(x), static_cast<int>(y),
                                       BuildDocumentTabMenu(
                                           [this](int command) { return ShortcutText(command); },
                                           static_cast<int>(m_documentSessions.size())));
            }
        },
        [this](bool on) { m_windowHost->Capture(on); },
        [this]() { Invalidate(); },
    });
    // 文档标签页登记给框架：命中得到标签/关闭 id 后，按下、移动、抬起与取消
    // 都由框架直接投给控件本体，应用不再手动转发。
    m_uiHost.Widgets().RegisterWidget(m_appUi.documentTabs, app::widget::kDocumentTabBase,
                                      app::widget::kDocumentCloseBase +
                                          app::widget::kDocumentSlots - 1);
    m_appUi.palette.Configure({
        [this](std::wstring_view query) { return SearchCommandPalette(query); },
        [this](int command) { ExecutePaletteCommand(command); },
        [this]() { StartCaretBlink(); },
        [this]()
        {
            CancelImeComposition();
            StopCaretBlink();
        },
        [this]() { Invalidate(); },
    });
    m_appUi.keymap.Configure({
        [this](std::wstring_view query) { return SearchKeymapRows(query); },
        [this](int command, const ui::KeyChord& chord) { return ApplyKeymapChord(command, chord); },
        [this](int command) { return ClearKeymapBinding(command); },
        [this](int command) { return ResetKeymapBinding(command); },
        [this]() { return ResetAllKeymapBindings(); },
        [this](const ui::KeyChord& chord) { return IsKeymapToggleChord(chord); },
        [this]()
        {
            SaveWorkspace();
            m_appUi.toolbarItems = BuildToolbarItems();
            Invalidate();
        },
        [this]() { Invalidate(); },
    });

    LoadWorkspace();
    LoadRecentFiles();

    ui::WindowCreateOptions options;
    options.title = title;
    options.className = L"StarLightGlaze.MainWindow";
    options.defaultClientWidth = kDefaultClientWidth;
    options.defaultClientHeight = kDefaultClientHeight;
    options.minClientWidth = kMinClientWidth;
    options.minClientHeight = kMinClientHeight;
    options.hasSavedBounds = m_hasSavedGeometry;
    options.savedBounds = m_savedWindowRect;
    // 首次启动（没有历史窗口几何）默认最大化；有历史时沿用保存的放置状态。
    options.maximized = m_startMaximized || !m_hasSavedGeometry;
    options.visible = false;
    if (!CreateMainWindow(options))
    {
        return false;
    }

    m_windowHost->SetTimer(ui::TimerId::Autosave, kAutosaveIntervalMs);
    const gfx::Rect client = m_windowHost->ClientBounds();
    const uint32_t width = static_cast<uint32_t>(std::max(client.Width(), 0.0f));
    const uint32_t height = static_cast<uint32_t>(std::max(client.Height(), 0.0f));

    if (!m_uiHost.Initialize(m_windowHost->NativeWindow(), width, height, m_uiHost.DpiScale()))
    {
        SLG_LOG_ERROR("UI host initialization failed");
        return false;
    }

    m_appUi.menu.Configure(
        [this]() { return BuildMenuEntries(m_appUi.menu.OpenIndex()); },
        [this](int command, const std::wstring& tag) { ExecuteMenuCommand(command, tag); },
        [this](int index, gfx::Rect* out)
        {
            return m_appUi.root != nullptr && m_appUi.root->FindWidget(
                                           ui::kMenuButtonBase +
                                               static_cast<ui::WidgetId>(index),
                                           out);
        },
        [this]() { return m_windowHost->ClientBounds(); },
        [this]()
        {
            ResetTooltip();
            Invalidate();
        },
        app::kMenuCount);
    m_appUi.menu.SetVisuals(&m_uiHost.Text(), &m_uiHost.ThemeRef(), m_uiHost.DpiScale());
    m_appUi.menu.BindState(m_uiHost.Widgets().State());
    m_appUi.menu.SetCaptureGate([this](bool on) { m_windowHost->Capture(on); });

    m_appUi.contextMenu.Configure(
        [this](int command, const std::wstring& tag)
        {
            if (m_appUi.contextMenu.CurrentMode() == ui::ContextMenu::Mode::TextInput)
            {
                ExecuteTextCommand(command);
            }
            else
            {
                ExecuteMenuCommand(command, tag);
            }
        },
        [this]() { return m_windowHost->ClientBounds(); },
        [this]()
        {
            ResetTooltip();
            Invalidate();
        });
    m_appUi.contextMenu.SetVisuals(&m_uiHost.Text(), &m_uiHost.ThemeRef(), m_uiHost.DpiScale());

    BuildLayout();
    ResetHistory();
    ApplyBrushSettings();
    ShowMainWindow(visible);
    if (visible)
    {
        OfferRecoveryDocument();
    }
    return true;
}

int Application::Run()
{
    return m_windowHost->Run();
}

bool Application::CreateMainWindow(const ui::WindowCreateOptions& options)
{
    if (!m_windowHost->Create(options))
    {
        return false;
    }
    // 初始缩放交给框架持有，Initialize 与后续布局都从它读取。
    m_uiHost.SetDpiScale(static_cast<float>(m_windowHost->Dpi()) / 96.0f);
    SLG_LOG_INFO("main window created (dpi {}, scale {:.2f})", m_windowHost->Dpi(),
                m_uiHost.DpiScale());
    return true;
}

void Application::DestroyMainWindow()
{
    ShutdownTasks();
    for (const DocumentSession& session : m_documentSessions)
    {
        DocumentIO::DeletePixelCache(session.evictedCachePath);
    }
    DocumentIO::PurgePixelCache();
    DiscardLayerTextures();
    m_uiHost.Shutdown();
    if (m_windowHost != nullptr)
    {
        m_windowHost->Destroy();
    }
}

void Application::ShowMainWindow(bool visible)
{
    m_windowHost->Show(visible);
}

void Application::OnSize(uint32_t, uint32_t)
{
    // 交换链尺寸由 UiHost 在下一帧按客户区校正，这里只重建布局。
    BuildLayout();
    Invalidate();
}

void Application::OnDpiChanged(uint32_t dpi, const gfx::Rect&)
{
    UpdateDpiScale(dpi);
}

void Application::UpdateDpiScale(uint32_t dpi)
{
    const float scale = dpi != 0 ? static_cast<float>(dpi) / 96.0f : 1.0f;
    if (scale == m_uiHost.DpiScale())
    {
        return;
    }

    const float previousScale = m_uiHost.DpiScale();
    m_uiHost.SetDpiScale(scale);
    if (m_viewInitialized && previousScale > 0.0f)
    {
        m_view.zoom = std::clamp(m_view.zoom * (scale / previousScale), kMinZoom, kMaxZoom);
    }
    m_appUi.menu.SetVisuals(&m_uiHost.Text(), &m_uiHost.ThemeRef(), m_uiHost.DpiScale());
    m_appUi.contextMenu.SetVisuals(&m_uiHost.Text(), &m_uiHost.ThemeRef(), m_uiHost.DpiScale());
    BuildLayout();
    SLG_LOG_INFO("dpi changed: {} ({:.0f}%)", dpi, m_uiHost.DpiScale() * 100.0f);
}

void Application::OnPaint()
{
    RenderFrame();
}

void Application::OnCloseRequested()
{
    RequestCloseWindow();
}

void Application::OnActivationChanged(bool active)
{
    if (active)
    {
        return;
    }
    CommitLayerRename();
    if (m_appUi.textEditLayer >= 0)
    {
        CommitTextEdit();
    }
    DismissPopups();
    if (m_appUi.menu.BarFocused())
    {
        m_appUi.menu.FocusBar(-1);
    }
    ResetTooltip();
    m_appUi.layoutCtrl.SplitterSession().PointerLeave();
    m_uiHost.SetHovered(ui::kNoWidget);
    Invalidate();
}

void Application::OnFocusChanged(bool focused)
{
    if (focused)
    {
        return;
    }
    CommitLayerRename();
    if (m_appUi.textEditLayer >= 0)
    {
        CommitTextEdit();
    }
    DismissPopups();
    if (m_appUi.menu.BarFocused())
    {
        m_appUi.menu.FocusBar(-1);
    }
}

void Application::OnDestroy()
{
    ShutdownTasks();
}

void Application::OnTimer(ui::TimerId timer)
{
    switch (timer)
    {
    case ui::TimerId::Caret:
        if (HasTextInput())
        {
            if (m_appUi.renameEdit.IsActive())
            {
                m_appUi.renameEdit.ToggleCaret();
            }
            else
            {
                m_appUi.caretVisible = !m_appUi.caretVisible;
            }
            Invalidate();
        }
        break;
    case ui::TimerId::Tooltip:
        m_appUi.tooltip.OnTimer(TooltipSuppressed());
        break;
    case ui::TimerId::Autosave:
        WriteRecoveryFile();
        break;
    case ui::TimerId::SelectionAnts:
        AdvanceSelectionAnts();
        break;
    }
}

void Application::OnTaskWake()
{
    PumpTaskCompletions();
}

ui::WindowChromeHit Application::ChromeHitTest(int clientX, int clientY) const
{
    if (m_appUi.dialog.IsOpen())
    {
        return ui::WindowChromeHit::Fixed;
    }
    if (clientY >= 0 &&
        clientY < static_cast<int>(ui::layout::kHeaderHeight * m_uiHost.DpiScale()) &&
        m_uiHost.HitTestAt(clientX, clientY) == ui::kNoWidget)
    {
        return ui::WindowChromeHit::Caption;
    }
    return ui::WindowChromeHit::Client;
}

bool Application::HasTextInput() const
{
    return m_textInput.HasInput();
}

gfx::Rect Application::TextCaretBounds() const
{
    return m_textInput.CaretBounds();
}

} // namespace app
