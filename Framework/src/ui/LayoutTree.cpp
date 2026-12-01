#include "ui/LayoutTree.h"

#include "ui/LayoutMetrics.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <cwctype>
#include <format>
#include <utility>

namespace ui
{
namespace
{
LayoutNode MakeLeafNode(AreaStyle style, AreaKey key, float fixed)
{
    LayoutNode node;
    node.key = key;
    node.style = style;
    node.fixed = fixed;
    return node;
}

LayoutNode MakeSplitNode(SplitAxis axis, AreaStyle style, AreaKey key, float fixed)
{
    LayoutNode node;
    node.split = true;
    node.axis = axis;
    node.key = key;
    node.style = style;
    node.fixed = fixed;
    return node;
}

// 哪些边界能拖由树的形状决定，不能只留在内存里：顶层容器堆叠的是
// 标题栏/工具栏/主体/状态栏，这几条边界是固定的；更深的容器都是可调整尺寸的区域组合。
// 解析、新建、默认布局都走这一条规则，否则存盘再读回后分割条会整体失效。
void ApplyStructuralSplitters(LayoutNode& node, int depth)
{
    if (node.split)
    {
        node.splitters = depth > 0;
    }
    for (LayoutNode& child : node.children)
    {
        ApplyStructuralSplitters(child, depth + 1);
    }
}


void AppendNumber(std::wstring& out, float value)
{
    const long long rounded = static_cast<long long>(std::lround(value));
    out += std::format(L"{}", rounded);
}

// 递归找到 key 对应的叶子，同时记录父容器与下标。
LayoutNode* FindParentImpl(LayoutNode& node, AreaKey key, int* index)
{
    for (size_t i = 0; i < node.children.size(); ++i)
    {
        LayoutNode& child = node.children[i];
        if (!child.split && child.key == key)
        {
            if (index != nullptr)
            {
                *index = static_cast<int>(i);
            }
            return &node;
        }
        if (child.split)
        {
            if (LayoutNode* found = FindParentImpl(child, key, index))
            {
                return found;
            }
        }
    }
    return nullptr;
}

// 解析用游标：越界统一返回 false，避免到处都是边界判断。
class Cursor
{
public:
    explicit Cursor(std::wstring_view text) : m_text(text) {}

    void SkipSpace()
    {
        while (m_pos < m_text.size() && std::iswspace(m_text[m_pos]) != 0)
        {
            ++m_pos;
        }
    }

    bool Eof()
    {
        SkipSpace();
        return m_pos >= m_text.size();
    }

    wchar_t Peek()
    {
        SkipSpace();
        return m_pos < m_text.size() ? m_text[m_pos] : L'\0';
    }

    bool Take(wchar_t expected)
    {
        if (Peek() != expected)
        {
            return false;
        }
        ++m_pos;
        return true;
    }

    void Advance()
    {
        if (m_pos < m_text.size())
        {
            ++m_pos;
        }
    }

    std::wstring_view Name()
    {
        SkipSpace();
        const size_t begin = m_pos;
        while (m_pos < m_text.size() && std::iswalpha(m_text[m_pos]) != 0)
        {
            ++m_pos;
        }
        return m_text.substr(begin, m_pos - begin);
    }

    bool Number(double* out)
    {
        SkipSpace();
        const size_t begin = m_pos;
        bool seenDigit = false;
        while (m_pos < m_text.size())
        {
            const wchar_t ch = m_text[m_pos];
            if (std::iswdigit(ch) != 0)
            {
                seenDigit = true;
                ++m_pos;
            }
            else if (ch == L'.')
            {
                ++m_pos;
            }
            else
            {
                break;
            }
        }
        if (!seenDigit)
        {
            return false;
        }
        const std::wstring piece(m_text.substr(begin, m_pos - begin));
        *out = _wtof(piece.c_str());
        return true;
    }

private:
    std::wstring_view m_text;
    size_t m_pos = 0;
};

bool ParseNode(Cursor& cursor, LayoutNode* out, int depth, const AreaTokens& tokens);

bool ParseChildren(Cursor& cursor, LayoutNode* out, int depth, const AreaTokens& tokens)
{
    if (!cursor.Take(L'['))
    {
        return false;
    }
    while (true)
    {
        if (cursor.Peek() == L']')
        {
            cursor.Advance();
            return !out->children.empty();
        }
        LayoutNode child;
        if (!ParseNode(cursor, &child, depth + 1, tokens))
        {
            return false;
        }
        out->children.push_back(std::move(child));
        if (cursor.Take(L','))
        {
            continue;
        }
        if (cursor.Peek() == L']')
        {
            cursor.Advance();
            return true;
        }
        return false;
    }
}

bool ParseNode(Cursor& cursor, LayoutNode* out, int depth, const AreaTokens& tokens)
{
    if (depth > 16)
    {
        return false;
    }

    const std::wstring_view name = cursor.Name();
    if (name.empty())
    {
        return false;
    }

    // 轴向记号是 1~2 个字符的 H/V（可带一个容器后缀），其余一律当叶子名。
    // 少了长度判断的话，"header"、"history" 这类以 h 开头的面板名会被当成水平容器。
    const wchar_t first = name[0];
    const bool axisLetter = (first == L'H' || first == L'h' || first == L'V' || first == L'v') &&
                            (name.size() == 1 || name.size() == 2);
    if (axisLetter)
    {
        out->split = true;
        out->axis = (first == L'H' || first == L'h') ? SplitAxis::Horizontal : SplitAxis::Vertical;
        // 文本表示整棵树，最外层那个容器就是根：它负责铺窗口底色。
        out->style = depth == 0 ? AreaStyle::Root : AreaStyle::Container;
        out->key = name.size() > 1 && tokens.parse ? tokens.parse(name) : kNoAreaKey;
        if (!ParseChildren(cursor, out, depth, tokens))
        {
            return false;
        }
    }
    else
    {
        const AreaKey key = tokens.parse ? tokens.parse(name) : kNoAreaKey;
        if (key == kNoAreaKey)
        {
            return false;
        }
        out->key = key;
        out->style = tokens.style ? tokens.style(key) : AreaStyle::Panel;
    }

    // 尺寸与权重后缀对叶子与分割节点都适用。
    while (true)
    {
        const wchar_t marker = cursor.Peek();
        if (marker == L'=')
        {
            cursor.Advance();
            double value = 0.0;
            if (!cursor.Number(&value))
            {
                return false;
            }
            out->fixed = static_cast<float>(value);
        }
        else if (marker == L'~')
        {
            cursor.Advance();
            double value = 1.0;
            if (!cursor.Number(&value))
            {
                return false;
            }
            out->weight = value > 0.0 ? static_cast<float>(value) : 1.0f;
        }
        else
        {
            break;
        }
    }
    return true;
}

void FormatNode(const LayoutNode& node, std::wstring& out, const AreaTokens& tokens)
{
    if (!node.split)
    {
        if (tokens.name)
        {
            out += tokens.name(node.key);
        }
    }
    else
    {
        out += node.axis == SplitAxis::Horizontal ? L"H" : L"V";
        if (tokens.containerSuffix)
        {
            const wchar_t suffix = tokens.containerSuffix(node.key);
            if (suffix != 0)
            {
                out += suffix;
            }
        }
        out += L'[';
        for (size_t i = 0; i < node.children.size(); ++i)
        {
            if (i > 0)
            {
                out += L',';
            }
            FormatNode(node.children[i], out, tokens);
        }
        out += L']';
    }

    if (node.fixed > 0.5f)
    {
        out += L'=';
        AppendNumber(out, node.fixed);
    }
    if (std::abs(node.weight - 1.0f) > 0.001f)
    {
        out += L'~';
        out += std::format(L"{:.3g}", static_cast<double>(node.weight));
    }
}

void PruneImpl(LayoutNode& node)
{
    for (size_t i = 0; i < node.children.size();)
    {
        LayoutNode& child = node.children[i];
        if (!child.split)
        {
            ++i;
            continue;
        }
        PruneImpl(child);
        if (child.children.empty())
        {
            node.children.erase(node.children.begin() + static_cast<ptrdiff_t>(i));
            continue;
        }
        if (child.children.size() == 1)
        {
            // 只剩一个子项的容器没有意义：子项提升上来，继承容器的尺寸角色，
            // 否则拖拽/停靠残留下来的空壳会把最小尺寸算错（画布被外壳的 0 下限挤没）。
            LayoutNode promoted = std::move(child.children.front());
            if (child.fixed > 0.0f)
            {
                promoted.fixed = child.fixed;
            }
            else
            {
                promoted.fixed = 0.0f;
                promoted.weight = child.weight;
            }
            child = std::move(promoted);
            continue;
        }
        ++i;
    }
}

// 只读版本：SiblingAxis 只需要看父容器的轴向。
const LayoutNode* FindParentConst(const LayoutNode& node, AreaKey key)
{
    for (const LayoutNode& child : node.children)
    {
        if (!child.split && child.key == key)
        {
            return &node;
        }
        if (child.split)
        {
            if (const LayoutNode* found = FindParentConst(child, key))
            {
                return found;
            }
        }
    }
    return nullptr;
}
} // namespace

std::wstring FormatLayout(const LayoutNode& root, const AreaTokens& tokens)
{
    std::wstring text;
    FormatNode(root, text, tokens);
    return text;
}

bool ParseLayout(std::wstring_view text, const AreaTokens& tokens, LayoutNode* out)
{
    if (out == nullptr)
    {
        return false;
    }
    Cursor cursor(text);
    LayoutNode parsed;
    if (!ParseNode(cursor, &parsed, 0, tokens))
    {
        return false;
    }
    if (!cursor.Eof() || !parsed.split)
    {
        return false;
    }
    // 宿主声明的必需区域必须都在，否则视为损坏并回退。
    for (const AreaKey required : tokens.required)
    {
        if (!ContainsKey(parsed, required))
        {
            return false;
        }
    }
    // 序列化文本只记录结构，可拖动的边界按结构重新推导。
    ApplyStructuralSplitters(parsed, 0);
    *out = std::move(parsed);
    return true;
}

LayoutNode* FindNode(LayoutNode& root, AreaKey key)
{
    // 分割容器也可以带身份（侧栏容器），因此不限定节点必须是叶子；
    // 普通容器没有身份，不会被任何区域查询命中。
    if (key != kNoAreaKey && root.key == key)
    {
        return &root;
    }
    for (LayoutNode& child : root.children)
    {
        if (LayoutNode* found = FindNode(child, key))
        {
            return found;
        }
    }
    return nullptr;
}

const LayoutNode* FindNode(const LayoutNode& root, AreaKey key)
{
    if (key != kNoAreaKey && root.key == key)
    {
        return &root;
    }
    for (const LayoutNode& child : root.children)
    {
        if (const LayoutNode* found = FindNode(child, key))
        {
            return found;
        }
    }
    return nullptr;
}

LayoutNode* FindParent(LayoutNode& root, AreaKey key, int* index)
{
    return FindParentImpl(root, key, index);
}

SplitAxis SiblingAxis(const LayoutNode& root, AreaKey key)
{
    const LayoutNode* parent = FindParentConst(root, key);
    return parent != nullptr ? parent->axis : SplitAxis::None;
}

LayoutNode* FindBody(LayoutNode& root, AreaKey bodyKey)
{
    // 主体容器是根节点下包含主视图区那个子容器。主视图可能被停靠/分割操作
    // 包进更深的容器，只取它的父节点会让最大化替换到错误的层级。
    for (LayoutNode& child : root.children)
    {
        if (child.split && ContainsKey(child, bodyKey))
        {
            return &child;
        }
    }
    return nullptr;
}

bool ContainsKey(const LayoutNode& root, AreaKey key)
{
    return FindNode(root, key) != nullptr;
}

void PruneEmptySplits(LayoutNode& root)
{
    PruneImpl(root);
}

bool RemoveLeaf(LayoutNode& root, AreaKey key, AreaKey mustKeep)
{
    LayoutNode draft = root;
    int index = -1;
    LayoutNode* parent = FindParentImpl(draft, key, &index);
    if (parent == nullptr)
    {
        return false;
    }
    parent->children.erase(parent->children.begin() + index);
    PruneImpl(draft);
    if (mustKeep != kNoAreaKey && !ContainsKey(draft, mustKeep))
    {
        return false;
    }
    root = std::move(draft);
    return true;
}

bool SplitLeaf(LayoutNode& root, AreaKey target, SplitAxis axis, AreaKey added,
               AreaStyle addedStyle, float addedExtent, bool before, AreaKey mustKeep)
{
    if (axis == SplitAxis::None || target == added)
    {
        return false;
    }
    if (ContainsKey(root, added))
    {
        return false;
    }

    LayoutNode draft = root;
    int index = -1;
    LayoutNode* targetNode = FindNode(draft, target);
    LayoutNode* parent = targetNode != nullptr ? FindParentImpl(draft, target, &index) : nullptr;
    if (targetNode == nullptr || parent == nullptr || targetNode->split)
    {
        return false;
    }

    LayoutNode original = std::move(parent->children[static_cast<size_t>(index)]);
    LayoutNode fresh = MakeLeafNode(addedStyle, added, addedExtent);

    LayoutNode split = MakeSplitNode(axis, AreaStyle::Container, kNoAreaKey, original.fixed);
    split.weight = original.weight;
    split.splitters = true;
    split.minExtent = 0.0f;
    // 原区域让出固定尺寸，改为与新区块平分。
    original.fixed = 0.0f;
    original.weight = 1.0f;

    if (before)
    {
        split.children.push_back(std::move(fresh));
        split.children.push_back(std::move(original));
    }
    else
    {
        split.children.push_back(std::move(original));
        split.children.push_back(std::move(fresh));
    }
    parent->children[static_cast<size_t>(index)] = std::move(split);
    if (mustKeep != kNoAreaKey && !ContainsKey(draft, mustKeep))
    {
        return false;
    }
    root = std::move(draft);
    return true;
}

bool MoveBeside(LayoutNode& root, AreaKey key, AreaKey target, bool before, float extent,
                AreaKey mustKeep)
{
    if (key == target)
    {
        return false;
    }

    LayoutNode draft = root;
    int index = -1;
    LayoutNode* parent = FindParentImpl(draft, key, &index);
    if (parent == nullptr)
    {
        return false;
    }
    int probeIndex = -1;
    const bool sameParent = FindParentImpl(draft, target, &probeIndex) == parent;
    LayoutNode moving = parent->children[static_cast<size_t>(index)];
    parent->children.erase(parent->children.begin() + index);
    PruneImpl(draft);

    int targetIndex = -1;
    LayoutNode* targetParent = FindParentImpl(draft, target, &targetIndex);
    if (targetParent == nullptr)
    {
        return false;
    }
    const size_t insertAt = static_cast<size_t>(targetIndex) + (before ? 0u : 1u);
    const auto inserted =
        targetParent->children.insert(targetParent->children.begin() +
                                          static_cast<ptrdiff_t>(insertAt),
                                      std::move(moving));
    if (!sameParent)
    {
        // 换了容器说明轴向也换了，原固定尺寸属于另一条轴，不能沿用；但也不能清成 0
        // ——那是"与邻居平分"，拖过去的面板会突然涨成半个画布。改用实测尺寸保持原大小，
        // 调用方给不出时才退回平分。
        inserted->fixed = std::max(extent, 0.0f);
    }
    if (mustKeep != kNoAreaKey && !ContainsKey(draft, mustKeep))
    {
        return false;
    }
    root = std::move(draft);
    return true;
}

bool MoveToEdge(LayoutNode& root, AreaKey key, AreaKey target, SplitAxis axis, bool before,
                float extent, AreaKey mustKeep)
{
    if (key == target || axis == SplitAxis::None)
    {
        return false;
    }

    LayoutNode draft = root;
    int index = -1;
    LayoutNode* parent = FindParentImpl(draft, key, &index);
    if (parent == nullptr)
    {
        return false;
    }

    int probeIndex = -1;
    LayoutNode* targetParentProbe = FindParentImpl(draft, target, &probeIndex);
    if (targetParentProbe == nullptr)
    {
        return false;
    }
    // 同轴插入就是普通重排，交给 MoveBeside，避免两条路径出现分歧。
    if (targetParentProbe->axis == axis)
    {
        return MoveBeside(root, key, target, before, extent, mustKeep);
    }

    LayoutNode moving = parent->children[static_cast<size_t>(index)];
    parent->children.erase(parent->children.begin() + index);
    PruneImpl(draft);

    int targetIndex = -1;
    LayoutNode* targetParent = FindParentImpl(draft, target, &targetIndex);
    if (targetParent == nullptr)
    {
        return false;
    }

    // 目标槽位整体降级为一个新分割：新面板按拖过来时的尺寸占位，目标吃掉剩余空间。
    // 这里原先两边都清零=平分，用户看到的却是"放下去就胖了"——宽度是面板自己的属性，
    // 不该因为换了邻居而改变。
    LayoutNode targetNode = std::move(targetParent->children[static_cast<size_t>(targetIndex)]);
    LayoutNode split = MakeSplitNode(axis, AreaStyle::Container, kNoAreaKey, targetNode.fixed);
    split.weight = targetNode.weight;
    split.splitters = true;
    split.minExtent = 0.0f;
    targetNode.fixed = 0.0f;
    targetNode.weight = 1.0f;
    // 给不出实测尺寸就退回平分：尺寸是面板自己的属性，只有调用方知道它原来多宽。
    moving.fixed = std::max(extent, 0.0f);

    if (before)
    {
        split.children.push_back(std::move(moving));
        split.children.push_back(std::move(targetNode));
    }
    else
    {
        split.children.push_back(std::move(targetNode));
        split.children.push_back(std::move(moving));
    }
    targetParent->children[static_cast<size_t>(targetIndex)] = std::move(split);

    if (mustKeep != kNoAreaKey && !ContainsKey(draft, mustKeep))
    {
        return false;
    }
    root = std::move(draft);
    return true;
}

std::unique_ptr<Area> BuildArea(const LayoutNode& node, const AreaConfigurator& configure)
{
    if (!node.split)
    {
        // 标题由宿主在 configure 回调里设置，布局层不内置任何应用文字。
        auto leaf = Area::MakeLeaf(node.style, node.key, {}, node.fixed);
        leaf->SetMinExtent(node.minExtent);
        leaf->SetMaxExtent(node.maxExtent);
        if (configure)
        {
            configure(*leaf);
        }
        return leaf;
    }

    std::vector<std::unique_ptr<Area>> children;
    std::vector<float> weights;
    children.reserve(node.children.size());
    weights.reserve(node.children.size());
    for (const LayoutNode& child : node.children)
    {
        children.push_back(BuildArea(child, configure));
        weights.push_back(child.weight > 0.0f ? child.weight : 1.0f);
    }

    auto split = Area::MakeSplit(node.axis, std::move(children), std::move(weights), node.fixed,
                                 node.style, node.key);
    split->SetMinExtent(node.minExtent);
    split->SetMaxExtent(node.maxExtent);
    split->SetSplittersEnabled(node.splitters);
    if (configure)
    {
        configure(*split);
    }
    return split;
}

void StoreSizes(LayoutNode& node, const Area& area)
{
    node.fixed = area.FixedExtent();
    if (!node.split)
    {
        return;
    }
    const int count = area.ChildCount();
    if (count <= 0 || node.children.empty())
    {
        return;
    }

    std::vector<bool> used(node.children.size(), false);
    const bool aligned = static_cast<size_t>(count) == node.children.size();
    for (int i = 0; i < count; ++i)
    {
        const Area* childArea = area.ChildAt(i);
        if (childArea == nullptr)
        {
            continue;
        }
        size_t index = static_cast<size_t>(i);
        const bool mismatch = !aligned || index >= node.children.size() ||
                              used[index] || node.children[index].key != childArea->Key();
        if (mismatch)
        {
            index = node.children.size();
            for (size_t candidate = 0; candidate < node.children.size(); ++candidate)
            {
                if (!used[candidate] && node.children[candidate].key == childArea->Key())
                {
                    index = candidate;
                    break;
                }
            }
            if (index >= node.children.size())
            {
                continue;
            }
        }
        used[index] = true;
        node.children[index].weight = area.ChildWeight(i);
        StoreSizes(node.children[index], *childArea);
    }
}

} // namespace ui
