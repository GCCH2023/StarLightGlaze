#pragma once

#include <string>
#include <string_view>

namespace ui
{

// 剪贴板，只处理宽文本格式。
//
// 本程序的文本本就是宽字符：走 ANSI 往返会按当前代码页丢字（中文尤其），
// 而丢字是静默的。读不到文本返回 false，不抛错、也不清空剪贴板——里面可能是
// 用户刚截的图，不该被程序拿走。写入失败（另一个进程正占着剪贴板）同样返回
// false：重试会卡住界面，当作本次没复制成功即可。
//
// 实现放在 platform/<平台>/ 下，这里是框架对外的唯一门面。
bool CopyTextToClipboard(std::wstring_view text);
bool ClipboardHasText();
bool ReadClipboardText(std::wstring* out);

} // namespace ui
