#pragma once
#include <windows.h>
#include <commdlg.h>
#include <tlhelp32.h>
#include <algorithm>
#include <string>
#include <vector>
#include "session_mixer.hpp"
#include "app_icons.hpp"
#include "dialog_theme.hpp"

// UI-only dialogs. No capture, network, or encoder ownership lives here.
namespace mixer_dialogs {
struct Program { DWORD pid = 0; std::wstring name; app_icons::Image icon{}; bool playing = false; std::wstring key; bool added=false; };
struct BroadcastSettings { std::wstring file, address, key; };
inline std::wstring value(HWND dialog, int id) {
    HWND item = GetDlgItem(dialog, id);
    int n = GetWindowTextLengthW(item);
    std::wstring text(static_cast<size_t>(n) + 1, L'\0');
    GetWindowTextW(item, text.data(), n + 1); text.resize(n); return text;
}
inline HWND item(HWND parent, const wchar_t* type, const wchar_t* label, DWORD style,
                 int x, int y, int w, int h, int id = 0) {
    RECT r{ui::px(MulDiv(x,14,10)),ui::px(MulDiv(y,14,10)),ui::px(MulDiv(x+w,14,10)),ui::px(MulDiv(y+h,14,10))};
    bool button=wcscmp(type,L"BUTTON")==0;
    if(button) style=(style & ~BS_TYPEMASK)|BS_OWNERDRAW;
    HWND result = CreateWindowExW(0, type, label, WS_VISIBLE | WS_CHILD | style,
        r.left, r.top, r.right-r.left, r.bottom-r.top, parent,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
    SendMessageW(result, WM_SETFONT, reinterpret_cast<WPARAM>(ui::body), TRUE);
    if(button) SetWindowSubclass(result,dialog_theme::hover,1,0);
    if(wcscmp(type,WC_COMBOBOXW)==0) ui::darkTheme(result,L"DarkMode_CFD");
    else if(wcscmp(type,L"LISTBOX")==0) ui::darkTheme(result);
    if(wcscmp(type,L"EDIT")==0) SendMessageW(result,EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,MAKELPARAM(ui::px(8),ui::px(8)));
    return result;
}
inline INT_PTR modal(HWND owner, DLGPROC proc, void* state, short height) {
    struct Template { DLGTEMPLATE dialog; WORD menu, cls, title; } data{};
    data.dialog.style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_CENTER;
    data.dialog.cx = 340; data.dialog.cy = height;
    return DialogBoxIndirectParamW(GetModuleHandleW(nullptr), &data.dialog, owner, proc,
                                  reinterpret_cast<LPARAM>(state));
}
struct Picker { Program selected; std::vector<Program> programs; app_icons::Cache icons; std::vector<std::wstring> excluded; };
inline bool canAdd(HWND h,const Picker& state) {
    auto index=SendDlgItemMessageW(h,10,LB_GETCURSEL,0,0);
    return index>=0 && static_cast<size_t>(index)<state.programs.size() && !state.programs[static_cast<size_t>(index)].added;
}
inline void populate(HWND h, Picker& state) {
    state.programs.clear(); SendDlgItemMessageW(h, 10, LB_RESETCONTENT, 0, 0);
    std::vector<sessions::Channel> channels;
    const HRESULT hr = sessions::enumerate(channels);
    for (const auto& c : channels) {
        if (!c.pid) continue;
        auto key=sessions::applicationKey(c);
        if (std::none_of(state.programs.begin(), state.programs.end(), [&](const Program& p) { return p.key == key; })) {
            bool added=std::find(state.excluded.begin(),state.excluded.end(),key)!=state.excluded.end();
            state.programs.push_back({c.pid,c.name,state.icons.get(c.pid),c.playing,key,added});
        }
    }
    const size_t available=static_cast<size_t>(std::count_if(state.programs.begin(),state.programs.end(),[](const Program& p){return !p.added;}));
    std::wstring status=FAILED(hr) ? L"오디오 세션을 읽지 못했습니다. 오디오 장치 연결을 확인한 뒤 새로고침하세요." :
        state.programs.empty() ? L"소리를 낸 적이 있는 앱이 아직 없습니다." :
        available==0 ? L"표시된 앱은 모두 믹서에 추가되어 있습니다." :
        L"추가할 수 있는 앱 "+std::to_wstring(available)+L"개 · 일시정지한 앱도 선택할 수 있습니다.";
    SetDlgItemTextW(h, 12, status.c_str());
    dialog_theme::tone(h, 12, FAILED(hr) ? dialog_theme::Error : available ? dialog_theme::Hint : dialog_theme::Warn);
    // Addable apps first, apps currently making sound before idle ones, then by name.
    std::sort(state.programs.begin(), state.programs.end(), [](const Program& a, const Program& b) {
        if (a.added != b.added) return !a.added;
        if (a.playing != b.playing) return a.playing;
        int cmp = _wcsicmp(a.name.c_str(), b.name.c_str()); return cmp ? cmp < 0 : a.pid < b.pid;
    });
    bool selected=false;
    for (const auto& program : state.programs) {
        // The string is what screen readers announce for the owner-drawn row.
        auto label = program.name + (program.added ? L", 이미 추가됨" : program.playing ? L", 재생 중" : L", 대기");
        auto index = SendDlgItemMessageW(h, 10, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
        if (program.pid == state.selected.pid) { SendDlgItemMessageW(h, 10, LB_SETCURSEL, index, 0); selected=true; }
    }
    // Pre-select the first addable app so Enter adds it immediately.
    if (!selected && !state.programs.empty() && !state.programs.front().added)
        SendDlgItemMessageW(h, 10, LB_SETCURSEL, 0, 0);
    EnableWindow(GetDlgItem(h, IDOK), canAdd(h,state));
}
inline INT_PTR CALLBACK pickerProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    auto* state = reinterpret_cast<Picker*>(GetWindowLongPtrW(h, DWLP_USER));
    if (msg == WM_INITDIALOG) {
        state = reinterpret_cast<Picker*>(lp); SetWindowLongPtrW(h, DWLP_USER, lp);
        SetWindowTextW(h, L"프로그램 추가");
        dialog_theme::initialize(h,265);
        HWND heading=item(h, L"STATIC", L"믹서에 추가할 앱을 선택하세요", 0, 12, 8, 316, 16);
        SendMessageW(heading, WM_SETFONT, reinterpret_cast<WPARAM>(ui::strong), TRUE);
        dialog_theme::tone(heading, dialog_theme::Title);
        item(h, L"STATIC", L"", SS_ENDELLIPSIS, 12, 27, 316, 18, 12);
        HWND list=item(h, L"LISTBOX", L"", WS_VSCROLL | WS_TABSTOP | LBS_NOTIFY | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT, 12, 50, 316, 171, 10);
        SendMessageW(list,LB_SETITEMHEIGHT,0,ui::px(52));
        dialog_theme::setEmptyText(list, L"표시할 앱이 없습니다.\n\n믹스할 앱에서 소리를 한 번 재생한 뒤\n‘새로고침’을 누르세요.");
        item(h, L"BUTTON", L"새로고침", WS_TABSTOP, 12, 231, 70, 22, 11);
        item(h, L"BUTTON", L"추가", WS_TABSTOP | BS_DEFPUSHBUTTON, 176, 231, 70, 22, IDOK);
        item(h, L"BUTTON", L"취소", WS_TABSTOP, 258, 231, 70, 22, IDCANCEL);
        populate(h, *state); SetFocus(list); return FALSE;
    }
    if(msg==WM_MEASUREITEM) { reinterpret_cast<MEASUREITEMSTRUCT*>(lp)->itemHeight=ui::px(h,52); return TRUE; }
    if(msg==WM_DRAWITEM && state) {
        auto& d=*reinterpret_cast<DRAWITEMSTRUCT*>(lp);
        if(d.CtlID==10) {
            auto s=[&](int v){ return ui::px(d.hwndItem,v); };
            ui::fill(d.hDC,d.rcItem,ui::Surface);
            if(d.itemID!=static_cast<UINT>(-1) && d.itemID<state->programs.size()) {
                const auto& program=state->programs[d.itemID];
                RECT r=d.rcItem; InflateRect(&r,-s(4),-s(2));
                const bool selected=(d.itemState&ODS_SELECTED)!=0, focused=GetFocus()==d.hwndItem;
                const COLORREF fill=selected ? (focused ? ui::AccentTint : ui::Raised) : ui::Surface;
                ui::round(d.hDC,r,fill,8,selected && focused ? ui::Accent : fill);
                const int icon=s(32), top=r.top+(r.bottom-r.top-icon)/2;
                if(program.icon && program.icon->handle)
                    DrawIconEx(d.hDC,r.left+s(10),top,program.icon->handle,icon,icon,0,nullptr,DI_NORMAL);
                else {
                    RECT tile{r.left+s(10),top,r.left+s(10)+icon,top+icon};
                    ui::round(d.hDC,tile,ui::Raised,8,ui::Line);
                    std::wstring initial=program.name.empty() ? L"?" : program.name.substr(0,1);
                    ui::text(d.hDC,initial.c_str(),tile,ui::strong,ui::Muted,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
                }
                // Right-hand state chip: green while the app is producing sound.
                const wchar_t* chip=program.added ? L"추가됨" : program.playing ? L"재생 중" : L"대기";
                const COLORREF chipInk=program.added ? ui::Faint : program.playing ? ui::Green : ui::Muted;
                const COLORREF chipBg=program.added ? ui::MutedTint : program.playing ? ui::GreenTint : ui::MutedTint;
                RECT chipRect{r.right-s(82),r.top+(r.bottom-r.top)/2-s(11),r.right-s(10),r.top+(r.bottom-r.top)/2+s(11)};
                ui::pill(d.hDC,chipRect,chip,chipInk,chipBg);
                RECT name{r.left+s(54),r.top+s(6),chipRect.left-s(8),r.top+s(26)};
                ui::text(d.hDC,program.name.c_str(),name,program.added ? ui::body : ui::strong,program.added ? ui::Muted : ui::Ink,
                    DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS);
                RECT sub{name.left,r.top+s(26),name.right,r.bottom-s(4)};
                auto description=program.added ? std::wstring(L"이미 믹서에 있습니다") : L"PID "+std::to_wstring(program.pid);
                ui::text(d.hDC,description.c_str(),sub,ui::small,ui::Faint,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS);
                if((d.itemState&ODS_FOCUS) && !ui::focusHidden(d.hwndItem)) ui::focusRing(d.hDC,r,8);
            }
            return TRUE;
        }
    }
    if (msg == WM_COMMAND && state) {
        int id = LOWORD(wp);
        if (id == 11) { populate(h, *state); return TRUE; }
        if (id == 10 && (HIWORD(wp) == LBN_SETFOCUS || HIWORD(wp) == LBN_KILLFOCUS)) {
            InvalidateRect(GetDlgItem(h, 10), nullptr, FALSE); return TRUE;
        }
        if (id == 10 && HIWORD(wp) == LBN_SELCHANGE) {
            EnableWindow(GetDlgItem(h, IDOK), canAdd(h,*state)); return TRUE;
        }
        if (id == IDOK || (id == 10 && HIWORD(wp) == LBN_DBLCLK)) {
            auto index = SendDlgItemMessageW(h, 10, LB_GETCURSEL, 0, 0);
            if (canAdd(h,*state)) {
                state->selected = state->programs[static_cast<size_t>(index)]; EndDialog(h, IDOK);
            }
            return TRUE;
        }
        if (id == IDCANCEL) { EndDialog(h, IDCANCEL); return TRUE; }
    }
    if (msg == WM_CLOSE) { EndDialog(h, IDCANCEL); return TRUE; }
    return dialog_theme::handle(h,msg,wp,lp);
}
inline bool pickProgram(HWND owner, Program& selected, std::vector<std::wstring> excluded={}) {
    Picker state{selected, {}, {}, std::move(excluded)};
    if (modal(owner, pickerProc, &state, 265) != IDOK) return false;
    selected = std::move(state.selected); return true;
}
inline INT_PTR CALLBACK broadcastProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    auto* state = reinterpret_cast<BroadcastSettings*>(GetWindowLongPtrW(h, DWLP_USER));
    if (msg == WM_INITDIALOG) {
        state = reinterpret_cast<BroadcastSettings*>(lp); SetWindowLongPtrW(h, DWLP_USER, lp);
        SetWindowTextW(h, L"MP4 방송 송출 설정");
        dialog_theme::initialize(h,270);
        dialog_theme::tone(item(h, L"STATIC", L"영상 파일", 0, 12, 12, 310, 14), dialog_theme::Hint);
        item(h, L"EDIT", state->file.c_str(), WS_BORDER | ES_AUTOHSCROLL | ES_READONLY, 12, 30, 232, 20, 20);
        item(h, L"BUTTON", L"찾아보기", WS_TABSTOP, 252, 30, 76, 20, 21);
        dialog_theme::tone(item(h, L"STATIC", L"서버 주소 (플랫폼에서 받은 rtmp:// 또는 rtmps:// 주소)", 0, 12, 62, 316, 14), dialog_theme::Hint);
        item(h, L"EDIT", state->address.c_str(), WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, 12, 80, 316, 20, 22);
        dialog_theme::tone(item(h, L"STATIC", L"스트림 키", 0, 12, 112, 316, 14), dialog_theme::Hint);
        item(h, L"EDIT", state->key.c_str(), WS_BORDER | ES_AUTOHSCROLL | ES_PASSWORD | WS_TABSTOP, 12, 130, 316, 20, 23);
        dialog_theme::tone(item(h, L"STATIC", L"이 창은 설정만 보관하며 방송을 시작하지 않습니다. 설정은 앱을 종료하면 지워집니다.", 0, 12, 165, 316, 38), dialog_theme::Warn);
        item(h, L"STATIC", L"", 0, 12, 205, 316, 24, 24);
        dialog_theme::tone(h, 24, dialog_theme::Error);
        item(h, L"BUTTON", L"설정 적용", WS_TABSTOP | BS_DEFPUSHBUTTON, 176, 236, 70, 22, IDOK);
        item(h, L"BUTTON", L"취소", WS_TABSTOP, 258, 236, 70, 22, IDCANCEL);
        return TRUE;
    }
    if (msg == WM_COMMAND && state) {
        if (LOWORD(wp) == 21) {
            wchar_t path[32768]{}; OPENFILENAMEW open{}; open.lStructSize = sizeof(open);
            open.hwndOwner = h; open.lpstrFilter = L"MP4 영상 (*.mp4)\0*.mp4\0\0";
            open.lpstrFile = path; open.nMaxFile = 32768;
            open.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
            if (GetOpenFileNameW(&open)) SetDlgItemTextW(h, 20, path);
            return TRUE;
        }
        if (LOWORD(wp) == IDOK) {
            auto file = value(h, 20), address = value(h, 22), key = value(h, 23);
            if (file.empty() || GetFileAttributesW(file.c_str()) == INVALID_FILE_ATTRIBUTES ||
                (address.rfind(L"rtmp://", 0) != 0 && address.rfind(L"rtmps://", 0) != 0) || key.empty()) {
                const bool badFile=file.empty() || GetFileAttributesW(file.c_str()) == INVALID_FILE_ATTRIBUTES;
                const bool badAddress=address.rfind(L"rtmp://", 0) != 0 && address.rfind(L"rtmps://", 0) != 0;
                SetDlgItemTextW(h,24,badFile ? L"‘찾아보기’로 MP4 파일을 선택하세요." :
                    badAddress ? L"서버 주소는 rtmp:// 또는 rtmps:// 로 시작해야 합니다." : L"스트림 키를 입력하세요.");
                SetFocus(GetDlgItem(h, badFile ? 21 : badAddress ? 22 : 23));
                return TRUE;
            }
            *state = {std::move(file), std::move(address), std::move(key)}; EndDialog(h, IDOK); return TRUE;
        }
        if (LOWORD(wp) == IDCANCEL) { EndDialog(h, IDCANCEL); return TRUE; }
    }
    if (msg == WM_CLOSE) { EndDialog(h, IDCANCEL); return TRUE; }
    return dialog_theme::handle(h,msg,wp,lp);
}
inline void configureBroadcast(HWND owner, BroadcastSettings& settings) {
    modal(owner, broadcastProc, &settings, 270);
}
} // namespace mixer_dialogs
