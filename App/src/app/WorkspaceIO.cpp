#include "app/WorkspaceIO.h"

#include "app/AppMetrics.h"
#include "app/ApplicationInternal.h"
#include "app/AreaKind.h"
#include "app/ColorText.h"
#include "core/Config.h"
#include "core/Log.h"
#include "core/Text.h"
#include "ui/Area.h"
#include "ui/LayoutMetrics.h"

#include <algorithm>
#include <format>

namespace app
{

// 只处理布局树、旧键迁移与窗口几何。工具参数、面板开关、颜色、导航器形态与主题
// 都在 AppSettings 里登记成了绑定，配置里的值在做本函数之前就已经落到模型上了。
bool WorkspaceIO::Restore(const core::Config& config, ui::LayoutHost& layout, EditorState& state,
                          CommandRegistry& commands, bool navigatorDocked,
                          WorkspaceWindowState& window)
{
    if (config.Empty())
    {
        SLG_LOG_INFO("workspace config is empty, using defaults");
        return false;
    }

    ui::LayoutNode& tree = layout.Tree();
    const std::wstring treeText = config.Get(L"layout.tree", L"");
    if (treeText.empty() || !ui::ParseLayout(treeText, area::Tokens(), &tree))
    {
        if (!treeText.empty())
        {
            SLG_LOG_WARN("layout tree invalid, falling back to defaults");
        }
        // 旧版本只保存三个尺寸键，读出来作为默认布局的初始值。
        const float sideWidth =
            std::max(config.GetFloat(L"layout.sideWidth", 288.0f), kWorkspaceMinSideWidth);
        const float propertiesHeight = std::max(
            config.GetFloat(L"layout.propertiesHeight", 380.0f), kWorkspaceMinPropertiesHeight);
        const float toolWidth = std::max(config.GetFloat(L"layout.toolColumnWidth", 56.0f),
                                         kWorkspaceMinToolColumnWidth);
        tree = area::DefaultLayout(sideWidth, propertiesHeight, toolWidth);
        // 旧版本用三个布尔量表示面板显隐，迁移成树上的节点。
        if (!config.GetBool(L"layout.showTools", true))
        {
            ui::RemoveLeaf(tree, area::kToolPanel, area::kCanvas);
        }
        if (!config.GetBool(L"layout.showProperties", true))
        {
            ui::RemoveLeaf(tree, area::kProperties, area::kCanvas);
        }
        if (!config.GetBool(L"layout.showLayers", true))
        {
            ui::RemoveLeaf(tree, area::kSidePanel, area::kCanvas);
        }
    }
    else
    {
        // 旧版本可能把拖拽/停靠留下的单子项容器存进了树里，读回后先规整一遍。
        ui::PruneEmptySplits(tree);
    }
    // 序列化只带结构与尺寸，最小/最大尺寸由策略表补回。
    area::ApplyExtents(tree);
    // 标题栏是固定条：旧配置里的单行高度在这里升级，避免下次保存又写回旧值。
    if (ui::LayoutNode* header = ui::FindNode(tree, area::kHeader))
    {
        header->fixed = ui::layout::kHeaderHeight;
    }
    layout.SetMaximized(area::FromToken(config.Get(L"layout.maximized", L"")));
    // 面板全被（旧配置）关掉时至少留下工具列，避免出现无法操作的空白布局。
    if (!ui::ContainsKey(tree, area::kToolPanel) &&
        !ui::ContainsKey(tree, area::kProperties) &&
        !ui::ContainsKey(tree, area::kSidePanel))
    {
        area::InsertDefault(tree, area::kToolPanel);
    }

    // 旧版本没有独立的色板视图开关，属性面板底部那个「色板节」的展开状态就是它的前身；
    // 迁移只在新键缺失时做一次，之后写回的就是新键。
    if (!config.Has(L"color.viewPalette") && config.Has(L"panel.paletteSection"))
    {
        state.colorViewPalette = config.GetBool(L"panel.paletteSection", state.colorViewPalette);
    }
    // 色板旧格式是 count + 逐项编号，整表读出来交给 color.palette 那个绑定。
    if (!config.Has(L"color.palette") && config.Has(L"color.palette.count"))
    {
        state.swatches.clear();
        const int count =
            std::clamp(config.GetInt(L"color.palette.count", 0), 0, ui::kPaletteCapacity);
        for (int index = 0; index < count; ++index)
        {
            gfx::Color color{};
            if (ParseColor(config.Get(std::format(L"color.palette.{}", index), L""), color))
            {
                state.swatches.push_back(color);
            }
        }
    }

    // 导航器两种形态：停靠位由布局树本身记录，折叠与吸附角由绑定还原。
    if (navigatorDocked && state.showNavigator)
    {
        area::InsertDefault(tree, area::kNavigator);
    }
    else if (!state.showNavigator)
    {
        ui::RemoveLeaf(tree, area::kNavigator, area::kCanvas);
    }
    // 颜色面板对所有工具通用：旧配置的布局树里没有这一列，按"缺省显示"补回来。
    if (config.GetBool(L"layout.showColor", true) &&
        !ui::ContainsKey(tree, area::kColor))
    {
        area::InsertDefault(tree, area::kColor);
        if (ui::LayoutNode* color = ui::FindNode(tree, area::kColor))
        {
            const float width = config.GetFloat(L"layout.colorWidth", 0.0f);
            if (width > 0.0f)
            {
                color->fixed = std::clamp(width, area::MinExtent(area::kColor),
                                          area::FixedExtent(area::kColor) * 1.4f);
            }
        }
    }
    else if (!config.GetBool(L"layout.showColor", true))
    {
        ui::RemoveLeaf(tree, area::kColor, area::kCanvas);
    }

    window.left = config.GetInt(L"window.left", 0);
    window.top = config.GetInt(L"window.top", 0);
    window.width = config.GetInt(L"window.width", 0);
    window.height = config.GetInt(L"window.height", 0);
    window.valid = window.width >= kMinClientWidth && window.height >= kMinClientHeight;
    window.maximized = config.GetBool(L"window.maximized", false);

    commands.LoadKeymap(config);
    SLG_LOG_INFO("workspace restored (layout {}, geometry {}x{} @ {},{})",
                core::ToUtf8(ui::FormatLayout(tree, area::Tokens())), window.width,
                window.height, window.left,
                window.top);
    return true;
}

void WorkspaceIO::Store(core::Config& config, const ui::LayoutHost& layout, const ui::Area* root,
                        const CommandRegistry& commands, const WorkspaceWindowState& window)
{
    // 落盘前按画布上的实际布局回写一份快照：窗口可能一次都没拖过，布局树里还是
    // 读配置时的原始值（例如旧版本留下的超限尺寸），原样写回就永远收敛不了。
    ui::LayoutNode snapshot = layout.Tree();
    if (root != nullptr)
    {
        ui::StoreSizes(snapshot, *root);
    }

    config.Set(L"layout.tree", ui::FormatLayout(snapshot, area::Tokens()));
    // 旧版本只认下面这几个键，继续写一份作为降级兜底。
    const ui::LayoutNode* side = ui::FindNode(snapshot, area::kSide);
    const ui::LayoutNode* propertiesNode = ui::FindNode(snapshot, area::kProperties);
    const ui::LayoutNode* toolsNode = ui::FindNode(snapshot, area::kToolPanel);
    if (side != nullptr)
    {
        config.SetFloat(L"layout.sideWidth", side->fixed);
    }
    if (propertiesNode != nullptr)
    {
        config.SetFloat(L"layout.propertiesHeight", propertiesNode->fixed);
    }
    if (toolsNode != nullptr)
    {
        config.SetFloat(L"layout.toolColumnWidth", toolsNode->fixed);
    }
    config.Set(L"layout.maximized",
               layout.Maximized() == area::kRoot
                   ? std::wstring_view{}
                   : std::wstring_view(area::Token(layout.Maximized())));
    config.SetBool(L"layout.showTools", layout.Visible(area::kToolPanel));
    config.SetBool(L"layout.showProperties", layout.Visible(area::kProperties));
    config.SetBool(L"layout.showLayers", layout.Visible(area::kSidePanel));
    config.SetBool(L"layout.showColor", layout.Visible(area::kColor));
    config.SetFloat(L"layout.colorWidth", [&layout] {
        const ui::LayoutNode* node = layout.Node(area::kColor);
        return node != nullptr ? node->fixed : 0.0f;
    }());
    commands.SaveKeymap(config);

    if (window.valid)
    {
        config.SetInt(L"window.left", window.left);
        config.SetInt(L"window.top", window.top);
        config.SetInt(L"window.width", window.width);
        config.SetInt(L"window.height", window.height);
        config.SetBool(L"window.maximized", window.maximized);
    }
}

} // namespace app
