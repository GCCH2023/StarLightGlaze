#include "ui/platform/win32/Win32WindowHost.h"

#include "core/Log.h"

#include <Windows.h>
#include <Windowsx.h>
#include <imm.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace ui::platform::win32
{
namespace
{

constexpr UINT kTaskWakeMessage = WM_APP + 1;

KeyModifiers ReadModifiers() noexcept
{
    return { (GetKeyState(VK_SHIFT) & 0x8000) != 0,
             (GetKeyState(VK_CONTROL) & 0x8000) != 0,
             (GetKeyState(VK_MENU) & 0x8000) != 0 };
}

UINT_PTR NativeTimer(TimerId timer)
{
    switch (timer)
    {
    case TimerId::Caret:
        return 1;
    case TimerId::Tooltip:
        return 2;
    case TimerId::Autosave:
        return 3;
    case TimerId::SelectionAnts:
        return 4;
    }
    return 0;
}

LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    auto* host = reinterpret_cast<Win32WindowHost*>(
        GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE)
    {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        host = static_cast<Win32WindowHost*>(create->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(host));
    }
    return host != nullptr ? DispatchWindowMessage(*host, message, wParam, lParam)
                           : DefWindowProcW(window, message, wParam, lParam);
}

std::wstring CompositionString(HIMC context, DWORD kind)
{
    const LONG bytes = ImmGetCompositionStringW(context, kind, nullptr, 0);
    if (bytes <= 0)
    {
        return {};
    }
    std::wstring value(static_cast<size_t>(bytes) / sizeof(wchar_t), L'\0');
    ImmGetCompositionStringW(context, kind, value.data(), bytes);
    return value;
}

// ---- 画笔光标 ------------------------------------------------------------
// 【要改形状就只改下面这个 kBrushCursorShape 表，别的地方不用动。】
//
// 坐标系：32 × 32 的设计网格，(0,0) 在左上角、同时就是热点（落笔点），
// 右下方向为正。程序按 SM_CXCURSOR（系统指针尺寸）等比放大后重新栅格化，
// 所以这里只管把形状在 32 × 32 里画准，换 DPI 不会变糊。
//
// 参照对象是系统箭头 IDC_ARROW。以下是它的实测轮廓（32 × 32，'#' = 不透明），
// 改图时对着这张表找点：
//
//    y | 像素
//    0 | #...............................   尖端 (0,0)
//    1 | ##..............................
//    2 | #.#.............................
//    3 | #..#............................
//    .. | ...（左边界 x=0；右侧是 45° 斜边，逐行外扩）
//   11 | ############....................   斜边走到 x≈12
//   12 | ############....................   右肩 (12,12)
//   13 | ########........................   内折点 (7,13) ← 箭柄从这里往右下伸
//   14 | ####.####.......................   左边：头部继续收窄   右边：箭柄
//   15 | ###..####.......................
//   16 | ##....####......................   箭柄一直伸到 (9,18) 附近
//   17 | ......####......................
//
// 原图是「箭头头部 + 一根往右下斜的箭柄」。当前形状的做法是：去掉箭柄，
// 但保留箭柄根部的内折，于是得到一个四点凹四边形：
//
//     尖端 (0,0) ──45° 斜边──▶ 右肩 (12,12)
//                                    │  下缘往内收
//                                    ▼
//                              内折点 (7,13)
//                                    │  再斜向左下
//                                    ▼
//                              左下 (0,16.5) ──竖边──▶ 回到尖端
//
// 内折点 (7,13) 就是凹口所在：它是凹点，靠奇偶规则判定才不会算错。
// 画出来是线框，内部完全透明，不会挡住底下的画布。
//
// 编辑约定：
//   - 顶点沿轮廓走一圈即可，顺时针、逆时针都接受；
//   - 可以随便加点（不限于四个），内部判定用奇偶规则，凹多边形也支持；
//   - 坐标可以带小数（例如 0.5），会按灰度边缘抗锯齿，不必强求整数。
constexpr int kMaxCursorSize = 128;
// 1bpp 掩码每行按 16 位对齐，最大尺寸下的行宽是固定值。
constexpr int kMaxMaskStride = ((kMaxCursorSize + 15) / 16) * 2;
static_assert(kMaxMaskStride == 16);

struct CursorPoint
{
    float x = 0.0f;
    float y = 0.0f;
};

constexpr CursorPoint kBrushCursorShape[] = {
    { 0.0f, 0.0f },    // 尖端 / 热点
    { 12.0f, 12.0f },  // 右肩
    { 6.0f, 12.0f },   // 内折点（凹点）：原箭头箭柄的根部，去掉箭柄时留作凹口
    { 0.0f, 16.0f },   // 左下角，由竖边回到尖端闭合
};

// 奇偶规则（射线法）：横向扫描线穿过多少条边，奇数即在形内。
// 三角形与凹多边形都适用，不会像逐边同号判定那样把凹口误判成外部。
bool InsideShape(const CursorPoint* shape, size_t count, float px, float py)
{
    bool inside = false;
    for (size_t i = 0, previous = count - 1; i < count; previous = i++)
    {
        const CursorPoint& a = shape[i];
        const CursorPoint& b = shape[previous];
        // 水平边不参与交点计数；用 > 号保证顶点只被数一次。
        if ((a.y > py) == (b.y > py))
        {
            continue;
        }
        const float crossing = a.x + (py - a.y) * (b.x - a.x) / (b.y - a.y);
        if (px < crossing)
        {
            inside = !inside;
        }
    }
    return inside;
}

// 到最近一条边的平方距离：只用于和描边宽度比大小，省掉开方。
float DistanceSquaredToEdges(const CursorPoint* shape, size_t count, float px, float py)
{
    float best = 1.0e30f;
    for (size_t i = 0; i < count; ++i)
    {
        const CursorPoint& a = shape[i];
        const CursorPoint& b = shape[(i + 1) % count];
        const float dx = b.x - a.x;
        const float dy = b.y - a.y;
        const float lengthSquared = dx * dx + dy * dy;
        float t = lengthSquared > 0.0f ? ((px - a.x) * dx + (py - a.y) * dy) / lengthSquared : 0.0f;
        t = std::clamp(t, 0.0f, 1.0f);
        const float qx = a.x + t * dx - px;
        const float qy = a.y + t * dy - py;
        best = std::min(best, qx * qx + qy * qy);
    }
    return best;
}

// 生成画笔光标位图：只描边、不填充，线条以外全部透明，画布不会被挡住。
// 描边分两层——外圈黑、内圈白，这是 Windows 单色光标的老办法：浅色画布上
// 看到黑线，深色画布上黑边融进背景、白线浮出来。热点固定在尖端。
HCURSOR CreateBrushCursor(int targetSize)
{
    const int size = std::clamp(targetSize, 16, kMaxCursorSize);
    const float scale = static_cast<float>(size) / 32.0f;

    BITMAPINFO header{};
    header.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    header.bmiHeader.biWidth = size;
    header.bmiHeader.biHeight = -size; // 负数 = 自上而下，行序与绘制顺序一致
    header.bmiHeader.biPlanes = 1;
    header.bmiHeader.biBitCount = 32;
    header.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HDC screen = GetDC(nullptr);
    HBITMAP color = CreateDIBSection(screen, &header, DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, screen);
    if (color == nullptr || bits == nullptr)
    {
        if (color != nullptr)
        {
            DeleteObject(color);
        }
        return nullptr;
    }

    CursorPoint shape[std::size(kBrushCursorShape)];
    for (size_t i = 0; i < std::size(kBrushCursorShape); ++i)
    {
        shape[i] = { kBrushCursorShape[i].x * scale, kBrushCursorShape[i].y * scale };
    }
    // 只描边、不填充。宽度以 32 基准计，随 scale 一起长，各档 DPI 观感一致：
    //   到边距离 < blackWidth → 黑（最外侧，贴着轮廓线）
    //   到边距离 < whiteWidth → 白（紧贴黑边内侧的一圈）
    // 再往里的全部透明——这是跟原先「白填充」唯一的差别所在。
    const float blackWidth = std::max(1.0f, scale);
    const float whiteWidth = blackWidth * 2.0f;
    const float blackSquared = blackWidth * blackWidth;
    const float whiteSquared = whiteWidth * whiteWidth;

    // 每像素 4×4 超采样：落在黑/白两条带里的样本数决定 alpha，线条边缘才不锯齿。
    constexpr int kSamples = 4;
    constexpr int kSamplesSquared = kSamples * kSamples;
    const int maskStride = ((size + 15) / 16) * 2;
    std::array<uint8_t, kMaxCursorSize * kMaxMaskStride> mask{};
    mask.fill(0xFF); // 1 = 透掉背景，先全透明，线条处再清零

    auto* pixels = static_cast<uint32_t*>(bits);
    for (int y = 0; y < size; ++y)
    {
        for (int x = 0; x < size; ++x)
        {
            int black = 0;
            int white = 0;
            for (int sy = 0; sy < kSamples; ++sy)
            {
                for (int sx = 0; sx < kSamples; ++sx)
                {
                    const float px = static_cast<float>(x) + (static_cast<float>(sx) + 0.5f) / kSamples;
                    const float py = static_cast<float>(y) + (static_cast<float>(sy) + 0.5f) / kSamples;
                    // 形外的样本一律不计数：形状内部只有贴着边的一圈会上色。
                    if (!InsideShape(shape, std::size(shape), px, py))
                    {
                        continue;
                    }
                    const float distance = DistanceSquaredToEdges(shape, std::size(shape), px, py);
                    if (distance < blackSquared)
                    {
                        ++black;
                    }
                    else if (distance < whiteSquared)
                    {
                        ++white;
                    }
                }
            }
            const size_t offset = static_cast<size_t>(y) * static_cast<size_t>(size) +
                                  static_cast<size_t>(x);
            const int ink = black + white;
            if (ink == 0)
            {
                pixels[offset] = 0; // 线的两侧都是透明的
                continue;
            }
            const uint32_t alpha = static_cast<uint32_t>(ink) * 255u / kSamplesSquared;
            const uint32_t value = black >= white ? 0u : 255u; // 黑在外、白在内
            pixels[offset] = (alpha << 24) | (value << 16) | (value << 8) | value;
            mask[static_cast<size_t>(y) * static_cast<size_t>(maskStride) +
                 static_cast<size_t>(x / 8)] &=
                static_cast<uint8_t>(~(1u << (7 - (x % 8))));
        }
    }

    // 单色掩码只给不认 alpha 的旧系统兜底；现系统按 32bpp 的 alpha 混合。
    HBITMAP maskBitmap = CreateBitmap(size, size, 1, 1, mask.data());
    ICONINFO icon{};
    icon.fIcon = FALSE;
    icon.xHotspot = 0;
    icon.yHotspot = 0;
    icon.hbmMask = maskBitmap;
    icon.hbmColor = color;
    HCURSOR cursor = maskBitmap != nullptr ? CreateIconIndirect(&icon) : nullptr;
    if (maskBitmap != nullptr)
    {
        DeleteObject(maskBitmap);
    }
    DeleteObject(color);
    return cursor;
}

// ---- 取色光标 ----
// 斜向滴管：尖端在左下（热点），管身向右上，胶圈与球囊用强调蓝。
// 与画笔光标同一套画法：4×4 超采样、外黑内白的描边，浅色/深色画布都看得清；
// 球囊加一点颜色与高光，比纯单色更容易一眼认出来。
constexpr CursorPoint kEyedropperTip[] = {
    { 2.5f, 29.5f },
    { 8.37f, 26.60f },
    { 5.40f, 23.63f },
};
constexpr CursorPoint kEyedropperTube[] = {
    { 7.80f, 26.60f },
    { 19.80f, 14.60f },
    { 17.40f, 12.20f },
    { 5.40f, 24.20f },
};
constexpr CursorPoint kEyedropperCollar[] = {
    { 15.65f, 20.45f },
    { 13.81f, 22.29f },
    { 9.71f, 18.19f },
    { 11.55f, 16.35f },
};

HCURSOR CreateEyedropperCursor(int targetSize)
{
    const int size = std::clamp(targetSize, 16, kMaxCursorSize);
    const float scale = static_cast<float>(size) / 32.0f;

    BITMAPINFO header{};
    header.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    header.bmiHeader.biWidth = size;
    header.bmiHeader.biHeight = -size; // 负数 = 自上而下
    header.bmiHeader.biPlanes = 1;
    header.bmiHeader.biBitCount = 32;
    header.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HDC screen = GetDC(nullptr);
    HBITMAP color = CreateDIBSection(screen, &header, DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, screen);
    if (color == nullptr || bits == nullptr)
    {
        if (color != nullptr)
        {
            DeleteObject(color);
        }
        return nullptr;
    }

    // 形状按 32 单位设计，随 DPI 一起缩放；描边宽度按设备像素走。
    auto scaled = [scale](const CursorPoint* shape, size_t count, CursorPoint* out)
    {
        for (size_t i = 0; i < count; ++i)
        {
            out[i] = { shape[i].x * scale, shape[i].y * scale };
        }
    };
    CursorPoint tip[std::size(kEyedropperTip)];
    CursorPoint tube[std::size(kEyedropperTube)];
    CursorPoint collar[std::size(kEyedropperCollar)];
    scaled(kEyedropperTip, std::size(tip), tip);
    scaled(kEyedropperTube, std::size(tube), tube);
    scaled(kEyedropperCollar, std::size(collar), collar);

    const float bulbX = 22.6f * scale;
    const float bulbY = 9.4f * scale;
    const float bulbRadius = 5.8f * scale;
    const float glossX = 20.7f * scale;
    const float glossY = 7.3f * scale;
    const float glossRadius = 1.55f * scale;

    const float outline = std::max(1.0f, scale);
    const float outlineSquared = outline * outline;
    const float bulbInner = std::max(bulbRadius - outline, 0.0f);
    const float bulbSquared = bulbRadius * bulbRadius;
    const float bulbInnerSquared = bulbInner * bulbInner;
    const float glossSquared = glossRadius * glossRadius;

    constexpr uint32_t kOutlineColor = 0x14161Au; // 近黑
    constexpr uint32_t kBodyColor = 0xF7F8FAu;    // 白
    constexpr uint32_t kAccentColor = 0x3478F6u;  // 强调蓝
    constexpr uint32_t kGlossColor = 0xFFFFFFu;

    constexpr int kSamples = 4;
    constexpr int kSamplesSquared = kSamples * kSamples;
    const int maskStride = ((size + 15) / 16) * 2;
    std::array<uint8_t, kMaxCursorSize * kMaxMaskStride> mask{};
    mask.fill(0xFF);

    auto* pixels = static_cast<uint32_t*>(bits);
    for (int y = 0; y < size; ++y)
    {
        for (int x = 0; x < size; ++x)
        {
            int ink = 0;
            uint32_t red = 0;
            uint32_t green = 0;
            uint32_t blue = 0;
            for (int sy = 0; sy < kSamples; ++sy)
            {
                for (int sx = 0; sx < kSamples; ++sx)
                {
                    const float px =
                        static_cast<float>(x) + (static_cast<float>(sx) + 0.5f) / kSamples;
                    const float py =
                        static_cast<float>(y) + (static_cast<float>(sy) + 0.5f) / kSamples;
                    bool painted = false;
                    uint32_t value = 0;
                    // 管身 → 尖头 → 胶圈 → 球囊 → 高光，后画的盖住先画的。
                    if (InsideShape(tube, std::size(tube), px, py))
                    {
                        painted = true;
                        value = DistanceSquaredToEdges(tube, std::size(tube), px, py) <
                                        outlineSquared
                                    ? kOutlineColor
                                    : kBodyColor;
                    }
                    if (InsideShape(tip, std::size(tip), px, py))
                    {
                        painted = true;
                        value = DistanceSquaredToEdges(tip, std::size(tip), px, py) <
                                        outlineSquared
                                    ? kOutlineColor
                                    : kBodyColor;
                    }
                    if (InsideShape(collar, std::size(collar), px, py))
                    {
                        painted = true;
                        value = DistanceSquaredToEdges(collar, std::size(collar), px, py) <
                                        outlineSquared
                                    ? kOutlineColor
                                    : kAccentColor;
                    }
                    const float bulbDx = px - bulbX;
                    const float bulbDy = py - bulbY;
                    const float bulbDistance = bulbDx * bulbDx + bulbDy * bulbDy;
                    if (bulbDistance <= bulbSquared)
                    {
                        painted = true;
                        value = bulbDistance >= bulbInnerSquared ? kOutlineColor : kAccentColor;
                    }
                    const float glossDx = px - glossX;
                    const float glossDy = py - glossY;
                    if (glossDx * glossDx + glossDy * glossDy <= glossSquared)
                    {
                        painted = true;
                        value = kGlossColor;
                    }
                    if (!painted)
                    {
                        continue;
                    }
                    ++ink;
                    red += (value >> 16) & 0xFFu;
                    green += (value >> 8) & 0xFFu;
                    blue += value & 0xFFu;
                }
            }
            const size_t offset = static_cast<size_t>(y) * static_cast<size_t>(size) +
                                  static_cast<size_t>(x);
            if (ink == 0)
            {
                pixels[offset] = 0;
                continue;
            }
            const uint32_t alpha = static_cast<uint32_t>(ink) * 255u / kSamplesSquared;
            const uint32_t count = static_cast<uint32_t>(ink);
            pixels[offset] = (alpha << 24) | ((red / count) << 16) | ((green / count) << 8) |
                             (blue / count);
            mask[static_cast<size_t>(y) * static_cast<size_t>(maskStride) +
                 static_cast<size_t>(x / 8)] &=
                static_cast<uint8_t>(~(1u << (7 - (x % 8))));
        }
    }

    HBITMAP maskBitmap = CreateBitmap(size, size, 1, 1, mask.data());
    ICONINFO icon{};
    icon.fIcon = FALSE;
    icon.xHotspot = static_cast<UINT>(std::lround(2.5f * scale));
    icon.yHotspot = static_cast<UINT>(std::lround(29.5f * scale));
    icon.hbmMask = maskBitmap;
    icon.hbmColor = color;
    HCURSOR cursor = maskBitmap != nullptr ? CreateIconIndirect(&icon) : nullptr;
    if (maskBitmap != nullptr)
    {
        DeleteObject(maskBitmap);
    }
    DeleteObject(color);
    return cursor;
}

} // namespace

intptr_t DispatchWindowMessage(Win32WindowHost& host, uint32_t message,
                               uintptr_t wParam, intptr_t lParam)
{
    return host.Dispatch(message, wParam, lParam);
}

struct Win32WindowHost::State
{
    explicit State(WindowHostDelegate& delegate) : delegate(delegate)
    {
        cursors[static_cast<size_t>(CursorKind::Arrow)] = LoadCursorW(nullptr, IDC_ARROW);
        cursors[static_cast<size_t>(CursorKind::Hand)] = LoadCursorW(nullptr, IDC_HAND);
        cursors[static_cast<size_t>(CursorKind::Cross)] = LoadCursorW(nullptr, IDC_CROSS);
        cursors[static_cast<size_t>(CursorKind::IBeam)] = LoadCursorW(nullptr, IDC_IBEAM);
        cursors[static_cast<size_t>(CursorKind::SizeAll)] = LoadCursorW(nullptr, IDC_SIZEALL);
        cursors[static_cast<size_t>(CursorKind::SizeWestEast)] = LoadCursorW(nullptr, IDC_SIZEWE);
        cursors[static_cast<size_t>(CursorKind::SizeNorthSouth)] = LoadCursorW(nullptr, IDC_SIZENS);
        RebuildCustomCursors();
    }

    ~State()
    {
        if (brushCursor != nullptr)
        {
            DestroyCursor(brushCursor);
        }
        if (eyedropperCursor != nullptr)
        {
            DestroyCursor(eyedropperCursor);
        }
    }

    State(const State&) = delete;
    State& operator=(const State&) = delete;

    // 自定义光标只在自己手里，销毁时要还；系统光标是共享资源，不能 DestroyCursor。
    void RebuildCustomCursors()
    {
        RebuildBrushCursor();
        RebuildEyedropperCursor();
    }

    void RebuildBrushCursor()
    {
        // 用窗口所在显示器的 DPI 取指针尺寸：GetSystemMetrics 只反映系统 DPI，
        // 多显示器下会把自定义光标画得比系统箭头小一圈。
        HCURSOR next = CreateBrushCursor(GetSystemMetricsForDpi(SM_CXCURSOR, dpi));
        if (next == nullptr)
        {
            // 生成失败就退回系统箭头，至少不是一个空光标句柄。
            cursors[static_cast<size_t>(CursorKind::Brush)] =
                cursors[static_cast<size_t>(CursorKind::Arrow)];
            return;
        }
        if (brushCursor != nullptr)
        {
            // 正显示着的光标先摘下来再销毁，避免系统还引用着它。
            if (GetCursor() == brushCursor)
            {
                SetCursor(cursors[static_cast<size_t>(CursorKind::Arrow)]);
            }
            DestroyCursor(brushCursor);
        }
        brushCursor = next;
        cursors[static_cast<size_t>(CursorKind::Brush)] = next;
    }

    void RebuildEyedropperCursor()
    {
        HCURSOR next = CreateEyedropperCursor(GetSystemMetricsForDpi(SM_CXCURSOR, dpi));
        if (next == nullptr)
        {
            // 生成失败时用十字兜底：至少还能看清落点。
            cursors[static_cast<size_t>(CursorKind::Eyedropper)] =
                cursors[static_cast<size_t>(CursorKind::Cross)];
            return;
        }
        if (eyedropperCursor != nullptr)
        {
            if (GetCursor() == eyedropperCursor)
            {
                SetCursor(cursors[static_cast<size_t>(CursorKind::Arrow)]);
            }
            DestroyCursor(eyedropperCursor);
        }
        eyedropperCursor = next;
        cursors[static_cast<size_t>(CursorKind::Eyedropper)] = next;
    }

    WindowHostDelegate& delegate;
    HWND window = nullptr;
    HINSTANCE instance = nullptr;
    std::wstring className;
    uint32_t dpi = 96;
    int minClientWidth = 640;
    int minClientHeight = 480;
    bool startMaximized = false;
    bool trackingMouse = false;
    // 正在执行自己的 ReleaseCapture：系统会同步回送 WM_CAPTURECHANGED，
    // 用它把「我们主动放手」与「被别的窗口抢走」区分开。
    bool selfRelease = false;
    HCURSOR brushCursor = nullptr;
    HCURSOR eyedropperCursor = nullptr;
    std::array<HCURSOR, static_cast<size_t>(CursorKind::Count)> cursors{};
};

Win32WindowHost::Win32WindowHost(WindowHostDelegate& delegate)
    : m_state(std::make_unique<State>(delegate))
{
}

Win32WindowHost::~Win32WindowHost()
{
    Destroy();
}

bool Win32WindowHost::Create(const WindowCreateOptions& options)
{
    State& state = *m_state;
    if (state.window != nullptr)
    {
        return true;
    }

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    state.instance = GetModuleHandleW(nullptr);
    state.className = options.className;
    state.minClientWidth = options.minClientWidth;
    state.minClientHeight = options.minClientHeight;
    state.startMaximized = options.maximized;

    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.style = CS_HREDRAW | CS_VREDRAW;
    windowClass.lpfnWndProc = &WindowProc;
    windowClass.hInstance = state.instance;
    windowClass.hCursor = state.cursors[static_cast<size_t>(CursorKind::Arrow)];
    windowClass.lpszClassName = state.className.c_str();
    if (RegisterClassExW(&windowClass) == 0)
    {
        SLG_LOG_ERROR("RegisterClassExW failed (error {})",
                     static_cast<unsigned>(GetLastError()));
        return false;
    }

    const UINT systemDpi = GetDpiForSystem();
    const float scale = systemDpi != 0 ? static_cast<float>(systemDpi) / 96.0f : 1.0f;
    RECT workArea{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0);
    const LONG maxWidth = std::max<LONG>(workArea.right - workArea.left - 80, 320);
    const LONG maxHeight = std::max<LONG>(workArea.bottom - workArea.top - 80, 240);

    LONG width = std::min(static_cast<LONG>(options.defaultClientWidth * scale), maxWidth);
    LONG height = std::min(static_cast<LONG>(options.defaultClientHeight * scale), maxHeight);
    // 没有可用的历史几何（首次启动、或旧位置已移出屏幕）时按工作区居中，
    // 避免窗口落在系统默认的级联位置。
    int x = workArea.left + (workArea.right - workArea.left - width) / 2;
    int y = workArea.top + (workArea.bottom - workArea.top - height) / 2;
    if (options.hasSavedBounds)
    {
        const gfx::Rect& saved = options.savedBounds;
        const bool onScreen = saved.right > workArea.left && saved.left < workArea.right &&
                              saved.bottom > workArea.top && saved.top < workArea.bottom;
        if (onScreen)
        {
            x = static_cast<int>(saved.left);
            y = static_cast<int>(saved.top);
            width = std::max<LONG>(static_cast<LONG>(saved.Width()), 320);
            height = std::max<LONG>(static_cast<LONG>(saved.Height()), 240);
        }
    }

    state.window = CreateWindowExW(
        0, state.className.c_str(), options.title.c_str(), WS_OVERLAPPEDWINDOW,
        x, y, width, height, nullptr, nullptr, state.instance, this);
    if (state.window == nullptr)
    {
        SLG_LOG_ERROR("CreateWindowExW failed (error {})",
                     static_cast<unsigned>(GetLastError()));
        UnregisterClassW(state.className.c_str(), state.instance);
        state.className.clear();
        return false;
    }

    SetWindowPos(state.window, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    state.dpi = GetDpiForWindow(state.window);
    if (state.dpi == 0)
    {
        state.dpi = systemDpi;
    }
    Show(options.visible);
    return true;
}

void Win32WindowHost::Destroy()
{
    State& state = *m_state;
    if (state.window != nullptr && IsWindow(state.window) != FALSE)
    {
        DestroyWindow(state.window);
    }
    state.window = nullptr;
    if (!state.className.empty())
    {
        UnregisterClassW(state.className.c_str(), state.instance);
        state.className.clear();
    }
}

void Win32WindowHost::Show(bool visible)
{
    State& state = *m_state;
    if (state.window == nullptr)
    {
        return;
    }
    ShowWindow(state.window, visible ? (state.startMaximized ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL)
                                     : SW_HIDE);
    if (visible)
    {
        UpdateWindow(state.window);
    }
}

int Win32WindowHost::Run()
{
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0)
    {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return static_cast<int>(message.wParam);
}

void Win32WindowHost::Close()
{
    if (m_state->window != nullptr)
    {
        PostMessageW(m_state->window, WM_CLOSE, 0, 0);
    }
}

void Win32WindowHost::Minimize()
{
    if (m_state->window != nullptr)
    {
        ShowWindow(m_state->window, SW_MINIMIZE);
    }
}

void Win32WindowHost::ToggleMaximize()
{
    if (m_state->window != nullptr)
    {
        ShowWindow(m_state->window, Maximized() ? SW_RESTORE : SW_MAXIMIZE);
    }
}

void Win32WindowHost::SetTitle(std::wstring_view title)
{
    if (m_state->window != nullptr)
    {
        const std::wstring value(title);
        SetWindowTextW(m_state->window, value.c_str());
    }
}

void Win32WindowHost::ShowMessage(std::wstring_view message, std::wstring_view title)
{
    if (m_state->window == nullptr)
    {
        return;
    }
    const std::wstring text(message);
    const std::wstring caption(title);
    MessageBoxW(m_state->window, text.c_str(), caption.c_str(), MB_OK | MB_ICONERROR);
}

gfx::NativeWindow Win32WindowHost::NativeWindow() const
{
    return { m_state->window };
}

gfx::Rect Win32WindowHost::ClientBounds() const
{
    RECT client{};
    if (m_state->window != nullptr)
    {
        GetClientRect(m_state->window, &client);
    }
    return { 0.0f, 0.0f, static_cast<float>(client.right - client.left),
             static_cast<float>(client.bottom - client.top) };
}

uint32_t Win32WindowHost::Dpi() const
{
    return m_state->dpi;
}

WindowPlacement Win32WindowHost::Placement() const
{
    WINDOWPLACEMENT placement{};
    placement.length = sizeof(placement);
    if (m_state->window == nullptr ||
        GetWindowPlacement(m_state->window, &placement) == FALSE)
    {
        return {};
    }
    const RECT& rect = placement.rcNormalPosition;
    return { true,
             { static_cast<float>(rect.left), static_cast<float>(rect.top),
               static_cast<float>(rect.right), static_cast<float>(rect.bottom) },
             placement.showCmd == SW_SHOWMAXIMIZED };
}

bool Win32WindowHost::Maximized() const
{
    return m_state->window != nullptr && IsZoomed(m_state->window) != FALSE;
}

void Win32WindowHost::SetTimer(TimerId timer, uint32_t elapsedMs)
{
    if (m_state->window != nullptr)
    {
        ::SetTimer(m_state->window, NativeTimer(timer), elapsedMs, nullptr);
    }
}

void Win32WindowHost::KillTimer(TimerId timer)
{
    if (m_state->window != nullptr)
    {
        ::KillTimer(m_state->window, NativeTimer(timer));
    }
}

void Win32WindowHost::Invalidate()
{
    if (m_state->window != nullptr)
    {
        InvalidateRect(m_state->window, nullptr, FALSE);
    }
}

void Win32WindowHost::RefreshCursor()
{
    if (m_state->window == nullptr)
    {
        return;
    }
    POINT point{};
    if (GetCursorPos(&point) == FALSE)
    {
        return;
    }
    ScreenToClient(m_state->window, &point);
    const CursorKind kind = m_state->delegate.CursorAt(point.x, point.y);
    SetCursor(m_state->cursors[static_cast<size_t>(kind)]);
}

void Win32WindowHost::Capture(bool enabled)
{
    if (m_state->window == nullptr)
    {
        return;
    }
    if (enabled)
    {
        SetCapture(m_state->window);
    }
    else if (GetCapture() == m_state->window)
    {
        // ReleaseCapture 是同步的：WM_CAPTURECHANGED 会在这一行里就回到 Dispatch。
        // 调用方此刻正站在自己的收尾流程里，先立个旗子，别让对方当成「被抢走」。
        m_state->selfRelease = true;
        ReleaseCapture();
        m_state->selfRelease = false;
    }
}

bool Win32WindowHost::HasCapture() const
{
    return m_state->window != nullptr && GetCapture() == m_state->window;
}

void Win32WindowHost::PostTaskWake()
{
    if (m_state->window != nullptr)
    {
        PostMessageW(m_state->window, kTaskWakeMessage, 0, 0);
    }
}

KeyModifiers Win32WindowHost::Modifiers() const
{
    return ReadModifiers();
}

gfx::Point Win32WindowHost::CursorPosition() const
{
    POINT point{};
    if (m_state->window == nullptr || GetCursorPos(&point) == FALSE)
    {
        return {};
    }
    ScreenToClient(m_state->window, &point);
    return { point.x, point.y };
}

uint32_t Win32WindowHost::MessageTime() const
{
    return GetMessageTime();
}

uint32_t Win32WindowHost::CaretBlinkTime() const
{
    const UINT period = ::GetCaretBlinkTime();
    return period == 0 || period == INFINITE ? 530u : period;
}

uint64_t Win32WindowHost::TickCount() const
{
    return GetTickCount64();
}

uint32_t Win32WindowHost::DoubleClickTime() const
{
    return GetDoubleClickTime();
}

gfx::Point Win32WindowHost::DoubleClickSize() const
{
    return { GetSystemMetrics(SM_CXDOUBLECLK), GetSystemMetrics(SM_CYDOUBLECLK) };
}

void Win32WindowHost::SyncImeWindow()
{
    State& state = *m_state;
    if (state.window == nullptr || !state.delegate.HasTextInput())
    {
        return;
    }
    const gfx::Rect caret = state.delegate.TextCaretBounds();
    if (caret.IsEmpty())
    {
        return;
    }
    HIMC context = ImmGetContext(state.window);
    if (context == nullptr)
    {
        return;
    }
    POINT point{ static_cast<LONG>(caret.left), static_cast<LONG>(caret.bottom) };
    ClientToScreen(state.window, &point);
    COMPOSITIONFORM form{};
    form.dwStyle = CFS_POINT;
    form.ptCurrentPos = point;
    ImmSetCompositionWindow(context, &form);
    ImmReleaseContext(state.window, context);
}

intptr_t Win32WindowHost::Dispatch(uint32_t messageValue, uintptr_t wParamValue, intptr_t lParamValue)
{
    const UINT message = messageValue;
    const WPARAM wParam = wParamValue;
    LPARAM lParam = lParamValue;
    State& state = *m_state;
    WindowHostDelegate& delegate = state.delegate;
    switch (message)
    {
    case WM_NCCREATE:
        return TRUE;

    case WM_SIZE:
    {
        const uint32_t width = static_cast<uint32_t>(LOWORD(lParam));
        const uint32_t height = static_cast<uint32_t>(HIWORD(lParam));
        delegate.OnSize(width, height);
        Invalidate();
        return 0;
    }

    case WM_NCCALCSIZE:
        if (wParam != FALSE)
        {
            if (IsZoomed(state.window))
            {
                MONITORINFO info{};
                info.cbSize = sizeof(info);
                if (GetMonitorInfoW(MonitorFromWindow(state.window, MONITOR_DEFAULTTONEAREST),
                                    &info) != FALSE)
                {
                    reinterpret_cast<NCCALCSIZE_PARAMS*>(lParam)->rgrc[0] = info.rcWork;
                }
            }
            return 0;
        }
        break;

    case WM_NCHITTEST:
    {
        POINT client{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        ScreenToClient(state.window, &client);
        const WindowChromeHit chrome = delegate.ChromeHitTest(client.x, client.y);
        if (chrome == WindowChromeHit::Fixed)
        {
            return HTCLIENT;
        }

        POINT screen{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        RECT windowRect{};
        GetWindowRect(state.window, &windowRect);
        const int border = static_cast<int>(6.0f * state.dpi / 96.0f);
        if (!IsZoomed(state.window))
        {
            const bool left = screen.x < windowRect.left + border;
            const bool right = screen.x >= windowRect.right - border;
            const bool top = screen.y < windowRect.top + border;
            const bool bottom = screen.y >= windowRect.bottom - border;
            if (top && left) return HTTOPLEFT;
            if (top && right) return HTTOPRIGHT;
            if (bottom && left) return HTBOTTOMLEFT;
            if (bottom && right) return HTBOTTOMRIGHT;
            if (left) return HTLEFT;
            if (right) return HTRIGHT;
            if (top) return HTTOP;
            if (bottom) return HTBOTTOM;
        }
        return chrome == WindowChromeHit::Caption ? HTCAPTION : HTCLIENT;
    }

    case WM_DPICHANGED:
    {
        state.dpi = LOWORD(wParam);
        // 指针尺寸跟着 DPI 走，自定义光标要按新尺寸重画，否则会比系统箭头小一圈。
        state.RebuildCustomCursors();
        const RECT& suggested = *reinterpret_cast<const RECT*>(lParam);
        delegate.OnDpiChanged(state.dpi,
                              { static_cast<float>(suggested.left),
                                static_cast<float>(suggested.top),
                                static_cast<float>(suggested.right),
                                static_cast<float>(suggested.bottom) });
        SetWindowPos(state.window, nullptr, suggested.left, suggested.top,
                     suggested.right - suggested.left, suggested.bottom - suggested.top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }

    case WM_GETMINMAXINFO:
    {
        const UINT dpi = GetDpiForWindow(state.window);
        const float scale = dpi != 0 ? static_cast<float>(dpi) / 96.0f : 1.0f;
        auto* info = reinterpret_cast<MINMAXINFO*>(lParam);
        info->ptMinTrackSize.x = static_cast<LONG>(state.minClientWidth * scale);
        info->ptMinTrackSize.y = static_cast<LONG>(state.minClientHeight * scale);
        return 0;
    }

    case WM_TIMER:
        switch (static_cast<UINT_PTR>(wParam))
        {
        case 1:
            delegate.OnTimer(TimerId::Caret);
            return 0;
        case 2:
            KillTimer(TimerId::Tooltip);
            delegate.OnTimer(TimerId::Tooltip);
            return 0;
        case 3:
            delegate.OnTimer(TimerId::Autosave);
            return 0;
        case 4:
            delegate.OnTimer(TimerId::SelectionAnts);
            return 0;
        default:
            break;
        }
        break;

    case kTaskWakeMessage:
        delegate.OnTaskWake();
        return 0;

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT:
    {
        PAINTSTRUCT paint{};
        BeginPaint(state.window, &paint);
        delegate.OnPaint();
        EndPaint(state.window, &paint);
        return 0;
    }

    case WM_CLOSE:
        delegate.OnCloseRequested();
        return 0;

    case WM_ACTIVATE:
        delegate.OnActivationChanged(LOWORD(wParam) != WA_INACTIVE);
        return 0;

    case WM_SETFOCUS:
        delegate.OnFocusChanged(true);
        return 0;

    case WM_KILLFOCUS:
        delegate.OnFocusChanged(false);
        return 0;

    case WM_DESTROY:
        delegate.OnDestroy();
        PostQuitMessage(0);
        return 0;

    case WM_MOUSEMOVE:
    {
        if (!state.trackingMouse)
        {
            TRACKMOUSEEVENT track{};
            track.cbSize = sizeof(track);
            track.dwFlags = TME_LEAVE;
            track.hwndTrack = state.window;
            state.trackingMouse = TrackMouseEvent(&track) != FALSE;
        }
        PointerInput in;
        in.x = static_cast<float>(GET_X_LPARAM(lParam));
        in.y = static_cast<float>(GET_Y_LPARAM(lParam));
        in.shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        delegate.OnPointerMove(in);
        return 0;
    }

    case WM_MOUSELEAVE:
        state.trackingMouse = false;
        delegate.OnPointerLeave();
        return 0;

    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN:
    {
        SetFocus(state.window);
        PointerInput in;
        in.x = static_cast<float>(GET_X_LPARAM(lParam));
        in.y = static_cast<float>(GET_Y_LPARAM(lParam));
        in.shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        in.button = message == WM_LBUTTONDOWN ? PointerButton::Left
                    : message == WM_RBUTTONDOWN ? PointerButton::Right
                                                : PointerButton::Middle;
        in.action = PointerAction::Down;
        delegate.OnPointerDown(in);
        return 0;
    }

    case WM_LBUTTONUP:
    case WM_RBUTTONUP:
    case WM_MBUTTONUP:
    {
        PointerInput in;
        in.x = static_cast<float>(GET_X_LPARAM(lParam));
        in.y = static_cast<float>(GET_Y_LPARAM(lParam));
        in.shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        in.button = message == WM_LBUTTONUP ? PointerButton::Left
                    : message == WM_RBUTTONUP ? PointerButton::Right
                                              : PointerButton::Middle;
        in.action = PointerAction::Up;
        delegate.OnPointerUp(in);
        return 0;
    }

    case WM_MOUSEWHEEL:
    {
        POINT point{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        ScreenToClient(state.window, &point);
        PointerInput in;
        in.x = static_cast<float>(point.x);
        in.y = static_cast<float>(point.y);
        in.shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        in.wheelDelta = static_cast<float>(GET_WHEEL_DELTA_WPARAM(wParam)) / WHEEL_DELTA;
        delegate.OnPointerMove(in);
        return 0;
    }

    case WM_CAPTURECHANGED:
        // 只有「别人拿走捕获」才算丢失。自己 ReleaseCapture 也会走到这里，而且是在
        // 调用方的收尾代码中途同步重入——再按「被抢走」扫一遍会话，会把刚要结束的
        // 笔画、拖拽、弹层当成意外中断再结算/作废一次。这类主动放手由调用方自己收尾。
        // 判别不能用 lParam。实测：lParam 是「拿到捕获的窗口」，自己 ReleaseCapture 时为
        // NULL；但 NULL 不能反推成「自己放的」——系统单方面收走捕获时同样可能没有接手
        // 窗口，那些情况仍然要扫一遍会话。
        if (state.selfRelease)
        {
            delegate.OnCaptureReleased();
        }
        else
        {
            delegate.OnCaptureLost();
        }
        return 0;

    case WM_CANCELMODE:
        // 系统取走当前模式（菜单跟踪、模态循环等）：把取消交给宿主收尾。
        delegate.OnPointerCancel();
        return 0;

    case WM_POINTERDOWN:
    case WM_POINTERUPDATE:
    case WM_POINTERUP:
    case WM_POINTERCAPTURECHANGED:
    {
        const UINT32 pointerId = GET_POINTERID_WPARAM(wParam);
        PenPointerInput in;
        in.pointerId = pointerId;
        in.action = message == WM_POINTERDOWN ? PenPointerAction::Down
                   : message == WM_POINTERUPDATE ? PenPointerAction::Update
                   : message == WM_POINTERUP ? PenPointerAction::Up
                                             : PenPointerAction::Cancel;
        if (message != WM_POINTERCAPTURECHANGED)
        {
            POINTER_INFO info{};
            if (!GetPointerInfo(pointerId, &info) ||
                (info.pointerType != PT_PEN && info.pointerType != PT_TOUCH))
            {
                return DefWindowProcW(state.window, message, wParam, lParam);
            }
            POINT point = info.ptPixelLocation;
            if (ScreenToClient(state.window, &point) == FALSE)
            {
                return DefWindowProcW(state.window, message, wParam, lParam);
            }
            in.x = static_cast<float>(point.x);
            in.y = static_cast<float>(point.y);
            // 触控笔移动不会带动系统光标：按下后光标（以及由它承载的画笔圆圈）
            // 会停在落笔处，看起来像不跟手。笔尖按下与移动时把光标同步过来。
            if (info.pointerType == PT_PEN &&
                (message == WM_POINTERDOWN || message == WM_POINTERUPDATE))
            {
                SetCursorPos(info.ptPixelLocation.x, info.ptPixelLocation.y);
            }
            if (info.pointerType == PT_PEN)
            {
                POINTER_PEN_INFO pen{};
                if (GetPointerPenInfo(pointerId, &pen))
                {
                    if ((pen.penMask & PEN_MASK_PRESSURE) != 0)
                    {
                        in.pressure = std::clamp(static_cast<float>(pen.pressure) / 1024.0f,
                                                 0.0f, 1.0f);
                    }
                    if ((pen.penMask & PEN_MASK_TILT_X) != 0) in.tiltX = pen.tiltX;
                    if ((pen.penMask & PEN_MASK_TILT_Y) != 0) in.tiltY = pen.tiltY;
                }
            }
            else
            {
                POINTER_TOUCH_INFO touch{};
                if (GetPointerTouchInfo(pointerId, &touch) &&
                    (touch.touchMask & TOUCH_MASK_PRESSURE) != 0)
                {
                    in.pressure = std::clamp(static_cast<float>(touch.pressure) / 1024.0f,
                                             0.0f, 1.0f);
                }
            }
        }
        return delegate.OnPenPointer(in) ? 0
                                         : DefWindowProcW(state.window, message, wParam, lParam);
    }

    case WM_SYSKEYDOWN:
    case WM_KEYDOWN:
    {
        KeyInput in;
        in.key = static_cast<unsigned>(wParam);
        const KeyModifiers modifiers = ReadModifiers();
        in.shift = modifiers.shift;
        in.control = modifiers.control;
        in.alt = modifiers.alt;
        in.system = message == WM_SYSKEYDOWN && modifiers.alt;
        return delegate.OnKeyDown(in) ? 0 : DefWindowProcW(state.window, message, wParam, lParam);
    }

    case WM_KEYUP:
    {
        KeyInput in;
        in.key = static_cast<unsigned>(wParam);
        const KeyModifiers modifiers = ReadModifiers();
        in.shift = modifiers.shift;
        in.control = modifiers.control;
        in.alt = modifiers.alt;
        return delegate.OnKeyUp(in) ? 0 : DefWindowProcW(state.window, message, wParam, lParam);
    }

    case WM_CHAR:
        return delegate.OnChar(static_cast<wchar_t>(wParam))
                   ? 0
                   : DefWindowProcW(state.window, message, wParam, lParam);

    case WM_IME_SETCONTEXT:
        if (delegate.HasTextInput())
        {
            lParam &= ~static_cast<LPARAM>(ISC_SHOWUICOMPOSITIONWINDOW);
        }
        return DefWindowProcW(state.window, message, wParam, lParam);

    case WM_IME_STARTCOMPOSITION:
        if (!delegate.HasTextInput())
        {
            return DefWindowProcW(state.window, message, wParam, lParam);
        }
        delegate.OnImeCompositionStarted();
        SyncImeWindow();
        return 0;

    case WM_IME_COMPOSITION:
    {
        if (!delegate.HasTextInput())
        {
            return DefWindowProcW(state.window, message, wParam, lParam);
        }
        HIMC context = ImmGetContext(state.window);
        if (context == nullptr)
        {
            return DefWindowProcW(state.window, message, wParam, lParam);
        }
        if ((lParam & GCS_RESULTSTR) != 0)
        {
            const std::wstring result = CompositionString(context, GCS_RESULTSTR);
            delegate.OnImeCompositionResult(result);
        }
        if ((lParam & GCS_COMPSTR) != 0)
        {
            const std::wstring composition = CompositionString(context, GCS_COMPSTR);
            if (composition.empty())
            {
                delegate.OnImeCompositionEnded();
            }
            else
            {
                delegate.OnImeCompositionUpdated(composition);
            }
        }
        ImmReleaseContext(state.window, context);
        SyncImeWindow();
        return 0;
    }

    case WM_IME_ENDCOMPOSITION:
        if (!delegate.HasTextInput())
        {
            return DefWindowProcW(state.window, message, wParam, lParam);
        }
        delegate.OnImeCompositionEnded();
        return 0;

    case WM_IME_CHAR:
        return delegate.HasTextInput() ? 0 : DefWindowProcW(state.window, message, wParam, lParam);

    case WM_SETCURSOR:
        if (LOWORD(lParam) == HTCLIENT)
        {
            POINT point{};
            GetCursorPos(&point);
            ScreenToClient(state.window, &point);
            const CursorKind kind = delegate.CursorAt(point.x, point.y);
            SetCursor(state.cursors[static_cast<size_t>(kind)]);
            return TRUE;
        }
        break;

    default:
        break;
    }
    return DefWindowProcW(state.window, message, wParam, lParam);
}

} // namespace ui::platform::win32

namespace ui
{
std::unique_ptr<WindowHost> CreateWin32WindowHost(WindowHostDelegate& delegate)
{
    return std::make_unique<platform::win32::Win32WindowHost>(delegate);
}
} // namespace ui
