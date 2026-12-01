#pragma once

#include <string>
#include <string_view>

namespace ui
{

// 一次按键组合。key 为 0 时表示只登记展示文本（例如由系统处理的 Alt+F4），
// 这类记录只用于菜单右侧文案，不参与按键匹配。
struct KeyChord
{
    unsigned key = 0;
    bool ctrl = false;
    bool shift = false;
    bool alt = false;
    std::wstring literal;

    bool Bound() const noexcept { return key != 0; }
    bool Empty() const noexcept { return key == 0 && literal.empty(); }
};

// 修饰键必须完全一致，避免 Ctrl+Shift+Z 误触发 Ctrl+Z。
bool SameChord(const KeyChord& a, const KeyChord& b) noexcept;

// 生成 "Ctrl+Shift+P" 形式的展示文本；literal 非空时原样返回。
std::wstring FormatChord(const KeyChord& chord);
// 解析 "Ctrl+Shift+P"。大小写不敏感，修饰键顺序任意。
// 无法识别的按键名返回空组合；纯文本（无修饰键且不是已知键名）按 literal 保留。
KeyChord ParseChord(std::wstring_view text);
// 规范化文本，用于冲突检测、配置键与日志。
std::wstring ChordId(const KeyChord& chord);

} // namespace ui
