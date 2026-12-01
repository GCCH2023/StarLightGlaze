#pragma once

#include "app/Layer.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace app
{

// 原生文档：扩展名固定为 .slg，文件头前 8 字节是 "STLGLAZE"。
// 与图像导出走不同的路径——文档保存图层树、文字参数与合成参数，不做压平。
inline constexpr const wchar_t* kDocumentFileExtension = L".slg";
inline constexpr const char* kDocumentFileMagic = "STLGLAZE";
inline constexpr const wchar_t* kDocumentFormatId = L"slg";
// 文件格式版本；headerBytes 允许后续版本在头部追加字段。
// 版本 2 起图层记录保留字段改为形状块字节长度，矢量层随文件保存形状对象。
// 版本 3 起每条形状记录尾部带曲线节点表，曲线工具的形状可以再编辑。
// 版本 4 起节点表之后带曲线折线化平滑度，旧文件按默认值 0.5 读入。
// 版本 5 起每条形状末尾带折线闭合标记，旧文件统一按开放折线读入。
// 版本 6 起闭合标记之后带圆角半径，旧文件按 0（尖角）读入。
// 版本 7 起圆角半径之后带 2D 挤出厚度，旧文件按 0（纯笔刷描边）读入。
inline constexpr uint32_t kDocumentFileVersion = 7;
// 恢复文件由宿主定期写入本地数据目录，文件名固定，正常退出后删除。
inline constexpr const wchar_t* kDocumentRecoveryFileName = L"recovery.slg";

// 一次读写的完整文档内容。layers 的顺序即叠放顺序（深度优先），
// pixels/text 的共享指针语义与编辑器内部一致；写出时按内容序列化。
struct DocumentFileData
{
    std::wstring name;
    int width = 0;
    int height = 0;
    int resolution = 300;
    // 0 像素/英寸，1 像素/厘米。
    int resolutionUnit = 0;
    gfx::Color background{ 1.0f, 1.0f, 1.0f, 1.0f };
    std::vector<LayerItem> layers;
    int activeLayer = 0;
    uint32_t nextLayerNumber = 1;
};

// 校验维度、图层树与文字参数的边界。读写两侧共用，避免写出的文件自己读不回来。
bool ValidateDocumentFileData(const DocumentFileData& data, std::wstring& error);

// 原子写入：先写同目录临时文件，成功后替换目标文件。
// 任一图层尺寸与文档不一致、树结构非法或磁盘写入失败都返回 false。
bool SaveDocumentToFile(const std::wstring& path, const DocumentFileData& data,
                        std::wstring& error);
// 读取并校验文件头、图层记录、像素数据与校验和；失败时 document 保持为空。
bool LoadDocumentFromFile(const std::wstring& path, DocumentFileData& document,
                          std::wstring& error);

// 扩展名是否为 .slg（大小写不敏感）。打开流程的操作者可能改错扩展名，
// 因此还要用 HasDocumentFileHeader 兜底。
bool IsDocumentFilePath(std::wstring_view path);
bool HasDocumentFileHeader(const std::wstring& path);

// %LOCALAPPDATA%\StarLightGlaze\recovery.slg。
std::wstring DocumentRecoveryFilePath();

} // namespace app
