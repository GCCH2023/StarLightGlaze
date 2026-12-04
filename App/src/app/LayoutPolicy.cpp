#include "app/LayoutPolicy.h"

#include "app/AreaKind.h"
#include "ui/LayoutMetrics.h"

#include <algorithm>
#include <utility>

namespace app
{
namespace area
{
namespace
{

constexpr float kToolColumnDefault = 56.0f;
constexpr float kSideDefault = 288.0f;
constexpr float kPropertiesDefault = 380.0f;
constexpr float kStatusHeight = 26.0f;

ui::LayoutNode Leaf(ui::AreaKey key, float fixed)
{
    ui::LayoutNode node;
    node.key = key;
    node.style = StyleOf(key);
    node.fixed = fixed;
    node.minExtent = MinExtent(key);
    node.maxExtent = MaxExtent(key);
    return node;
}

ui::LayoutNode Split(ui::SplitAxis axis, ui::AreaKey key, float fixed)
{
    ui::LayoutNode node;
    node.split = true;
    node.axis = axis;
    node.key = key;
    node.style = key == kRoot ? ui::AreaStyle::Root : ui::AreaStyle::Container;
    node.fixed = fixed;
    node.minExtent = MinExtent(key);
    return node;
}

// 顶层容器堆叠的是标题栏/工具栏/主体/状态栏，这几条边界固定；更深的容器都可调整。
void ApplySplitters(ui::LayoutNode& node, int depth)
{
    if (node.split)
    {
        node.splitters = depth > 0;
    }
    for (ui::LayoutNode& child : node.children)
    {
        ApplySplitters(child, depth + 1);
    }
}

} // namespace

ui::AreaStyle StyleOf(ui::AreaKey key)
{
    switch (key)
    {
    case kRoot:
        return ui::AreaStyle::Root;
    case kSide:
        return ui::AreaStyle::Container;
    case kHeader:
        return ui::AreaStyle::Header;
    case kToolbar:
        return ui::AreaStyle::Toolbar;
    case kCanvas:
        return ui::AreaStyle::Canvas;
    case kStatusBar:
        return ui::AreaStyle::StatusBar;
    // 带标题的停靠面板共用同一套骨架；谁是属性、谁是历史不影响怎么画。
    // 工具面板也走这一套：有标题带才能被拖动重排，停到别处后外观也与其它面板一致。
    case kToolPanel:
    case kProperties:
    case kSidePanel:
    case kNavigator:
    case kHistory:
    case kColor:
        return ui::AreaStyle::Panel;
    }
    return ui::AreaStyle::Panel;
}

bool IsPanel(ui::AreaKey key)
{
    return key == kToolPanel || key == kProperties || key == kSidePanel || key == kNavigator ||
           key == kHistory || key == kColor;
}

bool CanMaximize(ui::AreaKey key)
{
    switch (key)
    {
    case kCanvas:
    case kProperties:
    case kSidePanel:
    case kNavigator:
    case kHistory:
    case kColor:
    case kSide:
        return true;
    default:
        // 工具列与状态栏只有一条窄带，铺满没有意义，不参与最大化。
        return false;
    }
}

float MinExtent(ui::AreaKey key)
{
    switch (key)
    {
    case kToolPanel:
        return 44.0f;
    case kProperties:
        // 属性面板最挤的一行是"颜色 + 百分比 + 色块"，再窄就会互相压住；
        // 这个值既当它的高度下限，也当它所在那一列（侧栏）的宽度下限。
        return 200.0f;
    case kSidePanel:
        // 图层行要同时放下色块、名字、百分比、可见性与锁定两个开关，再窄就会叠字。
        return 220.0f;
    case kNavigator:
        // 缩略图再小就分不清位置，点击落点也会跳到不相干的区域。
        return 140.0f;
    case kHistory:
        // 一行步骤名要放得下十几个字，再窄就只能看到省略号。
        return 160.0f;
    case kColor:
        // 色板一行六格、颜色滑轨还要留出数值，再窄就只能挤成两行。
        return 208.0f;
    case kCanvas:
        // 画布是主视图，被拖到只剩一条缝就等于"面板盖住了画布"，这里给足下限。
        return 240.0f;
    case kSide:
        return 220.0f;
    default:
        return 0.0f;
    }
}

float MaxExtent(ui::AreaKey key)
{
    switch (key)
    {
    case kToolPanel:
        // 工具列加宽后会把按钮铺成多列，上限放宽到"一整排工具都排得下"的宽度，
        // 再宽就只剩留白了。
        return 260.0f;
    case kColor:
        // 颜色视图按宽度等比放大，再宽色板格与滑轨之间就只剩留白。
        return 320.0f;
    default:
        return 0.0f;
    }
}

float FixedExtent(ui::AreaKey key)
{
    switch (key)
    {
    case kToolPanel:
        return kToolColumnDefault;
    case kProperties:
        return kPropertiesDefault;
    case kNavigator:
        // 停靠时默认占一块接近方形的高度；宽度由所在列决定，后续可拖动边界调整。
        return 200.0f;
    case kHistory:
        // 与属性面板同处侧栏：首批几行历史应当一眼可见。
        return 220.0f;
    case kColor:
        // 独立一列，宽度按色板六格正好排下的尺寸。
        return 224.0f;
    case kSide:
        return kSideDefault;
    case kHeader:
        return ui::layout::kHeaderHeight;
    case kToolbar:
        return ui::layout::kToolbarHeight;
    case kStatusBar:
        return kStatusHeight;
    default:
        // 画布与图层面板默认吃剩余空间。
        return 0.0f;
    }
}

std::wstring Token(ui::AreaKey key)
{
    switch (key)
    {
    case kHeader:
        return L"header";
    case kToolbar:
        return L"toolbar";
    case kToolPanel:
        return L"tools";
    case kCanvas:
        return L"canvas";
    case kProperties:
        return L"properties";
    case kSidePanel:
        return L"layers";
    case kNavigator:
        return L"navigator";
    case kHistory:
        return L"history";
    case kColor:
        return L"color";
    case kStatusBar:
        return L"status";
    case kSide:
        return L"side";
    default:
        return L"root";
    }
}

ui::AreaKey FromToken(std::wstring_view token)
{
    if (token == L"header")
    {
        return kHeader;
    }
    if (token == L"toolbar")
    {
        return kToolbar;
    }
    if (token == L"tools")
    {
        return kToolPanel;
    }
    if (token == L"canvas")
    {
        return kCanvas;
    }
    if (token == L"properties")
    {
        return kProperties;
    }
    if (token == L"layers")
    {
        return kSidePanel;
    }
    if (token == L"navigator")
    {
        return kNavigator;
    }
    if (token == L"history")
    {
        return kHistory;
    }
    if (token == L"color")
    {
        return kColor;
    }
    if (token == L"status")
    {
        return kStatusBar;
    }
    // 侧栏容器在文本里写作 Vs / Hs，整段名字交给这里解释。
    if (token == L"Vs" || token == L"vs")
    {
        return kSide;
    }
    return kRoot;
}

ui::AreaTokens Tokens()
{
    ui::AreaTokens tokens;
    tokens.name = [](ui::AreaKey key) { return Token(key); };
    tokens.parse = [](std::wstring_view text) { return FromToken(text); };
    tokens.containerSuffix = [](ui::AreaKey key) -> wchar_t
    { return key == kSide ? L's' : 0; };
    tokens.style = [](ui::AreaKey key) { return StyleOf(key); };
    // 结构里缺了任何一条界面条或主视图，都视为损坏并回退默认布局。
    tokens.required = { kCanvas, kHeader, kToolbar, kStatusBar };
    return tokens;
}

std::wstring Name(ui::AreaKey key)
{
    switch (key)
    {
    case kHeader:
        return L"标题栏";
    case kToolbar:
        return L"工具栏";
    case kToolPanel:
        return L"工具列";
    case kCanvas:
        return L"画布";
    case kProperties:
        return L"属性面板";
    case kSidePanel:
        return L"图层面板";
    case kNavigator:
        return L"导航器";
    case kHistory:
        return L"历史面板";
    case kColor:
        return L"颜色面板";
    case kStatusBar:
        return L"状态栏";
    case kSide:
        return L"侧栏";
    default:
        return L"区域";
    }
}

ui::LayoutNode DefaultLayout(float sideWidth, float propertiesHeight, float toolColumnWidth)
{
    ui::LayoutNode body = Split(ui::SplitAxis::Horizontal, kRoot, 0.0f);
    body.children.push_back(Leaf(kToolPanel, toolColumnWidth));
    // 颜色列紧挨工具列：两者都属于"画之前要选的东西"，和画布之间不隔别的东西。
    body.children.push_back(Leaf(kColor, FixedExtent(kColor)));
    body.children.push_back(Leaf(kCanvas, 0.0f));

    ui::LayoutNode side = Split(ui::SplitAxis::Vertical, kSide, sideWidth);
    side.children.push_back(Leaf(kProperties, propertiesHeight));
    side.children.push_back(Leaf(kSidePanel, 0.0f));
    body.children.push_back(std::move(side));

    ui::LayoutNode root = Split(ui::SplitAxis::Vertical, kRoot, 0.0f);
    root.children.push_back(Leaf(kHeader, ui::layout::kHeaderHeight));
    root.children.push_back(Leaf(kToolbar, ui::layout::kToolbarHeight));
    root.children.push_back(std::move(body));
    root.children.push_back(Leaf(kStatusBar, kStatusHeight));
    ApplySplitters(root, 0);
    return root;
}

bool InsertDefault(ui::LayoutNode& root, ui::AreaKey key)
{
    if (!IsPanel(key))
    {
        return false;
    }
    ui::LayoutNode draft = root;
    if (ui::ContainsKey(draft, key))
    {
        return false;
    }

    if (key == kToolPanel)
    {
        ui::LayoutNode* body = ui::FindBody(draft, kCanvas);
        if (body == nullptr)
        {
            return false;
        }
        body->children.insert(body->children.begin(), Leaf(key, FixedExtent(key)));
        root = std::move(draft);
        return true;
    }

    if (key == kColor)
    {
        // 与默认布局一致：工具列右侧的一列。工具列不在时插到 body 最前面。
        ui::LayoutNode* body = ui::FindBody(draft, kCanvas);
        if (body == nullptr)
        {
            return false;
        }
        const bool afterTools = !body->children.empty() && body->children.front().key == kToolPanel;
        const auto at = body->children.begin() + (afterTools ? 1 : 0);
        body->children.insert(at, Leaf(key, FixedExtent(key)));
        root = std::move(draft);
        return true;
    }

    ui::LayoutNode* side = ui::FindNode(draft, kSide);
    if (side != nullptr && side->split && side->axis == ui::SplitAxis::Vertical)
    {
        ui::LayoutNode leaf = Leaf(key, FixedExtent(key));
        if (key == kProperties)
        {
            side->children.insert(side->children.begin(), std::move(leaf));
        }
        else
        {
            side->children.push_back(std::move(leaf));
        }
        root = std::move(draft);
        return true;
    }

    ui::LayoutNode* body = ui::FindBody(draft, kCanvas);
    if (body == nullptr)
    {
        return false;
    }
    ui::LayoutNode created = Split(ui::SplitAxis::Vertical, kSide, FixedExtent(kSide));
    created.splitters = true;
    created.children.push_back(Leaf(key, FixedExtent(key)));
    body->children.push_back(std::move(created));
    root = std::move(draft);
    return true;
}

void ApplyExtents(ui::LayoutNode& node)
{
    node.minExtent = MinExtent(node.key);
    node.maxExtent = MaxExtent(node.key);
    if (node.children.empty() && node.split)
    {
        return;
    }
    for (ui::LayoutNode& child : node.children)
    {
        ApplyExtents(child);
    }
}

} // namespace area

std::wstring AreaKindName(ui::AreaKey kind)
{
    return area::Name(kind);
}

ui::LayoutPolicy MakeLayoutPolicy()
{
    ui::LayoutPolicy policy;
    policy.defaultLayout = [] { return area::DefaultLayout(); };
    policy.styleOf = [](ui::AreaKey key) { return area::StyleOf(key); };
    policy.isPanel = [](ui::AreaKey key) { return area::IsPanel(key); };
    policy.canMaximize = [](ui::AreaKey key) { return area::CanMaximize(key); };
    policy.minExtent = [](ui::AreaKey key) { return area::MinExtent(key); };
    policy.fixedExtent = [](ui::AreaKey key) { return area::FixedExtent(key); };
    policy.maxExtent = [](ui::AreaKey key) { return area::MaxExtent(key); };
    policy.name = [](ui::AreaKey key) { return area::Name(key); };
    policy.insertDefault = [](ui::LayoutNode& tree, ui::AreaKey key)
    { return area::InsertDefault(tree, key); };
    policy.removeLeaf = [](ui::LayoutNode& tree, ui::AreaKey key, ui::AreaKey mustKeep)
    { return ui::RemoveLeaf(tree, key, mustKeep); };
    policy.hideCancelsMaximize = [](ui::AreaKey maximized, ui::AreaKey hidden)
    {
        // 关掉正在最大化的区域本身，或侧栏整体下的成员，都退回正常布局。
        return maximized == hidden ||
               (maximized == area::kSide &&
                (hidden == area::kProperties || hidden == area::kSidePanel));
    };
    policy.ensureVisibleForMaximize = [](ui::LayoutNode& tree, ui::AreaKey kind)
    {
        const auto ensure = [&tree](ui::AreaKey key)
        {
            if (!ui::ContainsKey(tree, key))
            {
                area::InsertDefault(tree, key);
            }
        };
        switch (kind)
        {
        case area::kToolPanel:
        case area::kProperties:
        case area::kSidePanel:
            ensure(kind);
            break;
        case area::kSide:
            ensure(area::kProperties);
            ensure(area::kSidePanel);
            break;
        default:
            break;
        }
        return true;
    };
    policy.scrollStep = [](ui::AreaKey kind, float scale)
    {
        // 属性与颜色面板按固定 DIP 滚动，图层/历史按三行高度滚动。
        if (kind == area::kProperties || kind == area::kColor)
        {
            return 60.0f * scale;
        }
        return 3.0f * (ui::layout::kListRow + ui::layout::kListRowGap) * scale;
    };
    policy.hiddenPanelOrder = { area::kProperties, area::kSidePanel, area::kHistory,
                                area::kColor, area::kToolPanel };
    policy.scrollAreas = { area::kSidePanel, area::kHistory, area::kProperties,
                           area::kColor };
    policy.tokens = area::Tokens();
    policy.root = area::kRoot;
    policy.canvas = area::kCanvas;
    policy.header = area::kHeader;
    policy.headerHeight = ui::layout::kHeaderHeight;
    return policy;
}

} // namespace app
