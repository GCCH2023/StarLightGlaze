#pragma once

#include "app/AppMetrics.h"
#include "gfx/Types.h"
#include "paint/ImageFilter.h"
#include "paint/ImageTransform.h"
#include "ui/Dialog.h"
#include "ui/NumberField.h"
#include "ui/TextField.h"

#include <string>
#include <vector>

namespace app
{

    // 确认类对话框的用途：三个出口的命令相同，具体行为由用途决定。
    enum class PendingDialog
    {
        None,
        UnsavedChanges,
        RecoverDocument
    };

    // 「不保存」之后要继续的文档操作。路径只对打开最近文件有意义。
    enum class PendingDocumentAction
    {
        None,
        NewDocument,
        OpenDocument,
        OpenRecent,
        CloseDocument,
        CloseWindow
    };

    // 对话框的静态文案与按钮：流程出口仍由宿主分派。
    struct DialogSpec
    {
        std::wstring title;
        std::vector<std::wstring> lines;
        std::vector<ui::DialogButton> buttons;
    };

    DialogSpec NewDocumentDialogSpec();
    // 确认丢弃改动：标题与说明带上当前文档名。
    DialogSpec UnsavedChangesDialogSpec(const std::wstring& documentName);
    DialogSpec RecoveryDialogSpec();

    // 新建文档背景选项的索引，与对话框下拉项顺序一致。
    inline constexpr int kNewDocBackgroundWhite = 0;
    inline constexpr int kNewDocBackgroundBlack = 1;
    inline constexpr int kNewDocBackgroundCustom = 2;
    inline constexpr int kNewDocBackgroundTransparent = 3;

    // 「背景色」对话框在新建文档的四项之后追加“前景色”快捷项。
    inline constexpr int kBackgroundChoiceForeground = 4;

    // 背景选项对应的实际颜色：新建文档与「背景色」对话框共用同一套映射。
    // custom 只在选择“指定色”时参与返回，其余选项忽略它。
    gfx::Color BackgroundChoiceColor(int choice, const gfx::Color& custom);

    // 一次待确认的文档操作：确认框用途、要继续的动作与目标路径。
    struct PendingDocumentRequest
    {
        PendingDialog dialog = PendingDialog::None;
        PendingDocumentAction action = PendingDocumentAction::None;
        std::wstring path;

        void Clear()
        {
            dialog = PendingDialog::None;
            action = PendingDocumentAction::None;
            path.clear();
        }
    };

    // 新建文档表单：字段、单位换算、预设与摘要文本。
    // 只依赖控件与对话框接口，文档尺寸/分辨率由宿主在 Begin 时传入。
    struct NewDocumentForm
    {
        ui::TextField name;
        ui::NumberField width{ 1, kMaxDocumentExtent };
        ui::NumberField height{ 1, kMaxDocumentExtent };
        ui::NumberField resolution{ 72, 2400 };
        int preset = 0;
        int unit = 0;
        int resolutionUnit = 0;
        int background = 0;
        gfx::Color backgroundColor{ 1.0f, 1.0f, 1.0f, 1.0f };
        int serial = 0;
        // 创建失败的原因，显示在摘要行；任何表单编辑都会清掉它。
        std::wstring error;
        // 背景色块打开了取色器：取色结果写回画布背景。
        bool colorPick = false;
        bool open = false;

        // 打开前按当前文档重置：序号递增、名称、尺寸、分辨率、单位与历史。
        void Begin(int documentWidth, int documentHeight, int documentResolution,
                   int documentResolutionUnit);
        // 收尾当前输入并把字段值落定；摘要行由宿主在提交后刷新。
        void Commit();
        // 关闭时复位打开标记与取色器标记。
        void Reset();
        // 对话框表单行：字段指针、预设与单位下拉都指向本对象成员。
        std::vector<ui::DialogField> Fields();
        // 名称留空时按会话序号补一个默认名。
        std::wstring NameOrFallback() const;
        // 提交值：一次读齐建文档需要的全部字段。
        struct Request
        {
            int width = 0;
            int height = 0;
            int resolution = 300;
            int resolutionUnit = 0;
            gfx::Color background{ 1.0f, 1.0f, 1.0f, 1.0f };
            std::wstring name;
        };
        // 读取并校验表单；尺寸非法时返回 false 并把原因写入 reason。
        bool ReadRequest(Request& out, std::wstring& reason) const;
        // 换算成像素并校验单边与总量；失败时 reason 带可显示的原因。
        bool ValidatedPixelSize(int& pixelWidth, int& pixelHeight, std::wstring& reason) const;
        // 像素/毫米换算基准：随打印分辨率与分辨率单位变化。
        double PixelsPerMm() const;
        // 切换显示单位：先按旧单位读成像素，再换算成新单位写回。
        void ConvertUnit(int oldUnit);
        void ApplyPreset(int presetIndex);
        void PixelSize(int& pixelWidth, int& pixelHeight) const;
        gfx::Color SwatchColor() const;
        // 把像素大小/打印尺寸或错误写到摘要行。
        void UpdateSummary(ui::Dialog& dialog, size_t pixelRow, size_t printRow) const;
    };

    // 图像大小对话框的表单状态：字段、比例联动与摘要行。
    // 只依赖控件与对话框接口，具体文档尺寸由宿主在调用时传入。
    struct ImageSizeDialogState
    {
        ui::NumberField width{ 1, kMaxDocumentExtent };
        ui::NumberField height{ 1, kMaxDocumentExtent };
        int aspect = 0;
        int initialWidth = 0;
        int initialHeight = 0;
        std::wstring error;
        bool open = false;

        // 打开前按当前文档尺寸重置字段与历史。
        void Begin(int documentWidth, int documentHeight);
        void Commit();
        void Reset();
        // 提交值：像素宽高。
        struct Request
        {
            int width = 0;
            int height = 0;
        };
        Request ReadRequest() const;
        // 保持比例时由输入的一侧推导另一侧；sourceRow 与 widthRow 用于辨认方向。
        void SyncAspect(int sourceRow, int widthRow);
        // 把当前尺寸或错误显示在摘要行；未打开时忽略。
        void UpdateSummary(ui::Dialog& dialog, size_t row, int documentWidth,
                           int documentHeight);
    };

    // 画布大小对话框的表单状态：字段、定位锚点与摘要行。
    struct CanvasSizeDialogState
    {
        ui::NumberField width{ 1, kMaxDocumentExtent };
        ui::NumberField height{ 1, kMaxDocumentExtent };
        int anchor = 0;
        std::wstring error;
        bool open = false;

        void Begin(int documentWidth, int documentHeight);
        void Commit();
        void Reset();
        // 提交值：像素宽高与收敛到合法范围的锚点。
        struct Request
        {
            int width = 0;
            int height = 0;
            paint::CanvasAnchor anchor = paint::CanvasAnchor::Center;
        };
        Request ReadRequest() const;
        void UpdateSummary(ui::Dialog& dialog, size_t row, int documentWidth,
                           int documentHeight);
    };

    // 「背景色」对话框：选项与新建文档一致，提交后写入当前文档的背景。
    struct BackgroundColorDialogState
    {
        int background = kNewDocBackgroundWhite;
        // 上次“指定色”的颜色；切换选项不会清掉它。
        gfx::Color color{ 1.0f, 1.0f, 1.0f, 1.0f };
        // 打开时的前景色：“前景色”选项的取值，也用于色块预览。
        gfx::Color foreground{ 0.0f, 0.0f, 0.0f, 1.0f };
        // 行尾色块打开了取色器：取色结果写回 color。
        bool colorPick = false;
        bool open = false;

        // 按当前文档背景反推选项与自定义色。
        void Begin(const gfx::Color& current, const gfx::Color& foregroundColor);
        void Reset();
        std::vector<ui::DialogField> Fields();
        gfx::Color SwatchColor() const;
    };

    // 统一设置对话框：分「视图 / 主题 / 面板」三页，字段值在打开时捕获、
    // 确定时写回。开关项用复选框，阈值用滑块加输入框。
    struct SettingsDialogState
    {
        // 打开时的宿主状态快照：各选项直接指向这里，关闭时无需回拷。
        struct Values
        {
            bool showGrid = false;
            // 常规网格间距，单位是文档像素。
            int gridSize = 120;
            bool showPixelGrid = false;
            int pixelGridThreshold = 8;
            bool canvasFollowPanel = true;
            bool darkTheme = true;
            bool toolPanel = true;
            bool propertiesPanel = true;
            bool layersPanel = true;
            bool historyPanel = true;
            bool colorPanel = true;
            bool showNavigator = true;
        };

        // 分页数量：视图 / 主题 / 面板，与 Pages() 的顺序一致。
        static constexpr int kPageCount = 3;

        Values value;
        // 阈值与网格间距的输入框：量程与配置持久化范围一致。
        ui::NumberField pixelGridThreshold{ 2, 64 };
        ui::NumberField gridSize{ 4, 1024 };
        // 上次停留的页签；跨开关保留，再次打开时回到该页。
        int page = 0;
        bool open = false;

        // 用宿主当前值填满各选项。
        void Begin(const Values& current);
        // 恢复全部选项到默认值；只改对话框里的待提交值。
        void ResetDefaults();
        // 只把面板显隐恢复为默认。
        void ResetPanels();
        // 收尾阈值输入框：夹取到量程并规范化文本。
        void Commit();
        void Reset();
        std::vector<ui::DialogPage> Pages();
        int PixelGridThreshold() const { return pixelGridThreshold.Value(); }
        int GridSize() const { return gridSize.Value(); }
    };

    DialogSpec SettingsDialogSpec();

    // 滤镜对话框的种类：三份表单共用一组参数控件，打开哪份由 kind 决定。
    enum class FilterDialogKind
    {
        None,
        BrightnessContrast,
        HueSaturation,
        GaussianBlur,
        Outline
    };

    // 滤镜表单：参数保留上次使用值，字段提交、摘要与滤镜设置都收在这里。
    struct FilterDialogState
    {
        ui::NumberField brightness{ -100, 100 };
        ui::NumberField contrast{ -100, 100 };
        ui::NumberField hue{ -180, 180 };
        ui::NumberField saturation{ -100, 100 };
        ui::NumberField blurRadius{ 0, paint::kMaxBlurRadius };
        ui::NumberField outlineWidth{ 1, paint::kMaxOutlineWidth };
        ui::NumberField outlineOpacity{ 0, 100 };
        // 0 外侧、1 居中、2 内侧；0 选区边界、1 图层内容。
        int outlinePosition = 0;
        int outlineScope = 1;
        bool outlineHasSelection = false;
        // true：图像描边（输入整幅可见图像，结果写回当前图层）；false：图层/选区描边。
        bool imageOutline = false;
        gfx::Color outlineColor{ 0.0f, 0.0f, 0.0f, 1.0f };
        bool outlineColorPick = false;
        std::wstring error;
        FilterDialogKind kind = FilterDialogKind::None;

        bool IsOpen() const noexcept { return kind != FilterDialogKind::None; }
        bool IsBrightness() const noexcept { return kind == FilterDialogKind::BrightnessContrast; }
        bool IsHue() const noexcept { return kind == FilterDialogKind::HueSaturation; }
        bool IsBlur() const noexcept { return kind == FilterDialogKind::GaussianBlur; }
        bool IsOutline() const noexcept { return kind == FilterDialogKind::Outline; }

        // 打开前清错误并丢弃该表单的历史。
        void Begin(FilterDialogKind dialogKind);
        void Begin(FilterDialogKind dialogKind, const gfx::Color& foreground, bool hasSelection);
        void Begin(FilterDialogKind dialogKind, const gfx::Color& foreground, bool hasSelection,
                   bool wholeImage);
        void Commit();
        void Reset();
        std::vector<ui::DialogField> Fields();
        // 按当前种类填滤镜参数；未打开时返回 false。
        bool FillSettings(paint::FilterSettings& settings) const;
        // 目标图层一行：错误优先，其次显示当前参数。
        std::wstring Summary(const std::wstring& layerName) const;
    };

    DialogSpec FilterDialogSpec(FilterDialogKind kind, const std::wstring& layerName,
                                bool imageOutline = false, bool targetHidden = false);

    // 当前打开的是哪一份文档表单；宿主据此决定提交与刷新哪一份摘要。
    enum class DocumentDialogKind
    {
        None,
        NewDocument,
        ImageSize,
        CanvasSize
    };

    DocumentDialogKind ActiveDocumentDialog(const NewDocumentForm& newDocument,
                                            const ImageSizeDialogState& imageSize,
                                            const CanvasSizeDialogState& canvasSize);

} // namespace app
