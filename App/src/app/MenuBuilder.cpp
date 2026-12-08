#include "app/MenuBuilder.h"

#include "app/ApplicationInternal.h"
#include "app/Command.h"
#include "app/LayoutPolicy.h"

#include <utility>

namespace app
{

std::vector<ui::MenuEntry> BuildFileMenu(const MenuShortcutFn& shortcut,
                                         std::vector<ui::MenuEntry> recentEntries,
                                         std::vector<ui::MenuEntry> exportEntries,
                                         int documentCount)
{
    // 空白工作区只保留新建、打开、最近文件与退出；其余项需要文档才有意义。
    const bool hasDocument = documentCount > 0;
    const bool hasMultiple = documentCount > 1;
    return {
        MenuItem(L"新建", shortcut(static_cast<int>(Command::NewDocument)),
                 Command::NewDocument, true, false, L'N'),
        MenuItem(L"打开…", shortcut(static_cast<int>(Command::OpenDocument)),
                 Command::OpenDocument, true, false, L'O'),
        MenuSubmenu(L"最近使用的文件", std::move(recentEntries), L'R'),
        MenuSeparator(),
        MenuItem(L"下一个文档", shortcut(static_cast<int>(Command::NextDocument)),
                 Command::NextDocument, hasMultiple, false, L'N'),
        MenuItem(L"上一个文档", shortcut(static_cast<int>(Command::PreviousDocument)),
                 Command::PreviousDocument, hasMultiple, false, L'P'),
        MenuItem(L"关闭文档", shortcut(static_cast<int>(Command::CloseDocument)),
                 Command::CloseDocument, hasDocument, false, L'C'),
        MenuItem(L"关闭全部文档", shortcut(static_cast<int>(Command::CloseAllDocuments)),
                 Command::CloseAllDocuments, hasDocument, false, L'T'),
        MenuSeparator(),
        MenuItem(L"保存", shortcut(static_cast<int>(Command::SaveDocument)),
                 Command::SaveDocument, hasDocument, false, L'S'),
        MenuItem(L"另存为…", shortcut(static_cast<int>(Command::SaveDocumentAs)),
                 Command::SaveDocumentAs, hasDocument, false, L'A'),
        MenuItem(L"保存全部", shortcut(static_cast<int>(Command::SaveAllDocuments)),
                 Command::SaveAllDocuments, hasDocument, false, L'V'),
        MenuSeparator(),
        MenuSubmenu(L"导出为", std::move(exportEntries), L'E'),
        MenuSeparator(),
        MenuItem(L"退出", shortcut(static_cast<int>(Command::Quit)), Command::Quit, true,
                 false, L'Q'),
    };
}

std::vector<ui::MenuEntry> BuildEditMenu(const MenuShortcutFn& shortcut, bool canUndo,
                                         bool canRedo)
{
    return {
        MenuItem(L"撤销", shortcut(static_cast<int>(Command::Undo)), Command::Undo, canUndo,
                 false, L'U'),
        MenuItem(L"重做", shortcut(static_cast<int>(Command::Redo)), Command::Redo, canRedo,
                 false, L'R'),
        MenuSeparator(),
        MenuItem(L"快捷键设置…", shortcut(static_cast<int>(Command::KeymapSettings)),
                 Command::KeymapSettings, true, false, L'K'),
    };
}

std::vector<ui::MenuEntry> BuildImageMenu(const MenuShortcutFn& shortcut, bool canTransform,
                                          bool canCrop, bool canOutline)
{
    (void)shortcut;
    return {
        MenuItem(L"图像大小…", L"", Command::ImageSize, canTransform, false, L'I'),
        MenuItem(L"画布大小…", L"", Command::CanvasSize, canTransform, false, L'C'),
        MenuItem(L"裁剪到选区", L"", Command::ImageCropToSelection, canCrop, false, L'T'),
        MenuItem(L"裁剪到内容边界", L"", Command::ImageCropToContent, canTransform, false, L'D'),
        MenuItem(L"背景色…", L"", Command::ImageBackgroundColor, canTransform, false, L'B'),
        MenuItem(L"描边…", L"", Command::ImageOutline, canOutline, false, L'O'),
        MenuSeparator(),
        MenuSubmenu(L"旋转文档",
                    {
                        MenuItem(L"顺时针 90°", L"", Command::RotateDocumentClockwise, canTransform,
                                 false, L'C'),
                        MenuItem(L"逆时针 90°", L"", Command::RotateDocumentCounterClockwise,
                                 canTransform, false, L'N'),
                        MenuItem(L"180°", L"", Command::RotateDocument180, canTransform, false,
                                 L'R'),
                    },
                    L'R'),
        MenuSubmenu(L"翻转文档",
                    {
                        MenuItem(L"水平翻转", L"", Command::FlipDocumentHorizontal, canTransform,
                                 false, L'H'),
                        MenuItem(L"竖直翻转", L"", Command::FlipDocumentVertical, canTransform,
                                 false, L'V'),
                    },
                    L'F'),
    };
}

std::vector<ui::MenuEntry> BuildFilterMenu(const MenuShortcutFn& shortcut, bool canFilter)
{
    return {
        MenuItem(L"亮度/对比度…", shortcut(static_cast<int>(Command::FilterBrightnessContrast)),
                 Command::FilterBrightnessContrast, canFilter, false, L'L'),
        MenuItem(L"色相/饱和度…", shortcut(static_cast<int>(Command::FilterHueSaturation)),
                 Command::FilterHueSaturation, canFilter, false, L'H'),
        MenuSeparator(),
        MenuItem(L"反相", shortcut(static_cast<int>(Command::FilterInvert)),
                 Command::FilterInvert, canFilter, false, L'I'),
        MenuItem(L"高斯模糊…", shortcut(static_cast<int>(Command::FilterGaussianBlur)),
                 Command::FilterGaussianBlur, canFilter, false, L'G'),
    };
}

std::vector<ui::MenuEntry> BuildSelectionMenu(const MenuShortcutFn& shortcut,
                                              bool hasSelection, bool showOutline,
                                              bool hasDocument)
{
    return {
        MenuItem(L"全选", shortcut(static_cast<int>(Command::SelectionSelectAll)),
                 Command::SelectionSelectAll, hasDocument, false, L'A'),
        MenuItem(L"取消选择", shortcut(static_cast<int>(Command::SelectionDeselect)),
                 Command::SelectionDeselect, hasDocument && hasSelection, false, L'D'),
        MenuItem(L"反向选择", shortcut(static_cast<int>(Command::SelectionInvert)),
                 Command::SelectionInvert, hasDocument && hasSelection, false, L'I'),
        MenuSeparator(),
        MenuItem(L"显示选区边框", shortcut(static_cast<int>(Command::SelectionToggleOutline)),
                 Command::SelectionToggleOutline, hasDocument, showOutline, L'O'),
    };
}

std::vector<ui::MenuEntry> BuildViewMenu(const MenuShortcutFn& shortcut,
                                         const ViewMenuState& state)
{
    return {
        MenuItem(L"显示网格", shortcut(static_cast<int>(Command::ToggleGrid)),
                 Command::ToggleGrid, true, state.showGrid, L'G'),
        MenuItem(L"显示像素网格", shortcut(static_cast<int>(Command::ViewPixelGrid)),
                 Command::ViewPixelGrid, true, state.showPixelGrid, L'X'),
        MenuSubmenu(L"像素网格阈值",
                    {
                        MenuItem(L"每像素 ≥ 4 屏幕像素",
                                 shortcut(static_cast<int>(Command::PixelGridThreshold4)),
                                 Command::PixelGridThreshold4, true,
                                 state.pixelGridThreshold == 4, 0),
                        MenuItem(L"每像素 ≥ 8 屏幕像素",
                                 shortcut(static_cast<int>(Command::PixelGridThreshold8)),
                                 Command::PixelGridThreshold8, true,
                                 state.pixelGridThreshold == 8, 0),
                        MenuItem(L"每像素 ≥ 12 屏幕像素",
                                 shortcut(static_cast<int>(Command::PixelGridThreshold12)),
                                 Command::PixelGridThreshold12, true,
                                 state.pixelGridThreshold == 12, 0),
                        MenuItem(L"每像素 ≥ 16 屏幕像素",
                                 shortcut(static_cast<int>(Command::PixelGridThreshold16)),
                                 Command::PixelGridThreshold16, true,
                                 state.pixelGridThreshold == 16, 0),
                    },
                    0),
        MenuItem(L"画布随面板缩放",
                 shortcut(static_cast<int>(Command::ToggleCanvasFollowPanel)),
                 Command::ToggleCanvasFollowPanel, true, state.canvasFollowPanel, 0),
        MenuSeparator(),
        MenuSubmenu(L"面板",
                    {
                        MenuItem(L"工具列", shortcut(static_cast<int>(Command::TogglePanelTools)),
                                 Command::TogglePanelTools, true, state.toolPanel, L'T'),
                        MenuItem(L"属性面板",
                                 shortcut(static_cast<int>(Command::TogglePanelProperties)),
                                 Command::TogglePanelProperties, true, state.propertiesPanel,
                                 L'P'),
                        MenuItem(L"图层面板",
                                 shortcut(static_cast<int>(Command::TogglePanelLayers)),
                                 Command::TogglePanelLayers, true, state.layersPanel, L'L'),
                        MenuItem(L"历史面板",
                                 shortcut(static_cast<int>(Command::TogglePanelHistory)),
                                 Command::TogglePanelHistory, true, state.historyPanel, L'H'),
                        MenuItem(L"颜色面板",
                                 shortcut(static_cast<int>(Command::TogglePanelColor)),
                                 Command::TogglePanelColor, true, state.colorPanel, L'C'),
                    },
                    L'P'),
        MenuSubmenu(L"主题",
                    {
                        MenuItem(L"深色", L"", Command::ThemeDark, true, state.darkTheme, L'D'),
                        MenuItem(L"浅色", L"", Command::ThemeLight, true, !state.darkTheme, L'L'),
                    },
                    L'T'),
        MenuItem(state.maximized ? L"还原区域" : L"最大化区域",
                 shortcut(static_cast<int>(Command::ToggleMaximizeArea)),
                 Command::ToggleMaximizeArea, true, false, L'M'),
        MenuItem(L"左右分割区域", shortcut(static_cast<int>(Command::SplitAreaLeftRight)),
                 Command::SplitAreaLeftRight, state.canSplit, false, 0),
        MenuItem(L"上下分割区域", shortcut(static_cast<int>(Command::SplitAreaTopBottom)),
                 Command::SplitAreaTopBottom, state.canSplit, false, 0),
        MenuItem(L"重置面板布局", L"", Command::ResetLayout, true, false, L'R'),
        MenuSeparator(),
        MenuSubmenu(L"缩放",
                    {
                        MenuItem(L"放大", shortcut(static_cast<int>(Command::ZoomIn)),
                                 Command::ZoomIn, true, false, L'I'),
                        MenuItem(L"缩小", shortcut(static_cast<int>(Command::ZoomOut)),
                                 Command::ZoomOut, true, false, L'O'),
                        MenuSeparator(),
                        MenuItem(L"适应窗口", shortcut(static_cast<int>(Command::FitView)),
                                 Command::FitView, true, false, L'F'),
                        MenuItem(L"实际大小", shortcut(static_cast<int>(Command::ActualSize)),
                                 Command::ActualSize, true, false, L'A'),
                    },
                    L'Z'),
        MenuSubmenu(L"画布变换",
                    {
                        MenuItem(L"顺时针旋转 90°",
                                 shortcut(static_cast<int>(Command::RotateViewClockwise)),
                                 Command::RotateViewClockwise, true, false, L'C'),
                        MenuItem(L"逆时针旋转 90°",
                                 shortcut(static_cast<int>(Command::RotateViewCounterClockwise)),
                                 Command::RotateViewCounterClockwise, true, false, L'N'),
                        MenuSeparator(),
                        MenuItem(L"水平镜像",
                                 shortcut(static_cast<int>(Command::MirrorViewHorizontal)),
                                 Command::MirrorViewHorizontal, true, state.mirrorX, L'H'),
                        MenuItem(L"竖直镜像",
                                 shortcut(static_cast<int>(Command::MirrorViewVertical)),
                                 Command::MirrorViewVertical, true, state.mirrorY, L'V'),
                        MenuSeparator(),
                        MenuItem(L"重置画布变换",
                                 shortcut(static_cast<int>(Command::ResetViewTransform)),
                                 Command::ResetViewTransform, true, false, L'T'),
                    },
                    L'T'),
        MenuItem(L"导航器", shortcut(static_cast<int>(Command::ToggleNavigator)),
                 Command::ToggleNavigator, true, state.showNavigator, L'V'),
        MenuItem(state.navigatorDocked ? L"浮出导航器" : L"停靠导航器", L"",
                 Command::DockNavigator, true, false, L'K'),
    };
}

std::vector<ui::MenuEntry> BuildLayerMenu(const MenuShortcutFn& shortcut,
                                          const LayerMenuState& state)
{
    return {
        MenuItem(L"剪切图层", shortcut(static_cast<int>(Command::Cut)), Command::Cut,
                 state.canCut, false, L'T'),
        MenuItem(L"复制图层", shortcut(static_cast<int>(Command::Copy)), Command::Copy,
                 state.canCopy, false, L'C'),
        MenuItem(L"粘贴图层", shortcut(static_cast<int>(Command::Paste)), Command::Paste,
                 state.canPaste, false, L'V'),
        MenuSeparator(),
        MenuItem(L"创建图层副本", shortcut(static_cast<int>(Command::LayerDuplicate)),
                 Command::LayerDuplicate, state.canDuplicate, false, L'D'),
        MenuItem(L"向下合并", shortcut(static_cast<int>(Command::LayerMergeDown)),
                 Command::LayerMergeDown, state.canMergeDown, false, L'M'),
        MenuItem(L"合并可见图层", shortcut(static_cast<int>(Command::LayerMergeVisible)),
                 Command::LayerMergeVisible, state.canMergeVisible, false, L'A'),
        MenuItem(L"拼合图像", shortcut(static_cast<int>(Command::LayerFlatten)),
                 Command::LayerFlatten, state.canFlatten, false, L'F'),
        MenuSeparator(),
        MenuItem(L"新建组", shortcut(static_cast<int>(Command::LayerNewGroup)),
                 Command::LayerNewGroup, state.hasDocument, false, L'G'),
        MenuItem(L"新建矢量图层", shortcut(static_cast<int>(Command::LayerNewVector)),
                 Command::LayerNewVector, state.hasDocument, false, L'S'),
        MenuItem(L"栅格化图层", shortcut(static_cast<int>(Command::LayerRasterize)),
                 Command::LayerRasterize, state.canRasterize, false, L'R'),
        MenuItem(L"描边…", L"", Command::LayerOutline, state.canOutline, false, L'O'),
        MenuSeparator(),
        MenuItem(L"重命名图层", shortcut(static_cast<int>(Command::LayerRename)),
                 Command::LayerRename, state.hasDocument, false, L'N'),
    };
}

std::vector<ui::MenuEntry> BuildLayerContextMenu(const MenuShortcutFn& shortcut,
                                                 const LayerMenuState& state,
                                                 bool canRemove)
{
    // 右键菜单与“图层”菜单保持同源，只在末尾补一条删除项。
    std::vector<ui::MenuEntry> entries = BuildLayerMenu(shortcut, state);
    entries.push_back(MenuItem(L"删除图层", shortcut(static_cast<int>(Command::LayerRemove)),
                               Command::LayerRemove, canRemove, false, L'X'));
    return entries;
}

std::vector<ui::MenuEntry> BuildDocumentTabMenu(const MenuShortcutFn& shortcut,
                                                int documentCount)
{
    return {
        MenuItem(L"关闭文档", shortcut(static_cast<int>(Command::CloseDocument)),
                 Command::CloseDocument, documentCount > 0, false, L'C'),
        MenuItem(L"关闭其他文档", L"", Command::CloseOtherDocuments, documentCount > 1, false,
                 L'O'),
        MenuItem(L"关闭全部文档", L"", Command::CloseAllDocuments, documentCount > 0, false,
                 L'T'),
    };
}

std::vector<ui::MenuEntry> BuildHelpMenu()
{
    return {
        MenuItem(L"关于 StarLightGlaze", L"", Command::About, true, false, L'A'),
    };
}

std::vector<ui::MenuEntry> BuildAreaContextMenu(ui::AreaKey kind,
                                                const MenuShortcutFn& shortcut,
                                                const AreaContextState& state)
{
    std::vector<ui::MenuEntry> entries;

    if (state.canMaximize)
    {
        entries.push_back(MenuItem(state.maximized ? L"还原区域" : L"最大化此区域",
                                   shortcut(static_cast<int>(Command::ToggleMaximizeArea)),
                                   Command::ToggleMaximizeArea, true, state.maximized, L'M'));
    }

    // 分割：把还没显示的面板放到该区域一侧；没有可用面板时给出灰掉的说明项。
    std::vector<ui::MenuEntry> splitEntries;
    if (!state.hasHiddenPanels)
    {
        splitEntries.push_back(MenuItem(L"所有面板都已显示", L"", Command::None, false, false,
                                        L' '));
    }
    else
    {
        splitEntries.push_back(MenuItem(L"左右分割", L"", Command::SplitAreaLeftRight,
                                        state.splitTarget, false, L'V'));
        splitEntries.push_back(MenuItem(L"上下分割", L"", Command::SplitAreaTopBottom,
                                        state.splitTarget, false, L'H'));
    }
    entries.push_back(MenuSubmenu(L"分割区域", std::move(splitEntries), L'S'));

    // 隐藏命令按面板固定拆分，菜单项文字与命令一一对应，不依赖当前上下文。
    bool canHide = true;
    switch (kind)
    {
    case area::kToolPanel:
        entries.push_back(MenuItem(L"隐藏工具列", L"", Command::TogglePanelTools, true, false,
                                   L'H'));
        break;
    case area::kProperties:
        entries.push_back(MenuItem(L"隐藏属性面板", L"", Command::TogglePanelProperties, true,
                                   false, L'H'));
        break;
    case area::kSidePanel:
        entries.push_back(MenuItem(L"隐藏图层面板", L"", Command::TogglePanelLayers, true, false,
                                   L'H'));
        break;
    case area::kHistory:
        entries.push_back(MenuItem(L"隐藏历史面板", L"", Command::TogglePanelHistory, true, false,
                                   L'H'));
        break;
    case area::kNavigator:
        entries.push_back(MenuItem(L"隐藏导航器", L"", Command::ToggleNavigator, true, false,
                                   L'H'));
        break;
    case area::kSide:
        entries.push_back(MenuItem(L"隐藏属性面板", L"", Command::TogglePanelProperties, true,
                                   false, L'P'));
        entries.push_back(MenuItem(L"隐藏图层面板", L"", Command::TogglePanelLayers, true, false,
                                   L'L'));
        entries.push_back(MenuItem(L"隐藏历史面板", L"", Command::TogglePanelHistory, true,
                                   false, L'H'));
        break;
    default:
        canHide = false;
        break;
    }
    if (canHide)
    {
        entries.push_back(MenuSeparator());
    }

    struct PanelRow
    {
        ui::AreaKey kind;
        Command command;
        bool visible;
        wchar_t mnemonic;
    };
    const PanelRow rows[] = {
        { area::kToolPanel, Command::TogglePanelTools, state.toolPanel, L'T' },
        { area::kProperties, Command::TogglePanelProperties, state.propertiesPanel, L'P' },
        { area::kSidePanel, Command::TogglePanelLayers, state.layersPanel, L'L' },
        { area::kNavigator, Command::ToggleNavigator, state.showNavigator, L'N' },
        { area::kHistory, Command::TogglePanelHistory, state.historyPanel, L'H' },
    };
    for (const PanelRow& row : rows)
    {
        entries.push_back(MenuItem(AreaKindName(row.kind),
                                   shortcut(static_cast<int>(row.command)), row.command, true,
                                   row.visible, row.mnemonic));
    }

    entries.push_back(MenuSeparator());
    entries.push_back(MenuItem(L"重置面板布局", L"", Command::ResetLayout, true, false, L'R'));
    return entries;
}

} // namespace app
