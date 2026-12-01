#pragma once

#include "app/Document.h"
#include "app/DocumentFile.h"
#include "paint/ImageCodec.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace app
{

    // 最近文件菜单的上限；列表按最近使用排序，去重后截断。
    inline constexpr int kMaxRecentFiles = 8;
    inline constexpr size_t kMaxRecoveryDocuments = 64;

    struct RecoveryDocument
    {
        uint64_t generation = 0;
        DocumentFileData data;
    };

    // 文档读写：把所有落盘/读盘的细节收在一处，宿主只负责界面编排与文档装载。
    // 不依赖 Application、面板或窗口；原生文档、图像编解码、恢复文件与最近文件
    // 都在这里完成，宿主拿到数据后再决定怎么放进编辑器。
    class DocumentIO
    {
    public:
        // ---- 原生文档 ----
        // 当前编辑状态 -> 可序列化的文档形态。
        static DocumentFileData Capture(const Document& document);
        static bool SaveNative(const std::wstring& path, const DocumentFileData& data,
                               std::wstring& error);
        static bool LoadNative(const std::wstring& path, DocumentFileData& data,
                               std::wstring& error);
        // 扩展名或文件头命中 .slg 时按原生文档处理，否则按图像解码。
        static bool IsNativePath(const std::wstring& path);

        // ---- 图像 ----
        // 成功时 codec 非空，打开流程据此补上文档的来源格式。
        static bool DecodeImage(const std::wstring& path, paint::ImageData& image,
                                const paint::ImageCodec*& codec, std::wstring& error);

        // ---- 自动恢复文件 ----
        static std::wstring RecoveryPath();
        static bool HasRecovery();
        static bool LoadRecovery(std::vector<DocumentFileData>& documents, std::wstring& error);
        static bool SaveRecovery(const std::vector<RecoveryDocument>& documents,
                                 std::wstring& error);
        static void DiscardRecovery();

        // ---- 像素换出缓存 ----
        // 非活动文档的图层位图可以整体落到本地缓存、内存里只留空层结构，
        // 切回时按图层 id 原样读回。缓存只服务本次进程，启动时整个目录清空。
        static std::wstring PixelCachePath(uint64_t generation);
        static bool SavePixelCache(const std::wstring& path, const Document& document,
                                   std::wstring& error);
        static bool LoadPixelCache(const std::wstring& path, Document& document,
                                   std::wstring& error);
        static void DeletePixelCache(const std::wstring& path);
        static void PurgePixelCache();

        // ---- 最近文件 ----
        // 列表只在内存里改动；何时落盘由宿主按运行模式决定。
        void LoadRecent();
        void SaveRecent() const;
        void RecordRecent(std::wstring_view path);
        void RemoveRecent(std::wstring_view path);
        const std::vector<std::wstring>& RecentFiles() const noexcept { return m_recentFiles; }
        std::vector<std::wstring>& RecentFiles() noexcept { return m_recentFiles; }

    private:
        std::vector<std::wstring> m_recentFiles;
    };

} // namespace app
