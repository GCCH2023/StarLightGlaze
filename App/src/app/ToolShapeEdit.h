#pragma once

#include "app/Layer.h"
#include "app/Tool.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace paint
{

class BitmapLayer;

} // namespace paint

namespace app
{

// 形状编辑（kToolShapeEdit）的拖动会话：抓住已有形状的端点、曲线节点或整体平移。
//
// 与曲线/折线不同，这里不是在造新对象，而是在改一个已经提交过的矢量对象：
// 像素缓存与几何必须同进同退 —— 每帧把几何改到位，只重画「上一帧 ∪ 这一帧」的
// 范围；松开时像素补丁和几何一起记一步历史，Esc 则把几何整块还原、不留痕迹。
//
// 「选中的是哪一条形状」不在这里：属性面板、菜单与快捷键都要读它，属于宿主的
// 选中状态。工具只保管"正在拖"的这一段，结束时按图层 id + 下标找回目标。
class ShapeEditTool final : public Tool
{
public:
    // 画布左键：命中已有形状就进入拖动会话；命中判定与备份都在宿主侧完成。
    bool Press(ToolContext& context, float documentX, float documentY) override;

    // 会话起点：备份整层像素，记住原始几何与抓取相位。备份失败返回 false（这一下不认）。
    // layerIndex 是按下时的图层下标，shapeIndex 是形状在图层里的下标；
    // grabPoint >= 0 表示拖曲线节点：0 锚点、1 出切线、2 入切线，-1 表示拖端点或整体。
    bool Start(ToolContext& context, int layerIndex, int shapeIndex, bool movingWhole,
               bool grabEnd, float documentX, float documentY, int grabPoint = -1,
               int grabPart = 0);

    void Drag(ToolContext& context, float documentX, float documentY, bool constrain) override;
    // 松开：按改动范围把像素与几何一起结算成一步历史。
    void Release(ToolContext& context) override;
    // Esc：几何回到按下之前、像素重画回原样，不写历史。
    void Cancel(ToolContext& context) override;
    bool Busy() const noexcept override { return m_dragging; }
    // 与 Busy() 同义，但名字说的是"正在拖"，宿主判断捕获与光标时读它更直观。
    bool Dragging() const noexcept { return m_dragging; }

    // 抓取相位：宿主的悬停光标按它挑尺寸/手形光标。
    bool MovingWhole() const noexcept { return m_movingWhole; }
    bool GrabEnd() const noexcept { return m_grabEnd; }
    int GrabPoint() const noexcept { return m_grabPoint; }
    int GrabPart() const noexcept { return m_grabPart; }

    // ---- 属性面板的滑杆会话 ----
    //
    // 与画布拖动互斥，但状态完全独立：滑杆回调不走指针消息，也不会经过 Release。
    // 一段拖动只在松手时记一步历史，标签按"这次到底改了哪个参数"决定。
    enum class Property
    {
        Size,
        Smooth,
        Corner,
        Thickness
    };

    // 备份整层像素并记住选中对象的初始参数；没有可编辑的矢量对象时返回 false。
    bool BeginProperty(ToolContext& context, int layerIndex, int shapeIndex);
    // 把滑杆位置 [0,1] 写成对应参数，只重画这条形状覆盖到的范围。
    // 参数与对象类型不符（例如在直线上拖平滑度）时原地返回，不改也不记。
    void SetProperty(ToolContext& context, Property property, float position);
    // 松手：像素与几何一起记一步历史；参数没变就什么都不记。
    void EndProperty(ToolContext& context);
    bool PropertyEditing() const noexcept { return m_propertyEditing; }
    // 备份还在说明有一段属性拖动没收尾：自检用它确认松手真的结算了。
    bool PropertyHasBackup() const noexcept { return m_propertyBackup != nullptr; }

private:
    // 会话收尾的共同部分：清标志、交出备份。返回落笔前的整层像素（没有则空）。
    // 原始几何不清：Release 结算完还要拿它判断这一趟到底改没改。
    std::shared_ptr<paint::BitmapLayer> Finish() noexcept;

    // 属性会话的共同骨架：按图层 id + 下标找回目标（拖动中图层会重排），
    // 顺手确认它还是矢量层且像素缓存还在。找不到返回空，layerIndex 保持 -1。
    VectorShape* LocateProperty(ToolContext& context, int& layerIndex);

    bool m_dragging = false;
    bool m_movingWhole = false;
    bool m_grabEnd = false;
    uint32_t m_layerId = 0;
    int m_shapeIndex = 0;
    // 抓取点（文档坐标）：拖动位移一律按它算，不逐帧累加，抖动不会积累。
    float m_grabX = 0.0f;
    float m_grabY = 0.0f;
    float m_origStartX = 0.0f;
    float m_origStartY = 0.0f;
    float m_origEndX = 0.0f;
    float m_origEndY = 0.0f;
    bool m_origConstrain = false;
    std::vector<VectorShape::CurvePoint> m_origPoints;
    int m_grabPoint = -1;
    int m_grabPart = 0;
    // 本次拖动最后一次写进图层的几何：用来发现"几何已被别的操作换掉"。
    // 撤销会换掉整个形状列表，这时按下时记住的对象已经不代表这次拖动了。
    VectorShape m_live;
    std::shared_ptr<paint::BitmapLayer> m_backup;
    // 累计改动范围：松开时只对这一块取补丁。
    bool m_hasBounds = false;
    int m_left = 0;
    int m_top = 0;
    int m_right = 0;
    int m_bottom = 0;
    // 上一帧形状占的范围：这一帧只重画「新旧位置的并集」。
    bool m_dirtyValid = false;
    int m_dirtyLeft = 0;
    int m_dirtyTop = 0;
    int m_dirtyRight = 0;
    int m_dirtyBottom = 0;

    // ---- 属性会话 ----
    bool m_propertyEditing = false;
    uint32_t m_propertyLayerId = 0;
    int m_propertyShapeIndex = 0;
    float m_propertyOrigRadius = 0.0f;
    float m_propertyOrigSmooth = 0.5f;
    float m_propertyOrigCorner = 0.0f;
    float m_propertyOrigThickness = 0.0f;
    // 最后写进图层的几何：撤销换掉形状列表时，用来发现"这一段拖动已经作废"。
    VectorShape m_propertyLive;
    std::shared_ptr<paint::BitmapLayer> m_propertyBackup;
    // 累计改动范围：松手时只对这一块取补丁。
    bool m_propertyHasBounds = false;
    int m_propertyLeft = 0;
    int m_propertyTop = 0;
    int m_propertyRight = 0;
    int m_propertyBottom = 0;
};

} // namespace app
