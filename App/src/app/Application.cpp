#include "app/Application.h"

#include "app/ApplicationInternal.h"

#include "app/FilePicker.h"
#include "ui/ListPanel.h"
#include "app/NavigatorPanel.h"
#include "app/PanelAssembly.h"
#include "ui/PropertiesPanel.h"
#include "app/StatusBarPanel.h"
#include "ui/IconListPanel.h"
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
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstring>
#include <format>
#include <filesystem>
#include <initializer_list>
#include <iterator>
#include <optional>
#include <utility>
#include <vector>

namespace app
{

Application::Application()
{
    // 框架成为窗口委托：系统事件先进 UiHost，业务处理与生命周期再转回来。
    m_uiHost.SetApp(*this);
    // 浮层栈交给框架：指针按"浮层 → 命中控件 → 应用"的层序分发。
    m_uiHost.SetPopupStack(&m_appUi.popups);
    m_uiHost.SetCallbacks({
        [this](ui::WidgetId id) { ActivateWidget(id); },
        [this](ui::WidgetId id) { UpdateTooltip(id); },
        [this](bool on)
        {
            if (m_windowHost != nullptr)
            {
                m_windowHost->Capture(on);
            }
        },
        [this]() { Invalidate(); },
        [this](float x, float y, const ui::UiState& state) -> ui::WidgetId
        {
            // 行内重命名与文档标签页盖在根控件树之上，命中顺序与过去一致。
            if (m_appUi.renameEdit.HitTest(x, y, state))
            {
                return app::widget::kInlineRename;
            }
            return m_appUi.documentTabs.HitAt(x, y);
        },
    });
    // 布局宿主只改模型；几何重建、工作区落盘与业务副作用由这里接。
    m_appUi.layoutCtrl.Configure(app::MakeLayoutPolicy(), {
        [this](const ui::SplitHandle& handle)
        {
            SLG_LOG_INFO("splitter drag: depth {} boundary {}", handle.path.size(),
                        handle.boundary);
            // 记下拖动前的缩放，作为“只缩不放”的上限。
            m_appUi.splitterZoomBase = m_view.IsReady() ? m_view.zoom : 0.0f;
            // 用户开始操作视图，自动适配就此结束（否则松手后会按新视口再缩一次）。
            m_viewAutoFit = false;
            ResetTooltip();
        },
        [this]()
        {
            BuildLayout();
            Invalidate();
        },
        [this](bool committed)
        {
            if (committed)
            {
                // 面板尺寸是界面偏好，只写工作区：不进文档撤销栈，也不把文档标记成未保存。
                SaveWorkspace();
            }
            else
            {
                BuildLayout();
            }
            m_appUi.splitterZoomBase = 0.0f;
        },
        [this](ui::AreaKey kind)
        {
            if (kind == area::kSidePanel)
            {
                SyncLayerRenameEdit();
            }
        },
        [this]() { Invalidate(); },
    });
    m_appUi.layoutCtrl.SetWidgets(m_uiHost.Widgets());
    m_appUi.tooltip.Configure(
        [this](ui::WidgetId id) { return TooltipText(id); },
        { [this](uint32_t delay) { m_windowHost->SetTimer(ui::TimerId::Tooltip, delay); },
          [this]() { m_windowHost->KillTimer(ui::TimerId::Tooltip); },
          [this]() { Invalidate(); } });
    m_appUi.blendCombo.Configure(
        { [this](int index) { SelectComboItem(index); },
          [this](bool captured) { m_windowHost->Capture(captured); },
          [this]() { Invalidate(); } });
    // 静态文案只注入一次：内容属于各面板，控件层不经手。
    // 菜单条上带出 Alt 助记提示（如“图层(T)”）；tooltip 仍用 kMenuTitles 的纯名称。
    m_appUi.menuTitles.reserve(app::kMenuCount);
    for (int i = 0; i < app::kMenuCount; ++i)
    {
        const wchar_t mnemonic = app::kMenuMnemonics[i];
        m_appUi.menuTitles.push_back(mnemonic != L'\0'
                                   ? std::format(L"{}({})", app::kMenuTitles[i], mnemonic)
                                   : std::wstring(app::kMenuTitles[i]));
    }
    // 面板交互回调在这里落成宿主方法；面板只存指针，表由成员长期持有。
    m_appUi.panelCallbacks.scrolled = [this]() { RelayoutPopups(); };
    m_appUi.panelCallbacks.sliderBegin = [this](ui::WidgetId id) { OnSliderBegin(id); };
    m_appUi.panelCallbacks.sliderEdit = [this](ui::WidgetId id, float position)
    { OnSliderEdit(id, position); };
    m_appUi.panelCallbacks.sliderEnd = [this](ui::WidgetId id, bool cancelled)
    { OnSliderEnd(id, cancelled); };
    m_appUi.panelCallbacks.colorEdited = [this](float hue, float saturation, float value, float alpha)
    { ApplyColorPanelEdit(hue, saturation, value, alpha); };
    m_appUi.panelCallbacks.paintNavigator = [this](gfx::UiRenderer& renderer, const gfx::Rect& content,
                                             float scale)
    { PaintNavigatorContent(renderer, content, scale); };
    m_appUi.panelCallbacks.toolTitles =
        std::vector<std::wstring>(std::begin(app::kToolTitles), std::end(app::kToolTitles));
    // 图形与工具序号的对应关系留在应用侧：框架面板只按序号取，不知道哪个图标属于哪支笔。
    m_appUi.panelCallbacks.toolIcons.reserve(app::kToolCount);
    for (int tool = 0; tool < app::kToolCount; ++tool)
    {
        m_appUi.panelCallbacks.toolIcons.push_back(app::GlyphForTool(tool));
    }
    PanelAssembly::Wire({ m_appUi.colorChipPanel, m_appUi.toolPanel, m_appUi.propertiesPanel, m_appUi.layersPanel,
                          m_appUi.navigatorPanel, m_appUi.colorPanel, m_appUi.historyPanel, m_appUi.statusBarPanel },
                        &m_appUi.panelCallbacks);
    // 三个框架面板的控件 id 由本应用分配：面板只按槽位取（base + slot），
    // 数字本身的含义是这里的事。下面几条静态断言把槽位顺序钉在 id 表上。
    static_assert(app::widget::kColorSwatch ==
                      app::widget::kColorBase + ColorChipPanel::kPrimarySlot,
                  "色块面板的前景槽位与 id 表不一致");
    static_assert(app::widget::kColorSecondary ==
                      app::widget::kColorBase + ColorChipPanel::kSecondarySlot,
                  "色块面板的背景槽位与 id 表不一致");
    static_assert(app::widget::kColorSwap ==
                      app::widget::kColorBase + ColorChipPanel::kSwapSlot,
                  "色块面板的交换槽位与 id 表不一致");
    static_assert(app::widget::kProcessingCancel ==
                      app::widget::kStatusBase + StatusBarPanel::kCancelSlot,
                  "状态栏的取消槽位与 id 表不一致");
    // 色块只占段头那三个数字，后面的颜色面板从第四格起，别让两块挤在一起。
    static_assert(app::widget::kColorBase + ColorChipPanel::kSlots ==
                      app::widget::kColorPanelBase,
                  "色块段与颜色面板的起点不衔接");
    static_assert(app::widget::kColorViewWheel ==
                          app::widget::kColorPanelBase + ui::ColorPanel::kViewWheelSlot &&
                      app::widget::kColorViewHsv ==
                          app::widget::kColorPanelBase + ui::ColorPanel::kViewHsvSlot &&
                      app::widget::kColorViewPalette ==
                          app::widget::kColorPanelBase + ui::ColorPanel::kViewPaletteSlot &&
                      app::widget::kColorScroll ==
                          app::widget::kColorPanelBase + ui::ColorPanel::kScrollSlot &&
                      app::widget::kColorBarBase ==
                          app::widget::kColorPanelBase + ui::ColorPanel::kBarSlot,
                  "颜色面板的槽位与 id 表不一致");
    static_assert(ui::kColorBarCount <= static_cast<int>(app::widget::kColorBarSlots),
                  "颜色滑轨数量超出 id 表预留的格数");
    static_assert(app::widget::kNavigatorView ==
                      app::widget::kNavigatorBase + NavigatorPanel::kContentSlot,
                  "导航器的内容槽位与 id 表不一致");
    static_assert(app::widget::kNavigatorFloat ==
                      app::widget::kNavigatorBase + NavigatorPanel::kFloatSlot,
                  "导航器的浮出槽位与 id 表不一致");
    m_appUi.colorChipPanel->SetIdBase(app::widget::kColorBase);
    // 颜色面板要三段 id：自己那段、色板格子那段、“加入当前色”那一格。
    m_appUi.colorPanel->SetIds({ app::widget::kColorPanelBase, app::widget::kPaletteBase,
                           app::widget::kPaletteAdd });
    // 视图开关与色板格子只报"点了哪一个"，动作仍是下面这些老逻辑。
    m_appUi.colorPanel->SetClickCallback(&Application::OnColorPanelClick, this);
    m_appUi.navigatorPanel->SetIdBase(app::widget::kNavigatorBase);
    m_appUi.layersPanel->SetIdBase(app::widget::kLayerBase);
    m_appUi.historyPanel->SetIdBase(app::widget::kHistoryBase);
    m_appUi.layersPanel->List().ConfigureInteraction({
        [this](uint32_t rowId)
        {
            const int index = LayerIndexOfId(rowId);
            if (index >= 0)
            {
                ActivateWidget(LayerWidget(index));
            }
        },
        [this](uint32_t rowId)
        {
            const int index = LayerIndexOfId(rowId);
            if (index >= 0)
            {
                BeginLayerRename(index);
            }
        },
        [this](uint32_t rowId)
        {
            const int index = LayerIndexOfId(rowId);
            if (index >= 0 && !IsLayerSelected(index))
            {
                SelectOnlyLayer(index);
                m_uiHost.Widgets().SetFocused(LayerWidget(index));
                BuildLayout();
            }
        },
        [this](uint32_t rowId, int slot)
        {
            const int from = LayerIndexOfId(rowId);
            if (from < 0)
            {
                return;
            }
            m_document.SetActiveLayer(from);
            ApplyLayerReorder(LayerDragBlocks(from), from, slot);
            BuildLayout();
        },
        [this](bool captured) { m_windowHost->Capture(captured); },
        [this]() { Invalidate(); },
    });
    // 双击判定的时窗跟系统设置走：面板自己不碰平台，值由宿主采一次给它。
    const uint32_t doubleClickTime = m_windowHost->DoubleClickTime();
    const gfx::Point doubleClickSize = m_windowHost->DoubleClickSize();
    m_appUi.layersPanel->List().SetDoubleClickWindow(doubleClickTime,
                                               static_cast<float>(doubleClickSize.x),
                                               static_cast<float>(doubleClickSize.y));
    m_appUi.layoutCtrl.SetDoubleClick(doubleClickTime, doubleClickSize.x, doubleClickSize.y);
    m_appUi.dialog.Configure({
        [this](int previous, int current)
        {
            CancelImeComposition();
            if (previous >= 0 && previous != current)
            {
                NormalizeDialogFields();
            }
            if (current >= 0 && m_appUi.dialog.FocusedEdit() != nullptr)
            {
                StartCaretBlink();
            }
            else
            {
                StopCaretBlink();
            }
            Invalidate();
        },
        [this]()
        {
            OnDialogFieldEdited();
            StartCaretBlink();
            Invalidate();
        },
        [this](int row, bool trailing, int item) { SelectDialogChoice(row, trailing, item); },
        [this](int, float x, float y, bool shift)
        {
            BeginTextSelection(static_cast<int>(x), static_cast<int>(y), shift);
        },
        [this](int) { OpenDialogColorPicker(); },
        [this](int command) { ExecuteMenuCommand(command); },
        [this]() { ExecuteMenuCommand(static_cast<int>(Command::DialogCancel)); },
        [this](bool captured) { m_windowHost->Capture(captured); },
        [this]() { Invalidate(); },
    });
    m_appUi.navigatorPanel->SetDoubleClickMs(std::chrono::milliseconds(doubleClickTime));
    // 文本选择的连击判定同理：系统参数由宿主采一次推下去。
    m_appUi.textSelection.SetDoubleClickWindow(doubleClickTime, doubleClickSize.x, doubleClickSize.y);
    m_appUi.renameEdit.SetId(app::widget::kInlineRename);
    m_appUi.renameEdit.SetDoubleClickWindow(doubleClickTime, doubleClickSize.x, doubleClickSize.y);
    m_appUi.renameEdit.Configure({
        [this](uint32_t layerId, std::wstring_view name) { CommitLayerRename(layerId, name); },
        [this](uint32_t layerId) { CancelLayerRename(layerId); },
        [this](int direction) { CycleFocus(direction); },
        [this](bool captured) { m_windowHost->Capture(captured); },
        [this](bool running)
        {
            if (running)
            {
                StartCaretBlink();
            }
            else
            {
                StopCaretBlink();
            }
        },
        [this]() { Invalidate(); },
    });
    m_appUi.statusBarPanel->SetIdBase(app::widget::kStatusBase);
    m_appUi.toolPanel->SetIdBase(app::widget::kToolBase);
    // 属性面板只认行描述里的 id；它自己独占的只有滚动条那一个槽位。
    static_assert(app::widget::kPropertiesScroll ==
                      app::widget::kPropertiesBase + ui::PropertiesPanel::kScrollSlot,
                  "属性面板的滚动条槽位与 id 表不一致");
    m_appUi.propertiesPanel->SetIdBase(app::widget::kPropertiesBase);
    // 启动为空白工作区：不预建文档会话，首个文档在新建/打开时才加入标签栏。
    // 仍保留一份无标签的暂存 Document，保证空状态下各编辑路径有合法对象可引用。
    m_document.SetName(app::kUntitledDocumentName);
    m_documentSessions.reserve(app::widget::kDocumentSlots);
    // 工具对象按 kTools 表造好，之后切工具只是改下标。
    CreateTools();
    // 历史栈只管排队与裁剪；快照的读写仍归宿主，控制器经回调驱动。
    m_historyCtrl.SetHandlers([this]() { return CaptureSnapshot(); },
                              [this](const EditorSnapshot& snapshot)
                              { RestoreSnapshot(snapshot); },
                              [this](const std::vector<PixelPatch>& patches, bool redo)
                              { ApplyPixelPatches(patches, redo); });
    ConfigurePopups();
}

void Application::ConfigurePopups()
{
    {
        ui::PopupStack::Entry entry;
        entry.owner = &m_appUi.menu;
        entry.closes = { &m_appUi.contextMenu };
        entry.pointerDownWhenClosed = true;
        entry.isOpen = [this]() { return m_appUi.menu.IsOpen(); };
        entry.close = [this]() { m_appUi.menu.Close(); };
        entry.pointerDown = [this](const ui::PointerInput& in)
        {
            return m_appUi.menu.PointerDown(static_cast<float>(static_cast<int>(in.x)),
                                      static_cast<float>(static_cast<int>(in.y))) !=
                   ui::MenuBar::InputResult::Ignore;
        };
        entry.pointerMove = [this](const ui::PointerInput& in)
        {
            return m_appUi.menu.PointerMove(static_cast<float>(static_cast<int>(in.x)),
                                      static_cast<float>(static_cast<int>(in.y))) !=
                   ui::MenuBar::InputResult::Ignore;
        };
        entry.pointerUp = [this](const ui::PointerInput& in)
        {
            return m_appUi.menu.PointerUp(static_cast<float>(static_cast<int>(in.x)),
                                    static_cast<float>(static_cast<int>(in.y))) !=
                   ui::MenuBar::InputResult::Ignore;
        };
        entry.cancelPointer = [this]() { m_appUi.menu.ClearPress(); };
        entry.pointerLeave = [this]() { m_appUi.menu.PointerLeave(); };
        entry.cursorAt = [this](float x, float y) -> std::optional<ui::CursorKind>
        {
            return m_appUi.menu.PopupCursorAt(x, y);
        };
        entry.wheel = [this](float) { return m_appUi.menu.IsOpen(); };
        entry.relayout = [this](const gfx::Rect& bounds) { m_appUi.menu.Relayout(bounds); };
        entry.draw = [this](const ui::WidgetDrawContext& context)
        {
            m_appUi.menu.Draw(context.renderer, context.text, context.theme);
        };
        m_appUi.popups.Add(std::move(entry));
    }
    {
        ui::PopupStack::Entry entry;
        entry.owner = &m_appUi.blendCombo;
        entry.closes = { &m_appUi.menu, &m_appUi.colorPicker };
        entry.isOpen = [this]() { return m_appUi.blendCombo.IsOpen(); };
        entry.close = [this]() { m_appUi.blendCombo.Close(); };
        entry.pointerDown = [this](const ui::PointerInput& in)
        {
            return m_appUi.blendCombo.PointerDown(static_cast<float>(static_cast<int>(in.x)),
                                            static_cast<float>(static_cast<int>(in.y))) !=
                   ui::ComboInputResult::Ignore;
        };
        entry.pointerMove = [this](const ui::PointerInput& in)
        {
            const auto result = m_appUi.blendCombo.PointerMove(
                static_cast<float>(static_cast<int>(in.x)),
                static_cast<float>(static_cast<int>(in.y)));
            if (result == ui::ComboInputResult::Ignore)
            {
                return false;
            }
            m_uiHost.SetHovered(ui::kNoWidget);
            return true;
        };
        entry.pointerUp = [this](const ui::PointerInput& in)
        {
            return m_appUi.blendCombo.PointerUp(static_cast<float>(static_cast<int>(in.x)),
                                          static_cast<float>(static_cast<int>(in.y))) !=
                   ui::ComboInputResult::Ignore;
        };
        entry.cancelPointer = [this]() { m_appUi.blendCombo.OnPointerCancel(); };
        entry.pointerLeave = [this]() { m_appUi.blendCombo.PointerLeave(); };
        entry.cursorAt = [this](float x, float y) -> std::optional<ui::CursorKind>
        {
            return m_appUi.blendCombo.PopupCursorAt(x, y);
        };
        entry.wheel = [this](float delta)
        {
            m_appUi.blendCombo.ScrollByItems(-static_cast<int>(delta) * 3);
            return true;
        };
        entry.relayout = [this](const gfx::Rect& bounds)
        {
            if (!m_appUi.blendCombo.IsOpen() || m_appUi.root == nullptr)
            {
                return;
            }
            gfx::Rect row{};
            if (!m_appUi.root->FindWidget(app::widget::kComboBlend, &row))
            {
                CloseCombo();
                return;
            }
            const float scroll = m_appUi.propertiesPanel->Scroll().Offset();
            row.top -= scroll;
            row.bottom -= scroll;
            m_appUi.blendCombo.Open(ui::layout::ComboControl(row, m_uiHost.DpiScale()), m_uiHost.DpiScale(),
                              m_uiHost.ThemeRef(), m_uiHost.Text(), bounds);
        };
        entry.draw = [this](const ui::WidgetDrawContext& context)
        {
            m_appUi.blendCombo.Draw(context.renderer, context.text, context.theme);
        };
        m_appUi.popups.Add(std::move(entry));
    }
    {
        ui::PopupStack::Entry entry;
        entry.owner = &m_appUi.renameEdit;
        entry.textInput = &m_appUi.renameEdit;
        entry.closes = { &m_appUi.menu, &m_appUi.blendCombo, &m_appUi.colorPicker, &m_appUi.contextMenu };
        entry.modal = true;
        entry.dismissible = false;
        entry.isOpen = [this]() { return m_appUi.renameEdit.IsActive(); };
        entry.close = [this]() { m_appUi.renameEdit.Close(); };
        entry.pointerDown = [this](const ui::PointerInput& in)
        {
            SyncLayerRenameEdit();
            return m_appUi.renameEdit.OnPointerDown(in);
        };
        entry.pointerMove = [this](const ui::PointerInput& in)
        {
            SyncLayerRenameEdit();
            m_appUi.renameEdit.OnPointerMove(in);
            return true;
        };
        entry.pointerUp = [this](const ui::PointerInput& in)
        {
            m_appUi.renameEdit.OnPointerUp(in);
            return true;
        };
        entry.cancelPointer = [this]() { m_appUi.renameEdit.OnPointerCancel(); };
        entry.cursorAt = [this](float x, float y) -> std::optional<ui::CursorKind>
        {
            return m_appUi.renameEdit.PopupCursorAt(x, y);
        };
        entry.wheel = [this](float)
        {
            CommitLayerRename();
            return false;
        };
        entry.relayout = [this](const gfx::Rect&) { SyncLayerRenameEdit(); };
        entry.draw = [this](const ui::WidgetDrawContext& context) { m_appUi.renameEdit.Draw(context); };
        m_appUi.popups.Add(std::move(entry));
    }
    {
        ui::PopupStack::Entry entry;
        entry.owner = &m_appUi.dialog;
        entry.textInput = &m_appUi.dialog;
        entry.closes = { &m_appUi.menu, &m_appUi.blendCombo, &m_appUi.contextMenu, &m_appUi.colorPicker,
                         &m_appUi.palette, &m_appUi.keymap };
        entry.modal = true;
        entry.dismissible = false;
        entry.isOpen = [this]() { return m_appUi.dialog.IsOpen(); };
        entry.close = [this]() { CloseDialog(); };
        entry.pointerDown = [this](const ui::PointerInput& in) { return m_appUi.dialog.OnPointerDown(in); };
        entry.pointerMove = [this](const ui::PointerInput& in)
        {
            m_appUi.dialog.OnPointerMove(in);
            return true;
        };
        entry.pointerUp = [this](const ui::PointerInput& in)
        {
            m_appUi.dialog.OnPointerUp(in);
            return true;
        };
        entry.cancelPointer = [this]() { m_appUi.dialog.CancelPointer(); };
        entry.pointerLeave = [this]() { m_appUi.dialog.PointerLeave(); };
        entry.cursorAt = [this](float x, float y) -> std::optional<ui::CursorKind>
        {
            return m_appUi.dialog.CursorAt(x, y);
        };
        entry.wheel = [](float) { return true; };
        entry.relayout = [this](const gfx::Rect& bounds)
        {
            if (!m_appUi.dialog.IsOpen())
            {
                return;
            }
            m_appUi.dialog.Relayout(m_uiHost.DpiScale(), m_uiHost.ThemeRef(), m_uiHost.Text(), bounds);
            if (m_textInput.ActiveTarget() == &m_appUi.dialog)
            {
                m_windowHost->SyncImeWindow();
            }
        };
        entry.draw = [this](const ui::WidgetDrawContext& context)
        {
            if (m_appUi.newDoc.open)
            {
                m_appUi.dialog.SetFieldSwatch(kNewDocRowBackground, NewDocumentSwatchColor(),
                                        m_appUi.newDoc.colorPick && m_appUi.colorPicker.IsOpen());
            }
            else if (m_appUi.background.open)
            {
                m_appUi.dialog.SetFieldSwatch(kBackgroundRowColor, m_appUi.background.SwatchColor(),
                                        m_appUi.background.colorPick && m_appUi.colorPicker.IsOpen());
            }
            else if (m_appUi.filter.IsOutline())
            {
                m_appUi.dialog.SetFieldSwatch(kOutlineRowColor, m_appUi.filter.outlineColor,
                                              m_appUi.filter.outlineColorPick &&
                                                  m_appUi.colorPicker.IsOpen());
            }
            m_appUi.dialog.SetCaretVisible(m_appUi.caretVisible);
            m_appUi.dialog.Draw(context);
        };
        m_appUi.popups.Add(std::move(entry));
    }
    {
        ui::PopupStack::Entry entry;
        entry.owner = &m_appUi.colorPicker;
        entry.closes = { &m_appUi.menu, &m_appUi.blendCombo, &m_appUi.contextMenu };
        entry.isOpen = [this]() { return m_appUi.colorPicker.IsOpen(); };
        entry.close = [this]() { CloseColorPicker(); };
        entry.pointerDown = [this](const ui::PointerInput& in)
        {
            const int x = static_cast<int>(in.x);
            const int y = static_cast<int>(in.y);
            if (BeginColorPickerPointer(x, y))
            {
                return true;
            }
            if (!m_appUi.colorPicker.Bounds().Contains(in.x, in.y))
            {
                CloseColorPicker();
            }
            return true;
        };
        entry.pointerMove = [this](const ui::PointerInput& in)
        {
            if (m_appUi.colorPicker.IsDragging())
            {
                UpdateColorPickerPointer(static_cast<int>(in.x), static_cast<int>(in.y));
                return true;
            }
            if (m_appUi.dialog.IsOpen())
            {
                return false;
            }
            m_uiHost.SetHovered(ui::kNoWidget);
            return true;
        };
        entry.pointerUp = [this](const ui::PointerInput&)
        {
            EndColorPickerPointer();
            return true;
        };
        entry.cancelPointer = [this]() { CancelColorPickerPointer(); };
        entry.cursorAt = [this](float x, float y) -> std::optional<ui::CursorKind>
        {
            return m_appUi.colorPicker.PopupCursorAt(x, y);
        };
        entry.wheel = [](float) { return true; };
        entry.relayout = [this](const gfx::Rect& bounds) { RelayoutColorPicker(bounds); };
        entry.draw = [this](const ui::WidgetDrawContext& context)
        {
            m_appUi.colorPicker.Draw(context.renderer, context.text, context.theme);
        };
        m_appUi.popups.Add(std::move(entry));
    }
    {
        ui::PopupStack::Entry entry;
        entry.owner = &m_appUi.palette;
        entry.textInput = &m_appUi.palette;
        entry.closes = { &m_appUi.menu, &m_appUi.blendCombo, &m_appUi.colorPicker, &m_appUi.keymap, &m_appUi.contextMenu };
        entry.modal = true;
        entry.isOpen = [this]() { return m_appUi.palette.IsOpen(); };
        entry.close = [this]() { CloseCommandPalette(); };
        entry.pointerDown = [this](const ui::PointerInput& in) { return m_appUi.palette.OnPointerDown(in); };
        entry.pointerMove = [this](const ui::PointerInput& in)
        {
            m_appUi.palette.OnPointerMove(in);
            return true;
        };
        entry.pointerUp = [this](const ui::PointerInput& in)
        {
            m_appUi.palette.OnPointerUp(in);
            return true;
        };
        entry.cancelPointer = [this]() { m_appUi.palette.OnPointerCancel(); };
        entry.pointerLeave = [this]() { m_appUi.palette.PointerLeave(); };
        entry.cursorAt = [this](float x, float y) -> std::optional<ui::CursorKind>
        {
            return m_appUi.palette.PopupCursorAt(x, y);
        };
        entry.wheel = [this](float delta)
        {
            m_appUi.palette.Scroll(static_cast<int>(delta));
            return true;
        };
        entry.relayout = [this](const gfx::Rect& bounds)
        {
            m_appUi.palette.Relayout(m_uiHost.DpiScale(), m_uiHost.ThemeRef(), m_uiHost.Text(), bounds);
            if (m_textInput.ActiveTarget() == &m_appUi.palette)
            {
                m_windowHost->SyncImeWindow();
            }
        };
        entry.draw = [this](const ui::WidgetDrawContext& context)
        {
            m_appUi.palette.SetCaretVisible(m_appUi.caretVisible);
            m_appUi.palette.Draw(context);
        };
        m_appUi.popups.Add(std::move(entry));
    }
    {
        ui::PopupStack::Entry entry;
        entry.owner = &m_appUi.keymap;
        entry.textInput = &m_appUi.keymap;
        entry.closes = { &m_appUi.menu, &m_appUi.blendCombo, &m_appUi.colorPicker, &m_appUi.palette, &m_appUi.contextMenu };
        entry.modal = true;
        entry.isOpen = [this]() { return m_appUi.keymap.IsOpen(); };
        entry.close = [this]() { CloseKeymapPanel(); };
        entry.pointerDown = [this](const ui::PointerInput& in)
        {
            SyncKeymapViewport();
            m_appUi.keymap.OnPointerDown(in);
            AfterKeymapInput();
            return true;
        };
        entry.pointerMove = [this](const ui::PointerInput& in)
        {
            SyncKeymapViewport();
            m_appUi.keymap.OnPointerMove(in);
            AfterKeymapInput();
            return true;
        };
        entry.pointerUp = [this](const ui::PointerInput& in)
        {
            m_appUi.keymap.OnPointerUp(in);
            return true;
        };
        entry.cancelPointer = [this]() { m_appUi.keymap.OnPointerCancel(); };
        entry.pointerLeave = [this]() { m_appUi.keymap.PointerLeave(); };
        entry.cursorAt = [this](float x, float y) -> std::optional<ui::CursorKind>
        {
            return m_appUi.keymap.PopupCursorAt(x, y);
        };
        entry.wheel = [this](float delta)
        {
            m_appUi.keymap.Scroll(static_cast<int>(delta));
            return true;
        };
        entry.draw = [this](const ui::WidgetDrawContext& context)
        {
            SyncKeymapViewport();
            m_appUi.keymap.SetCaretVisible(m_appUi.caretVisible);
            m_appUi.keymap.Draw(context);
        };
        m_appUi.popups.Add(std::move(entry));
    }
    {
        ui::PopupStack::Entry entry;
        entry.owner = &m_appUi.contextMenu;
        entry.closes = { &m_appUi.menu };
        entry.modal = true;
        entry.isOpen = [this]() { return m_appUi.contextMenu.IsOpen(); };
        entry.close = [this]() { m_appUi.contextMenu.Close(); };
        entry.pointerDown = [this](const ui::PointerInput& in)
        {
            ResetLayerDrag();
            if (m_appUi.contextMenu.PressItem(in.x, in.y))
            {
                m_windowHost->Capture(true);
            }
            else
            {
                m_appUi.contextMenu.Close();
            }
            Invalidate();
            return true;
        };
        entry.pointerMove = [this](const ui::PointerInput& in)
        {
            m_appUi.contextMenu.UpdateItemHover(in.x, in.y);
            return true;
        };
        entry.pointerUp = [this](const ui::PointerInput& in)
        {
            m_appUi.contextMenu.ReleaseItem(in.x, in.y);
            m_windowHost->Capture(false);
            Invalidate();
            return true;
        };
        entry.cancelPointer = [this]() { m_appUi.contextMenu.Close(); };
        entry.cursorAt = [this](float x, float y) -> std::optional<ui::CursorKind>
        {
            return m_appUi.contextMenu.PopupCursorAt(x, y);
        };
        entry.wheel = [this](float)
        {
            m_appUi.contextMenu.Close();
            return true;
        };
        entry.relayout = [this](const gfx::Rect& bounds) { m_appUi.contextMenu.Relayout(bounds); };
        entry.draw = [this](const ui::WidgetDrawContext& context)
        {
            m_appUi.contextMenu.Draw(context.renderer, context.text, context.theme);
        };
        m_appUi.popups.Add(std::move(entry));
    }
}

Application::~Application()
{
    ShutdownTasks();
    DestroyMainWindow();
    m_comApartment.reset();
}

void Application::BuildLayout()
{
    if (!m_windowHost->NativeWindow())
    {
        return;
    }

    const gfx::Rect bounds = m_windowHost->ClientBounds();

    // 重建会换掉所有区域对象：正在接管指针的面板先收尾，免得留下悬空指针。
    m_appUi.panelInput.Cancel();
    // 登记表里存的是树里的地址，这一轮重建之后全部作废，先清空再重收。
    m_appUi.panelAreas.clear();

    // 展示树由布局控制器给出：修复损坏的存储树、升级标题栏、套用最大化。
    ui::LayoutNode display = m_appUi.layoutCtrl.BuildDisplayTree();

    // 选中集合按 id 存：删层、折叠组之后剔除已不存在的行；
    // 直接改 activeLayer 的操作（新增、撤销等）则把集合收回成单选的当前层。
    m_state.layerSelection.Prune(VisibleLayerIds());
    if (!m_document.Layers().empty())
    {
        m_document.SetActiveLayer(std::clamp(
            m_document.ActiveLayer(), 0, static_cast<int>(m_document.Layers().size()) - 1));
        const uint32_t activeId =
            m_document.Layers()[static_cast<size_t>(m_document.ActiveLayer())].id;
        if (m_state.layerSelection.Empty() ||
            !m_state.layerSelection.IsSelected(activeId))
        {
            SelectOnlyLayer(m_document.ActiveLayer());
        }
    }

    m_appUi.toolbarItems = BuildToolbarItems();
    assert(m_appUi.toolbarItems.size() <= app::widget::kToolbarSlots &&
           "工具栏项数量超出 app::widget::kToolbarBase 预留的 id 段");

    const std::wstring statusText =
        m_appUi.layoutCtrl.Maximized() == area::kRoot
            ? std::wstring{}
            : std::format(L"{}已最大化 · Ctrl+Space 还原", AreaKindName(m_appUi.layoutCtrl.Maximized()));
    // 面板在挂进区域之前先拿到数据：布局期的绘制与命中都不会读到空模型。
    PushPanelModels();

    // 装配层只按区域分发内容；面板内容在这里一次备齐。
    const PanelSet panels{ m_appUi.colorChipPanel, m_appUi.toolPanel, m_appUi.propertiesPanel, m_appUi.layersPanel,
                           m_appUi.navigatorPanel, m_appUi.colorPanel, m_appUi.historyPanel, m_appUi.statusBarPanel };
    PanelWidget content;
    content.windowTitle = m_windowTitle;
    content.menuTitles = m_appUi.menuTitles;
    content.toolbarItems = m_appUi.toolbarItems;
    content.statusText = statusText;
    content.layerRows = BuildLayerRows();
    content.historyRows = BuildHistoryRows();
    content.colorViews = CurrentColorViews();
    content.canUndo = CanUndo();
    content.canRedo = CanRedo();
    m_appUi.root = ui::BuildArea(
        display, [&panels, &content, this](ui::Area& area)
        { PanelAssembly::ConfigureArea(area, panels, content, m_uiHost.ThemeRef()); });
    m_appUi.root->Layout(bounds, m_uiHost.DpiScale(), m_uiHost.ThemeRef());
    // 框架只读根控件树做命中；换树后必须重新登记，旧地址随 unique_ptr 一起作废。
    m_uiHost.SetRoot(m_appUi.root.get());
    SyncDocumentTabs();
    SyncLayerRenameEdit();
    // 分割条、停靠与滚动都借用刚算好的几何；换树之后必须重挂。
    m_appUi.layoutCtrl.Attach(*m_appUi.root, m_uiHost.ThemeRef(), m_uiHost.DpiScale());

    std::vector<ui::WidgetId> focusOrder;
    m_appUi.root->CollectWidgets(focusOrder);
    for (int index = 0; index < static_cast<int>(m_documentSessions.size()); ++index)
    {
        focusOrder.push_back(m_appUi.documentTabs.TabId(index));
        focusOrder.push_back(m_appUi.documentTabs.CloseId(index));
    }
    m_uiHost.Focus().SetOrder(std::move(focusOrder));
    // 面板叶子的几何在 Layout 里定稿，收在此时最稳；顺序与树序一致，
    // 重叠时先命中的那一个与过去从根遍历的结果相同。
    m_appUi.root->CollectPanelAreas(m_appUi.panelAreas);
    m_appUi.layoutCtrl.LayoutPanelScrolls();
    UpdateCanvasView();
    // 布局树重建后控件位置可能全变了，已打开的浮层按新锚点重贴一次。
    RelayoutPopups(bounds);
}

ui::AreaKey Application::AreaKindAt(int x, int y) const
{
    if (m_appUi.root == nullptr)
    {
        return area::kRoot;
    }

    // 叶子区域的矩形互不重叠，按固定顺序查找即可。
    constexpr ui::AreaKey kinds[] = {
        area::kCanvas,    area::kToolPanel, area::kProperties,
        area::kSidePanel, area::kNavigator, area::kHistory,
        area::kColor,     area::kStatusBar, area::kToolbar,
        area::kHeader,
    };
    const float px = static_cast<float>(x);
    const float py = static_cast<float>(y);
    for (const ui::AreaKey kind : kinds)
    {
        const ui::Area* area = m_appUi.root->FindKey(kind);
        if (area != nullptr && area->Bounds().Contains(px, py))
        {
            return kind;
        }
    }
    return area::kRoot;
}

void Application::ToggleAreaMaximized(ui::AreaKey kind)
{
    if (!area::CanMaximize(kind))
    {
        return;
    }

    m_appUi.layoutCtrl.ToggleMaximized(kind);

    ResetTooltip();
    // 最大化同样只是界面偏好：进工作区，不进文档撤销栈。
    BuildLayout();
    SaveWorkspace();
    Invalidate();
    SLG_LOG_INFO("area maximize: {}",
                m_appUi.layoutCtrl.Maximized() == area::kRoot
                    ? "none"
                    : core::ToUtf8(area::Token(m_appUi.layoutCtrl.Maximized())));
}

void Application::ToggleAreaMaximizedFromInput(ui::AreaKey context)
{
    // 右键菜单的目标区域在菜单弹出时确定；快捷键则取鼠标下的区域。
    ui::AreaKey kind = context;
    if (!area::CanMaximize(kind))
    {
        kind = AreaKindAt(m_cursorX, m_cursorY);
    }
    if (!area::CanMaximize(kind))
    {
        kind = area::kCanvas;
    }
    ToggleAreaMaximized(kind);
}

void Application::SetPanelVisible(ui::AreaKey kind, bool visible)
{
    if (!area::IsPanel(kind) || m_appUi.layoutCtrl.Visible(kind) == visible)
    {
        return;
    }
    // 导航器从"隐藏"回来时落在停靠位；要浮出请用专门的切换命令或按钮。
    if (kind == area::kNavigator)
    {
        m_navigatorDocked = true;
        m_state.showNavigator = visible;
    }

    if (!m_appUi.layoutCtrl.SetVisible(kind, visible))
    {
        SLG_LOG_WARN("panel {} failed: {}", core::ToUtf8(area::Token(kind)),
                    visible ? "insert" : "remove");
        return;
    }
    if (kind == area::kSidePanel && !visible)
    {
        ResetLayerDrag();
    }

    // 面板显隐是界面偏好，不是文档改动：只写工作区，不进文档撤销栈，
    // 也就不该让"未保存"提示亮起来。
    CommitLayoutChange();
    SLG_LOG_INFO("panel {}: {}", core::ToUtf8(area::Token(kind)),
                visible ? "shown" : "hidden");
}

void Application::TogglePanelVisible(ui::AreaKey kind)
{
    if (!area::IsPanel(kind))
    {
        return;
    }
    SetPanelVisible(kind, !m_appUi.layoutCtrl.Visible(kind));
}

void Application::CommitLayoutChange()
{
    ResetTooltip();
    BuildLayout();
    SaveWorkspace();
    Invalidate();
}

EditorSnapshot Application::CaptureSnapshot() const
{
    EditorSnapshot snapshot;
    snapshot.layers = m_document.Layers();
    snapshot.activeLayer = m_document.ActiveLayer();
    snapshot.layerSelection.ids = m_state.layerSelection.Ids();
    snapshot.layerSelection.anchor = m_state.layerSelection.Anchor();
    snapshot.layerSelection.active = m_state.layerSelection.Active();
    snapshot.nextLayerNumber = m_document.NextLayerNumber();
    snapshot.documentWidth = m_document.Width();
    snapshot.documentHeight = m_document.Height();
    snapshot.background = m_document.Background();
    // 掩码一经写入就不再原地修改，共享指针足以代表这一步的选区。
    snapshot.selection = m_selection;
    return snapshot;
}

void Application::ResetHistory()
{
    m_historyCtrl.Reset();
}

void Application::RecordHistory(std::wstring label)
{
    RecordHistory({}, std::move(label));
}

void Application::RecordHistory(std::vector<PixelPatch> patches, std::wstring label)
{
    MarkDocumentDirty();
    m_historyCtrl.Record(std::move(patches), std::move(label));
}

void Application::ApplyPixelPatches(const std::vector<PixelPatch>& patches, bool redo)
{
    if (patches.empty())
    {
        return;
    }
    for (const PixelPatch& patch : patches)
    {
        // 补丁按图层 id 定位：撤销会换回旧结构，下标可能已经变了。
        const int index = LayerIndexOfId(patch.layerId);
        if (index < 0)
        {
            continue;
        }
        paint::BitmapLayer* pixels = LayerPixels(index);
        if (pixels == nullptr)
        {
            // 撤销方向：该层此刻是"未分配"状态，整层透明，没什么可写回。
            // 重做方向：结构还原把像素换回了空指针，这一笔要重新分配才贴得上。
            if (!redo || !EnsureLayerPixels(m_document.Layers()[static_cast<size_t>(index)]))
            {
                continue;
            }
            pixels = LayerPixels(index);
            if (pixels == nullptr)
            {
                continue;
            }
        }
        const std::vector<uint8_t>& source = redo ? patch.after : patch.before;
        // WriteArea 会把区域并进脏矩形，画布下一帧就会重新上传这一片。
        pixels->WriteArea(patch.left, patch.top, patch.right, patch.bottom, source.data());
    }
    Invalidate();
}

void Application::RestoreSnapshot(const EditorSnapshot& snapshot)
{
    ++m_contentRevision;
    // 还原会替换图层与布局，进行中的重命名/拖拽必须当场收掉，否则句柄指向旧数据。
    if (m_appUi.renameEdit.IsActive())
    {
        EndLayerRename();
    }
    // 撤销/重做会换掉整个图层数组，文字编辑会话直接作废，不能再往旧图层里写。
    if (m_appUi.textEditLayer >= 0)
    {
        EndTextEdit();
    }
    EndDragSession();

    m_document.Layers() = snapshot.layers;
    const int layerCount = static_cast<int>(m_document.Layers().size());
    m_document.SetActiveLayer(
        layerCount > 0 ? std::clamp(snapshot.activeLayer, 0, layerCount - 1) : 0);
    m_state.layerSelection.SetState(snapshot.layerSelection.ids, snapshot.layerSelection.anchor,
                                    snapshot.layerSelection.active);
    m_document.SetNextLayerNumber(snapshot.nextLayerNumber);

    // 文档尺寸属于快照的一部分：撤销改画布/旋转后要换回去，并重新适配视图。
    const bool documentSizeChanged = snapshot.documentWidth != m_document.Width() ||
                                     snapshot.documentHeight != m_document.Height();
    if (snapshot.documentWidth > 0 && snapshot.documentHeight > 0)
    {
        m_document.SetSize(snapshot.documentWidth, snapshot.documentHeight);
    }
    m_document.SetBackground(snapshot.background);
    if (documentSizeChanged)
    {
        m_viewInitialized = false;
        m_viewAutoFit = true;
    }

    // 选区跟着快照走：撤销/重做既可能改掩码内容，也可能换回另一个文档尺寸。
    RestoreSelection(snapshot.selection);

    // 撤销可能把某层换回另一块位图（合并、剪贴板粘贴都会整块替换），
    // 纹理缓存与缩略图内容都不可信：纹理整块重建，缩略图清掉版本号后重算，
    // 但保留纹理对象本身，避免行里的指针悬空。
    DiscardLayerTextures();
    m_layerThumbnailRevision.clear();
    m_layerThumbnailCache.clear();
    InvalidateComposite();

    // 图层表变了，面板内容跟着重建（行数、滚动范围、属性面板的「形状」节）；
    // 布局不随撤销变化，重建只是把滚动偏移夹回新的内容范围。
    RefreshShapeSelection();
    CommitLayoutChange();
}

bool Application::CanUndo() const
{
    return m_historyCtrl.CanUndo();
}

bool Application::CanRedo() const
{
    return m_historyCtrl.CanRedo();
}

bool Application::Undo()
{
    // 还在输入的文字先落成一步历史，否则这次撤销会把没提交的编辑卷进去。
    if (m_appUi.textEditLayer >= 0)
    {
        CommitTextEdit();
    }
    return m_historyCtrl.Undo();
}

bool Application::Redo()
{
    if (m_appUi.textEditLayer >= 0)
    {
        CommitTextEdit();
    }
    return m_historyCtrl.Redo();
}

ui::AreaKey Application::ResolveActionArea(ui::AreaKey context) const
{
    if (context != area::kRoot)
    {
        return context;
    }
    const ui::AreaKey hovered = AreaKindAt(m_cursorX, m_cursorY);
    return hovered != area::kRoot ? hovered : area::kCanvas;
}

void Application::SplitArea(ui::AreaKey target, ui::SplitAxis axis)
{
    if (axis == ui::SplitAxis::None)
    {
        return;
    }
    const ui::AreaKey added = m_appUi.layoutCtrl.NextHiddenPanel();
    if (added == area::kRoot)
    {
        SLG_LOG_INFO("area split skipped: all panels are already on screen");
        return;
    }
    if (!m_appUi.layoutCtrl.Split(target, axis, added))
    {
        SLG_LOG_INFO("area split failed: {} + {}", core::ToUtf8(area::Token(target)),
                    core::ToUtf8(area::Token(added)));
        return;
    }

    RecordHistory(L"分割区域");
    CommitLayoutChange();
    SLG_LOG_INFO("area split: {} + {} ({})", core::ToUtf8(area::Token(target)),
                core::ToUtf8(area::Token(added)),
                axis == ui::SplitAxis::Horizontal ? "left-right" : "top-bottom");
}

void Application::BeginPanelDrag(ui::AreaKey kind, int x, int y)
{
    // 阈值之前什么都不改：单击标题条仍然是单击（双击切最大化走的是同一条路径）。
    if (!m_appUi.layoutCtrl.BeginDockDrag(kind, static_cast<float>(x), static_cast<float>(y),
                                    kPanelDragThreshold * m_uiHost.DpiScale()))
    {
        return;
    }
    m_uiHost.Widgets().SetPressed(ui::kNoWidget);
    ResetTooltip();
    m_uiHost.SetHovered(ui::kNoWidget);
    m_windowHost->Capture(true);
}

void Application::UpdatePanelDrag(int x, int y)
{
    // 阈值判断与落点解析都在框架里；这里只关心"要不要重绘"。
    if (m_appUi.layoutCtrl.MoveDockDrag(static_cast<float>(x), static_cast<float>(y)))
    {
        Invalidate();
    }
}

void Application::EndPanelDrag(bool commit)
{
    const bool dragging = m_appUi.layoutCtrl.DockDragging();
    const ui::AreaKey source = m_appUi.layoutCtrl.DockSource();
    const ui::DockTarget target = m_appUi.layoutCtrl.DockTarget();
    // End 无论成败都会结束会话：落点无效时结构不动，松开就是取消。
    const bool moved = m_appUi.layoutCtrl.EndDockDrag(commit);
    if (!moved)
    {
        if (commit && dragging)
        {
            SLG_LOG_INFO("panel drag skipped: {} beside {}",
                        core::ToUtf8(area::Token(source)),
                        core::ToUtf8(area::Token(target.kind)));
        }
        Invalidate();
        return;
    }

    // 重排会改变树的形状，先退出最大化再提交，避免显示子树与存储树对不上。
    m_appUi.layoutCtrl.ClearMaximized();
    CommitLayoutChange();
    SLG_LOG_INFO("panel drag: {} {} {} ({})", core::ToUtf8(area::Token(source)),
                target.before ? "before" : "after", core::ToUtf8(area::Token(target.kind)),
                target.axis == ui::SplitAxis::Horizontal ? "left-right" : "top-bottom");
}

void Application::DrawPanelDragOverlay()
{
    const gfx::Rect client = m_windowHost->ClientBounds();
    m_appUi.layoutCtrl.DrawDockOverlay(m_uiHost.Renderer(), m_uiHost.Text(), m_uiHost.ThemeRef(), m_uiHost.DpiScale(), client);
}

void Application::ResetLayout()
{
    // 默认布局里导航器是浮动卡片：重置时先摘掉停靠叶，浮出状态保持"显示"。
    m_navigatorDocked = false;
    m_appUi.navigatorPanel->SetCollapsed(false);
    m_appUi.navigatorPanel->SetCorner(1);
    m_appUi.layoutCtrl.Reset();
    // 重置布局也把视图交回程序托管：画布尺寸会变，顺带重新居中一次。
    m_viewAutoFit = true;
    CommitLayoutChange();
    SLG_LOG_INFO("layout reset to defaults");
}

void Application::ActivateWidget(ui::WidgetId id)
{
    ActivateWidget(id, m_windowHost->Modifiers());
}

void Application::ActivateWidget(ui::WidgetId id, const ui::KeyModifiers& modifiers)
{
    // 简单动作集中成表：id → 动作，新增同类按钮只需追加一条，不再补 else-if。
    const auto runTableAction = [this](ui::WidgetId widgetId) -> bool
    {
        enum class Action
        {
            Undo,
            Redo,
            NewLayerGroup,
            NewLayer,
            NewVectorLayer,
            DeleteLayer,
            ToggleClipMask,
            FloatNavigator,
            ToggleGrid,
            ApplyShapeColor,
            SwapColors,
            AddPaletteColor,
            CancelProcessing,
        };
        struct Entry
        {
            ui::WidgetId id;
            Action action;
        };
        static constexpr Entry kEntries[] = {
            { app::widget::kHistoryUndo, Action::Undo },
            { app::widget::kHistoryRedo, Action::Redo },
            { app::widget::kLayerGroup, Action::NewLayerGroup },
            { app::widget::kLayerAdd, Action::NewLayer },
            { app::widget::kLayerNewVector, Action::NewVectorLayer },
            { app::widget::kLayerRemove, Action::DeleteLayer },
            { app::widget::kLayerClipMask, Action::ToggleClipMask },
            { app::widget::kNavigatorFloat, Action::FloatNavigator },
            { app::widget::kCheckGrid, Action::ToggleGrid },
            { app::widget::kShapeColorRow, Action::ApplyShapeColor },
            { app::widget::kColorSwap, Action::SwapColors },
            { app::widget::kPaletteAdd, Action::AddPaletteColor },
            { app::widget::kProcessingCancel, Action::CancelProcessing },
        };
        for (const Entry& entry : kEntries)
        {
            if (entry.id != widgetId)
            {
                continue;
            }
            switch (entry.action)
            {
            case Action::Undo:
                Undo();
                break;
            case Action::Redo:
                Redo();
                break;
            case Action::NewLayerGroup:
                CreateLayerGroup();
                break;
            case Action::NewLayer:
                AddLayer();
                break;
            case Action::NewVectorLayer:
                AddVectorLayer();
                break;
            case Action::DeleteLayer:
                RemoveActiveLayer();
                break;
            case Action::ToggleClipMask:
                ToggleClipMask();
                break;
            case Action::FloatNavigator:
                FloatNavigator();
                break;
            case Action::ToggleGrid:
                ToggleGrid();
                break;
            case Action::ApplyShapeColor:
                ApplyShapeColor();
                break;
            case Action::SwapColors:
                SwapColors();
                break;
            case Action::AddPaletteColor:
                AddPaletteColor();
                break;
            case Action::CancelProcessing:
                CancelProcessingTask();
                break;
            }
            return true;
        }
        return false;
    };

    if (const int index = m_appUi.documentTabs.TabIndex(id); index >= 0)
    {
        ActivateDocument(index);
        return;
    }
    if (const int index = m_appUi.documentTabs.CloseIndex(id); index >= 0)
    {
        RequestCloseDocument(index);
        return;
    }
    if (id >= app::widget::kToolBase && id < app::widget::kToolBase + app::kToolCount)
    {
        SelectTool(static_cast<int>(id - app::widget::kToolBase));
    }
    else if (id >= app::widget::kToolbarBase && !m_appUi.toolbarItems.empty() &&
             id < app::widget::kToolbarBase + m_appUi.toolbarItems.size())
    {
        const ui::ToolbarItem& item = m_appUi.toolbarItems[id - app::widget::kToolbarBase];
        if (!item.separator && item.enabled)
        {
            ExecuteMenuCommand(item.command);
        }
        return;
    }
    else if (const int layerIndex = LayerIndexFromWidget(id); layerIndex >= 0)
    {
        // Ctrl 切选、Shift 从锚点连选，其余情况单选；点击和键盘回车共用。
        SelectLayer(layerIndex, modifiers.control ? ui::SelectionModel::Mode::Toggle
                                                 : (modifiers.shift ? ui::SelectionModel::Mode::Range
                                                                    : ui::SelectionModel::Mode::Replace));
        SLG_LOG_INFO("layer selected: {} ({} selected)",
                    core::ToUtf8(m_document.Layers()[static_cast<size_t>(layerIndex)].name),
                    m_state.layerSelection.Count());
    }
    else if (const int actionIndex = LayerRowActionIndex(id); actionIndex >= 0)
    {
        app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(actionIndex)];
        const bool lock = id >= ui::ListView::kRowLockBase;
        if (lock)
        {
            layer.locked = !layer.locked;
        }
        else
        {
            layer.visible = !layer.visible;
        }
        SLG_LOG_INFO("layer {}: {} ({})", lock ? "lock" : "visibility",
                    core::ToUtf8(layer.name), lock ? layer.locked : layer.visible);
        RecordHistory(lock ? L"图层锁定" : L"图层可见性");
        // 行内图标与整行明暗都来自行模型，重建后才会刷新。
        BuildLayout();
        Invalidate();
        return;
    }
    else if (const int step = HistoryStepFromWidget(id); step >= 0)
    {
        JumpToHistory(step);
        return;
    }
    else if (runTableAction(id))
    {
        return;
    }
    else if (id == ui::kWindowMinimize)
    {
        m_windowHost->Minimize();
        return;
    }
    else if (id == ui::kWindowMaximize)
    {
        m_windowHost->ToggleMaximize();
        return;
    }
    else if (id == ui::kWindowClose)
    {
        m_windowHost->Close();
        return;
    }
    else if (id == app::widget::kSectionBrush || id == app::widget::kSectionLayer ||
             id == app::widget::kSectionText || id == app::widget::kSectionGradient ||
             id == app::widget::kSectionShape)
    {
        bool* expanded = &m_state.brushSectionExpanded;
        const char* section = "brush";
        switch (id)
        {
        case app::widget::kSectionLayer:
            expanded = &m_state.layerSectionExpanded;
            section = "layer";
            break;
        case app::widget::kSectionText:
            expanded = &m_state.textSectionExpanded;
            section = "text";
            break;
        case app::widget::kSectionGradient:
            expanded = &m_state.gradientSectionExpanded;
            section = "gradient";
            break;
        case app::widget::kSectionShape:
            expanded = &m_state.shapeSectionExpanded;
            section = "shape";
            break;
        default:
            break;
        }
        *expanded = !*expanded;
        SLG_LOG_INFO("section {} {}", section, *expanded ? "expanded" : "collapsed");
        BuildLayout();
        Invalidate();
        return;
    }
    else if (id == app::widget::kTextFontRow || id == app::widget::kTextAlignRow ||
             id == app::widget::kCheckTextBold || id == app::widget::kCheckTextItalic)
    {
        if (id == app::widget::kTextFontRow)
        {
            const int count = static_cast<int>(std::size(app::kTextFonts));
            int index = 0;
            for (int i = 0; i < count; ++i)
            {
                if (m_state.textFamily == app::kTextFonts[i])
                {
                    index = i;
                    break;
                }
            }
            m_state.textFamily = app::kTextFonts[(index + 1) % count];
            SLG_LOG_INFO("text font: {}", core::ToUtf8(m_state.textFamily));
        }
        else if (id == app::widget::kTextAlignRow)
        {
            m_state.textAlign = (std::clamp(m_state.textAlign, 0, 2) + 1) % 3;
        }
        else if (id == app::widget::kCheckTextBold)
        {
            m_state.textBold = !m_state.textBold;
        }
        else
        {
            m_state.textItalic = !m_state.textItalic;
        }
        ApplyTextToolSettingsToEdit();
        Invalidate();
        return;
    }
    else if (id == app::widget::kCheckGradientRadial)
    {
        m_state.gradientRadial = !m_state.gradientRadial;
        SLG_LOG_INFO("gradient radial: {}", m_state.gradientRadial);
        Invalidate();
        return;
    }
    else if (id == app::widget::kComboBlend)
    {
        if (m_appUi.blendCombo.IsOpen())
        {
            CloseCombo();
        }
        else
        {
            OpenCombo();
        }
        return;
    }
    else if (id == app::widget::kColorSwatch || id == app::widget::kColorSecondary)
    {
        const bool secondary = id == app::widget::kColorSecondary;
        if (m_appUi.colorPicker.IsOpen())
        {
            CloseColorPicker();
        }
        else
        {
            m_state.secondaryColorTarget = secondary;
            m_appUi.colorPickAnchor = id;
            OpenColorPicker();
        }
        return;
    }
    Invalidate();
}

void Application::CycleFocus(int direction)
{
    // 焦点顺序与切换归框架；应用只负责把新焦点滚进可见区并重绘。
    if (!m_uiHost.CycleFocus(direction))
    {
        return;
    }
    EnsureFocusVisible();
    Invalidate();
}

void Application::EnsureFocusVisible()
{
    if (m_appUi.root != nullptr && m_uiHost.Widgets().Focused() != ui::kNoWidget)
    {
        m_appUi.root->RevealWidget(m_uiHost.Widgets().Focused());
    }
}

void Application::MoveToolbarFocus(int direction)
{
    const int count = static_cast<int>(m_appUi.toolbarItems.size());
    if (count == 0)
    {
        return;
    }

    int index = static_cast<int>(m_uiHost.Widgets().Focused() - app::widget::kToolbarBase);
    if (index < 0 || index >= count)
    {
        index = direction > 0 ? -1 : 0;
    }
    for (int step = 0; step < count; ++step)
    {
        index = (index + direction + count) % count;
        const ui::ToolbarItem& item = m_appUi.toolbarItems[static_cast<size_t>(index)];
        if (!item.separator && item.enabled)
        {
            m_uiHost.Widgets().SetFocused(item.id);
            Invalidate();
            return;
        }
    }
}

void Application::MoveToolFocus(int direction)
{
    const int count = app::kToolCount;
    int index = static_cast<int>(m_uiHost.Widgets().Focused() - app::widget::kToolBase);
    if (index < 0 || index >= count)
    {
        index = direction > 0 ? -1 : 0;
    }
    index = (index + direction + count) % count;
    m_uiHost.Widgets().SetFocused(app::widget::kToolBase + static_cast<ui::WidgetId>(index));
    Invalidate();
}

void Application::FocusLayerDisplay(int display, bool extend)
{
    const std::vector<int> visible = VisibleLayerIndices();
    if (visible.empty())
    {
        return;
    }
    display = std::clamp(display, 0, static_cast<int>(visible.size()) - 1);
    SelectLayer(visible[static_cast<size_t>(display)],
                extend ? ui::SelectionModel::Mode::Range : ui::SelectionModel::Mode::Replace);
}

void Application::MoveLayerFocus(int direction, bool extend)
{
    // 键盘导航走显示顺序：折叠起来的子项不该被上下键选中。
    const std::vector<int> visible = VisibleLayerIndices();
    const int rows = static_cast<int>(visible.size());
    if (rows == 0)
    {
        return;
    }

    int display = LayerIndexFromWidget(m_uiHost.Widgets().Focused());
    display = display >= 0 ? LayerToDisplay(display) : -1;
    if (display < 0)
    {
        display = LayerToDisplay(std::clamp(m_document.ActiveLayer(), 0,
                                            static_cast<int>(m_document.Layers().size()) - 1));
    }
    if (display < 0)
    {
        display = 0;
    }
    FocusLayerDisplay((display + direction + rows) % rows, extend);
}

void Application::MoveLayerFocusPage(int direction, bool extend)
{
    const std::vector<int> visible = VisibleLayerIndices();
    const int rows = static_cast<int>(visible.size());
    if (rows == 0)
    {
        return;
    }

    // 步长取视口能完整放下的行数，至少一行。
    int page = 1;
    if (m_appUi.root != nullptr)
    {
        if (const ui::Area* panel = m_appUi.root->FindKey(area::kSidePanel))
        {
            const ui::ListMetrics& list = m_appUi.layersPanel->Metrics(panel->Bounds(), m_uiHost.DpiScale(), m_uiHost.ThemeRef());
            if (list.rowPitch > 0.0f && !list.viewport.IsEmpty())
            {
                page = std::max(1, static_cast<int>(list.viewport.Height() / list.rowPitch));
            }
        }
    }

    int display = LayerIndexFromWidget(m_uiHost.Widgets().Focused());
    display = display >= 0 ? LayerToDisplay(display) : -1;
    if (display < 0)
    {
        display = 0;
    }
    FocusLayerDisplay(std::clamp(display + direction * page, 0, rows - 1), extend);
}

std::vector<uint32_t> Application::VisibleLayerIds() const
{
    const std::vector<int> visible = VisibleLayerIndices();
    std::vector<uint32_t> ids;
    ids.reserve(visible.size());
    for (int index : visible)
    {
        ids.push_back(m_document.Layers()[static_cast<size_t>(index)].id);
    }
    return ids;
}

bool Application::IsLayerSelected(int index) const
{
    if (index < 0 || index >= static_cast<int>(m_document.Layers().size()))
    {
        return false;
    }
    const uint32_t id = m_document.Layers()[static_cast<size_t>(index)].id;
    // 选中集合为空时退回单选，避免加载旧工作区后整列都不高亮。
    if (m_state.layerSelection.Empty())
    {
        return index == m_document.ActiveLayer();
    }
    return m_state.layerSelection.IsSelected(id);
}

void Application::SelectOnlyLayer(int layerIndex)
{
    if (layerIndex < 0 || layerIndex >= static_cast<int>(m_document.Layers().size()))
    {
        m_state.layerSelection.Clear();
        return;
    }
    m_document.SetActiveLayer(layerIndex);
    m_state.layerSelection.Select(m_document.Layers()[static_cast<size_t>(layerIndex)].id,
                                  ui::SelectionModel::Mode::Replace, {});
}

void Application::SelectLayer(int layerIndex, ui::SelectionModel::Mode mode)
{
    if (layerIndex < 0 || layerIndex >= static_cast<int>(m_document.Layers().size()))
    {
        return;
    }
    m_state.layerSelection.Select(m_document.Layers()[static_cast<size_t>(layerIndex)].id, mode,
                                  VisibleLayerIds());

    // 当前项跟着最近一次命中的行走，视图高亮与画布操作都认它。
    const int active = LayerIndexOfId(m_state.layerSelection.Active());
    m_document.SetActiveLayer(active >= 0 ? active : layerIndex);
    m_uiHost.Widgets().SetFocused(LayerWidget(m_document.ActiveLayer()));

    // 行模型（选中态）和列表几何都要重建；重建后再把当前行滚进可见区。
    BuildLayout();
    EnsureFocusVisible();
    Invalidate();
}

ui::ColorViews Application::CurrentColorViews() const
{
    return { m_state.colorViewWheel, m_state.colorViewHsv, m_state.colorViewPalette,
             static_cast<int>(m_state.swatches.size()) };
}

void Application::OnColorPanelClick(void* context, ui::WidgetId id)
{
    auto* self = static_cast<Application*>(context);
    if (id == app::widget::kColorViewWheel || id == app::widget::kColorViewHsv ||
        id == app::widget::kColorViewPalette)
    {
        self->ToggleColorView(id);
        return;
    }
    if (id >= app::widget::kPaletteBase &&
        id < app::widget::kPaletteBase + static_cast<ui::WidgetId>(ui::kPaletteCapacity))
    {
        self->ApplyPaletteColor(static_cast<int>(id - app::widget::kPaletteBase));
    }
}

void Application::ToggleColorView(ui::WidgetId id)
{
    bool* flag = nullptr;
    const char* name = "";
    switch (id)
    {
    case app::widget::kColorViewWheel:
        flag = &m_state.colorViewWheel;
        name = "wheel";
        break;
    case app::widget::kColorViewHsv:
        flag = &m_state.colorViewHsv;
        name = "hsv";
        break;
    case app::widget::kColorViewPalette:
        flag = &m_state.colorViewPalette;
        name = "palette";
        break;
    default:
        return;
    }
    *flag = !*flag;
    SLG_LOG_INFO("color view {}: {}", name, *flag ? "shown" : "hidden");
    // 关掉上面那个视图会让下面的内容整体上移，滚动偏移必须按新内容重算。
    BuildLayout();
    Invalidate();
}

ui::ColorPanelModel Application::BuildColorPanelModel() const
{
    ui::ColorPanelModel model;
    model.color = m_state.brushColor;
    model.hsv = PanelColorHsv(m_state);
    model.swatches = m_state.swatches;
    return model;
}

ui::PropertyDocument Application::BuildPropertyDocument() const
{
    PropertyDocumentContext context;
    context.activeTool = m_state.activeTool;
    context.runtime = &m_state.runtime;
    context.brushSectionExpanded = m_state.brushSectionExpanded;
    context.shapeSectionExpanded = m_state.shapeSectionExpanded;
    context.layerSectionExpanded = m_state.layerSectionExpanded;
    context.textSectionExpanded = m_state.textSectionExpanded;
    context.gradientSectionExpanded = m_state.gradientSectionExpanded;
    context.showGrid = m_state.showGrid;
    context.textBold = m_state.textBold;
    context.textItalic = m_state.textItalic;
    context.gradientRadial = m_state.gradientRadial;
    context.hasSelectedShape = SelectedShapeIndex() >= 0;
    context.shapeIsCurve = SelectedShapeIsCurve();
    context.shapeHasCorners = SelectedShapeHasCorners();
    context.blendMode = m_appUi.blendCombo.SelectedText();
    context.blendOpen = m_appUi.blendCombo.IsOpen();
    return app::BuildPropertyDocument(context);
}

void Application::PushPanelModels()
{
    if (m_appUi.colorPanel != nullptr)
    {
        m_appUi.colorPanel->SetModel(BuildColorPanelModel());
    }
    if (m_appUi.propertiesPanel != nullptr)
    {
        m_appUi.propertiesPanel->SetDocument(BuildPropertyDocument());
    }
    // 工具栏色块只关心两个颜色：面板不管它们是前景/背景，也不管交换逻辑。
    if (m_appUi.colorChipPanel != nullptr)
    {
        m_appUi.colorChipPanel->SetModel(m_state.brushColor, m_state.secondaryColor);
    }
    if (m_appUi.toolPanel != nullptr)
    {
        m_appUi.toolPanel->SetActive(m_state.activeTool);
    }
    if (m_appUi.statusBarPanel != nullptr)
    {
        const EditorText& runtime = m_state.runtime;
        m_appUi.statusBarPanel->SetText(
            { runtime.statusLeft, runtime.statusRight, runtime.statusCursor });
        m_appUi.statusBarPanel->SetProgress(
            { m_processingStatus.label, m_processingStatus.progress,
              m_processingStatus.cancelRequested });
    }
    if (m_appUi.layersPanel != nullptr)
    {
        // 图层策略：上限、组不能嵌组、至少留一层。判定留在宿主，面板只画可用态。
        const bool hasDocument = HasDocument();
        const int count = hasDocument ? static_cast<int>(m_document.Layers().size()) : 0;
        const int active = hasDocument ? m_document.ActiveLayer() : -1;
        const bool canAdd = hasDocument && count < m_state.maxLayers;
        const bool canRemove = hasDocument && count > 1;
        const bool canGroup = canAdd && active >= 0 && active < count &&
                              !m_document.Layers()[static_cast<size_t>(active)].group;
        // 剪贴是保持型按钮：点一下剪贴、再点释放，已剪贴时图标用强调色。
        const bool canClip = hasDocument && CanToggleClipMask();
        const bool clipped = hasDocument && ActiveLayerClipped();
        // 段内槽位由本应用的分段算出，面板不知道它们是几号。
        const auto slot = [](ui::WidgetId id) { return id - app::widget::kLayerBase; };
        m_appUi.layersPanel->SetTitleButtons({
            { slot(app::widget::kLayerGroup), ui::ControlIcon::Folder, canGroup },
            { slot(app::widget::kLayerNewVector), ui::ControlIcon::Path, canAdd },
            { slot(app::widget::kLayerAdd), ui::ControlIcon::Plus, canAdd },
            { slot(app::widget::kLayerRemove), ui::ControlIcon::Minus, canRemove },
            { slot(app::widget::kLayerClipMask), ui::ControlIcon::ClipMask, canClip, clipped },
        });
    }
}

void Application::ApplyColorPanelEdit(float hue, float saturation, float value, float alpha)
{
    // 面板恒改前景色。四个分量由面板给出，不再回读宿主记忆值：
    // 拖动纯黑那一帧也照实写，指示点不会因为反算不出饱和度而跳位。
    m_state.colorHue = hue;
    m_state.colorSaturation = saturation;
    m_state.colorValue = value;
    m_state.brushColor = ui::HsvColor(hue, saturation, value, alpha);
    // 面板是数据源也是消费者：改完立刻把新值推回去，否则同一帧内再拖另一条
    // 滑轨（例如改完色相接着拖不透明度）会拿到布局时那份旧模型，把刚改的色相弹回去。
    m_appUi.colorPanel->SetModel(BuildColorPanelModel());
    ApplyBrushSettings();
    Invalidate();
}

std::vector<ui::ListRow> Application::BuildHistoryRows() const
{
    if (!HasDocument())
    {
        return {};
    }
    std::vector<ui::ListRow> rows;
    const size_t count = m_historyCtrl.Size();
    rows.reserve(count);
    // 最新的一步排在最上面；当前位置高亮，被撤销掉的分支压暗。
    for (size_t offset = 0; offset < count; ++offset)
    {
        const size_t index = count - 1 - offset;
        ui::ListRow row;
        row.id = kHistoryRowIdBase + m_historyCtrl.SerialAt(index);
        row.text = m_historyCtrl.LabelAt(index);
        row.selected = index == m_historyCtrl.Index();
        row.dimmed = index > m_historyCtrl.Index();
        rows.push_back(std::move(row));
    }
    return rows;
}

int Application::HistoryStepFromWidget(ui::WidgetId id) const
{
    if (!ui::ListView::IsRowWidget(id))
    {
        return -1;
    }
    const uint32_t rowId = ui::ListView::RowIdOf(id);
    for (size_t index = 0; index < m_historyCtrl.Size(); ++index)
    {
        if (kHistoryRowIdBase + m_historyCtrl.SerialAt(index) == rowId)
        {
            return static_cast<int>(index);
        }
    }
    return -1;
}

ui::WidgetId Application::HistoryWidget(int step) const
{
    if (step < 0 || step >= static_cast<int>(m_historyCtrl.Size()))
    {
        return ui::kNoWidget;
    }
    return ui::ListView::RowWidget(
        kHistoryRowIdBase + m_historyCtrl.SerialAt(static_cast<size_t>(step)));
}

void Application::JumpToHistory(int step)
{
    if (m_historyCtrl.Empty())
    {
        return;
    }
    const int target = std::clamp(step, 0, static_cast<int>(m_historyCtrl.Size()) - 1);
    // 撤销/重做各自负责还原快照与像素，这里只决定走到哪一步。
    while (m_historyCtrl.Index() > static_cast<size_t>(target) && Undo())
    {
    }
    while (m_historyCtrl.Index() < static_cast<size_t>(target) && Redo())
    {
    }
    if (m_historyCtrl.Index() != static_cast<size_t>(target))
    {
        return;
    }
    m_uiHost.Widgets().SetFocused(HistoryWidget(target));
    BuildLayout();
    EnsureFocusVisible();
    Invalidate();
}

void Application::MoveHistoryFocus(int direction, bool page)
{
    if (m_historyCtrl.Empty())
    {
        return;
    }
    // 显示顺序最新在上：direction 为 -1 是上移（更新的一步）。
    const int focused = HistoryStepFromWidget(m_uiHost.Widgets().Focused());
    const int step = focused >= 0 ? focused : static_cast<int>(m_historyCtrl.Index());
    int amount = direction;
    if (page)
    {
        int rows = 1;
        if (m_appUi.root != nullptr)
        {
            if (const ui::Area* panel = m_appUi.root->FindKey(area::kHistory))
            {
                const ui::ListMetrics& list =
                    m_appUi.historyPanel->Metrics(panel->Bounds(), m_uiHost.DpiScale(), m_uiHost.ThemeRef());
                if (list.rowPitch > 0.0f && !list.viewport.IsEmpty())
                {
                    rows = std::max(1,
                                    static_cast<int>(list.viewport.Height() / list.rowPitch));
                }
            }
        }
        amount = direction * rows;
    }
    JumpToHistory(std::clamp(step - amount, 0, static_cast<int>(m_historyCtrl.Size()) - 1));
}

} // namespace app
