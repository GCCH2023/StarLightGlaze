#include "app/Application.h"

#include "app/ApplicationInternal.h"

#include "app/FilePicker.h"
#include "app/LayerTree.h"
#include "ui/ListPanel.h"
#include "ui/PropertiesPanel.h"
#include "app/StatusBarPanel.h"
#include "ui/IconListPanel.h"
#include "core/Config.h"
#include "core/Log.h"
#include "core/Text.h"
#include "ui/Control.h"
#include "ui/ExtentAllocator.h"
#include "ui/LayoutMetrics.h"
#include "ui/ListView.h"
#include "ui/SectionStack.h"
#include "ui/TabBar.h"
#include "ui/TextEdit.h"
#include "ui/ValueScale.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <filesystem>
#include <initializer_list>
#include <iterator>
#include <new>
#include <vector>

namespace app
{

bool Application::AddLayer()
{
    if (m_document.Layers().size() >= static_cast<size_t>(app::kMaxLayerCount))
    {
        return false;
    }

    int index = std::clamp(m_document.ActiveLayer(), 0,
                           static_cast<int>(m_document.Layers().size()));
    uint32_t parent = 0;
    if (index < static_cast<int>(m_document.Layers().size()))
    {
        const app::LayerItem& active = m_document.Layers()[static_cast<size_t>(index)];
        if (active.group)
        {
            // 选中的是组：新图层放进组里，紧跟在组标题下方。
            parent = active.id;
            m_document.Layers()[static_cast<size_t>(index)].expanded = true;
            ++index;
        }
        else
        {
            parent = active.parent;
        }
    }

    const uint32_t number = m_document.TakeNextLayerNumber();
    app::LayerItem layer;
    layer.id = number;
    layer.name = std::format(L"图层 {}", number);
    layer.parent = parent;
    // 新图层先不拿像素：空层不占内存，落笔时 EnsureActiveLayerPixels 才分配。
    m_document.Layers().insert(m_document.Layers().begin() + index, std::move(layer));
    m_document.SetActiveLayer(index);
    RecordHistory(L"新建图层");
    BuildLayout();
    Invalidate();
    return true;
}

bool Application::AddVectorLayer()
{
    if (m_document.Layers().size() >= static_cast<size_t>(app::kMaxLayerCount))
    {
        return false;
    }

    int index = std::clamp(m_document.ActiveLayer(), 0,
                           static_cast<int>(m_document.Layers().size()));
    uint32_t parent = 0;
    if (index < static_cast<int>(m_document.Layers().size()))
    {
        const app::LayerItem& active = m_document.Layers()[static_cast<size_t>(index)];
        if (active.group)
        {
            parent = active.id;
            m_document.Layers()[static_cast<size_t>(index)].expanded = true;
            ++index;
        }
        else
        {
            parent = active.parent;
        }
    }

    const uint32_t number = m_document.TakeNextLayerNumber();
    app::LayerItem layer;
    layer.id = number;
    layer.name = std::format(L"矢量 {}", number);
    layer.parent = parent;
    // 与普通图层一样按需分配像素，第一条形状落笔时才建缓存。
    layer.kind = app::LayerKind::Vector;
    m_document.Layers().insert(m_document.Layers().begin() + index, std::move(layer));
    m_document.SetActiveLayer(index);
    RecordHistory(L"新建矢量图层");
    BuildLayout();
    Invalidate();
    return true;
}

bool Application::RemoveActiveLayer()
{
    const int count = static_cast<int>(m_document.Layers().size());
    if (count <= 1)
    {
        return false;
    }

    // 选中集合里可能既有组又有它的子项：按"整棵子树"展开成待删下标，
    // 重叠部分自然合并，不会出现同一层删两次。
    const auto markSubtree = [this](int index, std::vector<bool>& remove) {
        const int last = index + LayerDescendantCount(index);
        for (int pos = index; pos <= last; ++pos)
        {
            remove[static_cast<size_t>(pos)] = true;
        }
    };

    std::vector<bool> remove(static_cast<size_t>(count), false);
    for (uint32_t id : m_state.layerSelection.Ids())
    {
        const int index = LayerIndexOfId(id);
        if (index >= 0)
        {
            markSubtree(index, remove);
        }
    }
    int firstRemoved = -1;
    for (int pos = 0; pos < count; ++pos)
    {
        if (remove[static_cast<size_t>(pos)])
        {
            firstRemoved = pos;
            break;
        }
    }
    if (firstRemoved < 0)
    {
        // 选中集合为空时退回当前图层。
        firstRemoved = std::clamp(m_document.ActiveLayer(), 0, count - 1);
        markSubtree(firstRemoved, remove);
    }

    // 至少要留一个非组图层，删完就没有画布可画了。
    int remaining = 0;
    for (int pos = 0; pos < count; ++pos)
    {
        if (!remove[static_cast<size_t>(pos)] &&
            !m_document.Layers()[static_cast<size_t>(pos)].group)
        {
            ++remaining;
        }
    }
    if (remaining <= 0)
    {
        return false;
    }

    std::vector<app::LayerItem> kept;
    kept.reserve(static_cast<size_t>(count));
    int newActive = -1;
    for (int pos = 0; pos < count; ++pos)
    {
        if (remove[static_cast<size_t>(pos)])
        {
            continue;
        }
        // 删除位置后面的第一个保留行接替当前项。
        if (newActive < 0 && pos > firstRemoved)
        {
            newActive = static_cast<int>(kept.size());
        }
        kept.push_back(std::move(m_document.Layers()[static_cast<size_t>(pos)]));
    }
    if (newActive < 0)
    {
        newActive = static_cast<int>(kept.size()) - 1;
    }

    // 被删掉的层纹理立刻回收，不必等绘制时再清扫。
    for (int pos = 0; pos < count; ++pos)
    {
        if (remove[static_cast<size_t>(pos)])
        {
            DiscardLayerTexture(m_document.Layers()[static_cast<size_t>(pos)].id);
        }
    }

    m_document.Layers() = std::move(kept);
    // 删掉的层可能正被当作剪贴基底，关系一并断开。
    PruneClipLinks();
    m_document.SetActiveLayer(std::clamp(newActive, 0, static_cast<int>(m_document.Layers().size()) - 1));
    m_state.layerSelection.Clear();
    m_uiHost.Widgets().SetFocused(LayerWidget(m_document.ActiveLayer()));
    RecordHistory(L"删除图层");
    BuildLayout();
    Invalidate();
    return true;
}

bool Application::CanClearActiveLayer() const
{
    if (m_processingTask || DocumentEditInProgress() || m_document.Layers().empty())
    {
        return false;
    }
    const int index = std::clamp(m_document.ActiveLayer(), 0,
                                 static_cast<int>(m_document.Layers().size()) - 1);
    const app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(index)];
    if (layer.group || LayerEffectivelyLocked(index))
    {
        return false;
    }
    // 没有内容可清时菜单项直接置灰，避免点下一条什么都不发生的历史记录。
    return (layer.pixels != nullptr && layer.pixels->Width() > 0 &&
            layer.pixels->Height() > 0) ||
           layer.text != nullptr || !layer.shapes.empty();
}

bool Application::ClearActiveLayer()
{
    if (!CanClearActiveLayer())
    {
        return false;
    }
    // 正在编辑的文字先落定，随后整层内容一起清掉。
    if (m_appUi.textEditLayer >= 0)
    {
        CommitTextEdit();
    }
    const int index = std::clamp(m_document.ActiveLayer(), 0,
                                 static_cast<int>(m_document.Layers().size()) - 1);
    app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(index)];

    std::vector<PixelPatch> patches;
    paint::BitmapLayer* pixels = layer.pixels.get();
    if (pixels != nullptr && pixels->Width() > 0 && pixels->Height() > 0 &&
        pixels->Pixels() != nullptr)
    {
        // 像素内容由补丁负责：结构快照共享同一块像素，存不下"清空前的样子"。
        PixelPatch patch;
        patch.layerId = layer.id;
        patch.left = 0;
        patch.top = 0;
        patch.right = pixels->Width();
        patch.bottom = pixels->Height();
        const std::size_t bytes = static_cast<std::size_t>(patch.right) *
                                  static_cast<std::size_t>(patch.bottom) * 4u;
        try
        {
            patch.before.assign(pixels->Pixels(), pixels->Pixels() + bytes);
            patch.after.assign(bytes, 0);
        }
        catch (const std::bad_alloc&)
        {
            SLG_LOG_WARN("layer clear rejected: undo buffer allocation failed");
            return false;
        }
        pixels->Clear();
        patches.push_back(std::move(patch));
    }
    // 文字与矢量对象属于结构数据，随 EditorSnapshot 一起撤销。
    layer.text.reset();
    layer.shapes.clear();
    RecordHistory(std::move(patches), L"清空图层");
    Invalidate();
    SLG_LOG_INFO("layer cleared: {}", layer.id);
    return true;
}

bool Application::CreateLayerGroup()
{
    if (m_document.Layers().empty())
    {
        return false;
    }
    const int index = std::clamp(m_document.ActiveLayer(), 0,
                                 static_cast<int>(m_document.Layers().size()) - 1);
    if (!app::CanCreateGroup(m_document.Layers(), index, app::kMaxLayerCount))
    {
        return false;
    }

    const uint32_t number = m_document.TakeNextLayerNumber();
    m_document.Layers() =
        app::CreateGroup(m_document.Layers(), index, number, std::format(L"组 {}", number));
    m_document.SetActiveLayer(index);
    RecordHistory(L"新建组");
    BuildLayout();
    Invalidate();
    return true;
}

bool Application::DuplicateLayer()
{
    const int active =
        m_document.Layers().empty()
            ? -1
            : std::clamp(m_document.ActiveLayer(), 0,
                         static_cast<int>(m_document.Layers().size()) - 1);
    if (!app::CanDuplicate(m_document.Layers(), active, app::kMaxLayerCount))
    {
        return false;
    }

    const uint32_t number = m_document.TakeNextLayerNumber();
    app::LayerDuplicateResult result =
        app::Duplicate(m_document.Layers(), active, number,
                       std::wstring(m_document.Layers()[static_cast<size_t>(active)].name) +
                           L" 副本",
                       m_document.Width(), m_document.Height());
    if (!result.apply)
    {
        return false;
    }

    m_document.Layers() = std::move(result.layers);
    m_document.SetActiveLayer(result.index);
    SelectOnlyLayer(result.index);
    RecordHistory(L"复制图层");
    BuildLayout();
    SLG_LOG_INFO("layer duplicated: {} -> {}", result.index + 1, result.index);
    Invalidate();
    return true;
}

bool Application::CanDuplicateLayer() const
{
    const int active =
        m_document.Layers().empty()
            ? -1
            : std::clamp(m_document.ActiveLayer(), 0,
                         static_cast<int>(m_document.Layers().size()) - 1);
    return app::CanDuplicate(m_document.Layers(), active, app::kMaxLayerCount);
}

bool Application::ActiveLayerClipped() const
{
    if (m_document.Layers().empty())
    {
        return false;
    }
    const int index = std::clamp(m_document.ActiveLayer(), 0,
                                 static_cast<int>(m_document.Layers().size()) - 1);
    return m_document.Layers()[static_cast<size_t>(index)].clipBase != 0;
}

bool Application::CanToggleClipMask() const
{
    if (m_document.Layers().empty())
    {
        return false;
    }
    const auto& layers = m_document.Layers();
    const int index = std::clamp(m_document.ActiveLayer(), 0, static_cast<int>(layers.size()) - 1);
    if (layers[static_cast<size_t>(index)].group)
    {
        return false;
    }
    // 已剪贴：随时可以释放。
    if (layers[static_cast<size_t>(index)].clipBase != 0)
    {
        return true;
    }
    // 未剪贴：下方没有可当基底的普通图层时，命令仍可用——执行时会把当前层当基底、
    // 在它上方补一个剪贴层。只有图层数满了才真的做不了。
    const int baseIndex = index + 1;
    if (baseIndex >= static_cast<int>(layers.size()))
    {
        return layers.size() < static_cast<size_t>(app::kMaxLayerCount);
    }
    return true;
}

bool Application::ToggleClipMask()
{
    if (m_document.Layers().empty())
    {
        return false;
    }
    std::vector<app::LayerItem>& layers = m_document.Layers();
    const int index = std::clamp(m_document.ActiveLayer(), 0, static_cast<int>(layers.size()) - 1);
    app::LayerItem& layer = layers[static_cast<size_t>(index)];
    // 组没有可借的 alpha：既不能当剪贴层，也不能被剪贴。
    if (layer.group)
    {
        SLG_LOG_INFO("clip mask ignored: active layer is a group");
        return false;
    }

    // 已剪贴：再按一次释放。
    if (layer.clipBase != 0)
    {
        layer.clipBase = 0;
        RecordHistory(L"释放剪贴蒙版");
        BuildLayout();
        Invalidate();
        SLG_LOG_INFO("clip mask released: layer {}", layer.id);
        return true;
    }

    // 常规路径：下方紧邻一个普通图层，直接剪贴过去。基底本身也可以已剪贴——
    // 链会一路解析到最底层，效果等同"多层共用同一个基底"。
    const int baseIndex = index + 1;
    if (baseIndex < static_cast<int>(layers.size()) && !layers[static_cast<size_t>(baseIndex)].group)
    {
        const uint32_t baseId = layers[static_cast<size_t>(baseIndex)].id;
        layers[static_cast<size_t>(index)].clipBase = baseId;
        RecordHistory(L"剪贴蒙版");
        BuildLayout();
        Invalidate();
        SLG_LOG_INFO("clip mask set: layer {} -> {}", layers[static_cast<size_t>(index)].id, baseId);
        return true;
    }

    // 下方没有可借 alpha 的普通图层（已在最底层，或紧邻是组）：把当前层当基底，
    // 在它上方补一个空层并剪贴过来。快捷键于是永远有结果，用户不必先手动建层。
    if (layers.size() >= static_cast<size_t>(app::kMaxLayerCount))
    {
        SLG_LOG_INFO("clip mask ignored: layer count at limit");
        return false;
    }
    // insert 之后原引用会失效，先把要用的字段取出来。
    const uint32_t baseId = layer.id;
    const uint32_t parentId = layer.parent;
    const uint32_t number = m_document.TakeNextLayerNumber();
    app::LayerItem clip;
    clip.id = number;
    clip.name = std::format(L"图层 {}", number);
    clip.parent = parentId;
    clip.clipBase = baseId;
    layers.insert(layers.begin() + index, std::move(clip));
    m_document.SetActiveLayer(index);
    RecordHistory(L"剪贴蒙版");
    BuildLayout();
    Invalidate();
    SLG_LOG_INFO("clip mask layer added: {} clipped to {}", number, baseId);
    return true;
}

void Application::PruneClipLinks()
{
    bool changed = false;
    for (app::LayerItem& layer : m_document.Layers())
    {
        if (layer.clipBase == 0)
        {
            continue;
        }
        // 基底必须还在，且不能是组（组没有可借的 alpha）。
        bool valid = false;
        for (const app::LayerItem& candidate : m_document.Layers())
        {
            if (candidate.id == layer.clipBase)
            {
                valid = !candidate.group;
                break;
            }
        }
        if (!valid)
        {
            layer.clipBase = 0;
            changed = true;
        }
    }
    if (changed)
    {
        InvalidateComposite();
    }
}

bool Application::CanMergeLayerDown() const
{
    if (m_document.Layers().empty())
    {
        return false;
    }
    const int index = std::clamp(m_document.ActiveLayer(), 0,
                                 static_cast<int>(m_document.Layers().size()) - 1);
    return app::CanMergeDown(m_document.Layers(), index);
}

bool Application::MergeLayerDown()
{
    // 编辑中的文字先提交，合并会重建像素与图层条目。
    if (m_appUi.textEditLayer >= 0)
    {
        CommitTextEdit();
    }
    const int active =
        m_document.Layers().empty()
            ? -1
            : std::clamp(m_document.ActiveLayer(), 0,
                         static_cast<int>(m_document.Layers().size()) - 1);
    app::LayerMergeResult result =
        app::MergeDown(m_document.Layers(), active, m_document.Width(), m_document.Height());
    if (result.allocationFailed)
    {
        SLG_LOG_ERROR("merge down: pixel allocation failed");
        return false;
    }
    if (!result.apply)
    {
        return false;
    }

    m_document.Layers() = std::move(result.layers);
    for (const uint32_t id : result.discardedIds)
    {
        DiscardLayerTexture(id);
        m_layerThumbnailRevision.erase(id);
    }
    m_document.SetActiveLayer(result.activeLayer);
    SelectOnlyLayer(result.activeLayer);
    PruneClipLinks();
    InvalidateComposite();
    RecordHistory(L"向下合并");
    BuildLayout();
    SLG_LOG_INFO("layer merge down: {} into {} ({} layers left)", result.sourceId, result.targetId,
                m_document.Layers().size());
    Invalidate();
    return true;
}

bool Application::CanMergeVisibleLayers() const
{
    return app::CanMergeVisible(m_document.Layers());
}

bool Application::MergeVisibleLayers()
{
    if (m_appUi.textEditLayer >= 0)
    {
        CommitTextEdit();
    }
    if (!app::CanMergeVisible(m_document.Layers()))
    {
        return false;
    }

    const paint::ImageData composite = CompositeVisibleLayers();
    auto merged = std::make_shared<paint::BitmapLayer>();
    if (!merged->Reset(m_document.Width(), m_document.Height()))
    {
        SLG_LOG_ERROR("merge visible: pixel allocation failed");
        return false;
    }
    if (composite.width == m_document.Width() && composite.height == m_document.Height() &&
        !composite.pixels.empty())
    {
        std::memcpy(merged->WritablePixels(), composite.pixels.data(), composite.pixels.size());
        merged->MarkDirtyArea(0, 0, m_document.Width(), m_document.Height());
    }

    app::LayerMergeResult result =
        app::MergeVisible(m_document.Layers(), std::move(merged), m_document.TakeNextLayerNumber(),
                          L"合并图层");
    if (!result.apply)
    {
        return false;
    }

    m_document.Layers() = std::move(result.layers);
    for (const uint32_t id : result.discardedIds)
    {
        DiscardLayerTexture(id);
        m_layerThumbnailRevision.erase(id);
    }
    m_document.SetActiveLayer(result.activeLayer);
    SelectOnlyLayer(result.activeLayer);
    PruneClipLinks();
    InvalidateComposite();
    RecordHistory(L"合并可见图层");
    BuildLayout();
    SLG_LOG_INFO("layer merge visible: {} layers -> 1 ({} entries left)", result.mergedCount,
                m_document.Layers().size());
    Invalidate();
    return true;
}

bool Application::CanFlattenImage() const
{
    return !m_document.Layers().empty() && m_document.Width() > 0 && m_document.Height() > 0;
}

bool Application::FlattenImage()
{
    if (m_appUi.textEditLayer >= 0)
    {
        CommitTextEdit();
    }
    if (!CanFlattenImage())
    {
        return false;
    }
    const paint::ImageData composite = CompositeVisibleLayers();
    auto merged = std::make_shared<paint::BitmapLayer>();
    if (!merged->Reset(m_document.Width(), m_document.Height()))
    {
        SLG_LOG_ERROR("flatten image: pixel allocation failed");
        return false;
    }
    if (composite.width == m_document.Width() && composite.height == m_document.Height() &&
        !composite.pixels.empty())
    {
        std::memcpy(merged->WritablePixels(), composite.pixels.data(), composite.pixels.size());
        merged->MarkDirtyArea(0, 0, m_document.Width(), m_document.Height());
    }

    app::LayerMergeResult result = app::Flatten(
        m_document.Layers(), std::move(merged), m_document.TakeNextLayerNumber(), L"拼合图层");
    if (!result.apply)
    {
        return false;
    }

    m_document.Layers() = std::move(result.layers);
    for (const uint32_t id : result.discardedIds)
    {
        DiscardLayerTexture(id);
        m_layerThumbnailRevision.erase(id);
    }
    m_document.SetActiveLayer(result.activeLayer);
    SelectOnlyLayer(result.activeLayer);
    PruneClipLinks();
    InvalidateComposite();
    RecordHistory(L"拼合图像");
    BuildLayout();
    SLG_LOG_INFO("image flattened: 1 layer");
    Invalidate();
    return true;
}

bool Application::CanCopyActiveLayer() const
{
    if (m_document.Layers().empty())
    {
        return false;
    }
    const int index = std::clamp(m_document.ActiveLayer(), 0,
                                 static_cast<int>(m_document.Layers().size()) - 1);
    return !m_document.Layers()[static_cast<size_t>(index)].group;
}

bool Application::CanCutActiveLayer() const
{
    if (!CanCopyActiveLayer())
    {
        return false;
    }
    const int index = std::clamp(m_document.ActiveLayer(), 0,
                                 static_cast<int>(m_document.Layers().size()) - 1);
    if (LayerEffectivelyLocked(index))
    {
        return false;
    }
    int nonGroup = 0;
    for (const app::LayerItem& layer : m_document.Layers())
    {
        if (!layer.group)
        {
            ++nonGroup;
        }
    }
    // 文档至少要留下一个可画的普通图层。
    return nonGroup > 1;
}

bool Application::CopyActiveLayer()
{
    if (!CanCopyActiveLayer())
    {
        return false;
    }
    const int index = std::clamp(m_document.ActiveLayer(), 0,
                                 static_cast<int>(m_document.Layers().size()) - 1);
    const app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(index)];
    m_layerClipboard = app::CaptureClipboard(layer);
    SLG_LOG_INFO("layer copied: {} ({}x{})", layer.id, m_layerClipboard.width,
                m_layerClipboard.height);
    return true;
}

bool Application::CutActiveLayer()
{
    if (!CanCutActiveLayer() || !CopyActiveLayer())
    {
        return false;
    }
    const int index = std::clamp(m_document.ActiveLayer(), 0,
                                 static_cast<int>(m_document.Layers().size()) - 1);
    SelectOnlyLayer(index);
    SLG_LOG_INFO("layer cut: {}", m_document.Layers()[static_cast<size_t>(index)].id);
    return RemoveActiveLayer();
}

bool Application::CanPasteLayer() const
{
    return m_layerClipboard.valid && m_document.Width() > 0 && m_document.Height() > 0 &&
           m_document.Layers().size() < static_cast<size_t>(app::kMaxLayerCount);
}

bool Application::PasteLayer()
{
    if (!CanPasteLayer())
    {
        return false;
    }
    app::LayerPasteResult result =
        app::Paste(m_document.Layers(), m_layerClipboard, m_document.ActiveLayer(),
                   m_document.TakeNextLayerNumber(), m_document.Width(), m_document.Height());
    if (result.allocationFailed)
    {
        SLG_LOG_ERROR("paste layer: pixel allocation failed");
        return false;
    }
    if (!result.apply)
    {
        return false;
    }

    m_document.Layers() = std::move(result.layers);
    m_document.SetActiveLayer(result.index);
    SelectOnlyLayer(result.index);
    RecordHistory(L"粘贴图层");
    BuildLayout();
    SLG_LOG_INFO("layer pasted: {} at {} (parent {})",
                m_document.Layers()[static_cast<size_t>(result.index)].id, result.index,
                result.parent);
    Invalidate();
    return true;
}


bool Application::ToggleLayerGroupAt(int displayIndex)
{
    const int index = DisplayToLayer(displayIndex);
    if (index < 0)
    {
        return false;
    }

    app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(index)];
    if (!layer.group)
    {
        return false;
    }
    layer.expanded = !layer.expanded;
    // 折叠后如果当前图层被藏起来了，焦点回到组上，避免选中项凭空消失。
    if (!layer.expanded && LayerIsInside(m_document.ActiveLayer(), layer.id))
    {
        m_document.SetActiveLayer(index);
        m_uiHost.Widgets().SetFocused(LayerWidget(index));
    }
    RecordHistory(layer.expanded ? L"展开组" : L"折叠组");
    BuildLayout();
    m_appUi.layoutCtrl.LayoutPanelScroll(area::kSidePanel);
    Invalidate();
    return true;
}

bool Application::HandleLayerTreeKey(int layerIndex, bool expand)
{
    const int count = static_cast<int>(m_document.Layers().size());
    if (layerIndex < 0 || layerIndex >= count)
    {
        return false;
    }

    app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(layerIndex)];
    if (layer.group)
    {
        if (expand == layer.expanded)
        {
            return false;
        }
        layer.expanded = expand;
        if (!expand && LayerIsInside(m_document.ActiveLayer(), layer.id))
        {
            m_document.SetActiveLayer(layerIndex);
            m_uiHost.Widgets().SetFocused(LayerWidget(layerIndex));
        }
        RecordHistory(expand ? L"展开组" : L"折叠组");
        BuildLayout();
        m_appUi.layoutCtrl.LayoutPanelScroll(area::kSidePanel);
        Invalidate();
        return true;
    }

    // 图层没有子项：右键不消费，左键回到父组，符合资源管理器的习惯。
    if (!expand && layer.parent != 0)
    {
        const int parentIndex = LayerIndexOfId(layer.parent);
        if (parentIndex >= 0)
        {
            m_document.SetActiveLayer(parentIndex);
            m_uiHost.Widgets().SetFocused(LayerWidget(parentIndex));
            m_appUi.layoutCtrl.LayoutPanelScroll(area::kSidePanel);
            Invalidate();
            return true;
        }
    }
    return false;
}

int Application::LayerArrowAt(int x, int y) const
{
    if (m_appUi.root == nullptr)
    {
        return -1;
    }
    const ui::Area* panel = m_appUi.root->FindKey(area::kSidePanel);
    if (panel == nullptr)
    {
        return -1;
    }

    const ui::ListMetrics& list = m_appUi.layersPanel->Metrics(panel->Bounds(), m_uiHost.DpiScale(), m_uiHost.ThemeRef());
    if (list.viewport.IsEmpty())
    {
        return -1;
    }
    const ui::ListView& listView = m_appUi.layersPanel->List();
    return listView.ArrowAt(list, static_cast<float>(x), static_cast<float>(y),
                            m_appUi.layersPanel->Scroll().Offset());
}

int Application::LayerIndexOfId(uint32_t id) const
{
    return app::IndexOfId(m_document.Layers(), id);
}

paint::BitmapLayer* Application::LayerPixels(int index)
{
    const int count = static_cast<int>(m_document.Layers().size());
    if (index < 0 || index >= count)
    {
        return nullptr;
    }
    return m_document.Layers()[static_cast<size_t>(index)].pixels.get();
}

const paint::BitmapLayer* Application::LayerPixels(int index) const
{
    const int count = static_cast<int>(m_document.Layers().size());
    if (index < 0 || index >= count)
    {
        return nullptr;
    }
    return m_document.Layers()[static_cast<size_t>(index)].pixels.get();
}

paint::BitmapLayer* Application::ActiveLayerPixels()
{
    if (m_document.Layers().empty())
    {
        return nullptr;
    }
    const int index =
        std::clamp(m_document.ActiveLayer(), 0, static_cast<int>(m_document.Layers().size()) - 1);
    return LayerPixels(index);
}

const paint::BitmapLayer* Application::ActiveLayerPixels() const
{
    if (m_document.Layers().empty())
    {
        return nullptr;
    }
    const int index =
        std::clamp(m_document.ActiveLayer(), 0, static_cast<int>(m_document.Layers().size()) - 1);
    return LayerPixels(index);
}

bool Application::EnsureLayerPixels(app::LayerItem& layer)
{
    if (layer.group)
    {
        // 组只是容器：即使以前意外分配过像素也一并释放。
        layer.pixels.reset();
        return true;
    }
    if (m_document.Width() <= 0 || m_document.Height() <= 0)
    {
        return false;
    }
    if (layer.pixels != nullptr && layer.pixels->Width() == m_document.Width() &&
        layer.pixels->Height() == m_document.Height())
    {
        return true;
    }

    auto allocated = std::make_shared<paint::BitmapLayer>();
    if (!allocated->Reset(m_document.Width(), m_document.Height()))
    {
        SLG_LOG_ERROR("layer {} pixel allocation failed: {}x{}", layer.id, m_document.Width(),
                     m_document.Height());
        return false;
    }
    const double megabytes = static_cast<double>(m_document.Width()) *
                              static_cast<double>(m_document.Height()) * 4.0 / (1024.0 * 1024.0);
    SLG_LOG_INFO("layer {} pixels allocated: {}x{} ({:.1f} MB, {} layers in use)", layer.id,
                m_document.Width(), m_document.Height(), megabytes, AllocatedLayerCount() + 1);
    // 尺寸变了，旧内容无法沿用（宽高都不同），直接换成新分配的全透明位图。
    layer.pixels = std::move(allocated);
    DiscardLayerTexture(layer.id);
    return true;
}

paint::BitmapLayer* Application::EnsureActiveLayerPixels()
{
    if (m_document.Layers().empty())
    {
        return nullptr;
    }
    const int index =
        std::clamp(m_document.ActiveLayer(), 0, static_cast<int>(m_document.Layers().size()) - 1);
    app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(index)];
    if (layer.group)
    {
        return nullptr;
    }
    if (!EnsureLayerPixels(layer))
    {
        return nullptr;
    }
    return layer.pixels.get();
}

int Application::AllocatedLayerCount() const
{
    int count = 0;
    for (const app::LayerItem& layer : m_document.Layers())
    {
        if (!layer.group && layer.pixels != nullptr)
        {
            ++count;
        }
    }
    return count;
}

size_t Application::AllocatedPixelBytes() const
{
    size_t total = 0;
    for (const app::LayerItem& layer : m_document.Layers())
    {
        if (layer.group || layer.pixels == nullptr)
        {
            continue;
        }
        total += static_cast<size_t>(layer.pixels->Width()) *
                 static_cast<size_t>(layer.pixels->Height()) * 4u;
    }
    return total;
}

namespace
{
    // 瓦片键：低 32 位列、高 32 位行。行列为负时不会出现（坐标先夹到文档内）。
    uint64_t TileKey(int column, int row)
    {
        return (static_cast<uint64_t>(static_cast<uint32_t>(row)) << 32) |
               static_cast<uint32_t>(column);
    }

    // 扫描一块矩形里有没有非全透明的像素；全透明的格子不必占纹理。
    bool HasVisiblePixels(const paint::BitmapLayer& pixels, int left, int top, int right, int bottom)
    {
        const uint8_t* base = pixels.Pixels();
        const uint32_t rowPitch = pixels.RowPitch();
        for (int y = top; y < bottom; ++y)
        {
            const uint8_t* row =
                base + static_cast<size_t>(y) * rowPitch + static_cast<size_t>(left) * 4;
            for (int x = left; x < right; ++x)
            {
                if (row[3] != 0)
                {
                    return true;
                }
                row += 4;
            }
        }
        return false;
    }
} // namespace

void Application::DiscardLayerTileSet(uint32_t layerId)
{
    m_layerTiles.erase(layerId);
    if (!m_layerTilesReloadAll)
    {
        m_layerTileReload.insert(layerId);
    }
}

void Application::DiscardLayerTexture(uint32_t layerId)
{
    DiscardLayerTileSet(layerId);
}

void Application::DiscardLayerTextures()
{
    // 整批丢弃时只留一个"全量重建"标记：下一帧统一扫描内容，
    // 空隙子不分配纹理，也顺手清掉已删除图层的残留。
    m_layerTiles.clear();
    m_layerTileReload.clear();
    m_layerTilesReloadAll = true;
}

void Application::ReloadLayerTiles(const app::LayerItem& layer)
{
    m_layerTiles.erase(layer.id);
    if (layer.group || layer.pixels == nullptr || !m_uiHost.D3D().IsReady())
    {
        return;
    }
    paint::BitmapLayer& pixels = *layer.pixels;
    const int width = pixels.Width();
    const int height = pixels.Height();
    if (width <= 0 || height <= 0)
    {
        return;
    }

    std::unordered_map<uint64_t, std::unique_ptr<gfx::Texture2D>> tiles;
    for (int top = 0; top < height; top += kLayerTileExtent)
    {
        const int bottom = std::min(top + kLayerTileExtent, height);
        for (int left = 0; left < width; left += kLayerTileExtent)
        {
            const int right = std::min(left + kLayerTileExtent, width);
            if (!HasVisiblePixels(pixels, left, top, right, bottom))
            {
                continue;
            }
            auto texture = std::make_unique<gfx::Texture2D>();
            if (!texture->Initialize(m_uiHost.D3D().Device(), static_cast<uint32_t>(right - left),
                                     static_cast<uint32_t>(bottom - top),
                                     DXGI_FORMAT_R8G8B8A8_UNORM))
            {
                SLG_LOG_ERROR("layer {} tile init failed: [{},{}]-[{},{}]", layer.id, left, top,
                             right, bottom);
                continue;
            }
            texture->UpdateOffsetPremultiplied(
                m_uiHost.D3D().Context(), pixels.Pixels(), pixels.RowPitch(),
                { 0.0f, 0.0f, static_cast<float>(right - left),
                  static_cast<float>(bottom - top) },
                left, top);
            tiles.emplace(TileKey(left / kLayerTileExtent, top / kLayerTileExtent),
                          std::move(texture));
        }
    }
    // 整层内容刚扫过、传过，位图侧的脏记录不再需要。
    pixels.TakeDirty();
    if (!tiles.empty())
    {
        m_layerTiles.emplace(layer.id, std::move(tiles));
    }
}

void Application::RebuildLayerTiles()
{
    if (!m_layerTilesReloadAll && m_layerTileReload.empty())
    {
        return;
    }
    if (!m_uiHost.D3D().IsReady())
    {
        // 设备还没就绪时保留标记，等第一次真正绘制再重建。
        return;
    }

    if (m_layerTilesReloadAll)
    {
        m_layerTiles.clear();
        m_layerTilesReloadAll = false;
        m_layerTileReload.clear();
        for (const app::LayerItem& layer : m_document.Layers())
        {
            ReloadLayerTiles(layer);
        }
        // 显存占用随内容走：全量重建后留一条统计，方便核对大画布是否按预期只占可见内容的格子。
        SLG_LOG_DEBUG("layer tiles rebuilt: {} tiles, {} KB", LayerTileCount(),
                     LayerTileBytes() / 1024u);
        return;
    }

    for (const uint32_t layerId : m_layerTileReload)
    {
        const int index = LayerIndexOfId(layerId);
        if (index < 0)
        {
            m_layerTiles.erase(layerId);
            continue;
        }
        ReloadLayerTiles(m_document.Layers()[static_cast<size_t>(index)]);
    }
    m_layerTileReload.clear();
}

void Application::UpdateLayerTiles(const app::LayerItem& layer)
{
    if (layer.group || layer.pixels == nullptr || !m_uiHost.D3D().IsReady())
    {
        return;
    }
    paint::BitmapLayer& pixels = *layer.pixels;
    const gfx::Rect dirty = pixels.TakeDirty();
    if (dirty.IsEmpty())
    {
        return;
    }
    const int width = pixels.Width();
    const int height = pixels.Height();
    if (width <= 0 || height <= 0)
    {
        return;
    }

    const int left = std::clamp(static_cast<int>(std::floor(dirty.left)), 0, width);
    const int top = std::clamp(static_cast<int>(std::floor(dirty.top)), 0, height);
    const int right = std::clamp(static_cast<int>(std::ceil(dirty.right)), 0, width);
    const int bottom = std::clamp(static_cast<int>(std::ceil(dirty.bottom)), 0, height);
    if (right <= left || bottom <= top)
    {
        return;
    }

    std::unordered_map<uint64_t, std::unique_ptr<gfx::Texture2D>>& tiles = m_layerTiles[layer.id];
    const int firstColumn = left / kLayerTileExtent;
    const int lastColumn = (right - 1) / kLayerTileExtent;
    const int firstRow = top / kLayerTileExtent;
    const int lastRow = (bottom - 1) / kLayerTileExtent;
    for (int row = firstRow; row <= lastRow; ++row)
    {
        for (int column = firstColumn; column <= lastColumn; ++column)
        {
            const int tileLeft = column * kLayerTileExtent;
            const int tileTop = row * kLayerTileExtent;
            const int tileRight = std::min(tileLeft + kLayerTileExtent, width);
            const int tileBottom = std::min(tileTop + kLayerTileExtent, height);
            const uint64_t key = TileKey(column, row);
            const auto known = tiles.find(key);
            if (known != tiles.end())
            {
                const int regionLeft = std::max(left, tileLeft);
                const int regionTop = std::max(top, tileTop);
                const int regionRight = std::min(right, tileRight);
                const int regionBottom = std::min(bottom, tileBottom);
                known->second->UpdateOffsetPremultiplied(
                    m_uiHost.D3D().Context(), pixels.Pixels(), pixels.RowPitch(),
                    { static_cast<float>(regionLeft - tileLeft),
                      static_cast<float>(regionTop - tileTop),
                      static_cast<float>(regionRight - tileLeft),
                      static_cast<float>(regionBottom - tileTop) },
                    regionLeft, regionTop);
                continue;
            }

            // 新格子要整格上传：纹理未写入的部分不能靠"应该还是透明"来假定。
            // 全透明的格子直接跳过，不占显存。
            if (!HasVisiblePixels(pixels, tileLeft, tileTop, tileRight, tileBottom))
            {
                continue;
            }
            auto texture = std::make_unique<gfx::Texture2D>();
            if (!texture->Initialize(m_uiHost.D3D().Device(), static_cast<uint32_t>(tileRight - tileLeft),
                                     static_cast<uint32_t>(tileBottom - tileTop),
                                     DXGI_FORMAT_R8G8B8A8_UNORM))
            {
                SLG_LOG_ERROR("layer {} tile init failed: [{},{}]-[{},{}]", layer.id, tileLeft,
                             tileTop, tileRight, tileBottom);
                continue;
            }
            texture->UpdateOffsetPremultiplied(
                m_uiHost.D3D().Context(), pixels.Pixels(), pixels.RowPitch(),
                { 0.0f, 0.0f, static_cast<float>(tileRight - tileLeft),
                  static_cast<float>(tileBottom - tileTop) },
                tileLeft, tileTop);
            tiles.emplace(key, std::move(texture));
            // 新格子只在内容第一次进入这块区域时出现，数量增长可从这里核对。
            SLG_LOG_DEBUG("layer {} tile allocated: [{},{}]-[{},{}] ({} tiles, {} KB)",
                         layer.id, tileLeft, tileTop, tileRight, tileBottom, LayerTileCount(),
                         LayerTileBytes() / 1024u);
        }
    }
}

void Application::DrawLayerTiles(const app::LayerItem& layer, float opacity)
{
    const auto layerTiles = m_layerTiles.find(layer.id);
    if (layerTiles == m_layerTiles.end() || layer.pixels == nullptr)
    {
        return;
    }
    const int pixelWidth = layer.pixels->Width();
    const int pixelHeight = layer.pixels->Height();
    if (pixelWidth <= 0 || pixelHeight <= 0 || m_document.Width() <= 0 || m_document.Height() <= 0)
    {
        return;
    }

    // 最近邻取样只给二值笔放大查看：像素画要清晰的像素块。普通画笔仍用线性取样，
    // 否则柔边在放大或高 DPI 下会被量化成明显锯齿。
    const bool pixelArt = m_state.activeTool == kToolBinPen && m_view.zoom >= 1.0f;
    const gfx::UiRenderer::TextureSampling sampling =
        pixelArt ? gfx::UiRenderer::TextureSampling::Nearest
                 : gfx::UiRenderer::TextureSampling::Linear;

    // 瓦片纹理与文档同向存放：屏幕角对应的文档角点已知，UV 就是该角点在
    // 格子内的比例。旋转/镜像只影响哪个文档角点落在屏幕的左上等位置，
    // 90° 倍数下格子仍是轴对齐矩形。
    for (const auto& entry : layerTiles->second)
    {
        const gfx::Texture2D* texture = entry.second.get();
        if (texture == nullptr || !texture->IsReady())
        {
            continue;
        }
        const int column = static_cast<int>(entry.first & 0xFFFFFFFFull);
        const int row = static_cast<int>(entry.first >> 32);
        const int left = column * kLayerTileExtent;
        const int top = row * kLayerTileExtent;
        const int right = std::min(left + kLayerTileExtent, pixelWidth);
        const int bottom = std::min(top + kLayerTileExtent, pixelHeight);
        if (right <= left || bottom <= top)
        {
            continue;
        }

        const float tileWidth = static_cast<float>(right - left);
        const float tileHeight = static_cast<float>(bottom - top);
        // 文档角点顺序：左上、右上、左下、右下。
        const float cornerX[4] = { static_cast<float>(left), static_cast<float>(right),
                                   static_cast<float>(left), static_cast<float>(right) };
        const float cornerY[4] = { static_cast<float>(top), static_cast<float>(top),
                                   static_cast<float>(bottom), static_cast<float>(bottom) };

        float screenX[4]{};
        float screenY[4]{};
        float minX = 0.0f;
        float minY = 0.0f;
        float maxX = 0.0f;
        float maxY = 0.0f;
        for (int corner = 0; corner < 4; ++corner)
        {
            m_view.DocumentToScreen(cornerX[corner], cornerY[corner], m_document.Width(),
                                    m_document.Height(), screenX[corner], screenY[corner]);
            if (corner == 0)
            {
                minX = maxX = screenX[corner];
                minY = maxY = screenY[corner];
            }
            else
            {
                minX = std::min(minX, screenX[corner]);
                minY = std::min(minY, screenY[corner]);
                maxX = std::max(maxX, screenX[corner]);
                maxY = std::max(maxY, screenY[corner]);
            }
        }

        // 视口裁剪：与画布可视区不相交的格子连绘命令都不必生成。
        // 放大到局部时大部分格子会落在这里，绘制开销只跟看到的格子走。
        if (maxX <= m_canvasBounds.left || minX >= m_canvasBounds.right ||
            maxY <= m_canvasBounds.top || minY >= m_canvasBounds.bottom)
        {
            continue;
        }

        // 找到映射到目标矩形四个角的文档角点，按目标角顺序写 UV。
        int tl = 0;
        int tr = 0;
        int bl = 0;
        int br = 0;
        for (int corner = 1; corner < 4; ++corner)
        {
            if (screenX[corner] < screenX[tl] ||
                (screenX[corner] == screenX[tl] && screenY[corner] < screenY[tl]))
            {
                tl = corner;
            }
            if (screenX[corner] > screenX[tr] ||
                (screenX[corner] == screenX[tr] && screenY[corner] < screenY[tr]))
            {
                tr = corner;
            }
            if (screenX[corner] < screenX[bl] ||
                (screenX[corner] == screenX[bl] && screenY[corner] > screenY[bl]))
            {
                bl = corner;
            }
            if (screenX[corner] > screenX[br] ||
                (screenX[corner] == screenX[br] && screenY[corner] > screenY[br]))
            {
                br = corner;
            }
        }

        const auto localU = [left, tileWidth](float docX)
        { return (docX - static_cast<float>(left)) / tileWidth; };
        const auto localV = [top, tileHeight](float docY)
        { return (docY - static_cast<float>(top)) / tileHeight; };

        gfx::QuadUv uv{};
        uv.u[0] = localU(cornerX[tl]);
        uv.u[1] = localU(cornerX[tr]);
        uv.u[2] = localU(cornerX[bl]);
        uv.u[3] = localU(cornerX[br]);
        uv.v[0] = localV(cornerY[tl]);
        uv.v[1] = localV(cornerY[tr]);
        uv.v[2] = localV(cornerY[bl]);
        uv.v[3] = localV(cornerY[br]);

        m_uiHost.Renderer().DrawImageQuadCornersPremultiplied(
            { minX, minY, maxX, maxY }, uv, { opacity, opacity, opacity, opacity },
            texture->View(), sampling);
    }
}

int Application::LayerTileCount() const
{
    int count = 0;
    for (const auto& layer : m_layerTiles)
    {
        count += static_cast<int>(layer.second.size());
    }
    return count;
}

size_t Application::LayerTileBytes() const
{
    size_t total = 0;
    for (const auto& layer : m_layerTiles)
    {
        for (const auto& tile : layer.second)
        {
            const gfx::Texture2D* texture = tile.second.get();
            if (texture != nullptr)
            {
                total += static_cast<size_t>(texture->Width()) *
                         static_cast<size_t>(texture->Height()) * 4u;
            }
        }
    }
    return total;
}

size_t Application::StrokeBackupBytes() const
{
    if (m_strokeBackup == nullptr)
    {
        return 0;
    }
    return static_cast<size_t>(m_strokeBackup->Width()) *
           static_cast<size_t>(m_strokeBackup->Height()) * 4u;
}

namespace
{
    uint64_t HashStep(uint64_t hash, uint64_t value)
    {
        hash ^= value;
        hash *= 1099511628211ull;
        return hash;
    }
} // namespace

bool Application::NeedsCpuComposite() const
{
    const int count = static_cast<int>(m_document.Layers().size());
    for (int index = 0; index < count; ++index)
    {
        const app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(index)];
        if (layer.group || layer.pixels == nullptr || !LayerEffectivelyVisible(index))
        {
            continue;
        }
        if (layer.blend != paint::BlendMode::Normal)
        {
            return true;
        }
        // 剪贴蒙版要读基底的 alpha，逐层贴图的 GPU 路径表达不了，统一走 CPU 合成。
        if (layer.clipBase != 0)
        {
            return true;
        }
    }
    return false;
}

uint64_t Application::CompositeConfiguration() const
{
    uint64_t hash = 1469598103934665603ull;
    hash = HashStep(hash, static_cast<uint64_t>(m_document.Width()));
    hash = HashStep(hash, static_cast<uint64_t>(m_document.Height()));
    const int count = static_cast<int>(m_document.Layers().size());
    hash = HashStep(hash, static_cast<uint64_t>(count));
    for (int index = 0; index < count; ++index)
    {
        const app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(index)];
        uint32_t opacityBits = 0;
        std::memcpy(&opacityBits, &layer.opacity, sizeof(opacityBits));
        hash = HashStep(hash, layer.id);
        hash = HashStep(hash, layer.group ? 1u : 0u);
        hash = HashStep(hash, layer.pixels != nullptr ? 1u : 0u);
        hash = HashStep(hash, LayerEffectivelyVisible(index) ? 1u : 0u);
        hash = HashStep(hash, static_cast<uint64_t>(layer.blend));
        hash = HashStep(hash, opacityBits);
        // 剪贴关系变了也要整幅重算，否则改完剪贴画面不刷新。
        hash = HashStep(hash, layer.clipBase);
    }
    return hash;
}

void Application::InvalidateComposite()
{
    m_compositeValid = false;
    m_compositeRevision.clear();
    m_compositeTexture.reset();
}

gfx::Texture2D* Application::CompositeTexture()
{
    if (!m_uiHost.D3D().IsReady() || m_document.Width() <= 0 || m_document.Height() <= 0)
    {
        return nullptr;
    }

    const uint32_t width = static_cast<uint32_t>(m_document.Width());
    const uint32_t height = static_cast<uint32_t>(m_document.Height());
    const uint64_t configuration = CompositeConfiguration();
    const gfx::Rect fullRect{ 0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height) };
    gfx::Rect upload{};
    const int count = static_cast<int>(m_document.Layers().size());

    if (!m_compositeValid || m_compositeConfiguration != configuration ||
        m_compositeImage.width != m_document.Width() || m_compositeImage.height != m_document.Height())
    {
        // 层结构、可见性或混合参数变了：整幅重算一次。
        m_compositeImage = CompositeVisibleLayers();
        m_compositeRevision.clear();
        for (int index = 0; index < count; ++index)
        {
            const app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(index)];
            if (layer.pixels == nullptr)
            {
                continue;
            }
            layer.pixels->TakeDirty();
            m_compositeRevision[layer.id] = layer.pixels->Revision();
        }
        m_compositeConfiguration = configuration;
        m_compositeValid = true;
        upload = fullRect;
    }
    else
    {
        // 配置没变：只把像素版本变了的层的脏矩形并起来重算。
        int left = m_document.Width();
        int top = m_document.Height();
        int right = 0;
        int bottom = 0;
        bool anyDirty = false;
        for (int index = 0; index < count; ++index)
        {
            const app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(index)];
            if (layer.group || layer.pixels == nullptr || !LayerEffectivelyVisible(index))
            {
                continue;
            }
            const uint32_t revision = layer.pixels->Revision();
            const auto known = m_compositeRevision.find(layer.id);
            if (known != m_compositeRevision.end() && known->second == revision)
            {
                continue;
            }
            gfx::Rect layerDirty = layer.pixels->TakeDirty();
            if (layerDirty.IsEmpty())
            {
                // 版本变了却没留下脏矩形（例如整层替换），保守地按整幅处理。
                layerDirty = fullRect;
            }
            left = std::min(left, static_cast<int>(std::floor(layerDirty.left)));
            top = std::min(top, static_cast<int>(std::floor(layerDirty.top)));
            right = std::max(right, static_cast<int>(std::ceil(layerDirty.right)));
            bottom = std::max(bottom, static_cast<int>(std::ceil(layerDirty.bottom)));
            m_compositeRevision[layer.id] = revision;
            anyDirty = true;
        }

        if (anyDirty)
        {
            left = std::clamp(left, 0, m_document.Width());
            top = std::clamp(top, 0, m_document.Height());
            right = std::clamp(right, 0, m_document.Width());
            bottom = std::clamp(bottom, 0, m_document.Height());
            const int regionWidth = right - left;
            const int regionHeight = bottom - top;
            if (regionWidth > 0 && regionHeight > 0)
            {
                uint8_t* const base = m_compositeImage.pixels.data();
                for (int y = top; y < bottom; ++y)
                {
                    std::memset(base + (static_cast<size_t>(y) * width + left) * 4, 0,
                                static_cast<size_t>(regionWidth) * 4);
                }
                for (int index = count - 1; index >= 0; --index)
                {
                    const app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(index)];
                    if (layer.group || layer.pixels == nullptr || !LayerEffectivelyVisible(index))
                    {
                        continue;
                    }
                    const paint::BitmapLayer& source = *layer.pixels;
                    if (source.Width() != m_document.Width() || source.Height() != m_document.Height())
                    {
                        continue;
                    }
                    // 剪贴层带基底的 alpha 掩码；基底与源同尺寸，按同一偏移取行即可。
                    const int clipIndex = app::ResolveClipBase(m_document.Layers(), index);
                    const paint::BitmapLayer* clipPixels = nullptr;
                    float clipOpacity = 1.0f;
                    if (clipIndex >= 0)
                    {
                        const app::LayerItem& clipLayer =
                            m_document.Layers()[static_cast<size_t>(clipIndex)];
                        if (clipLayer.pixels == nullptr || !LayerEffectivelyVisible(clipIndex) ||
                            clipLayer.pixels->Width() != m_document.Width() ||
                            clipLayer.pixels->Height() != m_document.Height())
                        {
                            continue;
                        }
                        clipPixels = clipLayer.pixels.get();
                        clipOpacity = clipLayer.opacity;
                    }
                    for (int y = top; y < bottom; ++y)
                    {
                        const size_t offset =
                            (static_cast<size_t>(y) * width + static_cast<size_t>(left)) * 4;
                        if (clipPixels != nullptr)
                        {
                            paint::BlendRowMasked(base + offset, source.Pixels() + offset,
                                                  clipPixels->Pixels() + offset, regionWidth,
                                                  layer.blend, layer.opacity, clipOpacity);
                        }
                        else
                        {
                            paint::BlendRow(base + offset, source.Pixels() + offset, regionWidth,
                                            layer.blend, layer.opacity);
                        }
                    }
                }
                upload = { static_cast<float>(left), static_cast<float>(top),
                           static_cast<float>(right), static_cast<float>(bottom) };
            }
        }
    }

    if (!m_compositeTexture)
    {
        m_compositeTexture = std::make_unique<gfx::Texture2D>();
    }
    if (!m_compositeTexture->IsReady() || m_compositeTexture->Width() != width ||
        m_compositeTexture->Height() != height)
    {
        if (!m_compositeTexture->Initialize(m_uiHost.D3D().Device(), width, height,
                                            DXGI_FORMAT_R8G8B8A8_UNORM))
        {
            SLG_LOG_ERROR("composite texture initialization failed: {}x{}", width, height);
            return nullptr;
        }
        // 新纹理内容未定义，必须整幅上传。
        upload = fullRect;
    }
    if (!upload.IsEmpty() && !m_compositeImage.pixels.empty())
    {
        m_compositeTexture->UpdatePremultiplied(m_uiHost.D3D().Context(),
                                                m_compositeImage.pixels.data(), width * 4,
                                                upload);
    }
    return m_compositeTexture.get();
}

bool Application::RefreshLayerThumbnails()
{
    if (!m_uiHost.D3D().IsReady())
    {
        return false;
    }
    if (!HasDocument())
    {
        m_layerThumbnails.clear();
        m_layerThumbnailRevision.clear();
        m_layerThumbnailCache.clear();
        return true;
    }

    bool setChanged = false;

    // 先回收不该再存在的：删层、撤销回空层、换文档都会让某个 id 消失或变空。
    for (auto entry = m_layerThumbnails.begin(); entry != m_layerThumbnails.end();)
    {
        const uint32_t layerId = entry->first;
        const int index = LayerIndexOfId(layerId);
        const bool stale =
            index < 0 || m_document.Layers()[static_cast<size_t>(index)].group ||
            m_document.Layers()[static_cast<size_t>(index)].pixels == nullptr;
        if (!stale)
        {
            ++entry;
            continue;
        }
        entry = m_layerThumbnails.erase(entry);
        m_layerThumbnailRevision.erase(layerId);
        m_layerThumbnailCache.erase(layerId);
        setChanged = true;
    }

    for (const app::LayerItem& layer : m_document.Layers())
    {
        if (layer.group || layer.pixels == nullptr)
        {
            continue;
        }
        const bool exists = m_layerThumbnails.find(layer.id) != m_layerThumbnails.end();
        const auto known = m_layerThumbnailRevision.find(layer.id);
        if (exists && known != m_layerThumbnailRevision.end() &&
            known->second == layer.pixels->Revision())
        {
            continue;
        }

        // 纹理与 CPU 副本都能接着用时才走局部重采样；换文档、改尺寸或副本缺失
        // 一律整幅重算，避免用旧布局的格子拼出新图。
        const auto cache = m_layerThumbnailCache.find(layer.id);
        const size_t expectedBytes = static_cast<size_t>(kThumbnailExtent) *
                                     static_cast<size_t>(kThumbnailExtent) * 4u;
        const bool cacheUsable =
            cache != m_layerThumbnailCache.end() &&
            cache->second.sourceWidth == layer.pixels->Width() &&
            cache->second.sourceHeight == layer.pixels->Height() &&
            cache->second.pixels.size() == expectedBytes;
        // 版本号变了却没有脏区（例如整层重置）时只能整幅重算。
        const gfx::Rect dirty = layer.pixels->TakeThumbnailDirty();
        if (!UpdateLayerThumbnail(layer, exists && cacheUsable ? dirty : gfx::Rect{}))
        {
            continue;
        }
        m_layerThumbnailRevision[layer.id] = layer.pixels->Revision();
        // 新建一张缩略图会让"有没有缩略图"的答案变，行必须重建才能拿到指针；
        // 已经有图只是内容变了，行手里的指针照样能画到新内容。
        setChanged = setChanged || !exists;
    }
    return setChanged;
}

bool Application::UpdateLayerThumbnail(const app::LayerItem& layer, const gfx::Rect& dirty)
{
    if (layer.pixels == nullptr || !m_uiHost.D3D().IsReady())
    {
        return false;
    }

    std::unique_ptr<gfx::Texture2D>& slot = m_layerThumbnails[layer.id];
    if (!slot)
    {
        slot = std::make_unique<gfx::Texture2D>();
    }
    const uint32_t extent = static_cast<uint32_t>(kThumbnailExtent);
    if (!slot->IsReady() || slot->Width() != extent || slot->Height() != extent)
    {
        if (!slot->Initialize(m_uiHost.D3D().Device(), extent, extent, DXGI_FORMAT_R8G8B8A8_UNORM))
        {
            SLG_LOG_ERROR("layer {} thumbnail texture failed", layer.id);
            return false;
        }
    }

    ThumbnailCache& cache = m_layerThumbnailCache[layer.id];
    const size_t expectedBytes = static_cast<size_t>(kThumbnailExtent) *
                                 static_cast<size_t>(kThumbnailExtent) * 4u;
    const bool cacheUsable = cache.sourceWidth == layer.pixels->Width() &&
                             cache.sourceHeight == layer.pixels->Height() &&
                             cache.pixels.size() == expectedBytes;
    if (dirty.IsEmpty() || !cacheUsable)
    {
        cache.pixels = paint::MakeThumbnail(*layer.pixels, kThumbnailExtent);
        if (cache.pixels.empty())
        {
            m_layerThumbnailCache.erase(layer.id);
            m_layerThumbnails.erase(layer.id);
            return false;
        }
        cache.sourceWidth = layer.pixels->Width();
        cache.sourceHeight = layer.pixels->Height();
        m_lastThumbnailCellCount = kThumbnailExtent * kThumbnailExtent;
        slot->Update(m_uiHost.D3D().Context(), cache.pixels.data(), extent * 4,
                     { 0.0f, 0.0f, static_cast<float>(extent),
                       static_cast<float>(extent) });
        return true;
    }

    int sampled = 0;
    const gfx::Rect updated = paint::UpdateThumbnailRegion(
        *layer.pixels, kThumbnailExtent, static_cast<int>(std::floor(dirty.left)),
        static_cast<int>(std::floor(dirty.top)), static_cast<int>(std::ceil(dirty.right)),
        static_cast<int>(std::ceil(dirty.bottom)), cache.pixels, &sampled);
    m_lastThumbnailCellCount = sampled;
    // dirty 只落在缩略图的留边上时没有格子需要重算，版本号照记，省掉一次全量上传。
    if (!updated.IsEmpty())
    {
        slot->Update(m_uiHost.D3D().Context(), cache.pixels.data(), extent * 4, updated);
    }
    return true;
}

ID3D11ShaderResourceView* Application::LayerThumbnailView(uint32_t layerId) const
{
    const auto found = m_layerThumbnails.find(layerId);
    if (found == m_layerThumbnails.end() || !found->second || !found->second->IsReady())
    {
        return nullptr;
    }
    return found->second->View();
}

paint::ImageData Application::CompositeVisibleLayers() const
{
    paint::ImageData result;
    if (m_document.Width() <= 0 || m_document.Height() <= 0 || m_document.Layers().empty())
    {
        return result;
    }
    result.width = m_document.Width();
    result.height = m_document.Height();
    result.pixels.assign(result.ByteSize(), 0);

    // 列表开头是最上层、末尾是最下层，所以从末尾往前叠：后叠的盖住先叠的。
    const int count = static_cast<int>(m_document.Layers().size());
    for (int index = count - 1; index >= 0; --index)
    {
        const app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(index)];
        if (layer.group || layer.pixels == nullptr || !LayerEffectivelyVisible(index))
        {
            continue;
        }
        const paint::BitmapLayer& source = *layer.pixels;
        if (source.Width() != m_document.Width() || source.Height() != m_document.Height())
        {
            continue;
        }
        // 剪贴层：先把基底的 alpha 乘进源 alpha，再按本层的混合模式叠加。
        // 基底被隐藏或没有像素时整层不显示（与"剪贴到看不见的基底"一致）。
        const int clipBase = app::ResolveClipBase(m_document.Layers(), index);
        if (clipBase >= 0)
        {
            const app::LayerItem& base = m_document.Layers()[static_cast<size_t>(clipBase)];
            if (base.pixels == nullptr || !LayerEffectivelyVisible(clipBase) ||
                base.pixels->Width() != m_document.Width() ||
                base.pixels->Height() != m_document.Height())
            {
                continue;
            }
            paint::BlendRowMasked(result.pixels.data(), source.Pixels(), base.pixels->Pixels(),
                                  result.pixels.size() / 4, layer.blend, layer.opacity,
                                  base.opacity);
            continue;
        }
        paint::BlendRow(result.pixels.data(), source.Pixels(),
                        result.pixels.size() / 4, layer.blend, layer.opacity);
    }
    return result;
}

bool Application::SampleCompositedColor(int pixelX, int pixelY, gfx::Color& out) const
{
    if (pixelX < 0 || pixelY < 0 || pixelX >= m_document.Width() || pixelY >= m_document.Height())
    {
        return false;
    }

    // 先在透明底上把可见层叠成一枚像素，再压到文档背景上；
    // 这样点的位置有半透明像素时，吸到的是画面上的观感色。
    uint8_t stack[4] = { 0, 0, 0, 0 };
    const int count = static_cast<int>(m_document.Layers().size());
    for (int index = count - 1; index >= 0; --index)
    {
        const app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(index)];
        if (layer.group || layer.pixels == nullptr || !LayerEffectivelyVisible(index))
        {
            continue;
        }
        const paint::BitmapLayer& source = *layer.pixels;
        if (pixelX >= source.Width() || pixelY >= source.Height())
        {
            continue;
        }
        const size_t offset =
            (static_cast<size_t>(pixelY) * static_cast<size_t>(source.Width()) +
             static_cast<size_t>(pixelX)) * 4;
        // 剪贴层：只在这一像素上把基底 alpha 乘进源 alpha，颜色仍取本层。
        const int clipIndex = app::ResolveClipBase(m_document.Layers(), index);
        if (clipIndex >= 0)
        {
            const app::LayerItem& clipLayer = m_document.Layers()[static_cast<size_t>(clipIndex)];
            if (clipLayer.pixels == nullptr || !LayerEffectivelyVisible(clipIndex))
            {
                continue;
            }
            const paint::BitmapLayer& clip = *clipLayer.pixels;
            if (pixelX >= clip.Width() || pixelY >= clip.Height())
            {
                continue;
            }
            const size_t clipOffset =
                (static_cast<size_t>(pixelY) * static_cast<size_t>(clip.Width()) +
                 static_cast<size_t>(pixelX)) * 4;
            const float clipAlpha =
                static_cast<float>(clip.Pixels()[clipOffset + 3]) / 255.0f * clipLayer.opacity;
            if (clipAlpha <= 0.0f)
            {
                continue;
            }
            uint8_t sampled[4] = { source.Pixels()[offset], source.Pixels()[offset + 1],
                                   source.Pixels()[offset + 2],
                                   static_cast<uint8_t>(static_cast<float>(source.Pixels()[offset + 3]) *
                                                            clipAlpha + 0.5f) };
            paint::BlendPixel(stack, sampled, layer.blend, layer.opacity);
            continue;
        }
        paint::BlendPixel(stack, source.Pixels() + offset, layer.blend, layer.opacity);
    }

    const auto toByte = [](float value)
    {
        return static_cast<uint8_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f);
    };
    uint8_t backdrop[4] = { toByte(m_document.Background().r), toByte(m_document.Background().g),
                            toByte(m_document.Background().b), toByte(m_document.Background().a) };
    if (stack[3] == 0 && backdrop[3] == 0)
    {
        // 全透明点没有可吸的颜色。
        return false;
    }
    paint::BlendPixel(backdrop, stack, paint::BlendMode::Normal, 1.0f);
    out.r = static_cast<float>(backdrop[0]) / 255.0f;
    out.g = static_cast<float>(backdrop[1]) / 255.0f;
    out.b = static_cast<float>(backdrop[2]) / 255.0f;
    out.a = static_cast<float>(backdrop[3]) / 255.0f;
    return true;
}

bool Application::LayerIsInside(int index, uint32_t groupId) const
{
    return app::IsInside(m_document.Layers(), index, groupId);
}

bool Application::LayerEffectivelyVisible(int index) const
{
    return app::EffectivelyVisible(m_document.Layers(), index);
}

bool Application::LayerEffectivelyLocked(int index) const
{
    return app::EffectivelyLocked(m_document.Layers(), index);
}

int Application::LayerDepth(int index) const
{
    return app::Depth(m_document.Layers(), index);
}

std::vector<int> Application::VisibleLayerIndices() const
{
    return app::VisibleIndices(m_document.Layers());
}

int Application::LayerDescendantCount(int index) const
{
    return app::DescendantCount(m_document.Layers(), index);
}

int Application::LayerToDisplay(int layerIndex) const
{
    return app::ToDisplay(m_document.Layers(), layerIndex);
}

int Application::DisplayToLayer(int display) const
{
    return app::FromDisplay(m_document.Layers(), display);
}

int Application::LayerIndexForDisplaySlot(int slot) const
{
    return app::IndexForDisplaySlot(m_document.Layers(), slot);
}

void Application::OnLayerPanelClick(void* context, ui::WidgetId id)
{
    auto* self = static_cast<Application*>(context);
    switch (id)
    {
    case app::widget::kLayerGroup:
        self->CreateLayerGroup();
        break;
    case app::widget::kLayerAdd:
        self->AddLayer();
        break;
    case app::widget::kLayerNewVector:
        self->AddVectorLayer();
        break;
    case app::widget::kLayerRemove:
        self->RemoveActiveLayer();
        break;
    case app::widget::kLayerClipMask:
        self->ToggleClipMask();
        break;
    default:
        break;
    }
}

std::vector<ui::ListRow> Application::BuildLayerRows() const
{
    if (!HasDocument())
    {
        return {};
    }
    const std::vector<int> visible = VisibleLayerIndices();
    std::vector<ui::ListRow> rows;
    rows.reserve(visible.size());
    for (int index : visible)
    {
        const app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(index)];
        ui::ListRow row;
        row.id = layer.id;
        row.text = layer.name;
        row.depth = LayerDepth(index);
        row.selected = IsLayerSelected(index);
        row.visible = layer.visible;
        row.locked = layer.locked;
        // 组关掉后子项也看不见，行整体压暗，但眼睛图标仍表示自身开关。
        row.dimmed = !LayerEffectivelyVisible(index);
        if (layer.group)
        {
            row.expandable = true;
            row.expanded = layer.expanded;
            row.folder = true;
            row.trailing = std::format(L"{} 项", LayerDescendantCount(index));
        }
        else
        {
            row.swatch = true;
            // 画过东西的层有缩略图；空层仍是纯色块，一眼能分出"这层有没有内容"。
            row.thumbnail = LayerThumbnailView(layer.id);
            // 行尾同时标出图层类型，形状对象与排版文字不会和普通像素层混淆。
            if (layer.kind == app::LayerKind::Vector)
            {
                row.trailing = L"矢量 100%";
            }
            else if (layer.kind == app::LayerKind::Text)
            {
                row.trailing = L"文字 100%";
            }
            else
            {
                row.trailing = L"100%";
            }
            // 剪贴层在行尾标出来：缩进已被图层树占用，用文字最不容易误读。
            if (layer.clipBase != 0)
            {
                row.trailing = std::format(L"剪贴 {}", row.trailing);
            }
        }
        rows.push_back(std::move(row));
    }
    return rows;
}

int Application::LayerIndexFromWidget(ui::WidgetId id) const
{
    if (!ui::ListView::IsRowWidget(id))
    {
        return -1;
    }
    const uint32_t rowId = ui::ListView::RowIdOf(id);
    for (size_t index = 0; index < m_document.Layers().size(); ++index)
    {
        if (m_document.Layers()[index].id == rowId)
        {
            return static_cast<int>(index);
        }
    }
    return -1;
}

int Application::LayerRowActionIndex(ui::WidgetId id) const
{
    if (!ui::ListView::IsRowActionWidget(id))
    {
        return -1;
    }
    return LayerIndexOfId(ui::ListView::ActionRowId(id));
}

ui::WidgetId Application::LayerWidget(int index) const
{
    if (index < 0 || index >= static_cast<int>(m_document.Layers().size()))
    {
        return ui::kNoWidget;
    }
    return ui::ListView::RowWidget(m_document.Layers()[static_cast<size_t>(index)].id);
}

bool Application::LayerHasSelectedAncestor(int index) const
{
    return app::HasSelectedAncestor(m_document.Layers(), index,
                                    [this](int layer) { return IsLayerSelected(layer); });
}

std::vector<int> Application::LayerDragBlocks(int pressedIndex) const
{
    return app::DragBlocks(m_document.Layers(), pressedIndex,
                           [this](int layer) { return IsLayerSelected(layer); });
}

void Application::ApplyLayerReorder(const std::vector<int>& layers, int from, int slot)
{
    app::LayerReorderResult result =
        app::ReorderLayers(m_document.Layers(), layers, from, slot);
    if (!result.apply)
    {
        return;
    }
    m_document.Layers() = std::move(result.layers);
    if (result.activeLayer >= 0)
    {
        m_document.SetActiveLayer(result.activeLayer);
    }
    if (!result.changed)
    {
        return;
    }
    RecordHistory(L"移动图层");
    SLG_LOG_INFO("layer reorder: {} block(s) (slot {}, parent {})", result.blockCount, result.slot,
                result.parent);
}

void Application::ResetLayerDrag()
{
    m_appUi.layersPanel->List().CancelInteraction();
}

bool Application::LayerListPressed() const
{
    return m_appUi.layersPanel->List().IsPressed();
}

bool Application::LayerListDragging() const
{
    return m_appUi.layersPanel->List().IsDragging();
}

} // namespace app
