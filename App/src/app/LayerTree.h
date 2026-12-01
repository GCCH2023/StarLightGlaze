#pragma once

#include "app/Document.h"
#include "app/Layer.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace app
{

// 图层树的结构查询与重排计算。
//
// 这里只读图层表、只算新顺序，不碰历史、像素缓存、视图与面板：
// 宿主负责在被拒时保持原样，在成功时落位并记一步历史。
// 图层表按深度优先存储，子项紧跟父项连续排列，查询都依赖这条不变量。

using LayerList = Document::LayerList;

int IndexOfId(const LayerList& layers, uint32_t id);
// index 是否位于 groupId 这棵子树内（不含自身）。
bool IsInside(const LayerList& layers, int index, uint32_t groupId);
// 自身与所有祖先都可见；任一祖先隐藏即不可见。
bool EffectivelyVisible(const LayerList& layers, int index);
// 自身或任一祖先被锁定。
bool EffectivelyLocked(const LayerList& layers, int index);
int Depth(const LayerList& layers, int index);
// 参与显示的下标：祖先组都展开的条目，顺序即存储顺序。
std::vector<int> VisibleIndices(const LayerList& layers);
// 组的后代数量；非组或越界返回 0。
int DescendantCount(const LayerList& layers, int index);
int ToDisplay(const LayerList& layers, int layerIndex);
int FromDisplay(const LayerList& layers, int display);
// 显示槽位对应的存储下标：槽位越界时返回图层总数（追加到末尾）。
int IndexForDisplaySlot(const LayerList& layers, int slot);

// 一次拖动重排的计算结果。
struct LayerReorderResult
{
    // false：这次拖动不产生任何改动（参数非法、落点在自身区间、或组会拖进自己）。
    bool apply = false;
    // 顺序或父级是否真的变了；apply 为真但 changed 为假时只需落位、不记历史。
    bool changed = false;
    // 拖动块落位后的当前层下标；-1 表示维持原值。
    int activeLayer = -1;
    // 收敛后的显示槽位、目标父级与参与移动的块数，供宿主记日志。
    int slot = 0;
    uint32_t parent = 0;
    int blockCount = 0;
    LayerList layers;
};

// 把 dragLayers（为空时退回 pressedIndex 单行）整体搬到显示槽位 slot。
LayerReorderResult ReorderLayers(const LayerList& layers, const std::vector<int>& dragLayers,
                                 int pressedIndex, int slot);

// ---- 建组与合并 ----

// 建组前的前置检查：图层非空、未达上限、当前层是普通图层。
bool CanCreateGroup(const LayerList& layers, int activeIndex, int maxLayers);
// 在当前层上方插入空组并把当前层挂进去；组 id 与名称由宿主分配。
LayerList CreateGroup(const LayerList& layers, int activeIndex, uint32_t id,
                      const std::wstring& name);

// 向下合并的前置检查：上下相邻、同父级、均未锁定、都是普通图层。
bool CanMergeDown(const LayerList& layers, int activeIndex);
// 至少两个有效可见的普通图层才能合并可见。
bool CanMergeVisible(const LayerList& layers);
// 复制图层的前置检查：未达上限、当前层是普通图层。
bool CanDuplicate(const LayerList& layers, int activeIndex, int maxLayers);

// 复制一块位图到新的 BitmapLayer；尺寸不一致时按左上角裁切/留空。
std::shared_ptr<paint::BitmapLayer> ClonePixels(const paint::BitmapLayer* source, int width,
                                                int height);

// 复制结果：副本插入的下标（原层上方）。
struct LayerDuplicateResult
{
    bool apply = false;
    bool allocationFailed = false;
    int index = -1;
    LayerList layers;
};

// 复制当前层并插在其上方，沿用同级的父组；name 与 id 由宿主分配。
LayerDuplicateResult Duplicate(const LayerList& layers, int activeIndex, uint32_t id,
                               const std::wstring& name, int width, int height);

// 合并结果：新图层表与需宿主清理的资源。
struct LayerMergeResult
{
    // false：前置条件不满足或像素分配失败，图层表保持不变。
    bool apply = false;
    // 像素分配失败时为 true，宿主据此记错误日志。
    bool allocationFailed = false;
    // 落位后的当前层。
    int activeLayer = -1;
    // 参与合并的源图层数（日志用）。
    int mergedCount = 0;
    // 合并双方的 id（日志用；目标为承接像素的下层/新层）。
    uint32_t sourceId = 0;
    uint32_t targetId = 0;
    // 需要宿主丢弃纹理与缩略图的图层 id。
    std::vector<uint32_t> discardedIds;
    LayerList layers;
};

// 把当前层向下合并到同父级的下一普通图层：下层打底，上层按混合模式混合。
LayerMergeResult MergeDown(const LayerList& layers, int activeIndex, int width, int height);
// 用合并后的位图替换所有有效可见的普通图层；merged 由宿主按合成结果准备好。
LayerMergeResult MergeVisible(const LayerList& layers,
                              std::shared_ptr<paint::BitmapLayer> merged, uint32_t id,
                              const std::wstring& name);
// 用合成后的位图替换全部图层，只留一条新图层。
LayerMergeResult Flatten(const LayerList& layers, std::shared_ptr<paint::BitmapLayer> merged,
                         uint32_t id, const std::wstring& name);

// ---- 选择与剪贴板 ----

// index 的任一祖先是否被选中（用于整棵子树随组走）。
bool HasSelectedAncestor(const LayerList& layers, int index,
                         const std::function<bool(int)>& isSelected);
// 拖动块：未选中时只有按下行；选中时取"被选中且祖先未被选中"的顶层块。
std::vector<int> DragBlocks(const LayerList& layers, int pressedIndex,
                            const std::function<bool(int)>& isSelected);

// 图层剪贴板：只存一份深拷贝，跨文档粘贴时按左上角对齐裁切。
struct LayerClipboard
{
    bool valid = false;
    std::wstring name;
    paint::BlendMode blend = paint::BlendMode::Normal;
    float opacity = 1.0f;
    bool visible = true;
    bool locked = false;
    int width = 0;
    int height = 0;
    std::vector<uint8_t> pixels;
    // 矢量层连同形状一起复制，粘贴后仍可继续编辑。
    LayerKind kind = LayerKind::Raster;
    std::vector<VectorShape> shapes;
};

// 把一条图层深拷贝进剪贴板；像素按原尺寸保存。
LayerClipboard CaptureClipboard(const LayerItem& layer);

// 粘贴结果：新图层表与插入位置。
struct LayerPasteResult
{
    bool apply = false;
    bool allocationFailed = false;
    int index = -1;
    uint32_t parent = 0;
    LayerList layers;
};

// 在 activeIndex 处插入剪贴板内容；目标是组时展开并放进组内。
LayerPasteResult Paste(const LayerList& layers, const LayerClipboard& clipboard, int activeIndex,
                       uint32_t id, int width, int height);

} // namespace app
