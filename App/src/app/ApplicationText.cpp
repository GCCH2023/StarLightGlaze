#include "app/Application.h"

#include "app/ApplicationInternal.h"

#include "app/FilePicker.h"
#include "ui/ListPanel.h"
#include "ui/PropertiesPanel.h"
#include "app/StatusBarPanel.h"
#include "ui/IconListPanel.h"
#include "core/Config.h"
#include "core/Log.h"
#include "core/Text.h"
#include "ui/Clipboard.h"
#include "ui/Control.h"
#include "ui/ExtentAllocator.h"
#include "ui/LayoutMetrics.h"
#include "ui/ListView.h"
#include "ui/SectionStack.h"
#include "ui/TabBar.h"
#include "ui/TextEdit.h"
#include "ui/ValueScale.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <filesystem>
#include <initializer_list>
#include <iterator>
#include <vector>

namespace app
{
bool Application::ActiveFieldIsNumeric() const
{
    const int field = m_appUi.dialog.FocusedField();
    if (!m_appUi.dialog.IsOpen() || field < 0 || field >= static_cast<int>(m_appUi.dialog.Fields().size()))
    {
        return false;
    }
    return m_appUi.dialog.Fields()[static_cast<size_t>(field)].numeric;
}

bool Application::ActiveFieldAllowsSign() const
{
    const int field = m_appUi.dialog.FocusedField();
    if (!m_appUi.dialog.IsOpen() || field < 0 || field >= static_cast<int>(m_appUi.dialog.Fields().size()))
    {
        return false;
    }
    return m_appUi.dialog.Fields()[static_cast<size_t>(field)].allowSign;
}

bool Application::OpenTextMenu(int x, int y)
{
    if (!m_windowHost->NativeWindow())
    {
        return false;
    }
    // 其它浮层正压在输入框上时，右键交给它们自己处理，避免菜单叠在菜单上。
    if (m_appUi.menu.IsOpen() || m_appUi.contextMenu.IsOpen() || m_appUi.blendCombo.IsOpen() ||
        m_appUi.colorPicker.IsOpen() || m_appUi.dialog.IsChoiceOpen())
    {
        return false;
    }

    ui::TextField* field = nullptr;
    gfx::Rect bounds{};
    if (m_appUi.dialog.IsOpen())
    {
        // 对话框是模态的：只有落在文本行上才响应，先切焦点再取几何。
        const int row = m_appUi.dialog.HitTestField(static_cast<float>(x), static_cast<float>(y));
        if (row < 0)
        {
            return false;
        }
        m_appUi.dialog.FocusField(row);
        field = m_appUi.dialog.Fields()[static_cast<size_t>(row)].edit;
        m_appUi.dialog.FieldBounds(static_cast<size_t>(row), &bounds);
    }
    else
    {
        field = ActiveTextField();
        bounds = m_textInput.ActiveBounds();
    }

    if (field == nullptr || bounds.IsEmpty() ||
        !bounds.Contains(static_cast<float>(x), static_cast<float>(y)))
    {
        return false;
    }

    const bool hasSelection = field->HasSelection();
    const bool canPaste = ui::ClipboardHasText();
    std::vector<ui::MenuEntry> entries;
    entries.push_back({ L"撤销", L"Ctrl+Z", static_cast<int>(Command::TextUndo),
                        field->CanUndo() });
    entries.push_back({ L"重做", L"Ctrl+Y", static_cast<int>(Command::TextRedo),
                        field->CanRedo() });
    entries.push_back({ L"", L"", 0, false, false, true });
    entries.push_back({ L"剪切", L"Ctrl+X", static_cast<int>(Command::TextCut),
                        hasSelection });
    entries.push_back({ L"复制", L"Ctrl+C", static_cast<int>(Command::TextCopy),
                        hasSelection });
    entries.push_back({ L"粘贴", L"Ctrl+V", static_cast<int>(Command::TextPaste),
                        canPaste });
    entries.push_back({ L"", L"", 0, false, false, true });
    entries.push_back({ L"全选", L"Ctrl+A", static_cast<int>(Command::TextSelectAll),
                        field->Length() > 0 });

    // 输入框菜单以点击点为零尺寸锚点，弹层向左/向上翻转由控件处理；
    // TextInput 模式下按普通键会先收起菜单再把按键交回编辑框。
    m_appUi.popups.Open(&m_appUi.contextMenu, [&]
    {
        m_appUi.contextMenu.Open(static_cast<float>(x), static_cast<float>(y), std::move(entries),
                           156.0f, ui::ContextMenu::Mode::TextInput);
    });
    ResetTooltip();
    Invalidate();
    return true;
}

bool Application::ExecuteTextCommand(int command)
{
    ui::TextInputTarget* target = m_textInput.ActiveTarget();
    if (target == nullptr)
    {
        return false;
    }
    ui::TextField* field = target->InputField();
    if (field == nullptr)
    {
        return false;
    }

    bool changed = false;
    bool textChanged = false;
    switch (static_cast<Command>(command))
    {
    case Command::TextUndo:
        changed = field->Undo();
        textChanged = changed;
        break;
    case Command::TextRedo:
        changed = field->Redo();
        textChanged = changed;
        break;
    // 剪切/复制/粘贴与按键走同一份实现（ui/TextEdit）：菜单项、快捷键、输入框
    // 里的 Ctrl+C 三条路都改同一处规则，否则"菜单能粘、快捷键不能"这类分叉
    // 只能靠用户报上来才发现。
    case Command::TextCut:
        changed = ui::CutSelection(*field);
        textChanged = changed;
        break;
    case Command::TextCopy:
        ui::CopySelection(*field);
        break;
    case Command::TextPaste:
        changed = ui::PasteInto(*field, ActiveFieldIsNumeric(), ActiveFieldAllowsSign());
        textChanged = changed;
        break;
    case Command::TextSelectAll:
        field->SelectAll();
        changed = true;
        break;
    default:
        return false;
    }

    if (changed)
    {
        if (textChanged)
        {
            target->OnTextChanged();
        }
        StartCaretBlink();
        Invalidate();
    }
    return true;
}

void Application::BeginLayerRename(int index)
{
    if (!m_windowHost->NativeWindow() || m_appUi.renameEdit.IsActive() || index < 0 ||
        index >= static_cast<int>(m_document.Layers().size()) || m_appUi.dialog.IsOpen() ||
        m_appUi.root == nullptr)
    {
        return;
    }

    const ui::WidgetId rowWidget = LayerWidget(index);
    gfx::Rect row{};
    const ui::Area* layers = m_appUi.root->FindKey(area::kSidePanel);
    if (layers == nullptr || !m_appUi.root->FindWidget(rowWidget, &row))
    {
        return;
    }

    // 列表给的是「未叠加滚动」的内容坐标，而编辑框画在客户区上：F2 或菜单也可能
    // 对屏幕外的行发起重命名，先把行滚回可见区，再减掉滚动偏移——否则列表滚过之后
    // 编辑框会落在旧位置，滚动量越大偏得越多。
    m_appUi.layersPanel->Scroll().Reveal(row);
    const float scrollOffset = m_appUi.layersPanel->Scroll().Offset();
    row.top -= scrollOffset;
    row.bottom -= scrollOffset;

    CloseMenu();
    CloseCombo();
    CancelImeComposition();
    ResetTooltip();
    m_document.SetActiveLayer(index);
    m_uiHost.Widgets().SetFocused(rowWidget);
    m_uiHost.Widgets().SetPressed(ui::kNoWidget);
    ResetLayerDrag();
    EndTextSelection(false);
    const gfx::Rect viewport =
        m_appUi.layersPanel->Metrics(layers->Bounds(), m_uiHost.DpiScale(), m_uiHost.ThemeRef()).viewport;
    m_appUi.popups.Open(&m_appUi.renameEdit, [&]
    {
        m_appUi.renameEdit.Open(ui::ListView::RowIdOf(rowWidget),
                          m_document.Layers()[static_cast<size_t>(index)].name, row, viewport,
                          m_uiHost.DpiScale(), m_uiHost.ThemeRef(), m_uiHost.Text());
    });
    // 重命名会顺带选中该行，行模型里的高亮要跟着刷新。
    BuildLayout();
    SLG_LOG_INFO("layer rename started: {}", index);
}

void Application::CommitLayerRename()
{
    if (!m_appUi.renameEdit.IsActive())
    {
        return;
    }
    const uint32_t layerId = m_appUi.renameEdit.TargetId();
    const std::wstring name(m_appUi.renameEdit.Text());
    CommitLayerRename(layerId, name);
}

void Application::CommitLayerRename(uint32_t layerId, std::wstring_view name)
{
    const int index = LayerIndexOfId(layerId);
    if (index < 0)
    {
        EndLayerRename();
        return;
    }

    std::wstring normalized(name);
    const auto isSpace = [](wchar_t ch) { return ch == L' ' || ch == L'\t'; };
    normalized.erase(normalized.begin(),
                     std::find_if_not(normalized.begin(), normalized.end(), isSpace));
    normalized.erase(std::find_if_not(normalized.rbegin(), normalized.rend(), isSpace).base(),
                     normalized.end());
    if (!normalized.empty() &&
        m_document.Layers()[static_cast<size_t>(index)].name != normalized)
    {
        m_document.Layers()[static_cast<size_t>(index)].name = std::move(normalized);
        RecordHistory(L"重命名图层");
    }
    EndLayerRename();
    SLG_LOG_INFO("layer renamed: {} -> {}", index,
                core::ToUtf8(m_document.Layers()[static_cast<size_t>(index)].name));
}

void Application::CancelLayerRename()
{
    if (m_appUi.renameEdit.IsActive())
    {
        CancelLayerRename(m_appUi.renameEdit.TargetId());
    }
}

void Application::CancelLayerRename(uint32_t layerId)
{
    SLG_LOG_INFO("layer rename cancelled: {}", layerId);
    EndLayerRename();
}

void Application::EndLayerRename()
{
    CancelImeComposition();
    m_appUi.renameEdit.Close();
    EndTextSelection(false);
    if (m_windowHost->HasCapture())
    {
        m_windowHost->Capture(false);
    }
    // 名称是行模型的一部分，改完要重灌列表才看得到新名字。
    BuildLayout();
    Invalidate();
}

bool Application::SyncLayerRenameEdit()
{
    if (!m_appUi.renameEdit.IsActive() || m_appUi.root == nullptr)
    {
        return false;
    }

    gfx::Rect row{};
    const ui::Area* layers = m_appUi.root->FindKey(area::kSidePanel);
    if (layers == nullptr ||
        !m_appUi.root->FindWidget(ui::ListView::RowWidget(m_appUi.renameEdit.TargetId()), &row))
    {
        return false;
    }
    const gfx::Rect viewport =
        m_appUi.layersPanel->Metrics(layers->Bounds(), m_uiHost.DpiScale(), m_uiHost.ThemeRef()).viewport;
    // 与 BeginLayerRename 同一口径：行坐标是内容坐标，编辑框要对上客户区就得减滚动偏移。
    // 这样滚动列表、拖分栏或改窗口尺寸后重排，编辑框都会跟着行走。
    const float scrollOffset = m_appUi.layersPanel->Scroll().Offset();
    row.top -= scrollOffset;
    row.bottom -= scrollOffset;
    m_appUi.renameEdit.Relayout(row, viewport, m_uiHost.DpiScale(), m_uiHost.ThemeRef(), m_uiHost.Text());
    return true;
}

void Application::StartCaretBlink()
{
    m_appUi.caretVisible = true;
    if (m_appUi.renameEdit.IsActive())
    {
        m_appUi.renameEdit.ResetCaret();
    }
    if (!m_windowHost->NativeWindow())
    {
        return;
    }
    m_windowHost->SetTimer(ui::TimerId::Caret, m_windowHost->CaretBlinkTime());
}

void Application::StopCaretBlink()
{
    m_appUi.caretVisible = false;
    m_windowHost->KillTimer(ui::TimerId::Caret);
}

namespace
{

gfx::Rect UnionRect(const gfx::Rect& a, const gfx::Rect& b)
{
    if (a.IsEmpty())
    {
        return b;
    }
    if (b.IsEmpty())
    {
        return a;
    }
    return { std::min(a.left, b.left), std::min(a.top, b.top), std::max(a.right, b.right),
             std::max(a.bottom, b.bottom) };
}

// 文档矩形裁到画布并取整成像素区间（右下开）；空区域返回 false。
bool PixelRegion(const gfx::Rect& rect, int width, int height, int& left, int& top, int& right,
                 int& bottom)
{
    left = std::clamp(static_cast<int>(std::floor(rect.left)), 0, width);
    top = std::clamp(static_cast<int>(std::floor(rect.top)), 0, height);
    right = std::clamp(static_cast<int>(std::ceil(rect.right)), 0, width);
    bottom = std::clamp(static_cast<int>(std::ceil(rect.bottom)), 0, height);
    return right > left && bottom > top;
}

bool SameTextSettings(const paint::TextLayerSettings& a, const paint::TextLayerSettings& b)
{
    return a.content == b.content && a.family == b.family && a.size == b.size &&
           a.weight == b.weight && a.italic == b.italic && a.align == b.align &&
           a.color.r == b.color.r && a.color.g == b.color.g && a.color.b == b.color.b &&
           a.color.a == b.color.a && a.originX == b.originX && a.originY == b.originY &&
           a.wrapWidth == b.wrapWidth;
}

float TextColumnWidthDoc(const paint::TextLayerSettings& settings, int documentWidth)
{
    return settings.wrapWidth > 1.0f
               ? settings.wrapWidth
               : std::max(static_cast<float>(documentWidth) - settings.originX, 1.0f);
}

// 对齐后的文本起点偏移；与光栅化的取整规则保持一致。
float TextLineOffsetDoc(const paint::TextLayerSettings& settings, float textWidth,
                        float columnWidth)
{
    if (settings.align == 1)
    {
        return std::max((columnWidth - textWidth) * 0.5f, 0.0f);
    }
    if (settings.align == 2)
    {
        return std::max(columnWidth - textWidth, 0.0f);
    }
    return 0.0f;
}

} // namespace

gfx::TextStyle Application::CanvasTextStyle(const paint::TextLayerSettings& settings,
                                            float sizeScale) const
{
    gfx::TextStyle style;
    style.family = settings.family;
    // TextRenderer 按 DIP × dpiScale 排版：除一次缩放，得到的才是文档/屏幕像素。
    style.size = settings.size * sizeScale / m_uiHost.DpiScale();
    style.weight = settings.weight;
    style.color = settings.color;
    return style;
}

int Application::TextLayerAt(float documentX, float documentY)
{
    for (int index = 0; index < static_cast<int>(m_document.Layers().size()); ++index)
    {
        const app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(index)];
        if (layer.group || layer.text == nullptr)
        {
            continue;
        }
        if (!LayerEffectivelyVisible(index) || LayerEffectivelyLocked(index))
        {
            continue;
        }
        gfx::Rect block =
            m_textRaster.Bounds(*layer.text, m_document.Width(), m_document.Height());
        if (block.IsEmpty())
        {
            const float em = std::max(layer.text->size, 1.0f);
            block = { layer.text->originX, layer.text->originY, layer.text->originX + em * 0.6f,
                      layer.text->originY + em * 1.2f };
        }
        // 字形之间的空白也要能点中，范围按字号外扩一点。
        const float pad = std::max(layer.text->size * 0.15f, 2.0f);
        block = { block.left - pad, block.top - pad, block.right + pad, block.bottom + pad };
        if (block.Contains(documentX, documentY))
        {
            return index;
        }
    }
    return -1;
}

gfx::Rect Application::TextEditBounds() const
{
    if (m_appUi.textEditLayer < 0 || m_appUi.textEditSettings == nullptr || !m_view.IsReady())
    {
        return {};
    }
    gfx::Rect block =
        m_textRaster.Bounds(*m_appUi.textEditSettings, m_document.Width(), m_document.Height());
    if (block.IsEmpty())
    {
        const float em = std::max(m_appUi.textEditSettings->size, 1.0f);
        block = { m_appUi.textEditSettings->originX, m_appUi.textEditSettings->originY,
                  m_appUi.textEditSettings->originX + em * 0.6f,
                  m_appUi.textEditSettings->originY + em * 1.2f };
    }

    // 画布可能旋转/镜像：把四角都映射过去，取屏幕包围盒。
    const float xs[4] = { block.left, block.right, block.left, block.right };
    const float ys[4] = { block.top, block.top, block.bottom, block.bottom };
    float minX = 0.0f;
    float minY = 0.0f;
    float maxX = 0.0f;
    float maxY = 0.0f;
    for (int corner = 0; corner < 4; ++corner)
    {
        float screenX = 0.0f;
        float screenY = 0.0f;
        m_view.DocumentToScreen(xs[corner], ys[corner], m_document.Width(), m_document.Height(),
                                screenX, screenY);
        if (corner == 0)
        {
            minX = maxX = screenX;
            minY = maxY = screenY;
            continue;
        }
        minX = std::min(minX, screenX);
        maxX = std::max(maxX, screenX);
        minY = std::min(minY, screenY);
        maxY = std::max(maxY, screenY);
    }
    const float pad = 4.0f * m_uiHost.DpiScale();
    return { minX - pad, minY - pad, maxX + pad, maxY + pad };
}

float Application::CanvasTextOffsetAt(int x, int y)
{
    if (m_appUi.textEditSettings == nullptr || !m_view.IsReady())
    {
        return 0.0f;
    }
    float documentX = 0.0f;
    float documentY = 0.0f;
    m_view.ScreenToDocument(static_cast<float>(x), static_cast<float>(y), m_document.Width(),
                            m_document.Height(), documentX, documentY);
    const gfx::TextStyle style = CanvasTextStyle(*m_appUi.textEditSettings, 1.0f);
    const float textWidth = m_uiHost.Text().MeasureWidth(m_appUi.canvasTextField.Text(), style);
    const float offset =
        TextLineOffsetDoc(*m_appUi.textEditSettings, textWidth,
                          TextColumnWidthDoc(*m_appUi.textEditSettings, m_document.Width()));
    return std::max(documentX - m_appUi.textEditSettings->originX - offset, 0.0f);
}

void Application::ApplyTextToolSettingsToEdit()
{
    m_state.textSize = std::clamp(m_state.textSize, app::kTextSizeMin, app::kTextSizeMax);
    m_state.textAlign = std::clamp(m_state.textAlign, 0, 2);
    if (m_appUi.textEditLayer < 0 || m_appUi.textEditSettings == nullptr)
    {
        return;
    }
    m_appUi.textEditSettings->family = m_state.textFamily;
    m_appUi.textEditSettings->size = std::max(m_state.textSize, 1.0f);
    m_appUi.textEditSettings->weight = m_state.textBold ? 700 : 400;
    m_appUi.textEditSettings->italic = m_state.textItalic;
    m_appUi.textEditSettings->align = m_state.textAlign;
    SyncTextEdit();
}

void Application::BeginTextEditAt(float documentX, float documentY)
{
    if (m_appUi.textEditLayer >= 0)
    {
        CommitTextEdit();
    }
    if (!m_textRaster.Initialize())
    {
        SLG_LOG_WARN("text tool unavailable: DirectWrite initialization failed");
        return;
    }
    if (m_document.Layers().empty())
    {
        return;
    }

    m_appUi.textEditPreviousActive = m_document.ActiveLayer();
    m_appUi.textEditBackup.reset();
    m_appUi.textEditOriginal.reset();
    m_appUi.textEditOriginalBounds = {};
    m_appUi.textEditPainted = {};
    m_appUi.textEditIsNew = false;

    int index = TextLayerAt(documentX, documentY);
    if (index < 0)
    {
        // 新文字层：参数取当前工具设置，原点落在点击处。
        const uint32_t id = m_document.TakeNextLayerNumber();
        app::LayerItem layer;
        layer.id = id;
        layer.name = std::format(L"文字 {}", id);
        layer.kind = app::LayerKind::Text;
        auto settings = std::make_shared<paint::TextLayerSettings>();
        settings->family = m_state.textFamily;
        settings->size = std::max(m_state.textSize, 1.0f);
        settings->weight = m_state.textBold ? 700 : 400;
        settings->italic = m_state.textItalic;
        settings->align = std::clamp(m_state.textAlign, 0, 2);
        settings->color = m_state.brushColor;
        settings->originX = documentX;
        settings->originY = documentY;
        layer.text = std::move(settings);
        index = std::clamp(m_document.ActiveLayer(), 0, static_cast<int>(m_document.Layers().size()));
        m_document.Layers().insert(m_document.Layers().begin() + index, std::move(layer));
        m_document.SetActiveLayer(index);
        m_appUi.textEditIsNew = true;
    }
    else
    {
        app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(index)];
        // 面板跟随这一层的排版参数，改字号/字体时看到的就是正在编辑的内容。
        m_state.textFamily = layer.text->family;
        m_state.textSize = layer.text->size;
        m_state.textBold = layer.text->weight >= 700;
        m_state.textItalic = layer.text->italic;
        m_state.textAlign = std::clamp(layer.text->align, 0, 2);
        m_appUi.textEditOriginal = layer.text;
        m_appUi.textEditOriginalBounds =
            m_textRaster.Bounds(*layer.text, m_document.Width(), m_document.Height());
        // 编辑期间改的是副本：取消能整个还原，提交时也能比较出到底改没改。
        layer.text = std::make_shared<paint::TextLayerSettings>(*layer.text);
        // 取消时要整块还原：记下编辑前的像素（空层保持空）。
        if (layer.pixels != nullptr)
        {
            auto backup = std::make_shared<paint::BitmapLayer>();
            if (backup->CopyFrom(*layer.pixels))
            {
                m_appUi.textEditBackup = std::move(backup);
            }
        }
        m_document.SetActiveLayer(index);
    }

    app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(index)];
    m_appUi.textEditLayer = index;
    m_appUi.textEditLayerId = layer.id;
    m_appUi.textEditSettings = layer.text;
    m_appUi.textEditPainted = m_appUi.textEditOriginalBounds;
    m_appUi.canvasTextField.SetText(layer.text->content);
    m_appUi.canvasTextField.ClearHistory();
    m_appUi.canvasTextField.SetCaret(m_appUi.canvasTextField.Length());
    SelectOnlyLayer(index);
    StartCaretBlink();
    BuildLayout();
    SLG_LOG_INFO("text edit started: layer {} ({} chars, new {})", layer.id,
                m_appUi.canvasTextField.Length(), m_appUi.textEditIsNew);
    Invalidate();
}

void Application::SyncTextEdit()
{
    if (m_appUi.textEditLayer < 0)
    {
        return;
    }
    const int index = LayerIndexOfId(m_appUi.textEditLayerId);
    if (index < 0 || m_document.Layers()[static_cast<size_t>(index)].text == nullptr)
    {
        return;
    }
    app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(index)];
    m_appUi.textEditSettings = layer.text;
    m_appUi.textEditSettings->content = m_appUi.canvasTextField.Text();
    if (!EnsureLayerPixels(layer) || layer.pixels == nullptr)
    {
        return;
    }
    paint::BitmapLayer* pixels = layer.pixels.get();
    // 先清上一帧的覆盖范围再整段重排：删字后不会留下旧字形。
    m_appUi.textEditPainted = m_textRaster.Rasterize(*m_appUi.textEditSettings, m_document.Width(),
                                               m_document.Height(), *pixels, m_appUi.textEditPainted);
    Invalidate();
}

void Application::CommitTextEdit()
{
    if (m_appUi.textEditLayer < 0)
    {
        return;
    }
    SyncTextEdit();

    const int index = LayerIndexOfId(m_appUi.textEditLayerId);
    if (index < 0 || m_document.Layers()[static_cast<size_t>(index)].text == nullptr)
    {
        EndTextEdit();
        return;
    }
    app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(index)];
    const bool isNew = m_appUi.textEditIsNew;

    // 新层什么都没输入：空文字层没有意义，连同空像素一起撤掉。
    if (isNew && layer.text->content.empty())
    {
        CancelTextEdit();
        return;
    }

    // 原有文字原样未改：恢复原参数指针，避免多出一步空历史。
    if (!isNew && m_appUi.textEditOriginal != nullptr &&
        SameTextSettings(*m_appUi.textEditOriginal, *layer.text))
    {
        layer.text = m_appUi.textEditOriginal;
        EndTextEdit();
        BuildLayout();
        Invalidate();
        return;
    }

    // 一步历史：覆盖范围取"原覆盖 ∪ 现覆盖"，像素前后各存一份。
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
    std::vector<PixelPatch> patches;
    const gfx::Rect nowBounds =
        m_textRaster.Bounds(*layer.text, m_document.Width(), m_document.Height());
    if (PixelRegion(UnionRect(m_appUi.textEditOriginalBounds, nowBounds), m_document.Width(),
                    m_document.Height(), left, top, right, bottom))
    {
        paint::BitmapLayer* pixels = layer.pixels.get();
        PixelPatch patch;
        patch.layerId = layer.id;
        patch.left = left;
        patch.top = top;
        patch.right = right;
        patch.bottom = bottom;
        if (pixels != nullptr)
        {
            patch.after = pixels->ReadArea(left, top, right, bottom);
        }
        if (m_appUi.textEditBackup != nullptr)
        {
            patch.before = m_appUi.textEditBackup->ReadArea(left, top, right, bottom);
        }
        else
        {
            // 原图层没有像素：这一片本来就是全透明。
            patch.before.assign(static_cast<size_t>(right - left) *
                                    static_cast<size_t>(bottom - top) * 4u,
                                0);
        }
        if (!patch.before.empty() && !patch.after.empty() && patch.before != patch.after)
        {
            patches.push_back(std::move(patch));
        }
    }

    RecordHistory(std::move(patches), isNew ? L"添加文字" : L"编辑文字");
    SLG_LOG_INFO("text committed: layer {} ({} chars, {} px)", layer.id,
                static_cast<int>(layer.text->content.size()), right - left);
    EndTextEdit();
    BuildLayout();
    Invalidate();
}

void Application::CancelTextEdit()
{
    if (m_appUi.textEditLayer < 0)
    {
        return;
    }
    const bool isNew = m_appUi.textEditIsNew;
    const int previous = m_appUi.textEditPreviousActive;
    const int index = LayerIndexOfId(m_appUi.textEditLayerId);

    if (index >= 0)
    {
        app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(index)];
        // 只还原本次可能覆盖过的区域；备份为空表示原本就是透明层。
        int left = 0;
        int top = 0;
        int right = 0;
        int bottom = 0;
        if (layer.pixels != nullptr &&
            PixelRegion(UnionRect(m_appUi.textEditOriginalBounds, m_appUi.textEditPainted),
                        m_document.Width(), m_document.Height(), left, top, right, bottom))
        {
            std::vector<uint8_t> restore;
            if (m_appUi.textEditBackup != nullptr)
            {
                restore = m_appUi.textEditBackup->ReadArea(left, top, right, bottom);
            }
            else
            {
                restore.assign(static_cast<size_t>(right - left) *
                                   static_cast<size_t>(bottom - top) * 4u,
                               0);
            }
            layer.pixels->WriteArea(left, top, right, bottom, restore.data());
        }
        if (!isNew && m_appUi.textEditOriginal != nullptr)
        {
            layer.text = m_appUi.textEditOriginal;
        }
        if (isNew)
        {
            const uint32_t id = layer.id;
            m_document.Layers().erase(m_document.Layers().begin() + index);
            DiscardLayerTexture(id);
            m_layerThumbnailRevision.erase(id);
            InvalidateComposite();
        }
    }

    EndTextEdit();
    if (!m_document.Layers().empty())
    {
        const int target = isNew ? previous : index;
        SelectOnlyLayer(std::clamp(target, 0, static_cast<int>(m_document.Layers().size()) - 1));
    }
    SLG_LOG_INFO("text edit cancelled (new {})", isNew);
    BuildLayout();
    Invalidate();
}

void Application::EndTextEdit()
{
    CancelImeComposition();
    m_appUi.textEditLayer = -1;
    m_appUi.textEditLayerId = 0;
    m_appUi.textEditIsNew = false;
    m_appUi.textEditBackup.reset();
    m_appUi.textEditOriginal.reset();
    m_appUi.textEditSettings.reset();
    m_appUi.textEditOriginalBounds = {};
    m_appUi.textEditPainted = {};
    m_appUi.canvasTextField.ClearComposition();
    m_appUi.canvasTextField.Clear();
    m_appUi.canvasTextField.ClearHistory();
    EndTextSelection(false);
    StopCaretBlink();
    if (m_windowHost->HasCapture())
    {
        m_windowHost->Capture(false);
    }
}

void Application::FlattenTextLayer(int index)
{
    if (index < 0 || index >= static_cast<int>(m_document.Layers().size()))
    {
        return;
    }
    if (m_document.Layers()[static_cast<size_t>(index)].text == nullptr)
    {
        return;
    }
    // 像素马上要被其它操作改写：先结束进行中的编辑，再摘掉排版参数。
    if (m_appUi.textEditLayer >= 0)
    {
        CommitTextEdit();
    }
    if (index >= static_cast<int>(m_document.Layers().size()))
    {
        return;
    }
    app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(index)];
    if (layer.text != nullptr)
    {
        layer.text.reset();
        layer.kind = app::LayerKind::Raster;
        SLG_LOG_INFO("text layer flattened: {}", layer.id);
    }
}

bool Application::BuildCanvasTextFrame(CanvasTextFrame& frame)
{
    if (m_appUi.textEditLayer < 0 || m_appUi.textEditSettings == nullptr || !m_view.IsReady() ||
        m_canvasBounds.IsEmpty())
    {
        return false;
    }

    const paint::TextLayerSettings& settings = *m_appUi.textEditSettings;
    frame.documentStyle = CanvasTextStyle(settings, 1.0f);
    frame.screenStyle = CanvasTextStyle(settings, m_view.zoom);
    const float textWidth = m_uiHost.Text().MeasureWidth(m_appUi.canvasTextField.Text(), frame.documentStyle);
    const float lineOffset =
        TextLineOffsetDoc(settings, textWidth, TextColumnWidthDoc(settings, m_document.Width()));
    frame.ascent = m_uiHost.Text().Ascent(frame.documentStyle);
    frame.lineHeight = m_uiHost.Text().LineHeight(frame.documentStyle);

    m_view.DocumentToScreen(settings.originX + lineOffset, settings.originY,
                            m_document.Width(), m_document.Height(), frame.originX,
                            frame.originY);
    float stepX = 0.0f;
    float stepY = 0.0f;
    m_view.DocumentToScreen(settings.originX + lineOffset + 1.0f, settings.originY,
                            m_document.Width(), m_document.Height(), stepX, stepY);
    frame.stepX = stepX - frame.originX;
    frame.stepY = stepY - frame.originY;
    m_view.DocumentToScreen(settings.originX + lineOffset, settings.originY + 1.0f,
                            m_document.Width(), m_document.Height(), frame.downX, frame.downY);
    frame.downX -= frame.originX;
    frame.downY -= frame.originY;
    const float unit = std::sqrt(frame.stepX * frame.stepX + frame.stepY * frame.stepY);
    if (unit <= 0.0f)
    {
        return false;
    }
    frame.zoom = unit;
    frame.angle = std::atan2(frame.stepY, frame.stepX);
    return true;
}

gfx::Rect Application::CanvasTextCaretBounds(const CanvasTextFrame& frame)
{
    const int index =
        m_appUi.canvasTextField.IsComposing() ? m_appUi.canvasTextField.SelectionStart()
                                        : m_appUi.canvasTextField.Caret();
    const float offset = m_uiHost.Text().MeasureWidth(
        std::wstring_view(m_appUi.canvasTextField.Text())
            .substr(0, static_cast<size_t>(std::max(index, 0))),
        frame.documentStyle);
    const float x = frame.originX + frame.stepX * offset;
    const float y = frame.originY + frame.stepY * offset;
    const float height = frame.lineHeight * frame.zoom;
    const float endX = x + frame.downX * height;
    const float endY = y + frame.downY * height;
    const float top = std::min(y, endY);
    const float bottom = std::max(y, endY);
    m_appUi.canvasTextField.SetCaretPoint(x, y);
    return { std::min(x, endX), top, std::max(x, endX) + 1.0f,
             bottom > top ? bottom : top + 1.0f };
}

void Application::DrawTextEditOverlay()
{
    CanvasTextFrame frame;
    if (!BuildCanvasTextFrame(frame))
    {
        return;
    }
    const gfx::TextStyle& docStyle = frame.documentStyle;
    const gfx::TextStyle& screenStyle = frame.screenStyle;
    const float originX = frame.originX;
    const float originY = frame.originY;
    const float stepX = frame.stepX;
    const float stepY = frame.stepY;
    const float downX = frame.downX;
    const float downY = frame.downY;
    const float zoom = frame.zoom;
    const float angle = frame.angle;
    const float ascent = frame.ascent;
    const float lineHeight = frame.lineHeight;

    m_uiHost.Renderer().PushClip(m_canvasBounds);

    // 文本块外框：一眼看出当前编辑范围。
    const gfx::Rect box = TextEditBounds();
    m_uiHost.Renderer().StrokeRoundedRect(box, 3.0f * m_uiHost.DpiScale(), std::max(1.0f, m_uiHost.DpiScale()), m_uiHost.ThemeRef().accent);

    const auto prefixDoc = [&](int caret) {
        return m_uiHost.Text().MeasureWidth(
            std::wstring_view(m_appUi.canvasTextField.Text())
                .substr(0, static_cast<size_t>(std::max(caret, 0))),
            docStyle);
    };

    if (m_appUi.canvasTextField.HasSelection())
    {
        const float start = prefixDoc(m_appUi.canvasTextField.SelectionStart());
        const float end = prefixDoc(m_appUi.canvasTextField.SelectionEnd());
        if (end > start)
        {
            const float selectionWidth = (end - start) * zoom;
            const float selectionHeight = lineHeight * zoom;
            const float centerOffset = (start + end) * 0.5f;
            const float centerX = originX + stepX * centerOffset + downX * lineHeight * 0.5f;
            const float centerY = originY + stepY * centerOffset + downY * lineHeight * 0.5f;
            m_uiHost.Renderer().FillRotatedRoundRect(
                { centerX - selectionWidth * 0.5f, centerY - selectionHeight * 0.5f,
                  centerX + selectionWidth * 0.5f, centerY + selectionHeight * 0.5f },
                angle, 0.0f, m_uiHost.ThemeRef().textSelection);
        }
    }

    const float caretDoc = prefixDoc(m_appUi.canvasTextField.Caret());
    const float caretX = originX + stepX * caretDoc;
    const float caretY = originY + stepY * caretDoc;
    const float caretHeight = lineHeight * zoom;
    const float caretThickness = std::max(1.0f, m_uiHost.DpiScale());
    CanvasTextCaretBounds(frame);
    if (m_appUi.caretVisible || m_appUi.canvasTextField.IsComposing())
    {
        const float centerX = caretX + downX * caretHeight * 0.5f;
        const float centerY = caretY + downY * caretHeight * 0.5f;
        m_uiHost.Renderer().FillRotatedRoundRect(
            { centerX - caretThickness * 0.5f, centerY - caretHeight * 0.5f,
              centerX + caretThickness * 0.5f, centerY + caretHeight * 0.5f },
            angle, 0.0f, m_uiHost.ThemeRef().textPrimary);
    }

    // 组合串只在画面正放时横排预览；旋转/镜像下正文仍由光栅化路径更新。
    const bool upright =
        m_view.quarterTurns == 0 && !m_view.mirrorX && !m_view.mirrorY;
    if (m_appUi.canvasTextField.IsComposing() && upright)
    {
        const std::wstring_view value = m_appUi.canvasTextField.Text();
        const int start = m_appUi.canvasTextField.SelectionStart();
        const int end = m_appUi.canvasTextField.SelectionEnd();
        const float baselineX = originX;
        const float baselineY = originY + ascent * zoom;
        const float compositionLeft = baselineX + prefixDoc(start) * zoom;
        m_uiHost.Text().DrawText(m_uiHost.Renderer(), baselineX, baselineY, value.substr(0, static_cast<size_t>(start)),
                        screenStyle);
        const float compositionRight = m_uiHost.Text().DrawText(
            m_uiHost.Renderer(), compositionLeft, baselineY, m_appUi.canvasTextField.Composition(), screenStyle);
        m_uiHost.Text().DrawText(m_uiHost.Renderer(), compositionRight, baselineY,
                        value.substr(static_cast<size_t>(end)), screenStyle);
        const float underline = std::max(1.0f, m_uiHost.DpiScale());
        m_uiHost.Renderer().FillRect({ compositionLeft, baselineY + lineHeight * zoom - underline,
                        compositionRight, baselineY + lineHeight * zoom },
                      m_uiHost.ThemeRef().accent);
    }

    m_uiHost.Renderer().PopClip();
}

bool Application::CanvasTextInput::IsInputActive() const noexcept
{
    return m_app.m_appUi.textEditLayer >= 0;
}

ui::TextField* Application::CanvasTextInput::InputField() noexcept
{
    return IsInputActive() ? &m_app.m_appUi.canvasTextField : nullptr;
}

const ui::TextField* Application::CanvasTextInput::InputField() const noexcept
{
    return IsInputActive() ? &m_app.m_appUi.canvasTextField : nullptr;
}

gfx::Rect Application::CanvasTextInput::InputBounds() const noexcept
{
    return IsInputActive() ? m_app.TextEditBounds() : gfx::Rect{};
}

gfx::Rect Application::CanvasTextInput::InputCaretBounds() const
{
    if (!IsInputActive())
    {
        return {};
    }
    app::Application::CanvasTextFrame frame;
    return m_app.BuildCanvasTextFrame(frame) ? m_app.CanvasTextCaretBounds(frame) : gfx::Rect{};
}

bool Application::CanvasTextInput::OnChar(wchar_t ch)
{
    if (!IsInputActive())
    {
        return false;
    }
    if (ch >= L' ' && m_app.m_appUi.canvasTextField.Insert(ch))
    {
        OnTextChanged();
    }
    return true;
}

bool Application::CanvasTextInput::BeginComposition()
{
    if (!IsInputActive())
    {
        return false;
    }
    m_app.m_appUi.canvasTextField.BeginComposition();
    return true;
}

bool Application::CanvasTextInput::UpdateComposition(std::wstring_view composition)
{
    if (!IsInputActive())
    {
        return false;
    }
    m_app.m_appUi.canvasTextField.UpdateComposition(composition);
    return true;
}

bool Application::CanvasTextInput::CommitComposition(std::wstring_view text)
{
    if (!IsInputActive())
    {
        return false;
    }
    const bool changed = m_app.m_appUi.canvasTextField.CommitComposition(text);
    if (changed)
    {
        OnTextChanged();
    }
    return changed;
}

void Application::CanvasTextInput::ClearComposition()
{
    m_app.m_appUi.canvasTextField.ClearComposition();
}

void Application::CanvasTextInput::OnTextChanged()
{
    m_app.SyncTextEdit();
    m_app.StartCaretBlink();
    m_app.Invalidate();
}

ui::TextField* Application::ActiveTextField()
{
    return m_textInput.ActiveField();
}

const ui::TextField* Application::ActiveTextField() const
{
    return m_textInput.ActiveField();
}

bool Application::BeginTextSelection(int x, int y, bool shift)
{
    if (m_appUi.renameEdit.IsActive())
    {
        return false;
    }
    ui::TextField* field = ActiveTextField();
    const gfx::Rect bounds = m_textInput.ActiveBounds();
    if (field == nullptr || bounds.IsEmpty() ||
        !bounds.Contains(static_cast<float>(x), static_cast<float>(y)))
    {
        return false;
    }

    // "这一次点击该变成什么"（单击定位 / 双击选词 / 三击全选 / Shift 扩选）的判定
    // 在 ui::TextSelection 里，与输入框绑在一起。这里只提供落点是哪个框的哪个 x。
    float localX = static_cast<float>(x) - bounds.left -
                   ui::layout::kTextFieldInset * m_uiHost.DpiScale();
    gfx::TextStyle style = m_uiHost.ThemeRef().bodyStyle;
    if (field == &m_appUi.canvasTextField && m_appUi.textEditSettings != nullptr)
    {
        // 画布文字没有输入框边框：命中点先换成文档坐标，再按字号换回文本偏移。
        localX = CanvasTextOffsetAt(x, y);
        style = CanvasTextStyle(*m_appUi.textEditSettings, 1.0f);
    }
    m_appUi.textSelection.Begin(*field, localX, x, y, m_uiHost.Text(), style, shift);
    m_appUi.caretVisible = true;
    m_windowHost->Capture(true);
    Invalidate();
    return true;
}

bool Application::UpdateTextSelection(int x)
{
    if (!m_appUi.textSelection.Active())
    {
        return false;
    }
    // 浮层关闭或焦点切换后，旧拖选立即作废：继续往旧框里塞光标，会是"鼠标在
    // 别处拖动，某个看不见的输入框在改选区"。
    ui::TextField* field = ActiveTextField();
    const gfx::Rect bounds = m_textInput.ActiveBounds();
    if (field == nullptr || field != m_appUi.textSelection.BoundField() || bounds.IsEmpty())
    {
        m_appUi.textSelection.End();
        return false;
    }
    if (field == &m_appUi.canvasTextField && m_appUi.textEditSettings != nullptr)
    {
        if (!m_appUi.textSelection.DragTo(*field, CanvasTextOffsetAt(x, m_cursorY), m_uiHost.Text(),
                                    CanvasTextStyle(*m_appUi.textEditSettings, 1.0f)))
        {
            return false;
        }
    }
    else if (!m_appUi.textSelection.DragTo(*field, static_cast<float>(x) - bounds.left -
                                                  ui::layout::kTextFieldInset * m_uiHost.DpiScale(),
                                     m_uiHost.Text(), m_uiHost.ThemeRef().bodyStyle))
    {
        return false;
    }
    m_appUi.caretVisible = true;
    Invalidate();
    return true;
}

void Application::EndTextSelection(bool releaseCapture)
{
    m_appUi.textSelection.End();
    if (releaseCapture && m_windowHost->HasCapture())
    {
        m_windowHost->Capture(false);
    }
}

bool Application::HandleTextEditKey(unsigned key, bool shift, bool control, bool numericOnly,
                                    bool allowSign)
{
    ui::TextInputTarget* target = m_textInput.ActiveTarget();
    if (target == nullptr)
    {
        return false;
    }

    // 键到文本的映射只有一份（ui/TextEdit）：会话负责目标解析与变化通知，
    // 这里只保留数值约束、光标定时器和应用侧的收尾。
    ui::TextEditOptions options;
    options.digitsOnly = numericOnly;
    options.allowSign = allowSign;
    const ui::TextEditResult edit =
        m_textInput.HandleKey(static_cast<unsigned>(key), shift, control, options);
    if (!edit.handled)
    {
        return false;
    }
    if (m_appUi.keymap.IsOpen() && target == &m_appUi.keymap)
    {
        AfterKeymapInput();
    }
    StartCaretBlink();
    Invalidate();
    return true;
}

bool Application::BeginImeComposition()
{
    if (!m_textInput.BeginComposition())
    {
        return false;
    }
    StartCaretBlink();
    Invalidate();
    return true;
}

bool Application::UpdateImeComposition(std::wstring_view composition)
{
    const bool updated = m_textInput.UpdateComposition(composition);
    if (updated)
    {
        Invalidate();
    }
    return updated;
}

bool Application::CommitImeComposition(std::wstring_view text)
{
    const bool changed = m_textInput.CommitComposition(text);
    StartCaretBlink();
    Invalidate();
    return changed;
}

void Application::CancelImeComposition()
{
    m_textInput.CancelComposition();
    Invalidate();
}

} // namespace app
