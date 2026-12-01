#pragma once

#include "ui/Key.h"

#include <Windows.h>

// ui::key 的编号直接采用 Win32 虚拟键码，窗口层把 wParam 原样传给框架就是对的。
// 这个文件是两套命名唯一的相遇点：任何一处对不上都在这里编不过，而不是等到
// 运行时发现"按了没反应"。换平台时照着这张表补一份该平台的映射。
namespace ui::platform::win32
{

static_assert(key::LeftMouse == VK_LBUTTON);
static_assert(key::RightMouse == VK_RBUTTON);
static_assert(key::ControlBreak == VK_CANCEL);
static_assert(key::MiddleMouse == VK_MBUTTON);
static_assert(key::X1Mouse == VK_XBUTTON1);
static_assert(key::X2Mouse == VK_XBUTTON2);
static_assert(key::Backspace == VK_BACK);
static_assert(key::Tab == VK_TAB);
static_assert(key::Clear == VK_CLEAR);
static_assert(key::Enter == VK_RETURN);
static_assert(key::Shift == VK_SHIFT);
static_assert(key::Control == VK_CONTROL);
static_assert(key::Alt == VK_MENU);
static_assert(key::LeftShift == VK_LSHIFT);
static_assert(key::RightShift == VK_RSHIFT);
static_assert(key::LeftControl == VK_LCONTROL);
static_assert(key::RightControl == VK_RCONTROL);
static_assert(key::LeftAlt == VK_LMENU);
static_assert(key::RightAlt == VK_RMENU);
static_assert(key::Pause == VK_PAUSE);
static_assert(key::CapsLock == VK_CAPITAL);
static_assert(key::Escape == VK_ESCAPE);
static_assert(key::Space == VK_SPACE);
static_assert(key::PageUp == VK_PRIOR);
static_assert(key::PageDown == VK_NEXT);
static_assert(key::End == VK_END);
static_assert(key::Home == VK_HOME);
static_assert(key::Left == VK_LEFT);
static_assert(key::Up == VK_UP);
static_assert(key::Right == VK_RIGHT);
static_assert(key::Down == VK_DOWN);
static_assert(key::PrintScreen == VK_SNAPSHOT);
static_assert(key::Insert == VK_INSERT);
static_assert(key::Delete == VK_DELETE);
static_assert(key::Menu == VK_APPS);
static_assert(key::LeftWindows == VK_LWIN);
static_assert(key::RightWindows == VK_RWIN);
static_assert(key::OEM_102 == VK_OEM_102);

static_assert(key::Numpad0 == VK_NUMPAD0);
static_assert(key::Numpad9 == VK_NUMPAD9);
static_assert(key::NumpadMultiply == VK_MULTIPLY);
static_assert(key::NumpadAdd == VK_ADD);
static_assert(key::NumpadSubtract == VK_SUBTRACT);
static_assert(key::NumpadDecimal == VK_DECIMAL);
static_assert(key::NumpadDivide == VK_DIVIDE);

static_assert(key::F1 == VK_F1);
static_assert(key::F2 == VK_F2);
static_assert(key::F3 == VK_F3);
static_assert(key::F4 == VK_F4);
static_assert(key::F5 == VK_F5);
static_assert(key::F6 == VK_F6);
static_assert(key::F7 == VK_F7);
static_assert(key::F8 == VK_F8);
static_assert(key::F9 == VK_F9);
static_assert(key::F10 == VK_F10);
static_assert(key::F24 == VK_F24);

static_assert(key::NumLock == VK_NUMLOCK);
static_assert(key::ScrollLock == VK_SCROLL);

static_assert(key::Semicolon == VK_OEM_1);
static_assert(key::Equals == VK_OEM_PLUS);
static_assert(key::Comma == VK_OEM_COMMA);
static_assert(key::Minus == VK_OEM_MINUS);
static_assert(key::Period == VK_OEM_PERIOD);
static_assert(key::Slash == VK_OEM_2);
static_assert(key::Grave == VK_OEM_3);
static_assert(key::LeftBracket == VK_OEM_4);
static_assert(key::Backslash == VK_OEM_5);
static_assert(key::RightBracket == VK_OEM_6);
static_assert(key::Quote == VK_OEM_7);
static_assert(key::Iso102 == VK_OEM_102);

} // namespace ui::platform::win32
