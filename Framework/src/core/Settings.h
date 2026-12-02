#pragma once

#include "core/Config.h"

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace core
{

// 配置文件里的数值文本。BindCustom 的编码/解码复用这两个函数，
// 保证自定义绑定与内置绑定写出来的格式一致。
std::wstring FormatInt(int value);
std::wstring FormatFloat(float value);
// 解析失败返回 nullopt；空串与纯空白同样算失败。
std::optional<int> ParseInt(std::wstring_view text);
std::optional<float> ParseFloat(std::wstring_view text);

// 设置存储：把「键 → 变量」绑定一次，之后 Load / Save 自动遍历全部绑定。
//
// 用法（进程启动时先注册，再 Load）：
//     settings.Bind(L"tool.brush.size", m_state.brushSize, 0.0f, 1.0f);
//     settings.Bind(L"tool.active", m_state.activeTool, 0, kToolCount - 1);
//     settings.BindCustom(L"filter.blur", [&f]{ return FormatInt(f.Value()); },
//                         [&f](std::wstring_view text){ ... });
//
// 约定：
// - 文件里没有该键时变量保持原值，所以默认值只写在成员的初始化列表里；
// - 读到的值按绑定的区间收紧，手工改坏配置不会让状态非法；
// - 保存时只覆盖已绑定的键，未注册的键原样保留，新旧版本可以共用同一份文件；
// - 绑定内部存的是引用或闭包，被绑定的对象必须活得比本对象久。
//
// 这样新增一项设置只需一行 Bind，不需要记得同时改「读」和「写」两处——
// 那正是这类代码最容易漏的地方。
class Settings final
{
public:
    using Encode = std::function<std::wstring()>;
    using Decode = std::function<void(std::wstring_view)>;

    void Bind(std::wstring_view key, bool& value);
    void Bind(std::wstring_view key, int& value, int min, int max);
    void Bind(std::wstring_view key, float& value, float min, float max);
    void Bind(std::wstring_view key, std::wstring& value);
    // 自己负责编码解码：颜色、枚举、控件字段这类不是裸变量的值走这里。
    // 同一个键重复注册时以后注册的为准，重复调用是安全的。
    // 文件里没有该键时 decode 不会被调用。
    void BindCustom(std::wstring_view key, Encode encode, Decode decode);

    // 读文件并依次应用到所有绑定。文件不存在视为空配置并返回 true；
    // 只有真正的读取错误才返回 false（此时不会改动任何被绑定的变量）。
    bool Load(const std::wstring& path);
    // 把所有绑定写回同一份配置并落盘。未成功 Load 过时直接返回 false。
    bool Save();

    // 逃生口：布局树、键位表这类由别的模块自己编排的复合值，仍按原来的
    // Config 接口读写，和绑定共用同一个文件、同一次落盘。
    Config& Raw() noexcept { return m_config; }
    const Config& Raw() const noexcept { return m_config; }
    const std::wstring& Path() const noexcept { return m_config.Path(); }
    bool Empty() const noexcept { return m_config.Empty(); }
    bool Loaded() const noexcept { return m_loaded; }

private:
    struct Entry
    {
        std::wstring key;
        Encode encode;
        Decode decode;
    };

    std::vector<Entry> m_entries;
    Config m_config;
    bool m_loaded = false;
};

} // namespace core
