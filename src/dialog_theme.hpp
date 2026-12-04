#pragma once
#include "ui_theme.hpp"
#include <commctrl.h>
#include <map>

namespace dialog_theme {
// Text tone for STATIC controls and button role for BUTTON controls. Stored in
// the child's GWLP_USERDATA, which neither control class uses itself.
enum Tone : LONG_PTR { Normal = 0, Hint = 1, Title = 2, Good = 3, Warn = 4, Error = 5, Primary = 10, Danger = 11, Quiet = 12 };
struct Brushes {
    HBRUSH background = CreateSolidBrush(ui::Background);
    HBRUSH field = CreateSolidBrush(ui::Surface);
    ~Brushes() { DeleteObject(background); DeleteObject(field); }
};
inline Brushes brushes;
inline void tone(HWND control, Tone value) {
    if (!control) return;
    SetWindowLongPtrW(control, GWLP_USERDATA, value);
    InvalidateRect(control, nullptr, TRUE);
}
inline void tone(HWND dialog, int id, Tone value) { tone(GetDlgItem(dialog, id), value); }
inline Tone toneOf(HWND control) { return static_cast<Tone>(GetWindowLongPtrW(control, GWLP_USERDATA)); }
inline COLORREF toneColor(Tone t) {
    switch (t) {
    case Hint: return ui::Muted;
    case Good: return ui::Green;
    case Warn: return ui::Amber;
    case Error: return ui::Danger;
    default: return ui::Ink;
    }
}
// Fonts for dialogs that move to a monitor with another DPI than the main window.
inline HFONT fontFor(UINT dpi, bool bold = false) {
    static std::map<UINT, std::pair<HFONT, HFONT>> cache;
    if (dpi == ui::dpi) return bold ? ui::strong : ui::body;
    auto& slot = cache[dpi];
    if (!slot.first) {
        const UINT saved = ui::dpi; ui::dpi = dpi;
        slot.first = ui::makeFont(13); slot.second = ui::makeFont(13, FW_BOLD);
        ui::dpi = saved;
    }
    return bold ? slot.second : slot.first;
}
inline void titleBar(HWND h) {
    if (HMODULE dwm = LoadLibraryW(L"dwmapi.dll")) {
        using SetAttribute = HRESULT (WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
        auto set = reinterpret_cast<SetAttribute>(GetProcAddress(dwm, "DwmSetWindowAttribute"));
        if (set) {
            BOOL enabled = TRUE; set(h, 20, &enabled, sizeof(enabled));      // DWMWA_USE_IMMERSIVE_DARK_MODE
            COLORREF caption = ui::Background, border = ui::Line;
            set(h, 35, &caption, sizeof(caption));                           // DWMWA_CAPTION_COLOR (Win11)
            set(h, 34, &border, sizeof(border));                             // DWMWA_BORDER_COLOR (Win11)
        }
        FreeLibrary(dwm);
    }
}
inline void initialize(HWND h, int height) {
    titleBar(h);
    RECT r{0, 0, ui::px(480), ui::px(MulDiv(height, 14, 10))};
    AdjustWindowRectExForDpi(&r, static_cast<DWORD>(GetWindowLongPtrW(h, GWL_STYLE)), FALSE,
        static_cast<DWORD>(GetWindowLongPtrW(h, GWL_EXSTYLE)), ui::dpi);
    HWND owner = GetAncestor(GetWindow(h, GW_OWNER), GA_ROOT);
    RECT parent{}; GetWindowRect(owner, &parent);
    MONITORINFO monitor{}; monitor.cbSize = sizeof(monitor);
    GetMonitorInfoW(MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST), &monitor);
    int width = r.right-r.left, tall = r.bottom-r.top;
    int x = parent.left+(parent.right-parent.left-width)/2, y=parent.top+(parent.bottom-parent.top-tall)/2;
    x=std::max<int>(monitor.rcWork.left,std::min<int>(x,monitor.rcWork.right-width));
    y=std::max<int>(monitor.rcWork.top,std::min<int>(y,monitor.rcWork.bottom-tall));
    SetWindowPos(h,nullptr,x,y,width,tall,SWP_NOZORDER|SWP_NOACTIVATE);
    SendMessageW(h, DM_SETDEFID, IDOK, 0);
    // Start with focus cues hidden; the first keyboard navigation reveals them.
    SendMessageW(h, WM_CHANGEUISTATE, MAKEWPARAM(UIS_INITIALIZE, 0), 0);
}
inline LRESULT CALLBACK hover(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    if(m==BM_SETSTYLE) return DefSubclassProc(h,m,(w & ~BS_TYPEMASK)|BS_OWNERDRAW,l);
    if(m==WM_MOUSEMOVE) {
        TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,h,0}; TrackMouseEvent(&track); InvalidateRect(h,nullptr,FALSE);
    } else if(m==WM_MOUSELEAVE || m==WM_ENABLE) InvalidateRect(h,nullptr,FALSE);
    return DefSubclassProc(h,m,w,l);
}
// Paints a centred, muted message inside a list box while it has no items.
inline LRESULT CALLBACK emptyList(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
    if ((m == WM_PAINT || m == WM_PRINTCLIENT) && SendMessageW(h, LB_GETCOUNT, 0, 0) == 0) {
        PAINTSTRUCT ps{}; HDC dc = m==WM_PAINT ? BeginPaint(h,&ps) : reinterpret_cast<HDC>(w);
        RECT r{}; GetClientRect(h, &r); ui::fill(dc, r, ui::Surface);
        auto* message = reinterpret_cast<const wchar_t*>(GetPropW(h, L"PortableMixer.Empty"));
        if (!message) message = reinterpret_cast<const wchar_t*>(data);
        if (message) {
            const int pad = ui::px(h, 18);
            RECT t{r.left + pad, r.top, r.right - pad, r.bottom};
            auto font = reinterpret_cast<HFONT>(SendMessageW(h, WM_GETFONT, 0, 0));
            RECT measure = t;
            auto old = SelectObject(dc, font ? font : ui::body);
            DrawTextW(dc, message, -1, &measure, DT_CENTER | DT_WORDBREAK | DT_CALCRECT | DT_NOPREFIX);
            SelectObject(dc, old);
            const int height = measure.bottom - measure.top;
            t.top = r.top + std::max(0L, (r.bottom - r.top - height) / 2); t.bottom = t.top + height;
            ui::text(dc, message, t, font ? font : ui::body, ui::Muted, DT_CENTER | DT_WORDBREAK);
        }
        if(m==WM_PAINT) EndPaint(h,&ps);
        return 0;
    }
    if (m == WM_ERASEBKGND && SendMessageW(h, LB_GETCOUNT, 0, 0) == 0) return 1;
    if (m == LB_RESETCONTENT || m == LB_DELETESTRING) InvalidateRect(h, nullptr, TRUE);
    if (m == WM_NCDESTROY) { RemovePropW(h, L"PortableMixer.Empty"); RemoveWindowSubclass(h, emptyList, 7); }
    return DefSubclassProc(h, m, w, l);
}
// `message` must outlive the list box (a string literal or dialog-owned string).
inline void setEmptyText(HWND list, const wchar_t* message) {
    if (!list) return;
    SetPropW(list, L"PortableMixer.Empty", const_cast<wchar_t*>(message));
    SetWindowSubclass(list, emptyList, 7, 0);
    InvalidateRect(list, nullptr, TRUE);
}
inline ui::Button roleOf(const DRAWITEMSTRUCT& d) {
    switch (toneOf(d.hwndItem)) {
    case Primary: return ui::Button::Primary;
    case Danger: return ui::Button::Danger;
    case Quiet: return ui::Button::Quiet;
    default: return d.CtlID == IDOK ? ui::Button::Primary : ui::Button::Secondary;
    }
}
// Rescales hand-placed children when a dialog crosses monitors of different DPI.
inline void rescale(HWND h, UINT from, UINT to, const RECT& suggested) {
    if (!from || from == to) return;
    HDWP batch = BeginDeferWindowPos(16);
    for (HWND c = GetWindow(h, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        RECT r{}; GetWindowRect(c, &r); MapWindowPoints(nullptr, h, reinterpret_cast<POINT*>(&r), 2);
        const int x = MulDiv(r.left, to, from), y = MulDiv(r.top, to, from);
        const int w = MulDiv(r.right - r.left, to, from), hgt = MulDiv(r.bottom - r.top, to, from);
        wchar_t type[32]{}; GetClassNameW(c, type, 32);
        const bool bold = toneOf(c) == Title && wcscmp(type, L"Static") == 0;
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(fontFor(to, bold)), FALSE);
        if (wcscmp(type, L"ListBox") == 0 && (GetWindowLongPtrW(c, GWL_STYLE) & LBS_OWNERDRAWFIXED)) {
            const auto item = SendMessageW(c, LB_GETITEMHEIGHT, 0, 0);
            if (item > 0) SendMessageW(c, LB_SETITEMHEIGHT, 0, MulDiv(static_cast<int>(item), to, from));
        }
        if (batch) batch = DeferWindowPos(batch, c, nullptr, x, y, w, hgt, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (batch) EndDeferWindowPos(batch);
    SetWindowPos(h, nullptr, suggested.left, suggested.top, suggested.right - suggested.left,
        suggested.bottom - suggested.top, SWP_NOZORDER | SWP_NOACTIVATE);
    InvalidateRect(h, nullptr, TRUE);
}
inline INT_PTR handle(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch(msg) {
    case WM_ERASEBKGND: { RECT r{}; GetClientRect(h,&r); ui::fill(reinterpret_cast<HDC>(wp),r,ui::Background); return TRUE; }
    case WM_CTLCOLORDLG: return reinterpret_cast<INT_PTR>(brushes.background);
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX:
    case WM_CTLCOLORSTATIC: {
        HDC dc=reinterpret_cast<HDC>(wp); HWND control=reinterpret_cast<HWND>(lp);
        wchar_t type[32]{}; GetClassNameW(control,type,32);
        bool field=wcscmp(type,L"Edit")==0 || msg==WM_CTLCOLORLISTBOX;
        const bool readOnly=field && (GetWindowLongPtrW(control,GWL_STYLE)&ES_READONLY);
        SetTextColor(dc,field ? (readOnly ? ui::Muted : ui::Ink) : toneColor(toneOf(control)));
        SetBkColor(dc,field ? ui::Surface : ui::Background);
        return reinterpret_cast<INT_PTR>(field ? brushes.field : brushes.background);
    }
    case WM_DPICHANGED: {
        // Children were created at ui::dpi; later moves track the last applied DPI.
        const auto stored=reinterpret_cast<UINT_PTR>(GetPropW(h,L"PortableMixer.Dpi"));
        const UINT from=stored ? static_cast<UINT>(stored) : ui::dpi, to=HIWORD(wp);
        rescale(h,from,to,*reinterpret_cast<RECT*>(lp));
        SetPropW(h,L"PortableMixer.Dpi",reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(to)));
        SetWindowLongPtrW(h,DWLP_MSGRESULT,0); return TRUE;
    }
    case WM_NCDESTROY: RemovePropW(h,L"PortableMixer.Dpi"); return FALSE;
    case WM_UPDATEUISTATE: InvalidateRect(h,nullptr,FALSE); return FALSE;
    case WM_DRAWITEM: {
        auto& d=*reinterpret_cast<DRAWITEMSTRUCT*>(lp);
        if(d.CtlType!=ODT_BUTTON) return FALSE;
        ui::drawButton(d,roleOf(d),ui::Background);
        return TRUE;
    }
    }
    return FALSE;
}
} // namespace dialog_theme
