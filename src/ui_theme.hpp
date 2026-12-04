#pragma once
#include <windows.h>
#include <rpc.h>
#include <algorithm>
#include <vector>

// rpcndr.h (pulled in by every COM/MMDevice header) does `#define small char`,
// which silently turns ui::small into `char`. Include it first so its include
// guard keeps it from returning, then drop the macro for the rest of the TU.
#ifdef small
#undef small
#endif

namespace ui {
// Palette. Names used by main.cpp stay stable; new tokens extend the system.
constexpr COLORREF Background = RGB(19, 22, 30), Surface = RGB(29, 33, 44);
constexpr COLORREF Raised = RGB(37, 43, 57), Hover = RGB(50, 57, 75), Pressed = RGB(62, 58, 92);
constexpr COLORREF Ink = RGB(236, 239, 247), Muted = RGB(150, 159, 180), Faint = RGB(92, 101, 124);
constexpr COLORREF Accent = RGB(176, 157, 255), AccentHover = RGB(194, 179, 255), AccentInk = RGB(24, 20, 44);
constexpr COLORREF Soft = RGB(37, 43, 57), Line = RGB(43, 49, 64), Green = RGB(108, 215, 195);
constexpr COLORREF Amber = RGB(245, 187, 121), Danger = RGB(246, 132, 150);
constexpr COLORREF GreenTint = RGB(26, 48, 48), AmberTint = RGB(52, 43, 32), DangerTint = RGB(60, 34, 44);
constexpr COLORREF AccentTint = RGB(46, 41, 72), MutedTint = RGB(34, 39, 52);

inline UINT dpi = 96;
inline HFONT body{}, heading{}, title{}, small{}, number{}, strong{};
inline HBRUSH surface = CreateSolidBrush(Surface);
struct Placement { HWND hwnd; int x, y, w, h; };
inline std::vector<Placement> controls;
inline int px(int value) { return MulDiv(value, static_cast<int>(dpi), 96); }
inline int px(HWND h, int value) {
    UINT d = h ? GetDpiForWindow(h) : 0;
    return MulDiv(value, static_cast<int>(d ? d : dpi), 96);
}
// "Malgun Gothic" carries both Hangul and Latin glyphs, so Korean labels and
// numbers share one baseline. Segoe UI is kept for the Latin display title.
inline HFONT makeFont(int size, int weight = FW_NORMAL, const wchar_t* face = L"맑은 고딕") {
    return CreateFontW(-px(size), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face);
}
inline void fonts() {
    for (HFONT f : {body, heading, title, small, number, strong}) if (f) DeleteObject(f);
    body = makeFont(13); heading = makeFont(17, FW_BOLD); title = makeFont(22, FW_BOLD);
    small = makeFont(12); number = makeFont(30, FW_SEMIBOLD, L"Segoe UI"); strong = makeFont(13, FW_BOLD);
}
inline RECT rect(int x, int y, int w, int h) { return {px(x), px(y), px(x+w), px(y+h)}; }
inline void fill(HDC dc, RECT r, COLORREF color) {
    HBRUSH b = CreateSolidBrush(color); FillRect(dc, &r, b); DeleteObject(b);
}
inline void round(HDC dc, RECT r, COLORREF color, int radius = 12, COLORREF border = Surface) {
    HBRUSH b = CreateSolidBrush(color); HPEN p = CreatePen(PS_SOLID, 1, border);
    auto oldB = SelectObject(dc, b); auto oldP = SelectObject(dc, p);
    RoundRect(dc, r.left, r.top, r.right, r.bottom, px(radius), px(radius));
    SelectObject(dc, oldB); SelectObject(dc, oldP); DeleteObject(b); DeleteObject(p);
}
inline void text(HDC dc, const wchar_t* text, RECT r, HFONT font, COLORREF color = Ink, UINT flags = DT_LEFT | DT_VCENTER | DT_SINGLELINE) {
    auto old = SelectObject(dc, font); SetBkMode(dc, TRANSPARENT); SetTextColor(dc, color);
    DrawTextW(dc, text, -1, &r, flags | DT_NOPREFIX); SelectObject(dc, old);
}
// Keyboard focus ring: a 2px accent outline instead of the dotted XOR rect,
// which is nearly invisible on dark surfaces.
inline void focusRing(HDC dc, RECT r, int radius = 10, COLORREF color = Accent) {
    HPEN p = CreatePen(PS_SOLID, std::max(1, px(2)), color);
    auto oldP = SelectObject(dc, p); auto oldB = SelectObject(dc, GetStockObject(NULL_BRUSH));
    RoundRect(dc, r.left, r.top, r.right, r.bottom, px(radius), px(radius));
    SelectObject(dc, oldB); SelectObject(dc, oldP); DeleteObject(p);
}
// Opts a common control into Windows' dark visual style (combo boxes use
// "DarkMode_CFD", list boxes and scroll bars "DarkMode_Explorer"). No-op on
// systems without those theme classes.
inline void darkTheme(HWND h, const wchar_t* cls = L"DarkMode_Explorer") {
    if (!h) return;
    if (HMODULE theme = LoadLibraryW(L"uxtheme.dll")) {
        using SetTheme = HRESULT (WINAPI*)(HWND, LPCWSTR, LPCWSTR);
        if (auto set = reinterpret_cast<SetTheme>(GetProcAddress(theme, "SetWindowTheme"))) set(h, cls, nullptr);
        FreeLibrary(theme);
    }
}
// True when Windows wants focus cues hidden (mouse-only interaction so far).
inline bool focusHidden(HWND h) {
    return (SendMessageW(h, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS) != 0;
}
// Small rounded status chip with a leading dot.
inline void pill(HDC dc, RECT r, const wchar_t* label, COLORREF fg, COLORREF bg, HFONT font = nullptr) {
    round(dc, r, bg, r.bottom - r.top, bg);
    const int h = r.bottom - r.top, dot = std::max(4, h / 4);
    const int cx = r.left + h / 2 + px(2), cy = (r.top + r.bottom) / 2;
    RECT d{cx - dot / 2, cy - dot / 2, cx - dot / 2 + dot, cy - dot / 2 + dot};
    round(dc, d, fg, dot, fg);
    RECT t{d.right + px(6), r.top, r.right - px(8), r.bottom};
    text(dc, label, t, font ? font : small, fg, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
}
// Shared owner-draw button so the mixer panel and every dialog look alike.
enum class Button { Secondary, Primary, Active, Danger, Quiet };
inline void drawButton(const DRAWITEMSTRUCT& d, Button kind, COLORREF behind, const wchar_t* labelOverride = nullptr) {
    const bool enabled = !(d.itemState & ODS_DISABLED), pressed = (d.itemState & ODS_SELECTED) != 0;
    POINT p{}; GetCursorPos(&p); ScreenToClient(d.hwndItem, &p);
    const bool hovered = enabled && PtInRect(&d.rcItem, p);
    COLORREF bg = Raised, fg = Ink, border = Raised;
    switch (kind) {
    case Button::Primary: bg = hovered ? AccentHover : Accent; fg = AccentInk; border = bg; break;
    case Button::Active: bg = hovered ? RGB(36, 62, 60) : GreenTint; fg = Green; border = RGB(52, 96, 90); break;
    case Button::Danger: bg = hovered ? RGB(76, 42, 54) : DangerTint; fg = Danger; border = RGB(98, 52, 66); break;
    case Button::Quiet: bg = hovered ? Hover : behind; fg = hovered ? Ink : Muted; border = bg; break;
    default: bg = hovered ? Hover : Raised; border = hovered ? RGB(66, 74, 96) : Raised; break;
    }
    if (pressed && enabled) { bg = kind == Button::Primary ? RGB(150, 130, 235) : Pressed; border = bg; }
    if (!enabled) { bg = kind == Button::Quiet ? behind : MutedTint; fg = Faint; border = bg; }
    fill(d.hDC, d.rcItem, behind);
    round(d.hDC, d.rcItem, bg, 10, border);
    wchar_t label[128]{};
    if (labelOverride) lstrcpynW(label, labelOverride, 128); else GetWindowTextW(d.hwndItem, label, 128);
    auto font = reinterpret_cast<HFONT>(SendMessageW(d.hwndItem, WM_GETFONT, 0, 0));
    text(d.hDC, label, d.rcItem, font ? font : body, fg, DT_CENTER | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    if ((d.itemState & ODS_FOCUS) && !(d.itemState & ODS_NOFOCUSRECT)) {
        RECT r = d.rcItem; InflateRect(&r, -1, -1);
        focusRing(d.hDC, r, 10, kind == Button::Primary ? Ink : Accent);
    }
}
inline void meter(HDC dc, int x, int y, int w, float value, COLORREF color) {
    value = std::clamp(value, 0.0f, 1.0f);
    constexpr int segments = 36;
    for (int i = 0; i < segments; ++i) {
        const int left = x + i*w/segments;
        fill(dc, rect(left, y, std::max(1, w/segments-3), 8),
            value > static_cast<float>(i)/segments ? (i > 32 ? RGB(230, 94, 110) : color) : Line);
    }
}
inline void layout() {
    for (auto c : controls) {
        MoveWindow(c.hwnd, px(c.x), px(c.y), px(c.w), px(c.h), TRUE);
        SendMessageW(c.hwnd, WM_SETFONT, reinterpret_cast<WPARAM>(body), TRUE);
    }
}
inline void release() {
    for (HFONT f : {body, heading, title, small, number, strong}) if (f) DeleteObject(f);
    body = heading = title = small = number = strong = nullptr;
    DeleteObject(surface);
}
}
