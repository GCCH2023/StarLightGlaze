#pragma once

#include "app/Layer.h"

namespace app
{

// 形状包围盒。形状编辑与矢量橡皮都要按"这条路径碰到哪些像素"来局部重画，
// 两边算的必须是同一份几何，所以这两个函数独立成头文件放在这里。

// 描边覆盖范围：路径外接矩形按笔刷半径与纹理余量外扩，再夹进文档。
// 结果左闭右开；整块落在文档外时 right <= left。
void ShapeBoundsRect(const VectorShape& shape, int width, int height, int& left, int& top,
                     int& right, int& bottom);

// 改动范围取新旧几何的并集：hasBounds 为 false 时用这次的范围打底。
void UnionShapeBounds(const VectorShape& shape, int width, int height, bool& hasBounds,
                      int& left, int& top, int& right, int& bottom);

} // namespace app
