#pragma once

#include "app/Document.h"
#include "app/EditorState.h"
#include "paint/Brush.h"
#include "paint/CanvasView.h"
#include "paint/SelectionMask.h"

#include <cstddef>
#include <string>

namespace app
{

    // 状态栏与属性滑杆文案所需的宿主状态。宿主只负责查询与填值，
    // 格式化规则、分段顺序与空态处理都在 UpdateRuntimeText 内。
    struct RuntimeTextContext
    {
        const EditorState& state;
        const Document& document;
        const paint::Brush& brush;
        float stabilizerLevel = 0.0f;
        // 笔刷半径的滑杆范围（文档像素），由宿主给出。
        float minBrushRadius = 2.0f;
        float maxBrushRadius = 80.0f;
        // 指针是否落在画布内（已含窗口离开判断）。
        bool cursorOnCanvas = false;
        int cursorX = 0;
        int cursorY = 0;
        const paint::CanvasView& view;
        bool curveBusy = false;
        size_t curvePoints = 0;
        bool polylineBusy = false;
        size_t polylinePoints = 0;
        const paint::SelectionMask* selection = nullptr;
        // 形状编辑会话选中的对象下标；-1 表示无有效选中。
        int selectedShapeIndex = -1;
        // 圆角与挤出厚度的滑杆上限（文档像素），属于宿主的参数范围。
        float maxCornerRadius = 64.0f;
        float maxShapeThickness = 64.0f;
        std::wstring activeLayerName;
        // 是否打开了文档。工具参数与文档无关，空白工作区也要派生；
        // 只有状态栏与图层/选中对象这类文档相关的文案才需要跳过。
        bool hasDocument = false;
    };

    // 重新派生状态栏左右段、画布坐标、形状分节数值与属性滑杆文案。
    void UpdateRuntimeText(const RuntimeTextContext& context, EditorText& out);

} // namespace app
