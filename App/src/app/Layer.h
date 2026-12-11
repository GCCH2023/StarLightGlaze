#pragma once

#include "gfx/Types.h"
#include "paint/BitmapLayer.h"
#include "paint/Blend.h"
#include "paint/TextRaster.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace app
{

// 图层类型：普通图层承载像素，文字层由排版参数生成，矢量层保存可再编辑的形状。
// 矢量层的像素只是这些形状的缓存，形状工具落笔时追加对象并重画缓存。
enum class LayerKind : uint8_t
{
    Raster,
    Text,
    Vector,
};

// 笔刷参数的逐字段比较：形状重新描边时参数不同就会画出不同结果。
inline bool SameBrush(const paint::Brush& left, const paint::Brush& right) noexcept
{
    return left.radius == right.radius && left.hardness == right.hardness &&
           left.opacity == right.opacity && left.pressureSize == right.pressureSize &&
           left.pressureOpacity == right.pressureOpacity &&
           left.pressureCurve == right.pressureCurve && left.tipTexture == right.tipTexture &&
           left.paperTexture == right.paperTexture && left.mixing == right.mixing &&
           left.dilution == right.dilution && left.colorExtend == right.colorExtend &&
           left.color.r == right.color.r && left.color.g == right.color.g &&
           left.color.b == right.color.b && left.color.a == right.color.a;
}

// 矢量形状：形状工具在矢量层上留下的一条路径。
// 几何按起止点与约束记录，重画时按落笔当时的笔刷参数与选区重放；
// clip 引用落笔时的选区掩码（掩码不可变），仅在本会话内有效，存盘不保存。
struct VectorShape
{
    // 曲线工具的贝塞尔节点：锚点与出切线端点（绝对坐标）；入切线取锚点的镜像。
    // 重画时相邻节点的出/入切线与本节点锚点拼成一段三次贝塞尔。
    struct CurvePoint
    {
        float x = 0.0f;
        float y = 0.0f;
        float handleX = 0.0f;
        float handleY = 0.0f;

        bool operator==(const CurvePoint& other) const noexcept
        {
            return x == other.x && y == other.y && handleX == other.handleX &&
                   handleY == other.handleY;
        }
    };

    int tool = 0;
    float startX = 0.0f;
    float startY = 0.0f;
    float endX = 0.0f;
    float endY = 0.0f;
    bool constrain = false;
    // 仅折线工具使用：末顶点回连首顶点，形成闭合多边形。
    bool closed = false;
    // 曲线与折线使用：首尾锚点与 startX/startY、endX/endY 保持一致。
    std::vector<CurvePoint> points;
    // 曲线折线化密度：0 最粗、1 最细，0.5 与早期固定采样一致；其它工具忽略。
    float smoothness = 0.5f;
    // 圆角半径（文档像素）：矩形与折线的折角按此半径倒圆；0 保持尖角。
    float cornerRadius = 0.0f;
    // 2D 挤出厚度（文档像素）：>0 时沿路径两侧各挤出这个距离，用实色填充；
    // 开放路径得到圆帽带，闭合路径连内部一起填实。0 保持原来的笔刷描边。
    float thickness = 0.0f;
    paint::Brush brush;
    std::shared_ptr<paint::SelectionMask> clip;

    bool operator==(const VectorShape& other) const noexcept
    {
        return tool == other.tool && startX == other.startX && startY == other.startY &&
               endX == other.endX && endY == other.endY && constrain == other.constrain &&
               closed == other.closed && points == other.points &&
               smoothness == other.smoothness && cornerRadius == other.cornerRadius &&
               thickness == other.thickness &&
               SameBrush(brush, other.brush) && clip == other.clip;
    }
};

// 图层条目：id 稳定不变，名称可重命名；列表顺序即叠放顺序。
// 树形结构用 parent 表达，存储顺序保持深度优先：子项紧跟父项之后、连续排列。
struct LayerItem
{
    uint32_t id = 0;
    std::wstring name;
    LayerKind kind = LayerKind::Raster;
    // 组：本身不承载像素，只用来收纳图层；可折叠。
    bool group = false;
    // 上级组的 id，0 表示根层。
    uint32_t parent = 0;
    // 仅对组有意义：折叠后子项不参与显示，但仍在模型里。
    bool expanded = true;
    // 行内开关：可见性影响画布渲染，锁定阻止在该层上绘制。
    bool visible = true;
    bool locked = false;
    // 合成参数：只影响这一层叠到下层时的结果，不改动像素。
    paint::BlendMode blend = paint::BlendMode::Normal;
    float opacity = 1.0f;
    // 剪贴蒙版：非 0 时这一层只显示在基底图层（记录的图层 id）有像素的位置。
    // 0 表示不剪贴。基底自己也被剪贴时，实际约束一路取到最底下那一层。
    uint32_t clipBase = 0;
    // 像素：按需分配，空指针表示这一层还没被画过（读取时视为整层透明），
    // 组永远为空。拷贝条目时共享同一份像素——撤销还原的是"条目指向哪块像素"，
    // 而不是像素内容本身（内容由笔画历史负责）。
    std::shared_ptr<paint::BitmapLayer> pixels;
    // 文字层：非空表示这一层的像素由这些排版参数生成，再次编辑可整体重新排版。
    // 一旦落笔或应用滤镜，像素脱离文字参数，这里会被清掉。
    std::shared_ptr<paint::TextLayerSettings> text;
    // 矢量层：按落笔顺序保存的形状，像素缓存由它们重画得到；
    // 固化（栅格化）或换用画笔类工具后清空，类型回到普通图层。
    std::vector<VectorShape> shapes;
};

// 剪贴蒙版的基底解析：沿 clipBase 链一路向下，返回最底那一层的下标。
// 没有剪贴、链断开（基底已被删）或成环时返回 -1。
// 合成、导出与界面标记共用这一份，免得三处各写一套"谁在剪贴谁"。
inline int ResolveClipBase(const std::vector<LayerItem>& layers, int index)
{
    if (index < 0 || index >= static_cast<int>(layers.size()))
    {
        return -1;
    }
    uint32_t target = layers[static_cast<size_t>(index)].clipBase;
    if (target == 0)
    {
        return -1;
    }
    int base = -1;
    // 链长不会超过图层总数，走满就是成环，直接放弃。
    for (size_t guard = 0; guard < layers.size(); ++guard)
    {
        int found = -1;
        for (size_t pos = 0; pos < layers.size(); ++pos)
        {
            if (layers[pos].id == target)
            {
                found = static_cast<int>(pos);
                break;
            }
        }
        if (found < 0)
        {
            return -1;
        }
        base = found;
        target = layers[static_cast<size_t>(found)].clipBase;
        if (target == 0)
        {
            return base;
        }
    }
    return -1;
}

} // namespace app
