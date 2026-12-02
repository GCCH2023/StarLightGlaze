#include "app/ColorText.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <format>

namespace app
{

std::wstring FormatColor(const gfx::Color& color)
{
    const auto channel = [](float value) {
        return static_cast<int>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
    };
    return std::format(L"#{:02X}{:02X}{:02X}{:02X}", channel(color.r), channel(color.g),
                       channel(color.b), channel(color.a));
}

bool ParseColor(std::wstring_view text, gfx::Color& out)
{
    if (text.size() != 9 || text.front() != L'#')
    {
        return false;
    }
    unsigned int r = 0;
    unsigned int g = 0;
    unsigned int b = 0;
    unsigned int a = 0;
    const std::wstring value(text);
    if (swscanf_s(value.c_str(), L"#%2x%2x%2x%2x", &r, &g, &b, &a) != 4)
    {
        return false;
    }
    out = { static_cast<float>(r) / 255.0f, static_cast<float>(g) / 255.0f,
            static_cast<float>(b) / 255.0f, static_cast<float>(a) / 255.0f };
    return true;
}

} // namespace app
