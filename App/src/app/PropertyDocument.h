#pragma once

#include "ui/PropertiesPanel.h"

#include <string>

namespace app
{

struct EditorText;

// 拼属性文档所需的宿主状态：工具、运行期数值、折叠与选中对象特征。
// 宿主负责查文档后填好，拼装规则与文案留在这个文件，不回落到宿主。
struct PropertyDocumentContext
{
    int activeTool = 0;
    const EditorText* runtime = nullptr;
    bool brushSectionExpanded = true;
    bool shapeSectionExpanded = true;
    bool layerSectionExpanded = true;
    bool textSectionExpanded = true;
    bool gradientSectionExpanded = true;
    bool showGrid = false;
    bool textBold = false;
    bool textItalic = false;
    bool gradientRadial = false;
    bool hasSelectedShape = false;
    bool shapeIsCurve = false;
    bool shapeHasCorners = false;
    std::wstring blendMode;
    bool blendOpen = false;
};

// 按当前工具与选中对象拼一份属性描述：哪节显示、每行的文案与控件 id 都在这。
ui::PropertyDocument BuildPropertyDocument(const PropertyDocumentContext& context);

} // namespace app
