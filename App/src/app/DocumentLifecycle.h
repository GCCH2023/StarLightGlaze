#pragma once

#include "app/Document.h"
#include "app/DocumentFile.h"

#include <cstddef>
#include <cstdint>
#include <string>

namespace app
{

// 文档生命周期里与界面无关的那一部分：建默认图层表、接管打开的数据。
// 这里不碰窗口、渲染器、面板、视图与历史，宿主只把结果落到界面上。

// 按层数重建一份全新的图层表：id 与名称从 1 开始编号，当前层回到 0，
// 图层 id 分配器顺延到最后一层之后。返回下一个可用图层号。
uint32_t ResetDefaultLayers(Document& document, int layerCount);

// 接管打开的数据：用 data 的图层替换文档图层，收敛当前层，写回来源与脏标记。
// 返回收敛后的当前层下标，供宿主同步选中态与焦点。
int AdoptDocumentLayers(Document& document, DocumentFileData&& data,
                        const std::wstring& path, bool dirty);

// 绑定来源文件：路径与格式一起写回，并设定脏标记。
// nameFromPath 为真时，用文件名（不含扩展名）覆盖文档名——另存为后标题跟随文件。
void BindDocumentSource(Document& document, const std::wstring& path,
                        std::wstring formatId, bool dirty, bool nameFromPath = false);

// 新建文档的元信息落位：背景、名称（空则用未命名文案）、分辨率，
// 并清空来源、把脏标记归零。尺寸与图层由调用方在此之前安置好。
void InitializeDocumentMetadata(Document& document, const gfx::Color& background,
                                std::wstring name, int resolution, int resolutionUnit);

// 文档驻留的图层位图字节数：惰性未分配的层按 0 计，只算 RGBA8 缓冲。
std::size_t DocumentPixelBytes(const Document& document);
// 待接管的打开数据里图层位图的字节数：在创建会话之前用于内存预算判定。
std::size_t DocumentFilePixelBytes(const DocumentFileData& data);

} // namespace app
