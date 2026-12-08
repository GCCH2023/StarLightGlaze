#include "app/LayerTree.h"

#include <algorithm>
#include <cstring>
#include <utility>

namespace app
{

int IndexOfId(const LayerList& layers, uint32_t id)
{
    // 0 号 id 约定表示"根"，不指向任何图层。
    if (id == 0)
    {
        return -1;
    }
    for (size_t index = 0; index < layers.size(); ++index)
    {
        if (layers[index].id == id)
        {
            return static_cast<int>(index);
        }
    }
    return -1;
}

bool IsInside(const LayerList& layers, int index, uint32_t groupId)
{
    const int count = static_cast<int>(layers.size());
    if (index < 0 || index >= count || groupId == 0)
    {
        return false;
    }

    uint32_t parent = layers[static_cast<size_t>(index)].parent;
    int guard = 0;
    while (parent != 0 && guard++ <= count)
    {
        if (parent == groupId)
        {
            return true;
        }
        const int parentIndex = IndexOfId(layers, parent);
        if (parentIndex < 0)
        {
            break;
        }
        parent = layers[static_cast<size_t>(parentIndex)].parent;
    }
    return false;
}

bool EffectivelyVisible(const LayerList& layers, int index)
{
    const int count = static_cast<int>(layers.size());
    if (index < 0 || index >= count)
    {
        return false;
    }

    uint32_t cursor = layers[static_cast<size_t>(index)].id;
    int guard = 0;
    while (cursor != 0 && guard++ <= count)
    {
        const int cursorIndex = IndexOfId(layers, cursor);
        if (cursorIndex < 0)
        {
            break;
        }
        const LayerItem& layer = layers[static_cast<size_t>(cursorIndex)];
        if (!layer.visible)
        {
            return false;
        }
        cursor = layer.parent;
    }
    return true;
}

bool EffectivelyLocked(const LayerList& layers, int index)
{
    const int count = static_cast<int>(layers.size());
    if (index < 0 || index >= count)
    {
        return false;
    }

    uint32_t cursor = layers[static_cast<size_t>(index)].id;
    int guard = 0;
    while (cursor != 0 && guard++ <= count)
    {
        const int cursorIndex = IndexOfId(layers, cursor);
        if (cursorIndex < 0)
        {
            break;
        }
        const LayerItem& layer = layers[static_cast<size_t>(cursorIndex)];
        if (layer.locked)
        {
            return true;
        }
        cursor = layer.parent;
    }
    return false;
}

int Depth(const LayerList& layers, int index)
{
    const int count = static_cast<int>(layers.size());
    if (index < 0 || index >= count)
    {
        return 0;
    }

    int depth = 0;
    uint32_t parent = layers[static_cast<size_t>(index)].parent;
    int guard = 0;
    while (parent != 0 && guard++ <= count)
    {
        const int parentIndex = IndexOfId(layers, parent);
        if (parentIndex < 0)
        {
            break;
        }
        ++depth;
        parent = layers[static_cast<size_t>(parentIndex)].parent;
    }
    return depth;
}

std::vector<int> VisibleIndices(const LayerList& layers)
{
    std::vector<int> visible;
    const int count = static_cast<int>(layers.size());
    visible.reserve(layers.size());
    for (int index = 0; index < count; ++index)
    {
        // 祖先里有折叠的组，整棵子树都不参与显示。
        bool hidden = false;
        uint32_t parent = layers[static_cast<size_t>(index)].parent;
        int guard = 0;
        while (parent != 0 && guard++ <= count)
        {
            const int parentIndex = IndexOfId(layers, parent);
            if (parentIndex < 0)
            {
                break;
            }
            const LayerItem& owner = layers[static_cast<size_t>(parentIndex)];
            if (owner.group && !owner.expanded)
            {
                hidden = true;
                break;
            }
            parent = owner.parent;
        }
        if (!hidden)
        {
            visible.push_back(index);
        }
    }
    return visible;
}

int DescendantCount(const LayerList& layers, int index)
{
    const int count = static_cast<int>(layers.size());
    if (index < 0 || index >= count || !layers[static_cast<size_t>(index)].group)
    {
        return 0;
    }

    // 存储是深度优先，子树必然紧跟其后连续排列，遇到第一个非后代就可以停。
    const uint32_t id = layers[static_cast<size_t>(index)].id;
    int descendants = 0;
    for (int next = index + 1; next < count; ++next)
    {
        if (!IsInside(layers, next, id))
        {
            break;
        }
        ++descendants;
    }
    return descendants;
}

int ToDisplay(const LayerList& layers, int layerIndex)
{
    const std::vector<int> visible = VisibleIndices(layers);
    for (size_t pos = 0; pos < visible.size(); ++pos)
    {
        if (visible[pos] == layerIndex)
        {
            return static_cast<int>(pos);
        }
    }
    return -1;
}

int FromDisplay(const LayerList& layers, int display)
{
    const std::vector<int> visible = VisibleIndices(layers);
    if (display < 0 || display >= static_cast<int>(visible.size()))
    {
        return -1;
    }
    return visible[static_cast<size_t>(display)];
}

int IndexForDisplaySlot(const LayerList& layers, int slot)
{
    const std::vector<int> visible = VisibleIndices(layers);
    if (slot < 0)
    {
        return 0;
    }
    if (slot >= static_cast<int>(visible.size()))
    {
        return static_cast<int>(layers.size());
    }
    return visible[static_cast<size_t>(slot)];
}

LayerReorderResult ReorderLayers(const LayerList& layers, const std::vector<int>& dragLayers,
                                 int pressedIndex, int slotIn)
{
    LayerReorderResult result;
    const int count = static_cast<int>(layers.size());
    if (pressedIndex < 0 || pressedIndex >= count || slotIn < 0)
    {
        return result;
    }

    // 拖动集合按存储顺序排列；单行拖动时退回按下那一行。
    std::vector<int> blocks;
    for (int index : dragLayers)
    {
        if (index >= 0 && index < count)
        {
            blocks.push_back(index);
        }
    }
    if (blocks.empty())
    {
        blocks.push_back(pressedIndex);
    }
    std::sort(blocks.begin(), blocks.end());
    blocks.erase(std::unique(blocks.begin(), blocks.end()), blocks.end());
    // 块之间不能嵌套：被别的块子树覆盖的条目随祖先走，重复搬会复制出两份。
    std::vector<int> topBlocks;
    for (int block : blocks)
    {
        bool covered = false;
        for (int top : topBlocks)
        {
            if (block < top + 1 + DescendantCount(layers, top))
            {
                covered = true;
                break;
            }
        }
        if (!covered)
        {
            topBlocks.push_back(block);
        }
    }
    blocks = std::move(topBlocks);

    std::vector<char> removed(static_cast<size_t>(count), 0);
    int removedCount = 0;
    for (int block : blocks)
    {
        const int size = 1 + DescendantCount(layers, block);
        for (int offset = 0; offset < size; ++offset)
        {
            removed[static_cast<size_t>(block + offset)] = 1;
        }
        removedCount += size;
    }

    const std::vector<int> visible = VisibleIndices(layers);
    const int slot = std::clamp(slotIn, 0, static_cast<int>(visible.size()));

    // 落点落在拖动内容自己的显示区间里（含组折叠后的单行）时顺序不会变，
    // 直接当无操作处理，避免误把子项拖出组。
    int minStart = count;
    int maxEnd = -1;
    for (int block : blocks)
    {
        const int start = ToDisplay(layers, block);
        if (start < 0)
        {
            continue;
        }
        const int size = 1 + DescendantCount(layers, block);
        int rows = 0;
        for (int row : visible)
        {
            if (row >= block && row < block + size)
            {
                ++rows;
            }
        }
        minStart = std::min(minStart, start);
        maxEnd = std::max(maxEnd, start + rows);
    }
    if (maxEnd < 0 || (slot >= minStart && slot <= maxEnd))
    {
        return result;
    }

    // 插入锚点：槽位之后第一条没被拖走的可见行；没有就追加到末尾。
    int anchor = count;
    for (int display = slot; display < static_cast<int>(visible.size()); ++display)
    {
        const int index = visible[static_cast<size_t>(display)];
        if (!removed[static_cast<size_t>(index)])
        {
            anchor = index;
            break;
        }
    }

    // 目标父级 = 锚点行的父级；追加到末尾则回到根层。
    // 这样"丢在组的第一个子项前"就是进组，"丢在组子树之后"就是出组。
    uint32_t parent = 0;
    if (anchor < count)
    {
        parent = layers[static_cast<size_t>(anchor)].parent;
    }
    for (int block : blocks)
    {
        if (!layers[static_cast<size_t>(block)].group)
        {
            continue;
        }
        // 组不能拖进自己或自己的子树，否则 parent 链会成环。
        const uint32_t id = layers[static_cast<size_t>(block)].id;
        const int parentIndex = IndexOfId(layers, parent);
        if (parent == id || (parentIndex >= 0 && IsInside(layers, parentIndex, id)))
        {
            return result;
        }
    }

    std::vector<uint32_t> oldIds(static_cast<size_t>(count));
    std::vector<uint32_t> oldParents(static_cast<size_t>(count));
    for (int index = 0; index < count; ++index)
    {
        oldIds[static_cast<size_t>(index)] = layers[static_cast<size_t>(index)].id;
        oldParents[static_cast<size_t>(index)] = layers[static_cast<size_t>(index)].parent;
    }

    // 先把所有块（含子树）整体摘出来，再在剩下的行里定位插入点。
    std::vector<std::vector<LayerItem>> blockItems;
    blockItems.reserve(blocks.size());
    for (int block : blocks)
    {
        const int size = 1 + DescendantCount(layers, block);
        std::vector<LayerItem> items;
        items.reserve(static_cast<size_t>(size));
        for (int offset = 0; offset < size; ++offset)
        {
            items.push_back(layers[static_cast<size_t>(block + offset)]);
        }
        blockItems.push_back(std::move(items));
    }

    std::vector<LayerItem> kept;
    kept.reserve(static_cast<size_t>(count - removedCount));
    for (int index = 0; index < count; ++index)
    {
        if (!removed[static_cast<size_t>(index)])
        {
            kept.push_back(layers[static_cast<size_t>(index)]);
        }
    }

    size_t insertAt = kept.size();
    if (anchor < count)
    {
        insertAt = 0;
        for (int index = 0; index < anchor; ++index)
        {
            if (!removed[static_cast<size_t>(index)])
            {
                ++insertAt;
            }
        }
    }

    std::vector<LayerItem> next;
    next.reserve(static_cast<size_t>(count));
    for (size_t index = 0; index < insertAt; ++index)
    {
        next.push_back(std::move(kept[index]));
    }
    int activeAfter = -1;
    for (size_t block = 0; block < blocks.size(); ++block)
    {
        blockItems[block].front().parent = parent;
        if (blocks[block] == pressedIndex)
        {
            activeAfter = static_cast<int>(next.size());
        }
        for (LayerItem& item : blockItems[block])
        {
            next.push_back(std::move(item));
        }
    }
    for (size_t index = insertAt; index < kept.size(); ++index)
    {
        next.push_back(std::move(kept[index]));
    }

    bool changed = next.size() != oldIds.size();
    for (size_t index = 0; !changed && index < next.size(); ++index)
    {
        changed = next[index].id != oldIds[index] || next[index].parent != oldParents[index];
    }

    result.apply = true;
    result.changed = changed;
    result.activeLayer = activeAfter;
    result.slot = slot;
    result.parent = parent;
    result.blockCount = static_cast<int>(blocks.size());
    result.layers = std::move(next);
    return result;
}

bool CanCreateGroup(const LayerList& layers, int activeIndex, int maxLayers)
{
    const int count = static_cast<int>(layers.size());
    if (count == 0 || count >= maxLayers || activeIndex < 0 || activeIndex >= count)
    {
        return false;
    }
    return !layers[static_cast<size_t>(activeIndex)].group;
}

LayerList CreateGroup(const LayerList& layers, int activeIndex, uint32_t id,
                      const std::wstring& name)
{
    LayerList next = layers;
    const int index = std::clamp(activeIndex, 0, static_cast<int>(next.size()) - 1);
    LayerItem group;
    group.id = id;
    group.name = name;
    group.group = true;
    group.parent = next[static_cast<size_t>(index)].parent;

    // 组插在当前图层上方，当前图层挂进新组，焦点落在新组上。
    next.insert(next.begin() + index, std::move(group));
    next[static_cast<size_t>(index) + 1].parent = id;
    return next;
}

bool CanMergeDown(const LayerList& layers, int activeIndex)
{
    const int count = static_cast<int>(layers.size());
    if (count < 2 || activeIndex < 0 || activeIndex >= count)
    {
        return false;
    }
    const int index = activeIndex;
    const LayerItem& upper = layers[static_cast<size_t>(index)];
    if (upper.group)
    {
        return false;
    }
    const int lowerIndex = index + 1;
    if (lowerIndex >= count)
    {
        return false;
    }
    const LayerItem& lower = layers[static_cast<size_t>(lowerIndex)];
    // 不能跨组合并：紧邻的下一条必须是同一父级里的普通图层。
    if (lower.group || lower.parent != upper.parent)
    {
        return false;
    }
    // 剪贴层的结果取决于基底 alpha。合并只是把两层像素叠成一张，
    // 合并后无法再表达这层依赖，画面会跳变，所以先要求释放剪贴再合并。
    if (upper.clipBase != 0 || lower.clipBase != 0)
    {
        return false;
    }
    return !EffectivelyLocked(layers, index) && !EffectivelyLocked(layers, lowerIndex);
}

bool CanMergeVisible(const LayerList& layers)
{
    int visible = 0;
    for (int index = 0; index < static_cast<int>(layers.size()); ++index)
    {
        if (!layers[static_cast<size_t>(index)].group && EffectivelyVisible(layers, index))
        {
            ++visible;
        }
    }
    return visible >= 2;
}

LayerMergeResult MergeDown(const LayerList& layers, int activeIndex, int width, int height)
{
    LayerMergeResult result;
    if (!CanMergeDown(layers, activeIndex))
    {
        return result;
    }
    const int index = activeIndex;
    const int lowerIndex = index + 1;
    const LayerItem& upper = layers[static_cast<size_t>(index)];
    const LayerItem& lower = layers[static_cast<size_t>(lowerIndex)];

    // 合成到一块新位图，再整块换给下层：撤销快照保存的是"条目指向哪块像素"，
    // 原地改写会让旧快照与新内容共享同一个对象，撤不回去。
    auto merged = std::make_shared<paint::BitmapLayer>();
    if (!merged->Reset(width, height))
    {
        result.allocationFailed = true;
        return result;
    }
    if (lower.pixels != nullptr)
    {
        const int copyWidth = std::min(lower.pixels->Width(), width);
        const int copyHeight = std::min(lower.pixels->Height(), height);
        for (int y = 0; y < copyHeight; ++y)
        {
            std::memcpy(merged->WritablePixels() + static_cast<size_t>(y) * merged->RowPitch(),
                        lower.pixels->Pixels() + static_cast<size_t>(y) * lower.pixels->RowPitch(),
                        static_cast<size_t>(copyWidth) * 4);
        }
    }
    if (upper.pixels != nullptr)
    {
        const int blendWidth = std::min(upper.pixels->Width(), width);
        const int blendHeight = std::min(upper.pixels->Height(), height);
        for (int y = 0; y < blendHeight; ++y)
        {
            paint::BlendRow(merged->WritablePixels() + static_cast<size_t>(y) * merged->RowPitch(),
                            upper.pixels->Pixels() +
                                static_cast<size_t>(y) * upper.pixels->RowPitch(),
                            static_cast<size_t>(blendWidth), upper.blend, upper.opacity);
        }
    }
    merged->MarkDirtyArea(0, 0, width, height);

    LayerItem mergedLayer = lower;
    mergedLayer.pixels = std::move(merged);
    // 合并后的像素不再对应下层的排版参数与形状，文字/矢量层从此固定成像素。
    mergedLayer.text.reset();
    mergedLayer.shapes.clear();
    mergedLayer.kind = LayerKind::Raster;

    result.layers = layers;
    result.layers[static_cast<size_t>(lowerIndex)] = std::move(mergedLayer);
    result.layers.erase(result.layers.begin() + index);
    result.discardedIds = { upper.id, lower.id };
    result.sourceId = upper.id;
    result.targetId = lower.id;
    result.mergedCount = 2;
    result.activeLayer = index;
    result.apply = true;
    return result;
}

LayerMergeResult MergeVisible(const LayerList& layers,
                              std::shared_ptr<paint::BitmapLayer> merged, uint32_t id,
                              const std::wstring& name)
{
    LayerMergeResult result;
    if (!CanMergeVisible(layers) || merged == nullptr)
    {
        return result;
    }

    const int count = static_cast<int>(layers.size());
    std::vector<int> mergedIndices;
    std::vector<char> remove(static_cast<size_t>(count), 0);
    for (int index = 0; index < count; ++index)
    {
        const LayerItem& layer = layers[static_cast<size_t>(index)];
        if (layer.group || !EffectivelyVisible(layers, index))
        {
            continue;
        }
        mergedIndices.push_back(index);
        remove[static_cast<size_t>(index)] = 1;
    }

    const int anchorIndex = mergedIndices.front();
    const uint32_t parent = layers[static_cast<size_t>(anchorIndex)].parent;

    LayerList kept;
    kept.reserve(layers.size());
    int insertAt = 0;
    for (int index = 0; index < count; ++index)
    {
        const LayerItem& layer = layers[static_cast<size_t>(index)];
        if (remove[static_cast<size_t>(index)])
        {
            result.discardedIds.push_back(layer.id);
            continue;
        }
        if (index < anchorIndex)
        {
            ++insertAt;
        }
        kept.push_back(layer);
    }

    LayerItem item;
    item.id = id;
    item.name = name;
    item.parent = parent;
    item.pixels = std::move(merged);
    kept.insert(kept.begin() + insertAt, std::move(item));

    result.layers = std::move(kept);
    result.mergedCount = static_cast<int>(mergedIndices.size());
    result.targetId = id;
    result.activeLayer = insertAt;
    result.apply = true;
    return result;
}

bool CanDuplicate(const LayerList& layers, int activeIndex, int maxLayers)
{
    const int count = static_cast<int>(layers.size());
    if (count == 0 || count >= maxLayers || activeIndex < 0 || activeIndex >= count)
    {
        return false;
    }
    return !layers[static_cast<size_t>(activeIndex)].group;
}

std::shared_ptr<paint::BitmapLayer> ClonePixels(const paint::BitmapLayer* source, int width,
                                                int height)
{
    if (source == nullptr || width <= 0 || height <= 0)
    {
        return nullptr;
    }
    auto copy = std::make_shared<paint::BitmapLayer>();
    if (!copy->Reset(width, height))
    {
        return nullptr;
    }
    const int copyWidth = std::min(source->Width(), width);
    const int copyHeight = std::min(source->Height(), height);
    if (copyWidth <= 0 || copyHeight <= 0)
    {
        return copy;
    }
    for (int y = 0; y < copyHeight; ++y)
    {
        std::memcpy(copy->WritablePixels() + static_cast<size_t>(y) * copy->RowPitch(),
                    source->Pixels() + static_cast<size_t>(y) * source->RowPitch(),
                    static_cast<size_t>(copyWidth) * 4);
    }
    copy->MarkDirtyArea(0, 0, copyWidth, copyHeight);
    return copy;
}

LayerDuplicateResult Duplicate(const LayerList& layers, int activeIndex, uint32_t id,
                               const std::wstring& name, int width, int height)
{
    LayerDuplicateResult result;
    const int count = static_cast<int>(layers.size());
    if (activeIndex < 0 || activeIndex >= count ||
        layers[static_cast<size_t>(activeIndex)].group)
    {
        return result;
    }

    const LayerItem& source = layers[static_cast<size_t>(activeIndex)];
    std::shared_ptr<paint::BitmapLayer> copyPixels;
    if (source.pixels != nullptr)
    {
        copyPixels = ClonePixels(source.pixels.get(), width, height);
        if (copyPixels == nullptr)
        {
            result.allocationFailed = true;
            return result;
        }
    }

    LayerItem copy = source;
    copy.id = id;
    copy.name = name;
    copy.pixels = std::move(copyPixels);
    // 副本放在原层上方（列表下标更小），并沿用同级的父组。
    result.layers = layers;
    result.layers.insert(result.layers.begin() + activeIndex, std::move(copy));
    result.index = activeIndex;
    result.apply = true;
    return result;
}

LayerMergeResult Flatten(const LayerList& layers, std::shared_ptr<paint::BitmapLayer> merged,
                         uint32_t id, const std::wstring& name)
{
    LayerMergeResult result;
    if (layers.empty() || merged == nullptr)
    {
        return result;
    }

    result.discardedIds.reserve(layers.size());
    for (const LayerItem& layer : layers)
    {
        result.discardedIds.push_back(layer.id);
    }

    LayerItem item;
    item.id = id;
    item.name = name;
    item.pixels = std::move(merged);
    result.layers.push_back(std::move(item));
    result.mergedCount = static_cast<int>(layers.size());
    result.targetId = id;
    result.activeLayer = 0;
    result.apply = true;
    return result;
}

bool HasSelectedAncestor(const LayerList& layers, int index,
                         const std::function<bool(int)>& isSelected)
{
    const int count = static_cast<int>(layers.size());
    if (index < 0 || index >= count)
    {
        return false;
    }

    uint32_t parent = layers[static_cast<size_t>(index)].parent;
    int guard = 0;
    while (parent != 0 && guard++ <= count)
    {
        const int parentIndex = IndexOfId(layers, parent);
        if (parentIndex < 0)
        {
            break;
        }
        if (isSelected(parentIndex))
        {
            return true;
        }
        parent = layers[static_cast<size_t>(parentIndex)].parent;
    }
    return false;
}

std::vector<int> DragBlocks(const LayerList& layers, int pressedIndex,
                            const std::function<bool(int)>& isSelected)
{
    const int count = static_cast<int>(layers.size());
    if (pressedIndex < 0 || pressedIndex >= count)
    {
        return {};
    }
    if (!isSelected(pressedIndex))
    {
        return { pressedIndex };
    }

    // 整棵子树随组走，子项不再单独成块；顺序沿用存储顺序。
    std::vector<int> blocks;
    for (int index = 0; index < count; ++index)
    {
        if (isSelected(index) && !HasSelectedAncestor(layers, index, isSelected))
        {
            blocks.push_back(index);
        }
    }
    return blocks.empty() ? std::vector<int>{ pressedIndex } : blocks;
}

LayerClipboard CaptureClipboard(const LayerItem& layer)
{
    LayerClipboard clipboard;
    clipboard.valid = true;
    clipboard.name = layer.name;
    clipboard.blend = layer.blend;
    clipboard.opacity = layer.opacity;
    clipboard.visible = layer.visible;
    clipboard.locked = layer.locked;
    clipboard.kind = layer.kind;
    clipboard.shapes = layer.shapes;
    if (layer.pixels != nullptr)
    {
        clipboard.width = layer.pixels->Width();
        clipboard.height = layer.pixels->Height();
        const size_t bytes =
            static_cast<size_t>(clipboard.width) * static_cast<size_t>(clipboard.height) * 4;
        if (bytes > 0)
        {
            clipboard.pixels.assign(layer.pixels->Pixels(), layer.pixels->Pixels() + bytes);
        }
    }
    return clipboard;
}

LayerPasteResult Paste(const LayerList& layers, const LayerClipboard& clipboard, int activeIndex,
                       uint32_t id, int width, int height)
{
    LayerPasteResult result;
    const int count = static_cast<int>(layers.size());
    int index = std::clamp(activeIndex, 0, count);
    result.layers = layers;
    uint32_t parent = 0;
    if (index < count)
    {
        LayerItem& active = result.layers[static_cast<size_t>(index)];
        if (active.group)
        {
            parent = active.id;
            active.expanded = true;
            ++index;
        }
        else
        {
            parent = active.parent;
        }
    }

    LayerItem layer;
    layer.id = id;
    layer.name = clipboard.name.empty() ? L"图层" : clipboard.name;
    layer.parent = parent;
    layer.visible = clipboard.visible;
    layer.locked = clipboard.locked;
    layer.blend = clipboard.blend;
    layer.opacity = clipboard.opacity;
    layer.kind = clipboard.kind;
    layer.shapes = clipboard.shapes;
    if (!clipboard.pixels.empty())
    {
        auto copy = std::make_shared<paint::BitmapLayer>();
        if (!copy->Reset(width, height))
        {
            result.allocationFailed = true;
            return result;
        }
        const int copyWidth = std::min(clipboard.width, width);
        const int copyHeight = std::min(clipboard.height, height);
        if (copyWidth > 0 && copyHeight > 0)
        {
            for (int y = 0; y < copyHeight; ++y)
            {
                std::memcpy(copy->WritablePixels() + static_cast<size_t>(y) * copy->RowPitch(),
                            clipboard.pixels.data() +
                                static_cast<size_t>(y) * clipboard.width * 4,
                            static_cast<size_t>(copyWidth) * 4);
            }
            copy->MarkDirtyArea(0, 0, copyWidth, copyHeight);
        }
        layer.pixels = std::move(copy);
    }

    result.layers.insert(result.layers.begin() + index, std::move(layer));
    result.index = index;
    result.parent = parent;
    result.apply = true;
    return result;
}

} // namespace app
