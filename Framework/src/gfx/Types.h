#pragma once

namespace gfx
{

struct Color
{
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    float a = 0.0f;
};

// 四边形四角 UV，顺序为左上、右上、左下、右下。
// 轴对齐贴图用 Rect 即可；90° 旋转或镜像后四角 UV 不再构成矩形，用这个结构。
struct QuadUv
{
    float u[4] = { 0.0f, 1.0f, 0.0f, 1.0f };
    float v[4] = { 0.0f, 0.0f, 1.0f, 1.0f };
};

struct Point
{
    int x = 0;
    int y = 0;
};

// 以物理像素为单位的矩形（左上/右下），与 Win32 RECT 的取值习惯一致。
struct Rect
{
    float left = 0.0f;
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;

    float Width() const noexcept { return right - left; }
    float Height() const noexcept { return bottom - top; }
    bool IsEmpty() const noexcept { return right <= left || bottom <= top; }
    bool Contains(float x, float y) const noexcept
    {
        return x >= left && x < right && y >= top && y < bottom;
    }
};

struct NativeWindow
{
    void* handle = nullptr;

    explicit operator bool() const noexcept { return handle != nullptr; }
};

} // namespace gfx
