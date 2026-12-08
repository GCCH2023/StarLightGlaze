#include "app/DocumentDialogs.h"

#include "app/ApplicationInternal.h"
#include "app/Command.h"
#include "paint/ImageTransform.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <utility>

namespace app
{

// 颜色按显示精度比较：取色器只动浮点通道，肉眼相同即可认为是同一个颜色。
namespace
{
    bool SameBackgroundColor(const gfx::Color& a, const gfx::Color& b)
    {
        constexpr float kEpsilon = 1.0f / 512.0f;
        return std::abs(a.r - b.r) < kEpsilon && std::abs(a.g - b.g) < kEpsilon &&
               std::abs(a.b - b.b) < kEpsilon && std::abs(a.a - b.a) < kEpsilon;
    }
} // namespace

gfx::Color BackgroundChoiceColor(int choice, const gfx::Color& custom)
{
    switch (choice)
    {
    case kNewDocBackgroundWhite:
        return { 1.0f, 1.0f, 1.0f, 1.0f };
    case kNewDocBackgroundBlack:
        return { 0.0f, 0.0f, 0.0f, 1.0f };
    case kNewDocBackgroundTransparent:
        return { 1.0f, 1.0f, 1.0f, 0.0f };
    default:
        return custom;
    }
}

DialogSpec NewDocumentDialogSpec()
{
    return { L"新建文档",
             { L"设置画布尺寸、分辨率与背景，创建后可继续调整视图。" },
             {
                 { L"取消", static_cast<int>(Command::DialogCancel), false },
                 { L"创建", static_cast<int>(Command::DialogConfirm), true },
             } };
}

DialogSpec UnsavedChangesDialogSpec(const std::wstring& documentName)
{
    return { L"未保存的更改",
             {
                 std::format(L"是否保存对“{}”的更改？", documentName),
                 L"如果不保存，本次修改将永久丢失。",
             },
             {
                 { L"保存", static_cast<int>(Command::DialogConfirm), true },
                 { L"不保存", static_cast<int>(Command::DialogDiscard) },
                 { L"取消", static_cast<int>(Command::DialogCancel) },
             } };
}

DialogSpec RecoveryDialogSpec()
{
    return { L"恢复文档",
             {
                 L"检测到上次未正常退出时留下的自动恢复文件。",
                 L"恢复后可以继续编辑；保存时会让你选择正式文件。",
             },
             {
                 { L"恢复", static_cast<int>(Command::DialogConfirm), true },
                 { L"丢弃", static_cast<int>(Command::DialogDiscard) },
                 { L"暂不处理", static_cast<int>(Command::DialogCancel) },
             } };
}

void NewDocumentForm::Begin(int documentWidth, int documentHeight, int documentResolution,
                            int documentResolutionUnit)
{
    ++serial;
    name.SetMaxLength(64);
    name.SetText(std::format(L"未命名 {}", serial));
    preset = 0;
    unit = 0;
    resolutionUnit = documentResolutionUnit;
    // 背景下拉与自定义背景色不在这里重置：它们记在表单上，关掉对话框再打开
    // 仍然保留上次的选择；跨进程的保留由 core::Settings 绑定这两项负责。
    // 沿用当前文档的尺寸与打印分辨率，连续新建时不必反复输入。
    resolution.SetValue(documentResolution);
    width.SetValue(documentWidth);
    height.SetValue(documentHeight);
    error.clear();
    // 打开对话框是一次程序化重置，历史从空白开始。
    name.ClearHistory();
    width.Edit().ClearHistory();
    height.Edit().ClearHistory();
    resolution.Edit().ClearHistory();
}

void NewDocumentForm::Commit()
{
    width.Commit();
    height.Commit();
    resolution.Commit();
}

void NewDocumentForm::Reset()
{
    open = false;
    colorPick = false;
}

std::vector<ui::DialogField> NewDocumentForm::Fields()
{
    std::vector<std::wstring> presets;
    presets.reserve(static_cast<size_t>(kNewDocSizePresetCount));
    for (const NewDocSizePreset& entry : kNewDocSizePresets)
    {
        presets.emplace_back(entry.label);
    }
    return {
        { L"名称", &name, false },
        { L"预设尺寸", nullptr, false, {}, std::move(presets), &preset },
        { L"宽度", &width.Edit(), true, {}, {}, nullptr, { L"像素", L"毫米", L"厘米" }, &unit },
        { L"高度", &height.Edit(), true, {}, {}, nullptr, { L"像素", L"毫米", L"厘米" }, &unit },
        { L"打印分辨率", &resolution.Edit(), true, {}, {}, nullptr,
          { L"像素/英寸", L"像素/厘米" }, &resolutionUnit },
        { L"背景", nullptr, false, {}, { L"白色", L"黑色", L"指定色", L"透明" }, &background,
          {}, nullptr, 0.0f, 44.0f },
        { L"像素大小", nullptr, false, {} },
        { L"打印尺寸", nullptr, false, {} },
    };
}

std::wstring NewDocumentForm::NameOrFallback() const
{
    std::wstring value = name.Text();
    if (value.empty())
    {
        value = std::format(L"未命名 {}", serial);
    }
    return value;
}

bool NewDocumentForm::ReadRequest(Request& out, std::wstring& reason) const
{
    if (!ValidatedPixelSize(out.width, out.height, reason))
    {
        return false;
    }
    out.resolution = resolution.Value();
    out.resolutionUnit = resolutionUnit;
    out.background = SwatchColor();
    out.name = NameOrFallback();
    return true;
}

bool NewDocumentForm::ValidatedPixelSize(int& pixelWidth, int& pixelHeight,
                                         std::wstring& reason) const
{
    PixelSize(pixelWidth, pixelHeight);
    if (pixelWidth <= 0 || pixelHeight <= 0 || pixelWidth > kMaxDocumentExtent ||
        pixelHeight > kMaxDocumentExtent)
    {
        reason = std::format(L"尺寸超出范围：单边最大 {} 像素", kMaxDocumentExtent);
        return false;
    }
    if (static_cast<long long>(pixelWidth) * static_cast<long long>(pixelHeight) >
        kMaxDocumentPixels)
    {
        reason = std::format(L"像素总量过大：上限 {} 百万像素", kMaxDocumentPixels / 1000000);
        return false;
    }
    return true;
}

double NewDocumentForm::PixelsPerMm() const
{
    const double value = static_cast<double>(resolution.Value());
    // 像素/英寸 与 像素/厘米 统一折成每毫米像素数。
    const double pixelsPerInch = resolutionUnit == 0 ? value : value * 2.54;
    return pixelsPerInch / 25.4;
}

void NewDocumentForm::ConvertUnit(int oldUnit)
{
    if (oldUnit == unit || unit < 0 || unit > 2)
    {
        return;
    }
    const double pixelsPerMm = PixelsPerMm();
    const auto toPixels = [](int value, int fromUnit, double pxPerMm)
    {
        const double scaled = static_cast<double>(value);
        return fromUnit == 0 ? scaled
                             : (fromUnit == 1 ? scaled * pxPerMm : scaled * pxPerMm * 10.0);
    };
    const auto fromPixels = [](double pixels, int toUnit, double pxPerMm)
    {
        const double value = toUnit == 0 ? pixels
                             : (toUnit == 1 ? pixels / pxPerMm
                                            : pixels / (pxPerMm * 10.0));
        return std::max(static_cast<int>(std::lround(value)), 1);
    };

    const int pixelWidth = width.Value();
    const int pixelHeight = height.Value();
    width.SetValue(fromPixels(toPixels(pixelWidth, oldUnit, pixelsPerMm), unit, pixelsPerMm));
    height.SetValue(
        fromPixels(toPixels(pixelHeight, oldUnit, pixelsPerMm), unit, pixelsPerMm));
    // 换单位是程序化换算，旧数字属于旧单位，不能拿来做撤销。
    width.Edit().ClearHistory();
    height.Edit().ClearHistory();
    preset = 0;
}

void NewDocumentForm::ApplyPreset(int presetIndex)
{
    if (presetIndex <= 0 || presetIndex >= kNewDocSizePresetCount)
    {
        return;
    }
    const NewDocSizePreset& size = kNewDocSizePresets[presetIndex];
    unit = 0;
    width.SetValue(size.width);
    height.SetValue(size.height);
    // 预设是整组换值，历史按旧尺寸记的，直接丢弃。
    width.Edit().ClearHistory();
    height.Edit().ClearHistory();
}

void NewDocumentForm::PixelSize(int& pixelWidth, int& pixelHeight) const
{
    const double pixelsPerMm = PixelsPerMm();
    const auto toPixels = [pixelsPerMm](int value, int fromUnit)
    {
        const double scaled = static_cast<double>(value);
        const double pixels = fromUnit == 0
                                  ? scaled
                                  : (fromUnit == 1 ? scaled * pixelsPerMm
                                                   : scaled * pixelsPerMm * 10.0);
        return static_cast<int>(std::lround(pixels));
    };
    pixelWidth = toPixels(width.Value(), unit);
    pixelHeight = toPixels(height.Value(), unit);
}

gfx::Color NewDocumentForm::SwatchColor() const
{
    return BackgroundChoiceColor(background, backgroundColor);
}

void NewDocumentForm::UpdateSummary(ui::Dialog& dialog, size_t pixelRow, size_t printRow) const
{
    if (!open)
    {
        return;
    }
    if (!error.empty())
    {
        // 创建被拒时把原因显示在摘要行，用户改完任意字段再恢复常规摘要。
        dialog.SetFieldValue(pixelRow, error);
        dialog.SetFieldValue(printRow, L"—");
        return;
    }
    const double pixelsPerMm = PixelsPerMm();
    // 毫米直接取当前显示单位的值，避免像素取整后再折回造成误差。
    const auto toMillimeters = [](int value, int fromUnit)
    {
        return fromUnit == 1 ? static_cast<double>(value)
                             : (fromUnit == 2 ? static_cast<double>(value) * 10.0 : -1.0);
    };

    int pixelWidth = 0;
    int pixelHeight = 0;
    PixelSize(pixelWidth, pixelHeight);
    const double mmWidth = unit == 0 ? static_cast<double>(pixelWidth) / pixelsPerMm
                                     : toMillimeters(width.Value(), unit);
    const double mmHeight = unit == 0 ? static_cast<double>(pixelHeight) / pixelsPerMm
                                      : toMillimeters(height.Value(), unit);
    dialog.SetFieldValue(pixelRow,
                         std::format(L"{} × {} 像素", pixelWidth, pixelHeight));
    dialog.SetFieldValue(printRow, std::format(L"{:.1f} × {:.1f} 毫米", mmWidth, mmHeight));
}

void ImageSizeDialogState::Begin(int documentWidth, int documentHeight)
{
    initialWidth = documentWidth;
    initialHeight = documentHeight;
    width.SetValue(documentWidth);
    height.SetValue(documentHeight);
    aspect = 0;
    error.clear();
    width.Edit().ClearHistory();
    height.Edit().ClearHistory();
}

void ImageSizeDialogState::Commit()
{
    width.Commit();
    height.Commit();
}

ImageSizeDialogState::Request ImageSizeDialogState::ReadRequest() const
{
    Request out;
    out.width = width.Value();
    out.height = height.Value();
    return out;
}

void ImageSizeDialogState::Reset()
{
    open = false;
}

void ImageSizeDialogState::SyncAspect(int sourceRow, int widthRow)
{
    if (aspect != 0 || initialWidth <= 0 || initialHeight <= 0)
    {
        return;
    }
    const bool widthDrives = sourceRow == widthRow;
    const ui::TextField& edited = widthDrives ? width.Edit() : height.Edit();
    // 输入框被清空时先不动另一侧，等用户落下一个有效数字再同步。
    if (edited.Text().empty())
    {
        return;
    }
    const auto clampExtent = [](long long value)
    {
        return static_cast<int>(
            std::clamp<long long>(value, 1LL, static_cast<long long>(kMaxDocumentExtent)));
    };
    if (widthDrives)
    {
        const long long next = static_cast<long long>(width.Value()) * initialHeight /
                               initialWidth;
        height.SetValue(clampExtent(next));
        height.Edit().ClearHistory();
    }
    else
    {
        const long long next = static_cast<long long>(height.Value()) * initialWidth /
                               initialHeight;
        width.SetValue(clampExtent(next));
        width.Edit().ClearHistory();
    }
}

void ImageSizeDialogState::UpdateSummary(ui::Dialog& dialog, size_t row, int documentWidth,
                                         int documentHeight)
{
    if (!open)
    {
        return;
    }
    if (!error.empty())
    {
        dialog.SetFieldValue(row, error);
        return;
    }
    dialog.SetFieldValue(row,
                         std::format(L"当前尺寸：{} × {} 像素", documentWidth, documentHeight));
}

void CanvasSizeDialogState::Begin(int documentWidth, int documentHeight)
{
    width.SetValue(documentWidth);
    height.SetValue(documentHeight);
    anchor = static_cast<int>(paint::CanvasAnchor::Center);
    error.clear();
    width.Edit().ClearHistory();
    height.Edit().ClearHistory();
}

void CanvasSizeDialogState::Commit()
{
    width.Commit();
    height.Commit();
}

CanvasSizeDialogState::Request CanvasSizeDialogState::ReadRequest() const
{
    Request out;
    out.width = width.Value();
    out.height = height.Value();
    // 锚点来自下拉框下标，收敛到枚举的合法区间再交给文档层。
    out.anchor = static_cast<paint::CanvasAnchor>(std::clamp(anchor, 0, 8));
    return out;
}

void CanvasSizeDialogState::Reset()
{
    open = false;
}

void CanvasSizeDialogState::UpdateSummary(ui::Dialog& dialog, size_t row, int documentWidth,
                                          int documentHeight)
{
    if (!open)
    {
        return;
    }
    if (!error.empty())
    {
        dialog.SetFieldValue(row, error);
        return;
    }
    dialog.SetFieldValue(row,
                         std::format(L"当前尺寸：{} × {} 像素", documentWidth, documentHeight));
}

void BackgroundColorDialogState::Begin(const gfx::Color& current,
                                       const gfx::Color& foregroundColor)
{
    foreground = foregroundColor;
    // 透明背景没有可展示的 RGB：把自定义色换成白色，切到“指定色”时取色器不至于全透明。
    color = current.a <= 0.0f ? gfx::Color{ 1.0f, 1.0f, 1.0f, 1.0f } : current;
    if (current.a <= 0.0f)
    {
        background = kNewDocBackgroundTransparent;
    }
    else if (SameBackgroundColor(current, { 1.0f, 1.0f, 1.0f, 1.0f }))
    {
        background = kNewDocBackgroundWhite;
    }
    else if (SameBackgroundColor(current, { 0.0f, 0.0f, 0.0f, 1.0f }))
    {
        background = kNewDocBackgroundBlack;
    }
    else
    {
        background = kNewDocBackgroundCustom;
    }
}

void BackgroundColorDialogState::Reset()
{
    open = false;
    colorPick = false;
}

std::vector<ui::DialogField> BackgroundColorDialogState::Fields()
{
    return {
        { L"背景", nullptr, false, {},
          { L"白色", L"黑色", L"指定色", L"透明", L"前景色" }, &background, {}, nullptr, 0.0f,
          44.0f },
    };
}

gfx::Color BackgroundColorDialogState::SwatchColor() const
{
    if (background == kBackgroundChoiceForeground)
    {
        return foreground;
    }
    return BackgroundChoiceColor(background, color);
}

DialogSpec SettingsDialogSpec()
{
    return { L"设置",
             {},
             {
                 { L"取消", static_cast<int>(Command::DialogCancel), false },
                 { L"确定", static_cast<int>(Command::DialogConfirm), true },
             } };
}

void SettingsDialogState::Begin(const Values& current)
{
    value = current;
    // 输入框自带量程：越界值在这里就被夹回各自范围。
    pixelGridThreshold.SetValue(current.pixelGridThreshold);
    pixelGridThreshold.Edit().ClearHistory();
    gridSize.SetValue(current.gridSize);
    gridSize.Edit().ClearHistory();
    open = true;
}

void SettingsDialogState::Commit()
{
    pixelGridThreshold.Commit();
    gridSize.Commit();
}

void SettingsDialogState::ResetDefaults()
{
    value = Values{};
    pixelGridThreshold.SetValue(value.pixelGridThreshold);
    pixelGridThreshold.Edit().ClearHistory();
    gridSize.SetValue(value.gridSize);
    gridSize.Edit().ClearHistory();
}

void SettingsDialogState::ResetPanels()
{
    value.toolPanel = true;
    value.propertiesPanel = true;
    value.layersPanel = true;
    value.historyPanel = true;
    value.colorPanel = true;
    value.showNavigator = true;
}

void SettingsDialogState::Reset()
{
    open = false;
}

namespace
{
    // 设置页里的复选框行：标签与布尔值一一对应。
    ui::DialogField CheckboxRow(std::wstring label, bool* checked)
    {
        ui::DialogField field;
        field.label = std::move(label);
        field.checked = checked;
        return field;
    }
} // namespace

std::vector<ui::DialogPage> SettingsDialogState::Pages()
{
    ui::DialogPage view;
    view.label = L"视图";
    view.fields.push_back(CheckboxRow(L"显示网格", &value.showGrid));

    ui::DialogField grid;
    grid.label = L"网格大小（文档像素）";
    grid.edit = &gridSize.Edit();
    grid.numeric = true;
    grid.slider = true;
    grid.sliderMin = gridSize.Minimum();
    grid.sliderMax = gridSize.Maximum();
    view.fields.push_back(std::move(grid));

    view.fields.push_back(CheckboxRow(L"显示像素网格", &value.showPixelGrid));

    ui::DialogField threshold;
    threshold.label = L"像素网格阈值（屏幕像素）";
    threshold.edit = &pixelGridThreshold.Edit();
    threshold.numeric = true;
    threshold.slider = true;
    threshold.sliderMin = pixelGridThreshold.Minimum();
    threshold.sliderMax = pixelGridThreshold.Maximum();
    view.fields.push_back(std::move(threshold));
    view.fields.push_back(CheckboxRow(L"画布随面板缩放", &value.canvasFollowPanel));

    ui::DialogPage theme;
    theme.label = L"主题";
    theme.fields.push_back(CheckboxRow(L"深色主题", &value.darkTheme));

    ui::DialogPage panels;
    panels.label = L"面板";
    panels.fields.push_back(CheckboxRow(L"工具列", &value.toolPanel));
    panels.fields.push_back(CheckboxRow(L"属性面板", &value.propertiesPanel));
    panels.fields.push_back(CheckboxRow(L"图层面板", &value.layersPanel));
    panels.fields.push_back(CheckboxRow(L"历史面板", &value.historyPanel));
    panels.fields.push_back(CheckboxRow(L"颜色面板", &value.colorPanel));
    panels.fields.push_back(CheckboxRow(L"导航器", &value.showNavigator));

    // 面板页底部的两个表单操作：只改待提交值，点确定后才生效。
    ui::DialogField resetPanels;
    resetPanels.value = L"重置面板布局";
    resetPanels.actionCommand = static_cast<int>(Command::SettingsResetPanels);
    panels.fields.push_back(std::move(resetPanels));

    ui::DialogField resetAll;
    resetAll.value = L"恢复默认设置";
    resetAll.actionCommand = static_cast<int>(Command::SettingsResetDefaults);
    panels.fields.push_back(std::move(resetAll));

    return { std::move(view), std::move(theme), std::move(panels) };
}

DialogSpec FilterDialogSpec(FilterDialogKind kind, const std::wstring& layerName,
                            bool imageOutline, bool targetHidden)
{
    switch (kind)
    {
    case FilterDialogKind::BrightnessContrast:
        return { L"亮度/对比度",
                 { std::format(L"调整当前图层「{}」的明暗与反差，透明区域保持透明。", layerName) },
                 { { L"取消", static_cast<int>(Command::DialogCancel), false },
                   { L"确定", static_cast<int>(Command::DialogConfirm), true } } };
    case FilterDialogKind::HueSaturation:
        return { L"色相/饱和度",
                 { std::format(L"旋转当前图层「{}」的色相，并调整颜色的浓淡。", layerName) },
                 { { L"取消", static_cast<int>(Command::DialogCancel), false },
                   { L"确定", static_cast<int>(Command::DialogConfirm), true } } };
    case FilterDialogKind::GaussianBlur:
        return { L"高斯模糊",
                 { std::format(L"按半径平滑当前图层「{}」，边缘向外延伸。", layerName) },
                 { { L"取消", static_cast<int>(Command::DialogCancel), false },
                   { L"确定", static_cast<int>(Command::DialogConfirm), true } } };
    case FilterDialogKind::Outline:
        if (imageOutline)
        {
            // 目标图层不可见时描边写进去也看不到，提前说明并会在完成后显示该层。
            return { L"图像描边",
                     { targetHidden
                           ? std::format(
                                 L"沿整幅图像内容添加描边，结果写入当前图层「{}」。"
                                 L"该图层当前不可见，完成后会自动显示。",
                                 layerName)
                           : std::format(L"沿整幅图像内容添加描边，结果写入当前图层「{}」。",
                                         layerName) },
                     { { L"取消", static_cast<int>(Command::DialogCancel), false },
                       { L"确定", static_cast<int>(Command::DialogConfirm), true } } };
        }
        return { L"描边",
                 { std::format(L"沿当前图层「{}」的内容或选区边界添加描边。", layerName) },
                 { { L"取消", static_cast<int>(Command::DialogCancel), false },
                   { L"确定", static_cast<int>(Command::DialogConfirm), true } } };
    case FilterDialogKind::None:
        break;
    }
    return {};
}

void FilterDialogState::Begin(FilterDialogKind dialogKind)
{
    Begin(dialogKind, gfx::Color{ 0.0f, 0.0f, 0.0f, 1.0f }, false);
}

void FilterDialogState::Begin(FilterDialogKind dialogKind, const gfx::Color& foreground,
                              bool hasSelection)
{
    Begin(dialogKind, foreground, hasSelection, false);
}

void FilterDialogState::Begin(FilterDialogKind dialogKind, const gfx::Color& foreground,
                              bool hasSelection, bool wholeImage)
{
    kind = dialogKind;
    error.clear();
    imageOutline = wholeImage;
    switch (kind)
    {
    case FilterDialogKind::BrightnessContrast:
        brightness.Edit().ClearHistory();
        contrast.Edit().ClearHistory();
        break;
    case FilterDialogKind::HueSaturation:
        hue.Edit().ClearHistory();
        saturation.Edit().ClearHistory();
        break;
    case FilterDialogKind::GaussianBlur:
        blurRadius.Edit().ClearHistory();
        break;
    case FilterDialogKind::Outline:
        outlineWidth.Edit().ClearHistory();
        outlineOpacity.Edit().ClearHistory();
        if (outlineWidth.Edit().Text().empty())
        {
            outlineWidth.SetValue(2);
        }
        if (outlineOpacity.Edit().Text().empty())
        {
            outlineOpacity.SetValue(100);
        }
        outlineHasSelection = hasSelection;
        // 无选区时只有一个“图层内容”选项，索引从 0 开始；有选区时 0 是选区边界。
        outlineScope = 0;
        outlineColor = foreground.a > 0.0f ? foreground : gfx::Color{ 0.0f, 0.0f, 0.0f, 1.0f };
        outlineColorPick = false;
        break;
    case FilterDialogKind::None:
        break;
    }
}

void FilterDialogState::Commit()
{
    switch (kind)
    {
    case FilterDialogKind::BrightnessContrast:
        brightness.Commit();
        contrast.Commit();
        break;
    case FilterDialogKind::HueSaturation:
        hue.Commit();
        saturation.Commit();
        break;
    case FilterDialogKind::GaussianBlur:
        blurRadius.Commit();
        break;
    case FilterDialogKind::Outline:
        outlineWidth.Commit();
        outlineOpacity.Commit();
        break;
    case FilterDialogKind::None:
        break;
    }
}

void FilterDialogState::Reset()
{
    kind = FilterDialogKind::None;
    outlineColorPick = false;
}

std::vector<ui::DialogField> FilterDialogState::Fields()
{
    // 负号字段：numeric + allowSign 一起给，粘贴与键盘输入都走同一条判定。
    const auto signedRow = [](std::wstring label, ui::TextField* edit)
    {
        ui::DialogField field;
        field.label = std::move(label);
        field.edit = edit;
        field.numeric = true;
        field.allowSign = true;
        return field;
    };
    const auto numericRow = [](std::wstring label, ui::TextField* edit)
    {
        ui::DialogField field;
        field.label = std::move(label);
        field.edit = edit;
        field.numeric = true;
        return field;
    };
    const auto summaryRow = []
    {
        ui::DialogField field;
        field.label = L"目标图层";
        return field;
    };

    std::vector<ui::DialogField> fields;
    switch (kind)
    {
    case FilterDialogKind::BrightnessContrast:
        fields.push_back(signedRow(L"亮度", &brightness.Edit()));
        fields.push_back(signedRow(L"对比度", &contrast.Edit()));
        break;
    case FilterDialogKind::HueSaturation:
        fields.push_back(signedRow(L"色相", &hue.Edit()));
        fields.push_back(signedRow(L"饱和度", &saturation.Edit()));
        break;
    case FilterDialogKind::GaussianBlur:
    {
        ui::DialogField radius;
        radius.label = L"半径";
        radius.edit = &blurRadius.Edit();
        radius.numeric = true;
        fields.push_back(std::move(radius));
        break;
    }
    case FilterDialogKind::Outline:
    {
        ui::DialogField scope;
        scope.label = L"范围";
        if (imageOutline)
        {
            scope.value = L"整幅图像";
        }
        else
        {
            scope.choices = outlineHasSelection
                                ? std::vector<std::wstring>{ L"选区边界", L"图层内容" }
                                : std::vector<std::wstring>{ L"图层内容" };
            scope.choiceIndex = &outlineScope;
        }
        fields.push_back(std::move(scope));

        fields.push_back(numericRow(L"宽度", &outlineWidth.Edit()));

        ui::DialogField position;
        position.label = L"位置";
        position.choices = { L"外侧", L"居中", L"内侧" };
        position.choiceIndex = &outlinePosition;
        fields.push_back(std::move(position));

        ui::DialogField color;
        color.label = L"颜色";
        color.trailingReserve = 44.0f;
        color.trailingSwatch = true;
        color.swatchColor = outlineColor;
        fields.push_back(std::move(color));

        fields.push_back(numericRow(L"不透明度", &outlineOpacity.Edit()));
        break;
    }
    case FilterDialogKind::None:
        break;
    }
    fields.push_back(summaryRow());
    return fields;
}

bool FilterDialogState::FillSettings(paint::FilterSettings& settings) const
{
    switch (kind)
    {
    case FilterDialogKind::BrightnessContrast:
        settings.kind = paint::FilterKind::BrightnessContrast;
        settings.brightness = brightness.Value();
        settings.contrast = contrast.Value();
        return true;
    case FilterDialogKind::HueSaturation:
        settings.kind = paint::FilterKind::HueSaturation;
        settings.hueShift = hue.Value();
        settings.saturation = saturation.Value();
        return true;
    case FilterDialogKind::GaussianBlur:
        settings.kind = paint::FilterKind::GaussianBlur;
        settings.blurRadius = static_cast<float>(blurRadius.Value());
        return true;
    case FilterDialogKind::Outline:
        settings.kind = paint::FilterKind::Outline;
        settings.outlineOnly = imageOutline;
        settings.outlineWidth = std::max(1, outlineWidth.Value());
        settings.outlinePosition = static_cast<paint::OutlinePosition>(
            std::clamp(outlinePosition, 0, 2));
        settings.outlineColor = outlineColor;
        settings.outlineColor.a *=
            static_cast<float>(std::clamp(outlineOpacity.Value(), 0, 100)) / 100.0f;
        settings.outlineSelectionBoundary =
            !imageOutline && outlineHasSelection && outlineScope == 0;
        return true;
    case FilterDialogKind::None:
        break;
    }
    return false;
}

std::wstring FilterDialogState::Summary(const std::wstring& layerName) const
{
    if (!error.empty())
    {
        return error;
    }
    switch (kind)
    {
    case FilterDialogKind::BrightnessContrast:
        return std::format(L"{}：亮度 {}，对比度 {}", layerName, brightness.Value(),
                           contrast.Value());
    case FilterDialogKind::HueSaturation:
        return std::format(L"{}：色相 {}°，饱和度 {}", layerName, hue.Value(),
                           saturation.Value());
    case FilterDialogKind::GaussianBlur:
        return std::format(L"{}：半径 {} 像素", layerName, blurRadius.Value());
    case FilterDialogKind::Outline:
    {
        static const wchar_t* kPositions[] = { L"外侧", L"居中", L"内侧" };
        const wchar_t* position =
            kPositions[std::clamp(outlinePosition, 0, 2)];
        const wchar_t* scope =
            imageOutline ? L"整幅图像"
                         : (outlineHasSelection && outlineScope == 0 ? L"选区边界" : L"图层内容");
        const std::wstring target = imageOutline ? std::wstring(L"图像") : layerName;
        return std::format(L"{}：{}，{}，宽度 {} 像素，{}%", target, scope, position,
                           outlineWidth.Value(), outlineOpacity.Value());
    }
    case FilterDialogKind::None:
        break;
    }
    return {};
}

DocumentDialogKind ActiveDocumentDialog(const NewDocumentForm& newDocument,
                                        const ImageSizeDialogState& imageSize,
                                        const CanvasSizeDialogState& canvasSize)
{
    if (newDocument.open)
    {
        return DocumentDialogKind::NewDocument;
    }
    if (imageSize.open)
    {
        return DocumentDialogKind::ImageSize;
    }
    if (canvasSize.open)
    {
        return DocumentDialogKind::CanvasSize;
    }
    return DocumentDialogKind::None;
}

} // namespace app
