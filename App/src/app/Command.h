#pragma once

#include "core/Config.h"
#include "ui/Shortcut.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace app
{

// 命令标识：菜单、工具栏、快捷键、命令面板共用同一份枚举。
// 新增命令时只需在 BuildCommands() 里登记一次，三处展示与匹配自动同步。
enum class Command : int
{
    None = 0,
    NewDocument,
    OpenDocument,
    CloseDocument,
    CloseOtherDocuments,
    CloseAllDocuments,
    NextDocument,
    PreviousDocument,
    SaveDocument,
    SaveDocumentAs,
    SaveAllDocuments,
    ExportDocument,
    // 图像与画布：像素级重采样/裁剪与文档旋转翻转，都会改动文档内容。
    ImageSize,
    CanvasSize,
    // 修改整幅图像的背景色；更改进历史，并可随文档保存。
    ImageBackgroundColor,
    // 按当前选区包围盒裁切画布；没有选区时在菜单里置灰。
    ImageCropToSelection,
    // 按可见图层非透明像素的并集边界裁切画布。
    ImageCropToContent,
    RotateDocumentClockwise,
    RotateDocumentCounterClockwise,
    RotateDocument180,
    FlipDocumentHorizontal,
    FlipDocumentVertical,
    // 图层滤镜：前三个带参数走对话框，反相直接作用于当前图层。
    FilterBrightnessContrast,
    FilterHueSaturation,
    FilterInvert,
    FilterGaussianBlur,
    // 选区：全选/取消/反选都进历史，边框显示只是视图开关。
    SelectionSelectAll,
    SelectionDeselect,
    SelectionInvert,
    SelectionToggleOutline,
    Quit,
    Undo,
    Redo,
    Cut,
    Copy,
    Paste,
    // 把当前图层收进一个新组（图层树的入口）。
    LayerNewGroup,
    // 图层编辑：副本、向下合并、合并可见、拼合。
    LayerDuplicate,
    LayerMergeDown,
    LayerMergeVisible,
    LayerFlatten,
    // 删除当前图层：图层面板右键菜单的出口，与面板的减号按钮同一条路径。
    LayerRemove,
    // 重命名当前图层：右键菜单出口；F2 由消息层按焦点行直接处理，这里只作展示。
    LayerRename,
    // 矢量图层：新建一层形状对象；把形状固化成像素后回到普通图层。
    LayerNewVector,
    LayerRasterize,
    ToggleGrid,
    // 前景/背景两槽颜色：交换或恢复为黑/白。
    SwapColors,
    ResetColors,
    // 指针处取色：按一次弹出取色器，再按一次收起。
    ColorPickerAtCursor,
    // 拖动分割条时画布是否随视口缩放适配；关闭则保持缩放、只裁切。
    ToggleCanvasFollowPanel,
    ZoomIn,
    ZoomOut,
    FitView,
    ActualSize,
    // 画布视图变换：90° 旋转与镜像只影响显示，不改文档像素。
    RotateViewClockwise,
    RotateViewCounterClockwise,
    MirrorViewHorizontal,
    MirrorViewVertical,
    ResetViewTransform,
    ToggleNavigator,
    // 浮动卡片与停靠面板之间切换。
    DockNavigator,
    About,
    DialogConfirm,
    DialogCancel,
    // 未保存确认框的第三个出口：丢弃改动继续原操作。
    DialogDiscard,
    ToolBrush,
    ToolEraser,
    ToolSelect,
    ToolLasso,
    ToolEyedropper,
    ToolTransform,
    ToolGradient,
    ToolText,
    ToolMagicWand,
    ToolBucket,
    ToolLine,
    ToolRect,
    ToolEllipse,
    ToolCurve,
    ToolShapeEdit,
    ToolPolyline,
    ToolAirbrush,
    ToolBinPen,
    // 笔刷半径按固定比例步进：按住 Shift 走细调比例。
    BrushSizeDecrease,
    BrushSizeIncrease,
    KeymapSettings,
    CommandPalette,
    ToggleMaximizeArea,
    ResetLayout,
    TogglePanelTools,
    TogglePanelProperties,
    TogglePanelLayers,
    TogglePanelHistory,
    TogglePanelColor,
    // 主题：只换配色 token，不重排控件；两套主题共用字体与尺寸。
    ThemeDark,
    ThemeLight,
    // 布局树编辑：分割当前区域，把尚未显示的面板放到一侧。
    // 命名按用户视角：LeftRight 是左右并列（Area 的 Horizontal），TopBottom 是上下堆叠。
    SplitAreaLeftRight,
    SplitAreaTopBottom,
    // 输入框右键菜单：只作用于当前获得焦点的编辑框，与文档级撤销/剪贴板分开。
    TextUndo,
    TextRedo,
    TextCut,
    TextCopy,
    TextPaste,
    TextSelectAll,
    // 菜单内部命令：路径由 MenuEntry::tag 携带，不进命令注册表与快捷键绑定。
    OpenRecent,
    // 沿当前图层内容或选区边界添加描边，结果写回当前图层。
    // 放在末尾，避免新增命令改变已有命令的整数 id 与已保存的快捷键绑定。
    LayerOutline,
    // 以整幅可见图像为轮廓添加描边，结果写入当前图层。
    ImageOutline,
    // 逐像素网格：手动显示，二值笔在放大时也会自动显示。
    ViewPixelGrid,
    // 统一设置对话框：帮助菜单的入口，集中管理视图等偏好。
    SettingsDialog,
    // 设置对话框内的表单操作：全部恢复默认值、重置面板显示选项。
    // 只改对话框里的待提交值，确定前不影响宿主。
    SettingsResetDefaults,
    SettingsResetPanels,
    // 剪贴蒙版：把当前层剪贴到下方图层（已剪贴时再执行一次是释放）。
    // 追加在末尾：新增命令不能改变已有命令的整数 id 与已保存的快捷键绑定。
    LayerClipMask,
    // 清空当前图层的内容（像素、文字、矢量形状），保留图层本身。
    LayerClear
};

struct CommandInfo
{
    Command id = Command::None;
    // 稳定的 ASCII 标识，用于配置键（key.<key>）与日志。
    std::wstring key;
    std::wstring name;
    std::wstring category;
    // 默认绑定与当前绑定分离，便于“恢复默认”和“是否被改过”的判断。
    std::vector<ui::KeyChord> defaults;
    std::vector<ui::KeyChord> chords;
};

// 命令注册表：唯一事实来源。
// - 快捷键匹配按当前绑定；
// - 菜单/工具提示的展示文本按当前绑定的第一个组合；
// - 改绑后立即生效，并可通过 LoadKeymap/SaveKeymap 落到工作区配置。
class CommandRegistry final
{
public:
    void Clear();

    // 返回引用，便于注册后立刻设置额外字段。
    CommandInfo& Add(Command id, std::wstring key, std::wstring name, std::wstring category,
                     std::vector<ui::KeyChord> chords = {});

    const CommandInfo* Find(int id) const;
    CommandInfo* FindMutable(int id);

    // 精确匹配：修饰键必须完全一致。
    bool Match(uint32_t key, bool ctrl, bool shift, bool alt, int* command) const;

    // 展示文本：返回主绑定（第一个组合），没有绑定时返回空串。
    std::wstring Label(int id) const;

    // 查找与 chord 冲突的其它命令；没有冲突返回 Command::None。
    Command ConflictOf(const ui::KeyChord& chord, int exceptId) const;

    // 改绑。冲突时不做修改并返回占用者；成功返回 Command::None。
    Command Rebind(int id, std::vector<ui::KeyChord> chords);
    void ResetToDefaults(int id);
    void ResetAllToDefaults();

    // 命令面板：按名称与分类做不区分大小写的子串匹配，短名称优先。
    std::vector<const CommandInfo*> Search(std::wstring_view query) const;

    const std::vector<CommandInfo>& All() const noexcept { return m_commands; }

    // 从配置恢复绑定：key.<key> 存在时覆盖，空值表示解绑。
    void LoadKeymap(const core::Config& config);
    // 写回配置：每条命令一行，值形如 "Ctrl+N" 或 "Ctrl+N | E"；
    // 只作展示的组合写成 "!Ctrl+Z"，空值表示解绑。
    void SaveKeymap(core::Config& config) const;

private:
    std::vector<CommandInfo> m_commands;
};

// 拼接/解析一条命令的绑定列表，供配置读写与命令面板共用。
// 只作展示的组合（key 为 0）带 '!' 前缀，读回时仍然是展示文本而非绑定。
std::wstring JoinChords(const std::vector<ui::KeyChord>& chords);
std::vector<ui::KeyChord> SplitChords(std::wstring_view text);

// 顶栏菜单的 Alt+助记键（Alt+F 打开“文件”等）由窗口消息层先于命令匹配消费，
// 因此不能作为命令绑定；改绑时用它给出明确提示，避免存下一个永远不响应的组合。
bool IsMenuMnemonicChord(const ui::KeyChord& chord);

} // namespace app
