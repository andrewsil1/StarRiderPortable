#pragma once
#include <windows.h>

namespace sr::windows_host {
// The UI thread owns HWND mode changes. DXGI automatic Alt+Enter stays disabled:
// borderless mode retains the desktop mode and the presenter's 4:3 viewport.
struct WindowMode {
    bool fullscreen=false;
    WINDOWPLACEMENT placement{sizeof(WINDOWPLACEMENT)};
    LONG_PTR style=0,extended_style=0;

    bool fit_monitor(HWND window) const {
        MONITORINFO monitor{sizeof(monitor)};
        if(!GetMonitorInfo(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&monitor))return false;
        return SetWindowPos(window,nullptr,monitor.rcMonitor.left,monitor.rcMonitor.top,
            monitor.rcMonitor.right-monitor.rcMonitor.left,monitor.rcMonitor.bottom-monitor.rcMonitor.top,
            SWP_NOZORDER|SWP_FRAMECHANGED)!=FALSE;
    }
    bool set_fullscreen(HWND window,bool enabled) {
        if(enabled==fullscreen)return true;
        if(enabled) {
            if(!GetWindowPlacement(window,&placement))return false;
            style=GetWindowLongPtr(window,GWL_STYLE);
            extended_style=GetWindowLongPtr(window,GWL_EXSTYLE);
            SetWindowLongPtr(window,GWL_STYLE,(style&~WS_OVERLAPPEDWINDOW)|WS_POPUP);
            fullscreen=true;
            if(fit_monitor(window))return true;
            // Restore the original mode if monitor selection or sizing fails.
            fullscreen=false;
            SetWindowLongPtr(window,GWL_STYLE,style);
            SetWindowPlacement(window,&placement);
            SetWindowPos(window,nullptr,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_FRAMECHANGED);
            return false;
        }
        fullscreen=false;
        SetWindowLongPtr(window,GWL_STYLE,style);
        SetWindowLongPtr(window,GWL_EXSTYLE,extended_style);
        const bool restored=SetWindowPlacement(window,&placement)!=FALSE;
        return SetWindowPos(window,nullptr,0,0,0,0,
            SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_FRAMECHANGED)!=FALSE && restored;
    }
    bool handle_key(HWND window,UINT message,WPARAM key,LPARAM flags) {
        if(key!=VK_RETURN || !(flags&(LPARAM(1)<<29)))return false;
        // TranslateMessage also posts a system character; consume it so the
        // shortcut does not trigger DefWindowProc's menu/system beep.
        if(message==WM_SYSCHAR)return true;
        if(message!=WM_SYSKEYDOWN)return false;
        // Ignore key repeat: one mode change per physical Alt+Enter press.
        if(!(flags&(LPARAM(1)<<30)))set_fullscreen(window,!fullscreen);
        return true;
    }
};
}
