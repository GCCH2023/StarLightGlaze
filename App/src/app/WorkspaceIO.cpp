#include "app/WorkspaceIO.h"

#include "app/AppMetrics.h"
#include "app/ApplicationInternal.h"
#include "app/AreaKind.h"
#include "core/Config.h"
#include "core/Log.h"
#include "core/Text.h"
#include "ui/Area.h"
#include "ui/ColorModel.h"
#include "ui/LayoutMetrics.h"

#include <algorithm>
#include <format>

namespace app
{
namespace
{
    // 颜色存成 #RRGGBBAA，便于用户直接改配置；解析失败时保留默认值。
    std::wstring FormatColor(const gfx::Color& color)
    {
        const auto channel = [](float value) {
            return static_cast<int>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
        };
        return std::format(L"#{:02X}{:02X}{:02X}{:02X}", channel(color.r), channel(color.g),
                           channel(color.b), channel(color.a));
    }

    bool ParseColor(std::wstring_view text, gfx::Color& out)
    {
        if (text.size() != 9 || text.front() != L'#')
        {
            return false;
        }
        unsigned int r = 0;
        unsigned int g = 0;
        unsigned int b = 0;
        unsigned int a = 0;
        const std::wstring value(text);
        if (swscanf_s(value.c_str(), L"#%2x%2x%2x%2x", &r, &g, &b, &a) != 4)
        {
            return false;
        }
        out = { static_cast<float>(r) / 255.0f, static_cast<float>(g) / 255.0f,
                static_cast<float>(b) / 255.0f, static_cast<float>(a) / 255.0f };
        return true;
    }
} // namespace

bool WorkspaceIO::Load(ui::LayoutHost& layout, EditorState& state, CommandRegistry& commands,
                       bool& canvasFollowPanel, bool& navigatorDocked,
                       bool& navigatorCollapsed, int& navigatorCorner,
                       WorkspaceWindowState& window, ui::ThemeKind& theme)
{
    core::Config config;
    const std::wstring path = core::WorkspacePath();
    if (!config.Load(path))
    {
        SLG_LOG_WARN("workspace config load failed: {}", core::ToUtf8(path));
        return false;
    }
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
    state.brushSectionExpanded =
        config.GetBool(L"panel.brushSection", state.brushSectionExpanded);
    state.layerSectionExpanded =
        config.GetBool(L"panel.layerSection", state.layerSectionExpanded);
    state.gradientSectionExpanded =
        config.GetBool(L"panel.gradientSection", state.gradientSectionExpanded);
    gfx::Color savedColor;
    if (ParseColor(config.Get(L"color.primary", L""), savedColor))
    {
        state.brushColor = savedColor;
        state.SyncColorHsvFromRgb();
    }
    if (ParseColor(config.Get(L"color.secondary", L""), savedColor))
    {
        state.secondaryColor = savedColor;
    }
    state.swatches.clear();
    const int paletteCount =
        std::clamp(config.GetInt(L"color.palette.count", 0), 0, ui::kPaletteCapacity);
    for (int index = 0; index < paletteCount; ++index)
    {
        const std::wstring value = config.Get(std::format(L"color.palette.{}", index), L"");
        if (ParseColor(value, savedColor))
        {
            state.swatches.push_back(savedColor);
        }
    }
    state.colorViewWheel = config.GetBool(L"color.viewWheel", state.colorViewWheel);
    state.colorViewHsv = config.GetBool(L"color.viewHsv", state.colorViewHsv);
    // panel.paletteSection 是旧版本里"属性面板底部色板节"的展开状态：
    // 色板搬到颜色面板之后，用它的值做色板视图的初始默认，老配置不会突然少一块。
    state.colorViewPalette = config.GetBool(
        L"color.viewPalette", config.GetBool(L"panel.paletteSection", state.colorViewPalette));
    state.gradientRadial = config.GetBool(L"tool.gradientRadial", state.gradientRadial);
    state.textSectionExpanded =
        config.GetBool(L"panel.textSection", state.textSectionExpanded);
    state.shapeSectionExpanded =
        config.GetBool(L"panel.shapeSection", state.shapeSectionExpanded);
    state.textFamily = config.Get(L"tool.textFamily", state.textFamily);
    state.textSize = std::clamp(config.GetFloat(L"tool.textSize", state.textSize),
                                app::kTextSizeMin, app::kTextSizeMax);
    state.textBold = config.GetBool(L"tool.textBold", state.textBold);
    state.textItalic = config.GetBool(L"tool.textItalic", state.textItalic);
    state.textAlign = std::clamp(config.GetInt(L"tool.textAlign", state.textAlign), 0, 2);
    state.showGrid = config.GetBool(L"view.grid", state.showGrid);
    canvasFollowPanel = config.GetBool(L"view.canvasFollowPanel", canvasFollowPanel);
    // 导航器两种形态：停靠位由布局树本身记录，这里只补上"浮出/折叠/吸附角"。
    state.showNavigator = config.GetBool(L"view.navigator", state.showNavigator);
    navigatorDocked = config.GetBool(L"view.navigatorDocked", false) ||
                      ui::ContainsKey(tree, area::kNavigator);
    navigatorCollapsed = config.GetBool(L"view.navigatorCollapsed", false);
    navigatorCorner = config.GetInt(L"view.navigatorCorner", 1);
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
    state.activeTool = std::clamp(config.GetInt(L"tool.active", state.activeTool), 0,
                                  app::kToolCount - 1);

    window.left = config.GetInt(L"window.left", 0);
    window.top = config.GetInt(L"window.top", 0);
    window.width = config.GetInt(L"window.width", 0);
    window.height = config.GetInt(L"window.height", 0);
    window.valid = window.width >= kMinClientWidth && window.height >= kMinClientHeight;
    window.maximized = config.GetBool(L"window.maximized", false);

    commands.LoadKeymap(config);
    // 主题键缺失或值非法时保持启动时的深色默认值。
    theme = config.Get(L"ui.theme", L"dark") == L"light" ? ui::ThemeKind::Light
                                                         : ui::ThemeKind::Dark;
    SLG_LOG_INFO("workspace restored (layout {}, geometry {}x{} @ {},{})",
                core::ToUtf8(ui::FormatLayout(tree, area::Tokens())), window.width,
                window.height, window.left,
                window.top);
    return true;
}

bool WorkspaceIO::Save(const ui::LayoutHost& layout, const ui::Area* root,
                       const EditorState& state, const CommandRegistry& commands,
                       bool canvasFollowPanel, bool navigatorDocked, bool navigatorCollapsed,
                       int navigatorCorner, const WorkspaceWindowState& window,
                       ui::ThemeKind theme)
{
    core::Config config;
    const std::wstring path = core::WorkspacePath();
    // 先读回旧文件，保留其它版本写入的键。
    config.Load(path);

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
    config.SetBool(L"panel.brushSection", state.brushSectionExpanded);
    config.SetBool(L"panel.layerSection", state.layerSectionExpanded);
    config.SetBool(L"panel.gradientSection", state.gradientSectionExpanded);
    config.SetBool(L"color.viewWheel", state.colorViewWheel);
    config.SetBool(L"color.viewHsv", state.colorViewHsv);
    config.SetBool(L"color.viewPalette", state.colorViewPalette);
    config.Set(L"color.primary", FormatColor(state.brushColor));
    config.Set(L"color.secondary", FormatColor(state.secondaryColor));
    config.SetInt(L"color.palette.count", static_cast<int>(state.swatches.size()));
    for (size_t index = 0; index < state.swatches.size(); ++index)
    {
        config.Set(std::format(L"color.palette.{}", index),
                   FormatColor(state.swatches[index]));
    }
    config.SetBool(L"view.grid", state.showGrid);
    // 主题写语义值而不是索引：以后新增主题时旧配置仍然可读。
    config.Set(L"ui.theme", theme == ui::ThemeKind::Light ? L"light" : L"dark");
    config.SetBool(L"tool.gradientRadial", state.gradientRadial);
    config.SetBool(L"panel.textSection", state.textSectionExpanded);
    config.SetBool(L"panel.shapeSection", state.shapeSectionExpanded);
    config.Set(L"tool.textFamily", state.textFamily);
    config.SetFloat(L"tool.textSize", state.textSize);
    config.SetBool(L"tool.textBold", state.textBold);
    config.SetBool(L"tool.textItalic", state.textItalic);
    config.SetInt(L"tool.textAlign", state.textAlign);
    config.SetBool(L"view.canvasFollowPanel", canvasFollowPanel);
    config.SetBool(L"view.navigator", state.showNavigator);
    config.SetBool(L"view.navigatorDocked", navigatorDocked);
    config.SetBool(L"view.navigatorCollapsed", navigatorCollapsed);
    config.SetInt(L"view.navigatorCorner", navigatorCorner);
    config.SetInt(L"tool.active", state.activeTool);
    commands.SaveKeymap(config);

    if (window.valid)
    {
        config.SetInt(L"window.left", window.left);
        config.SetInt(L"window.top", window.top);
        config.SetInt(L"window.width", window.width);
        config.SetInt(L"window.height", window.height);
        config.SetBool(L"window.maximized", window.maximized);
    }

    if (!config.Save())
    {
        SLG_LOG_WARN("workspace save failed: {}", core::ToUtf8(path));
        return false;
    }
    return true;
}

} // namespace app
