#pragma once

// 框架的按键词表。
//
// 数值刻意沿用 Win32 虚拟键码的编号：窗口层拿到的 wParam 原样传进来就是对的值，
// 调用点不必在每次按键都做一次翻译。这条约定不是口头约定——ui/platform/win32/Keys.h
// 把两者逐个钉在编译期，谁改了编号都编不过。换平台时只需要在那里补一张映射表。
namespace ui::key
{

inline constexpr unsigned LeftMouse = 0x01;
inline constexpr unsigned RightMouse = 0x02;
inline constexpr unsigned ControlBreak = 0x03;
inline constexpr unsigned MiddleMouse = 0x04;
inline constexpr unsigned X1Mouse = 0x05;
inline constexpr unsigned X2Mouse = 0x06;
inline constexpr unsigned Backspace = 0x08;
inline constexpr unsigned Tab = 0x09;
inline constexpr unsigned Clear = 0x0C;
inline constexpr unsigned Enter = 0x0D;
inline constexpr unsigned Shift = 0x10;
inline constexpr unsigned Control = 0x11;
inline constexpr unsigned Alt = 0x12; // 单独按下时用于进入菜单栏焦点
inline constexpr unsigned LeftShift = 0xA0;
inline constexpr unsigned RightShift = 0xA1;
inline constexpr unsigned LeftControl = 0xA2;
inline constexpr unsigned RightControl = 0xA3;
inline constexpr unsigned LeftAlt = 0xA4;
inline constexpr unsigned RightAlt = 0xA5;
inline constexpr unsigned Pause = 0x13;
inline constexpr unsigned CapsLock = 0x14;
inline constexpr unsigned Escape = 0x1B;
inline constexpr unsigned Space = 0x20;
inline constexpr unsigned PageUp = 0x21;
inline constexpr unsigned PageDown = 0x22;
inline constexpr unsigned End = 0x23;
inline constexpr unsigned Home = 0x24;
inline constexpr unsigned Left = 0x25;
inline constexpr unsigned Up = 0x26;
inline constexpr unsigned Right = 0x27;
inline constexpr unsigned Down = 0x28;
inline constexpr unsigned PrintScreen = 0x2C;
inline constexpr unsigned Insert = 0x2D;
inline constexpr unsigned Delete = 0x2E;
inline constexpr unsigned Menu = 0x5D; // 上下文菜单键
inline constexpr unsigned LeftWindows = 0x5B;
inline constexpr unsigned RightWindows = 0x5C;
inline constexpr unsigned OEM_102 = 0xE2;

inline constexpr unsigned Numpad0 = 0x60;
inline constexpr unsigned Numpad1 = 0x61;
inline constexpr unsigned Numpad2 = 0x62;
inline constexpr unsigned Numpad3 = 0x63;
inline constexpr unsigned Numpad4 = 0x64;
inline constexpr unsigned Numpad5 = 0x65;
inline constexpr unsigned Numpad6 = 0x66;
inline constexpr unsigned Numpad7 = 0x67;
inline constexpr unsigned Numpad8 = 0x68;
inline constexpr unsigned Numpad9 = 0x69;
inline constexpr unsigned NumpadMultiply = 0x6A;
inline constexpr unsigned NumpadAdd = 0x6B;
inline constexpr unsigned NumpadSubtract = 0x6D;
inline constexpr unsigned NumpadDecimal = 0x6E;
inline constexpr unsigned NumpadDivide = 0x6F;

// 功能键连续 24 个，键名文本按 F1 偏移算出来。
inline constexpr unsigned F1 = 0x70;
inline constexpr unsigned F2 = 0x71;
inline constexpr unsigned F3 = 0x72;
inline constexpr unsigned F4 = 0x73;
inline constexpr unsigned F5 = 0x74;
inline constexpr unsigned F6 = 0x75;
inline constexpr unsigned F7 = 0x76;
inline constexpr unsigned F8 = 0x77;
inline constexpr unsigned F9 = 0x78;
inline constexpr unsigned F10 = 0x79;
inline constexpr unsigned F24 = 0x87;

inline constexpr unsigned NumLock = 0x90;
inline constexpr unsigned ScrollLock = 0x91;

// 主键区右侧的符号键，按位置命名（各语言配列不同，物理位置不变）。
inline constexpr unsigned Semicolon = 0xBA; // VK_OEM_1
inline constexpr unsigned Equals = 0xBB; // VK_OEM_PLUS
inline constexpr unsigned Comma = 0xBC;
inline constexpr unsigned Minus = 0xBD; // VK_OEM_MINUS
inline constexpr unsigned Period = 0xBE;
inline constexpr unsigned Slash = 0xBF;
inline constexpr unsigned Grave = 0xC0; // VK_OEM_3
inline constexpr unsigned LeftBracket = 0xDB; // VK_OEM_4
inline constexpr unsigned Backslash = 0xDC; // VK_OEM_5
inline constexpr unsigned RightBracket = 0xDD; // VK_OEM_6
inline constexpr unsigned Quote = 0xDE; // VK_OEM_7
// ISO 配列多出来的那颗键（反斜杠与竖线的位置）。
inline constexpr unsigned Iso102 = 0xE2;

} // namespace ui::key
