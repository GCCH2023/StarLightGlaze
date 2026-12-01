#pragma once

#include "ui/Area.h"
#include "ui/AreaKey.h"

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ui
{

// 持久化布局树：与每帧重建的 Area 绘制树结构一一对应，但可以序列化、增删与重排。
// 叶子记录身份、绘制样式与尺寸，分割节点记录轴向与子项顺序；
// fixed 为 0 时按 weight 分配剩余空间。
//
// 这里没有任何"哪个面板多大、哪些面板能拖、叫什么名字"的知识：
// 那些都是应用策略，见 app/LayoutPolicy.h。
struct LayoutNode
{
    // 区域身份（不透明键，0 表示容器没有身份）。
    AreaKey key = kNoAreaKey;
    // 叶子的绘制样式；分割节点恒为 Root / Container。
    AreaStyle style = AreaStyle::Container;
    bool split = false;
    SplitAxis axis = SplitAxis::None;
    // 固定尺寸（DIP，0 表示弹性）、弹性权重、被压缩时的最小尺寸与拖大时的上限。
    float fixed = 0.0f;
    float weight = 1.0f;
    float minExtent = 0.0f;
    float maxExtent = 0.0f;
    // 该分割节点上的边界是否允许拖动。
    bool splitters = false;
    std::vector<LayoutNode> children;

    bool IsLeaf() const noexcept { return !split; }
};

LayoutNode* FindNode(LayoutNode& root, AreaKey key);
const LayoutNode* FindNode(const LayoutNode& root, AreaKey key);
// 查找某个叶子的父容器与其在父容器中的位置，找不到时返回 nullptr。
LayoutNode* FindParent(LayoutNode& root, AreaKey key, int* index);
// 叶子所在父容器的排布轴向：拖拽落点按这条轴判定"插在前面还是后面"。
// 不在树上或父容器无轴时返回 SplitAxis::None。
SplitAxis SiblingAxis(const LayoutNode& root, AreaKey key);
// 主体容器：根节点下包含 bodyKey 的那个子容器，布局被改坏时返回 nullptr。
LayoutNode* FindBody(LayoutNode& root, AreaKey bodyKey);
bool ContainsKey(const LayoutNode& root, AreaKey key);

// 从树里移除一个面板；父容器空掉时连带移除，只剩一个子项时保留容器（子项自动铺满）。
// mustKeep 非 0 时，移除后树里必须仍有它（通常是主视图区），否则不改动并返回 false。
bool RemoveLeaf(LayoutNode& root, AreaKey key, AreaKey mustKeep = kNoAreaKey);
// 把 target 所在槽位替换成轴向分割，added 放在 before 为真时的前侧。
// addedStyle 决定新区块怎么画，addedExtent 是它在落点轴上的初始尺寸（0 = 与邻居平分）。
bool SplitLeaf(LayoutNode& root, AreaKey target, SplitAxis axis, AreaKey added,
               AreaStyle addedStyle, float addedExtent, bool before,
               AreaKey mustKeep = kNoAreaKey);
// 把面板移动到 target 相邻的位置，用于拖拽重排；跨容器时会从原位置摘除。
//
// extent 是这块面板**拖过来那一刻沿目标轴的实测尺寸**（DIP）。跨容器时原固定尺寸
// 属于另一条轴、不能沿用，但也不该清成 0——那是"与邻居平分"，面板会突然涨成半个
// 画布。传 0 表示调用方给不出尺寸，退回平分。
bool MoveBeside(LayoutNode& root, AreaKey key, AreaKey target, bool before,
                float extent = 0.0f, AreaKey mustKeep = kNoAreaKey);
// 四向停靠：axis 与 target 所在容器的轴一致时等价于 MoveBeside；
// 不一致时把 target 所在的槽位替换成该轴向的新分割，实现"停到某一侧"。
bool MoveToEdge(LayoutNode& root, AreaKey key, AreaKey target, SplitAxis axis, bool before,
                float extent = 0.0f, AreaKey mustKeep = kNoAreaKey);
// 递归清理空的分割节点。
void PruneEmptySplits(LayoutNode& root);

// ---- 序列化 ----
// 文本格式只记录结构与尺寸，区域名由宿主提供：框架不认识 "properties" 这类词。
struct AreaTokens
{
    // 身份 → 文本记号；返回空串表示该身份不可序列化。
    std::function<std::wstring(AreaKey)> name;
    // 文本记号 → 身份；无法识别时返回 kNoAreaKey。
    std::function<AreaKey(std::wstring_view)> parse;
    // 容器节点的后缀记号（如侧栏的 's'）；返回 0 表示无后缀。
    std::function<wchar_t(AreaKey)> containerSuffix;
    // 叶子身份 → 绘制样式。缺省按 Panel 处理，容器由框架自己判定。
    std::function<AreaStyle(AreaKey)> style;
    // 解析后必须存在的区域，缺任何一个视为文本损坏。
    std::vector<AreaKey> required;
};

std::wstring FormatLayout(const LayoutNode& root, const AreaTokens& tokens);
bool ParseLayout(std::wstring_view text, const AreaTokens& tokens, LayoutNode* out);

// 按树构建 Area；configure 用于注入叶子内容（工具栏项、标题、面板内容等）。
using AreaConfigurator = std::function<void(Area&)>;
std::unique_ptr<Area> BuildArea(const LayoutNode& node, const AreaConfigurator& configure = {});

// 把 Area 上拖动后的尺寸写回树。结构不一致时（例如最大化只构建了子树）按身份配对。
void StoreSizes(LayoutNode& node, const Area& area);

} // namespace ui
