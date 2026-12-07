#include "app/Application.h"

#include "app/ApplicationInternal.h"
#include "core/Log.h"
#include "core/Text.h"

#include <algorithm>
#include <format>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace app
{

bool Application::CanFilterActiveLayer() const
{
    if (m_processingTask || DocumentEditInProgress() || m_document.Layers().empty())
    {
        return false;
    }
    const int index = std::clamp(m_document.ActiveLayer(), 0,
                                 static_cast<int>(m_document.Layers().size()) - 1);
    const app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(index)];
    if (layer.group || layer.pixels == nullptr)
    {
        return false;
    }
    return !LayerEffectivelyLocked(index);
}

bool Application::CanImageOutline() const
{
    if (m_processingTask || DocumentEditInProgress() || m_document.Layers().empty())
    {
        return false;
    }
    const int index = std::clamp(m_document.ActiveLayer(), 0,
                                 static_cast<int>(m_document.Layers().size()) - 1);
    const app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(index)];
    // 目标可以是空白图层：描边写入时才分配像素。
    if (layer.group || LayerEffectivelyLocked(index))
    {
        return false;
    }
    // 轮廓来自所有可见图层的合成结果，至少要有一层可见像素。
    for (size_t i = 0; i < m_document.Layers().size(); ++i)
    {
        const app::LayerItem& candidate = m_document.Layers()[i];
        if (!candidate.group && candidate.pixels != nullptr &&
            LayerEffectivelyVisible(static_cast<int>(i)))
        {
            return true;
        }
    }
    return false;
}

bool Application::ApplyLayerFilter(const paint::FilterSettings& settings, std::wstring& error)
{
    return ApplyLayerFilter(settings, FilterScope::ActiveLayer, error);
}

bool Application::ApplyLayerFilter(const paint::FilterSettings& settings, FilterScope scope,
                                   std::wstring& error)
{
    error.clear();
    paint::FilterSettings effective = settings;
    if (scope == FilterScope::ImageOutline)
    {
        effective.outlineOnly = true;
    }
    if (m_processingTask)
    {
        error = L"已有图像处理任务正在进行，请稍候";
        return false;
    }
    if (m_document.Layers().empty())
    {
        error = L"当前没有可处理的图层";
        return false;
    }
    // 进行中的文字编辑先落定，图层数组可能因新建空层被撤掉而移位。
    if (m_appUi.textEditLayer >= 0)
    {
        CommitTextEdit();
    }
    if (DocumentEditInProgress())
    {
        error = L"请先结束当前的画布或图层编辑操作";
        return false;
    }
    const int index = std::clamp(m_document.ActiveLayer(), 0,
                                 static_cast<int>(m_document.Layers().size()) - 1);
    app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(index)];
    if (layer.group)
    {
        error = L"当前图层是组，请选择像素图层";
        return false;
    }
    if (LayerEffectivelyLocked(index))
    {
        error = L"当前图层已锁定";
        return false;
    }
    paint::BitmapLayer* pixels = layer.pixels.get();
    if (pixels != nullptr && (pixels->Width() <= 0 || pixels->Height() <= 0))
    {
        error = L"当前图层没有可处理的像素";
        return false;
    }
    // 图像描边可以写进空白图层，提交结果时再按文档尺寸分配像素。
    if (pixels == nullptr && scope != FilterScope::ImageOutline)
    {
        error = L"当前图层是空白图层，没有可处理的像素";
        return false;
    }

    DocumentTaskStamp stamp;
    LayerFilterSnapshot snapshot;
    paint::ImageData composite;
    try
    {
        CaptureDocumentTaskStamp(m_document, m_documentGeneration, m_contentRevision, m_selection,
                                 stamp);
        if (scope == FilterScope::ImageOutline)
        {
            // “图像描边”以所有可见图层的合成结果为输入，描边本身写回当前图层。
            composite = CompositeVisibleLayers();
            if (composite.Empty())
            {
                error = L"图像没有可描边的可见内容";
                return false;
            }
        }
        if (!CaptureLayerFilter(m_document, m_selection, effective, scope,
                                scope == FilterScope::ImageOutline ? &composite : nullptr,
                                snapshot, error))
        {
            return false;
        }
    }
    catch (const std::bad_alloc&)
    {
        error = L"内存不足，无法创建滤镜处理快照";
        return false;
    }

    auto result = std::make_shared<LayerFilterResult>();
    core::TaskHandle handle = SubmitTask(
        [snapshot, result](const core::CancellationToken& token,
                           const core::TaskProgressCallback& progress)
        {
            if (!ComputeLayerFilter(snapshot, token, *result, progress))
            {
                throw std::runtime_error(core::ToUtf8(result->error));
            }
        },
        [this, stamp, result](const core::TaskCompletion& completion)
        {
            if (!FinishProcessingTask(completion.handle))
            {
                return;
            }
            CompleteLayerFilterTask(stamp, std::move(*result), completion);
        });
    if (!handle.IsValid())
    {
        error = L"无法启动滤镜处理任务";
        return false;
    }
    BeginProcessingTask(effective.outlineOnly
                            ? L"图像描边"
                            : (effective.kind == paint::FilterKind::Outline ? L"描边"
                                                                           : L"滤镜"),
                        std::move(handle));
    return true;
}

void Application::CompleteLayerFilterTask(const DocumentTaskStamp& stamp, LayerFilterResult result,
                                          const core::TaskCompletion& completion)
{
    if (completion.status == core::TaskStatus::Canceled)
    {
        SLG_LOG_INFO("layer filter canceled");
        return;
    }
    if (completion.status == core::TaskStatus::Failed)
    {
        std::wstring message = result.error.empty() ? L"滤镜处理失败" : result.error;
        SLG_LOG_ERROR("layer filter failed: {}", core::ToUtf8(message));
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
        SLG_LOG_INFO("layer filter result discarded: document changed");
        ShowFileError(L"文档已在滤镜处理期间修改，结果未应用");
        return;
    }

    const int index = LayerIndexOfId(stamp.activeLayerId);
    if (index < 0 || result.before.empty() || result.after.empty())
    {
        SLG_LOG_ERROR("layer filter commit rejected: target or pixels missing");
        return;
    }
    LayerItem& layer = m_document.Layers()[static_cast<size_t>(index)];
    if (LayerEffectivelyLocked(index))
    {
        SLG_LOG_WARN("layer filter commit rejected: target is no longer editable");
        return;
    }
    if (result.before == result.after)
    {
        return;
    }
    paint::BitmapLayer* pixels = layer.pixels.get();
    if (pixels == nullptr)
    {
        // 图像描边允许写进空白图层：此时才分配像素。
        if (!EnsureLayerPixels(layer))
        {
            SLG_LOG_ERROR("layer filter commit rejected: pixel allocation failed");
            ShowFileError(L"无法为图层分配像素，滤镜结果未应用");
            return;
        }
        pixels = layer.pixels.get();
        if (pixels == nullptr)
        {
            return;
        }
    }

    const int width = pixels->Width();
    const int height = pixels->Height();
    pixels->WriteArea(0, 0, width, height, result.after.data());
    layer.text.reset();
    layer.shapes.clear();
    layer.kind = LayerKind::Raster;
    if (result.revealLayer && !LayerEffectivelyVisible(index))
    {
        // 图像描边可以写进隐藏图层；把该层连同所在组一起显示出来，
        // 可见性会随这一步历史一起撤销。
        layer.visible = true;
        int parentIndex = layer.parent != 0 ? LayerIndexOfId(layer.parent) : -1;
        while (parentIndex >= 0)
        {
            LayerItem& ancestor = m_document.Layers()[static_cast<size_t>(parentIndex)];
            ancestor.visible = true;
            parentIndex = ancestor.parent != 0 ? LayerIndexOfId(ancestor.parent) : -1;
        }
    }

    PixelPatch patch;
    patch.layerId = layer.id;
    patch.left = 0;
    patch.top = 0;
    patch.right = width;
    patch.bottom = height;
    patch.before = std::move(result.before);
    patch.after = std::move(result.after);
    std::vector<PixelPatch> patches;
    patches.push_back(std::move(patch));
    const std::wstring historyLabel =
        result.historyLabel.empty() ? L"滤镜" : result.historyLabel;
    RecordHistory(std::move(patches), historyLabel);
    Invalidate();
    SLG_LOG_INFO("filter applied: layer {} ({}x{})", layer.id, width, height);
}

void Application::InvertActiveLayer()
{
    paint::FilterSettings settings;
    settings.kind = paint::FilterKind::Invert;
    std::wstring error;
    if (!ApplyLayerFilter(settings, error))
    {
        SLG_LOG_WARN("invert rejected: {}", core::ToUtf8(error));
    }
}

namespace
{
    std::wstring ActiveLayerName(const std::vector<app::LayerItem>& layers, int active)
    {
        if (layers.empty())
        {
            return L"";
        }
        const int index = std::clamp(active, 0, static_cast<int>(layers.size()) - 1);
        return layers[static_cast<size_t>(index)].name;
    }
} // namespace

void Application::ShowBrightnessContrastDialog()
{
    if (!m_windowHost->NativeWindow() || !CanFilterActiveLayer())
    {
        return;
    }
    CommitLayerRename();
    CloseColorPicker();

    const gfx::Rect windowBounds = m_windowHost->ClientBounds();

    const std::wstring layerName =
        ActiveLayerName(m_document.Layers(), m_document.ActiveLayer());
    m_appUi.filter.Begin(FilterDialogKind::BrightnessContrast);
    const DialogSpec spec = FilterDialogSpec(FilterDialogKind::BrightnessContrast, layerName);
    m_appUi.popups.Open(&m_appUi.dialog, [&]
    {
        m_appUi.dialog.Open(spec.title, spec.lines, spec.buttons, m_uiHost.DpiScale(), m_uiHost.ThemeRef(), m_uiHost.Text(),
                      windowBounds, m_appUi.filter.Fields());
    });
    UpdateFilterSummary();
    m_appUi.dialog.FocusField(kBrightnessRowBrightness);
    m_appUi.filter.brightness.Edit().SelectAll();
    ResetTooltip();
    Invalidate();
    SLG_LOG_INFO("dialog opened: brightness/contrast");
}

void Application::ShowHueSaturationDialog()
{
    if (!m_windowHost->NativeWindow() || !CanFilterActiveLayer())
    {
        return;
    }
    CommitLayerRename();
    CloseColorPicker();

    const gfx::Rect windowBounds = m_windowHost->ClientBounds();

    const std::wstring layerName =
        ActiveLayerName(m_document.Layers(), m_document.ActiveLayer());
    m_appUi.filter.Begin(FilterDialogKind::HueSaturation);
    const DialogSpec spec = FilterDialogSpec(FilterDialogKind::HueSaturation, layerName);
    m_appUi.popups.Open(&m_appUi.dialog, [&]
    {
        m_appUi.dialog.Open(spec.title, spec.lines, spec.buttons, m_uiHost.DpiScale(), m_uiHost.ThemeRef(), m_uiHost.Text(),
                      windowBounds, m_appUi.filter.Fields());
    });
    UpdateFilterSummary();
    m_appUi.dialog.FocusField(kHueRowHue);
    m_appUi.filter.hue.Edit().SelectAll();
    ResetTooltip();
    Invalidate();
    SLG_LOG_INFO("dialog opened: hue/saturation");
}

void Application::ShowGaussianBlurDialog()
{
    if (!m_windowHost->NativeWindow() || !CanFilterActiveLayer())
    {
        return;
    }
    CommitLayerRename();
    CloseColorPicker();

    const gfx::Rect windowBounds = m_windowHost->ClientBounds();

    const std::wstring layerName =
        ActiveLayerName(m_document.Layers(), m_document.ActiveLayer());
    m_appUi.filter.Begin(FilterDialogKind::GaussianBlur);
    const DialogSpec spec = FilterDialogSpec(FilterDialogKind::GaussianBlur, layerName);
    m_appUi.popups.Open(&m_appUi.dialog, [&]
    {
        m_appUi.dialog.Open(spec.title, spec.lines, spec.buttons, m_uiHost.DpiScale(), m_uiHost.ThemeRef(), m_uiHost.Text(),
                      windowBounds, m_appUi.filter.Fields());
    });
    UpdateFilterSummary();
    m_appUi.dialog.FocusField(kBlurRowRadius);
    m_appUi.filter.blurRadius.Edit().SelectAll();
    ResetTooltip();
    Invalidate();
    SLG_LOG_INFO("dialog opened: gaussian blur");
}

void Application::ShowOutlineDialog()
{
    if (!m_windowHost->NativeWindow() || !CanFilterActiveLayer())
    {
        return;
    }
    CommitLayerRename();
    CloseColorPicker();

    const gfx::Rect windowBounds = m_windowHost->ClientBounds();

    const std::wstring layerName =
        ActiveLayerName(m_document.Layers(), m_document.ActiveLayer());
    m_appUi.filter.Begin(FilterDialogKind::Outline, m_state.brushColor, HasSelection());
    const DialogSpec spec = FilterDialogSpec(FilterDialogKind::Outline, layerName);
    m_appUi.popups.Open(&m_appUi.dialog, [&]
    {
        m_appUi.dialog.Open(spec.title, spec.lines, spec.buttons, m_uiHost.DpiScale(),
                            m_uiHost.ThemeRef(), m_uiHost.Text(), windowBounds,
                            m_appUi.filter.Fields());
    });
    UpdateFilterSummary();
    m_appUi.dialog.FocusField(kOutlineRowWidth);
    m_appUi.filter.outlineWidth.Edit().SelectAll();
    ResetTooltip();
    Invalidate();
    SLG_LOG_INFO("dialog opened: outline");
}

void Application::ShowImageOutlineDialog()
{
    if (!m_windowHost->NativeWindow() || !CanImageOutline())
    {
        return;
    }
    CommitLayerRename();
    CloseColorPicker();

    const gfx::Rect windowBounds = m_windowHost->ClientBounds();

    const std::wstring layerName =
        ActiveLayerName(m_document.Layers(), m_document.ActiveLayer());
    const int activeIndex =
        std::clamp(m_document.ActiveLayer(), 0,
                   static_cast<int>(m_document.Layers().size()) - 1);
    const bool targetHidden = !LayerEffectivelyVisible(activeIndex);
    m_appUi.filter.Begin(FilterDialogKind::Outline, m_state.brushColor, false, true);
    const DialogSpec spec = FilterDialogSpec(FilterDialogKind::Outline, layerName, true,
                                             targetHidden);
    m_appUi.popups.Open(&m_appUi.dialog, [&]
    {
        m_appUi.dialog.Open(spec.title, spec.lines, spec.buttons, m_uiHost.DpiScale(),
                            m_uiHost.ThemeRef(), m_uiHost.Text(), windowBounds,
                            m_appUi.filter.Fields());
    });
    UpdateFilterSummary();
    m_appUi.dialog.FocusField(kOutlineRowWidth);
    m_appUi.filter.outlineWidth.Edit().SelectAll();
    ResetTooltip();
    Invalidate();
    SLG_LOG_INFO("dialog opened: image outline");
}

void Application::UpdateFilterSummary()
{
    int row = -1;
    switch (m_appUi.filter.kind)
    {
    case FilterDialogKind::BrightnessContrast:
        row = kBrightnessRowSummary;
        break;
    case FilterDialogKind::HueSaturation:
        row = kHueRowSummary;
        break;
    case FilterDialogKind::GaussianBlur:
        row = kBlurRowSummary;
        break;
    case FilterDialogKind::Outline:
        row = kOutlineRowSummary;
        break;
    case FilterDialogKind::None:
        return;
    }
    const std::wstring layerName =
        ActiveLayerName(m_document.Layers(), m_document.ActiveLayer());
    m_appUi.dialog.SetFieldValue(static_cast<size_t>(row), m_appUi.filter.Summary(layerName));
}

bool Application::ApplyFilterDialog()
{
    paint::FilterSettings settings;
    if (!m_appUi.filter.FillSettings(settings))
    {
        return false;
    }

    m_appUi.filter.error.clear();
    std::wstring error;
    const FilterScope scope =
        m_appUi.filter.imageOutline ? FilterScope::ImageOutline : FilterScope::ActiveLayer;
    if (!ApplyLayerFilter(settings, scope, error))
    {
        m_appUi.filter.error = std::move(error);
        UpdateFilterSummary();
        SLG_LOG_WARN("filter rejected: {}", core::ToUtf8(m_appUi.filter.error));
        Invalidate();
        return false;
    }
    return true;
}

} // namespace app
