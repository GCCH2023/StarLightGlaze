#pragma once

#include "ui/Area.h"
#include "ui/Menu.h"

#include <functional>
#include <string>
#include <vector>

namespace app
{

    // 命令 → 快捷键文本；返回空串表示没有绑定。
    using MenuShortcutFn = std::function<std::wstring(int command)>;

    // 视图菜单的宿主状态：面板显隐、区域最大化、主题、镜像与导航器形态。
    struct ViewMenuState
    {
        bool showGrid = false;
        bool showPixelGrid = false;
        int pixelGridThreshold = 8;
        bool canvasFollowPanel = false;
        bool toolPanel = true;
        bool propertiesPanel = true;
        bool layersPanel = true;
        bool historyPanel = true;
        bool colorPanel = true;
        bool maximized = false;
        bool canSplit = false;
        bool darkTheme = true;
        bool mirrorX = false;
        bool mirrorY = false;
        bool showNavigator = false;
        bool navigatorDocked = false;
    };

    // 图层菜单的可用性：哪些结构性操作在当前文档上成立。
    struct LayerMenuState
    {
        // 空白工作区没有图层可操作：菜单整体置灰。
        bool hasDocument = false;
        bool canCut = false;
        bool canCopy = false;
        bool canPaste = false;
        bool canDuplicate = false;
        bool canMergeDown = false;
        bool canMergeVisible = false;
        bool canFlatten = false;
        bool canRasterize = false;
        bool canOutline = false;
    };

    std::vector<ui::MenuEntry> BuildFileMenu(const MenuShortcutFn& shortcut,
                                             std::vector<ui::MenuEntry> recentEntries,
                                             std::vector<ui::MenuEntry> exportEntries,
                                             int documentCount);
    std::vector<ui::MenuEntry> BuildEditMenu(const MenuShortcutFn& shortcut, bool canUndo,
                                             bool canRedo);
    std::vector<ui::MenuEntry> BuildImageMenu(const MenuShortcutFn& shortcut, bool canTransform,
                                              bool canCrop, bool canOutline);
    std::vector<ui::MenuEntry> BuildFilterMenu(const MenuShortcutFn& shortcut, bool canFilter);
    std::vector<ui::MenuEntry> BuildSelectionMenu(const MenuShortcutFn& shortcut,
                                                  bool hasSelection, bool showOutline,
                                                  bool hasDocument);
    std::vector<ui::MenuEntry> BuildViewMenu(const MenuShortcutFn& shortcut,
                                             const ViewMenuState& state);
    std::vector<ui::MenuEntry> BuildLayerMenu(const MenuShortcutFn& shortcut,
                                              const LayerMenuState& state);
    // 图层行右键菜单：与“图层”菜单同源，末尾补一条删除项（仅剩一层时灰显）。
    std::vector<ui::MenuEntry> BuildLayerContextMenu(const MenuShortcutFn& shortcut,
                                                     const LayerMenuState& state,
                                                     bool canRemove);
    // 文档标签右键菜单：右键已先把该标签切成当前文档，命令直接作用于它。
    std::vector<ui::MenuEntry> BuildDocumentTabMenu(const MenuShortcutFn& shortcut,
                                                    int documentCount);
    std::vector<ui::MenuEntry> BuildHelpMenu();

    // 区域右键菜单的宿主状态：能否最大化、是否已最大化、能否分割，
    // 以及各面板当前的显隐。
    struct AreaContextState
    {
        bool canMaximize = false;
        bool maximized = false;
        bool splitTarget = false;
        bool hasHiddenPanels = false;
        bool toolPanel = true;
        bool propertiesPanel = true;
        bool layersPanel = true;
        bool historyPanel = true;
        bool showNavigator = false;
    };

    std::vector<ui::MenuEntry> BuildAreaContextMenu(ui::AreaKey kind,
                                                    const MenuShortcutFn& shortcut,
                                                    const AreaContextState& state);

} // namespace app
