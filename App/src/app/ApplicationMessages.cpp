#include "app/Application.h"

#include "app/ApplicationInternal.h"

#include "ui/Key.h"

namespace app
{

bool Application::OnPointerMove(const ui::PointerInput& in)
{
    if (in.wheelDelta != 0.0f)
    {
        // 滚轮在当前布局与面板上就地消费，不做悬停命中。
        HandleMouseWheel(in);
        return true;
    }
    return HandlePointerMove(in);
}

bool Application::OnPointerLeave()
{
    return HandlePointerLeave();
}

bool Application::OnPointerDown(const ui::PointerInput& in)
{
    switch (in.button)
    {
    case ui::PointerButton::Left:
        return HandleLeftButtonDown(in);
    case ui::PointerButton::Right:
        HandleRightButtonDown(in);
        return true;
    case ui::PointerButton::Middle:
        HandleMiddleButtonDown(in);
        return true;
    case ui::PointerButton::None:
        break;
    }
    return false;
}

bool Application::OnPointerUp(const ui::PointerInput& in)
{
    switch (in.button)
    {
    case ui::PointerButton::Left:
        return HandleLeftButtonUp(in);
    case ui::PointerButton::Middle:
        HandleMiddleButtonUp();
        return true;
    case ui::PointerButton::Right:
        if (m_rightSampling)
        {
            m_rightSampling = false;
            m_windowHost->RefreshCursor();
        }
        break;
    case ui::PointerButton::None:
        break;
    }
    return false;
}

void Application::OnPointerCancel()
{
    // 系统取走当前模式时与捕获丢失同一条收尾路径：已经落在画布上的笔迹照样结算，
    // 面板/菜单/对话框的拖动一并作废，最后归还可能残留的鼠标捕获。
    HandlePointerCaptureChanged();
    m_windowHost->Capture(false);
    Invalidate();
}

void Application::OnCaptureLost()
{
    HandlePointerCaptureChanged();
}

void Application::OnCaptureReleased()
{
    // 自己放掉捕获：发起方已经在自己的流程里把会话收好了，这里不能重扫一遍
    // （那会把刚要结束的笔画、拖拽、弹层当成意外中断再处理一次）。只兜掉可能
    // 与捕获一起残留的按下态，避免控件一直亮着。
    if (m_uiHost.Widgets().Pressed() != ui::kNoWidget)
    {
        m_uiHost.Widgets().SetPressed(ui::kNoWidget);
        Invalidate();
    }
}

bool Application::OnPenPointer(const ui::PenPointerInput& in)
{
    return HandlePenPointer(in);
}

bool Application::OnKeyDown(const ui::KeyInput& in)
{
    if (in.system)
    {
        if (m_appUi.keymap.IsOpen() && m_appUi.keymap.OnKey(in))
        {
            if (m_appUi.keymap.IsOpen())
            {
                StartCaretBlink();
            }
            AfterKeymapInput();
            return true;
        }
        if (m_appUi.dialog.IsOpen() || m_appUi.renameEdit.IsActive() || m_appUi.blendCombo.IsOpen() ||
            m_appUi.colorPicker.IsOpen())
        {
            return false;
        }
        // 调直径手势是模态的：拖动期间 Ctrl+Alt 必然按住，W/S/N 等系统键组合
        // 不能再去触发菜单焦点或快捷键（否则会在拖动中途关闭、保存或切换文档）。
        if (m_brushSizeDrag)
        {
            return true;
        }
        // Ctrl+Alt 是应用手势（拖动调笔刷直径等）：此时 Alt 不该把菜单条焦点抢过去，
        // 也不能放回 DefWindowProc，否则系统会把这次按下当成激活菜单。
        if (in.key == ui::key::Alt && in.control)
        {
            m_windowHost->RefreshCursor();
            return true;
        }
        if (in.key == ui::key::Alt)
        {
            if (m_appUi.contextMenu.IsOpen())
            {
                CloseContextMenu();
            }
            else
            {
                m_appUi.menu.HandleKey(ui::key::Alt);
                m_appUi.popups.NotifyOpened(&m_appUi.menu);
            }
            // Alt 单独按下就切到临时取色态：光标立刻变成滴管，不等鼠标移动。
            m_windowHost->RefreshCursor();
            return true;
        }
        int index = -1;
        // 带 Ctrl 的字母让给快捷键与应用手势：Ctrl+Alt+S 这类组合不该先被助记键
        // 截去开菜单。Alt 单独按下已在上面处理，Alt+字母仍走系统习惯。
        if (!in.control && in.key >= L'A' && in.key <= L'Z')
        {
            for (int i = 0; i < app::kMenuCount; ++i)
            {
                if (app::kMenuMnemonics[i] == static_cast<wchar_t>(in.key))
                {
                    index = i;
                    break;
                }
            }
        }
        if (index >= 0)
        {
            m_appUi.popups.Open(&m_appUi.menu, [&]
            {
                m_appUi.menu.FocusBar(index);
                m_appUi.menu.OpenBar(index);
            });
            return true;
        }
        if (HandleShortcut(in))
        {
            return true;
        }
        // Ctrl+Alt+字母 是应用手势的键盘前缀（配合调直径这类拖动），没命中快捷键也
        // 吞掉：放回系统会被当成菜单激活或弹出提示音。
        if (in.control && in.alt)
        {
            return true;
        }
        return false;
    }

    if (m_appUi.contextMenu.IsOpen())
    {
        const auto result = m_appUi.contextMenu.HandleKey(in.key);
        if (result == ui::ContextMenu::KeyResult::Handled)
        {
            return true;
        }
    }
    return HandleGestureKey(in.key) || HandleTextInputKey(in) ||
           HandleMenuKey(in) || HandlePanelWidgetKey(in);
}

bool Application::OnKeyUp(const ui::KeyInput& in)
{
    // 松开 Alt 退出临时取色：立刻恢复工具光标，不等下一次鼠标移动。
    if (in.key == ui::key::Alt)
    {
        m_windowHost->RefreshCursor();
    }
    return false;
}

bool Application::OnChar(wchar_t ch)
{
    if (m_appUi.keymap.IsOpen() && m_appUi.keymap.IsCapturing())
    {
        return true;
    }
    if (m_appUi.dialog.IsOpen() && m_appUi.colorPicker.IsOpen())
    {
        return true;
    }
    const bool keymapInput = m_textInput.ActiveTarget() == &m_appUi.keymap;
    const bool handled = m_textInput.OnChar(ch);
    if (handled && keymapInput)
    {
        if (m_appUi.keymap.IsOpen())
        {
            StartCaretBlink();
        }
        AfterKeymapInput();
    }
    return handled;
}

void Application::OnImeCompositionStarted()
{
    BeginImeComposition();
}

void Application::OnImeCompositionUpdated(std::wstring_view composition)
{
    UpdateImeComposition(composition);
}

void Application::OnImeCompositionResult(std::wstring_view result)
{
    CommitImeComposition(result);
}

void Application::OnImeCompositionEnded()
{
    CancelImeComposition();
}

} // namespace app
