#pragma once
#include "session_mixer.hpp"
#include "mixer_dialogs.hpp"
#include "ui_theme.hpp"
#include "app_icons.hpp"
#include "brand.hpp"
#include "mix_monitor.hpp"
#include "mix_inputs.hpp"
#include "added_programs.hpp"
#include "soundboard_ui.hpp"
#include <commctrl.h>
#include <array>
#include <cwctype>

// Every fader controls only this application's outgoing audio mix.
class SessionPanel {
public:
    static constexpr int Width = 640, Height = 480;
private:
    // Shares the ui:: palette so the panel, settings screen and dialogs match.
    static constexpr COLORREF Canvas = ui::Background, Card = ui::Surface;
    static constexpr COLORREF Border = ui::Line, Text = ui::Ink, Dim = ui::Muted;
    static constexpr COLORREF Purple = ui::Accent;
    static constexpr int SettingsButton = 906;  // forwards WM_COMMAND 905 to the parent
    static constexpr int LiveTab = 909, SoundboxTab = 905;  // tab clicks notify the parent with 907
    static constexpr int RecordButton = 908;  // forwards WM_COMMAND 908 to the parent
    static constexpr int ContentTop=166, ContentHeight=211, StatusTop=396;
    HBRUSH cardBrush_ = CreateSolidBrush(Card);
    HFONT titleFont_{}, valueFont_{}, nameFont_{};
    HWND hwnd_{};
    std::vector<sessions::Channel> channels_;
    sessions::Channel master_;
    static constexpr size_t AppSlots=3;
    sessions::Channel* channelAt(size_t slot) {
        if(slot==AppSlots) return &master_;
        const size_t index=page_*AppSlots+slot;
        return index<channels_.size() ? &channels_[index] : nullptr;
    }
    sessions::AddedPrograms added_;
    std::map<std::wstring,app_icons::Image> selectedIcons_;
    app_icons::Cache iconCache_;
    std::vector<app_icons::Image> icons_;
    struct Strip { HWND slider{}, mute{}, label{}, remove{}; };
    std::array<Strip, 4> strips_{};
    HWND previous_{}, next_{};
    MixMonitor* monitor_{};
    mix::Inputs* inputs_{};
    Soundboard* soundboard_{};
    HWND listenButton_{}, listenStatus_{};
    HWND mixToggle_{}, addButton_{};
    bool running_=false;
    // Tabs: 바로 송출 (app cards) and 사운드박스 (embedded clip list).
    bool soundboxActive_=false;
    bool listenMix_=false, listenClips_=false;
    soundboard_ui::Box box_;
    HWND liveTab_{}, soundboxTab_{}, recordButton_{};
    bool recording_=false;
    ULONGLONG clipMessageUntil_=0;
    std::wstring clipStatus_, microphone_=L"마이크 · 설정에서 선택";
    std::wstring runStatus_=L"앱을 추가한 뒤 송출을 시작하세요.";
    void syncMonitor() {
        const bool enabled=monitor_->enabled.load();
        if(!soundboxActive_) {
            setText(listenButton_,enabled ? L"듣기 끄기" : L"내 스피커로 듣기");
            setText(listenStatus_,enabled ? monitor_->statusText() : L"");
            return;
        }
        setText(listenButton_,enabled ? L"클립 듣기 끄기" : L"클립만 듣기");
        setText(listenStatus_,!enabled ? L"" : !running_ ? L"송출을 시작하면 내 스피커에는 클립만 들립니다." :
            monitor_->active.load() ? L"내 스피커에 클립만 재생 중 · 마이크 제외" : monitor_->statusText());
    }
    size_t page_ = 0;
    unsigned tick_ = 0;
    bool dragging_ = false;
    std::wstring error_;
    static COLORREF color(size_t i) {
        constexpr COLORREF colors[]{RGB(176,157,255), RGB(108,215,195), RGB(245,187,121), RGB(133,184,255)};
        return colors[i % 4];
    }
    void fonts() {
        for (auto f : {titleFont_, valueFont_, nameFont_}) if (f) DeleteObject(f);
        titleFont_ = ui::makeFont(22, FW_BOLD);  // same face as ui::title on the settings screen
        valueFont_ = ui::makeFont(23, FW_SEMIBOLD, L"Segoe UI");
        nameFont_ = ui::makeFont(13, FW_BOLD);
    }
    static void setText(HWND h, const std::wstring& value) {
        // Avoid redundant WM_SETTEXT: it flickers and spams screen-reader name changes.
        wchar_t old[160]{}; GetWindowTextW(h, old, 160);
        if (value != old) SetWindowTextW(h, value.c_str());
    }
    // Status pill and banner share one vocabulary: idle / connecting / live / error.
    enum class Live { Idle, Connecting, Live };
    Live live() const {
        if (master_.output && master_.output->active.load()) return Live::Live;
        return running_ ? Live::Connecting : Live::Idle;
    }
    void keepFocusUsable() {
        HWND focus = GetFocus();
        if (focus && GetParent(focus) == hwnd_ && (!IsWindowEnabled(focus) || !IsWindowVisible(focus)))
            SetFocus(soundboxActive_ ? (box_.list() ? box_.list() : soundboxTab_) :
                IsWindowEnabled(previous_) ? previous_ : IsWindowEnabled(next_) ? next_ : addButton_);
    }
    static LRESULT CALLBACK hoverProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
        if (m == WM_MOUSEMOVE) {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, h, 0}; TrackMouseEvent(&track);
            InvalidateRect(h, nullptr, FALSE);
        } else if (m == WM_MOUSELEAVE || m == WM_SETFOCUS || m == WM_KILLFOCUS || m == WM_ENABLE) InvalidateRect(h, nullptr, FALSE);
        return DefSubclassProc(h, m, w, l);
    }
    static LRESULT CALLBACK sliderProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        auto* panel=reinterpret_cast<SessionPanel*>(data);
        if(m==WM_ERASEBKGND) return 1;
        if(m==WM_PRINTCLIENT) { panel->drawSlider(reinterpret_cast<HDC>(w),h); return 0; }
        if(m==WM_PAINT) {
            // Trackbar invalidation follows its native thumb, which is narrower
            // than our handle. Repaint the whole control to clear old handles.
            InvalidateRect(h,nullptr,FALSE);
            PAINTSTRUCT ps{}; HDC dc=BeginPaint(h,&ps);
            RECT r{}; GetClientRect(h,&r);
            HDC buffer=CreateCompatibleDC(dc);
            HBITMAP bitmap=buffer ? CreateCompatibleBitmap(dc,r.right,r.bottom) : nullptr;
            if(bitmap) {
                auto old=SelectObject(buffer,bitmap);
                panel->drawSlider(buffer,h);
                BitBlt(dc,0,0,r.right,r.bottom,buffer,0,0,SRCCOPY);
                SelectObject(buffer,old); DeleteObject(bitmap);
            } else panel->drawSlider(dc,h);
            if(buffer) DeleteDC(buffer);
            EndPaint(h,&ps); return 0;
        }
        if(m==WM_NCDESTROY) RemoveWindowSubclass(h,sliderProc,1);
        // Native trackbar logic still handles mouse, keyboard and accessibility.
        const auto result=DefSubclassProc(h,m,w,l);
        if(m==TBM_SETPOS || m==WM_SETFOCUS || m==WM_KILLFOCUS || m==WM_ENABLE)
            InvalidateRect(h,nullptr,FALSE);
        return result;
    }
    HWND make(const wchar_t* type, const wchar_t* label, DWORD style, int x, int y, int w, int h, int id) {
        HWND c = CreateWindowExW(0, type, label, WS_CHILD | WS_VISIBLE | style, ui::px(x), ui::px(y), ui::px(w), ui::px(h),
            hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(ui::body), TRUE);
        if (wcscmp(type, L"BUTTON") == 0) {
            SetWindowLongPtrW(c, GWL_STYLE, GetWindowLongPtrW(c, GWL_STYLE) | BS_OWNERDRAW);
            SetWindowSubclass(c, hoverProc, 1, 0);
        }
        return c;
    }
    void controls() {
        // Creation order is tab order: tabs, global actions, the live view, the
        // soundbox view, then monitoring.
        make(L"BUTTON", L"설정", WS_TABSTOP, 532, 14, 88, 32, SettingsButton);
        liveTab_=make(L"BUTTON", L"바로 송출", WS_TABSTOP, 24, 62, 110, 28, LiveTab);
        soundboxTab_=make(L"BUTTON", L"사운드박스", WS_TABSTOP, 138, 62, 110, 28, SoundboxTab);
        mixToggle_=make(L"BUTTON", L"▶ 송출 시작", WS_TABSTOP, 452, 58, 168, 36, 904);
        addButton_=make(L"BUTTON", L"+ 앱 추가", WS_TABSTOP, 20, 126, 106, 30, 1);
        recordButton_=make(L"BUTTON", L"● 앱 소리 녹음", WS_TABSTOP, 134, 126, 128, 30, RecordButton);
        previous_ = make(L"BUTTON", L"‹", WS_TABSTOP, 392, 126, 34, 30, 3);
        next_ = make(L"BUTTON", L"›", WS_TABSTOP, 432, 126, 34, 30, 4);
        if (soundboard_) box_.create(hwnd_, *soundboard_, *master_.output, 20, ContentTop, 447, ContentHeight);
        for (int i = 0; i < 4; ++i) {
            const int x = 20 + i * 153;
            strips_[i].remove = make(L"BUTTON", L"×", WS_TABSTOP, x+109, 174, 24, 24, 50+i);
            strips_[i].label = make(L"STATIC", L"", SS_CENTER, x+12, 218, 117, 26, 20+i);
            SendMessageW(strips_[i].label, WM_SETFONT, reinterpret_cast<WPARAM>(valueFont_), TRUE);
            strips_[i].slider = make(TRACKBAR_CLASSW, L"프로그램 볼륨", TBS_VERT | TBS_NOTICKS | WS_TABSTOP,
                x+43, 246, 44, 88, 30+i);
            SendMessageW(strips_[i].slider, TBM_SETRANGE, TRUE, MAKELPARAM(0, mix::MaxMixPercent));
            SendMessageW(strips_[i].slider, TBM_SETPAGESIZE, 0, 5);
            SetWindowSubclass(strips_[i].slider,sliderProc,1,reinterpret_cast<DWORD_PTR>(this));
            strips_[i].mute = make(L"BUTTON", L"음소거", WS_TABSTOP, x+14, 340, 113, 28, 40+i);
        }
        listenButton_ = make(L"BUTTON", L"내 스피커로 듣기", WS_TABSTOP, 458, 431, 162, 30, 70);
        listenStatus_ = make(L"STATIC", L"", SS_LEFT | SS_CENTERIMAGE | SS_ENDELLIPSIS | SS_NOPREFIX, 20, 431, 428, 30, 73);
        syncMonitor(); setText(recordButton_, recording_ ? L"■ 녹음 중지" : L"● 앱 소리 녹음");
    }
    void invalidateBanner() { RECT r = ui::rect(20, StatusTop, 600, 28); InvalidateRect(hwnd_, &r, FALSE); }
    static void showControl(HWND h, bool visible) {
        if (h && ((GetWindowLongPtrW(h, GWL_STYLE) & WS_VISIBLE) != 0) != visible) ShowWindow(h, visible ? SW_SHOW : SW_HIDE);
    }
    // Shows exactly one view. The master strip, monitor and status stay common.
    void applyTab() {
        for (HWND h : {addButton_, recordButton_}) showControl(h, !soundboxActive_);
        box_.show(soundboxActive_);
        // Clip hotkeys only exist while the soundbox tab is open, so they never
        // steal keys from other apps while the live view is in use.
        if (soundboard_) soundboard_->suspendHotkeys(!soundboxActive_);
        if (soundboxActive_) box_.refresh();
        sync();
        InvalidateRect(liveTab_, nullptr, FALSE); InvalidateRect(soundboxTab_, nullptr, FALSE);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
    void selectTab(bool soundbox) {
        if (soundbox == soundboxActive_) return;
        // Discard pending samples from the outgoing tab before changing its monitor source.
        monitor_->enable(false);
        soundboxActive_ = soundbox; error_.clear();
        applyTab();
        SendMessageW(GetParent(hwnd_), WM_COMMAND, 907, static_cast<LPARAM>(soundboxActive_));
        if(soundboxActive_ ? listenClips_ : listenMix_)
            monitor_->enable(true,soundboxActive_ ? MixMonitor::Feed::Clips : MixMonitor::Feed::FullMix);
        syncMonitor();
    }
    void refresh() {
        std::vector<sessions::Channel> next;
        HRESULT hr = sessions::enumerate(next);
        error_ = FAILED(hr) ? L"오디오 장치를 읽지 못했습니다. 장치 연결과 Windows 오디오 서비스를 확인하세요." : L"";
        // Preserve the first visible channel across additions/removals when possible.
        std::wstring anchor = page_*AppSlots < channels_.size() ? channels_[page_*AppSlots].id : L"";
        channels_ = added_.reconcile(next);
        std::vector<mix::Input> inputs;
        for(const auto& c:channels_) inputs.push_back({c.id,c.pids,c.inputControl});
        inputs_->set(std::move(inputs));
        icons_.clear();
        for (const auto& channel : channels_) {
            auto& icon=selectedIcons_[channel.id];
            if(!channel.volumes.empty()) icon=iconCache_.get(channel.pid);
            icons_.push_back(icon);
        }
        auto it = std::find_if(channels_.begin(), channels_.end(), [&](const auto& c) { return c.id == anchor; });
        if (it != channels_.end()) page_ = static_cast<size_t>(it-channels_.begin())/AppSlots;
        page_ = std::min(page_, channels_.empty() ? size_t(0) : (channels_.size()-1)/AppSlots);
        sync(); InvalidateRect(hwnd_, nullptr, FALSE);
    }
    void sync() {
        for (size_t i = 0; i < strips_.size(); ++i) {
            auto& s = strips_[i]; auto* channel=channelAt(i);
            bool exists = channel!=nullptr;
            auto show=[](HWND h,bool visible) {
                if(((GetWindowLongPtrW(h,GWL_STYLE)&WS_VISIBLE)!=0)!=visible)
                    ShowWindow(h,visible ? SW_SHOW : SW_HIDE);
            };
            // App strips belong to the live tab; the master strip is shared context.
            const bool inView = exists && (i == AppSlots || !soundboxActive_);
            for (HWND h : {s.mute, s.label}) show(h,inView);
            // Never briefly show the master's remove button during refresh.
            show(s.remove,inView && !channel->master);
            if (!exists) { show(s.slider,false); continue; }
            auto& c = *channel; c.read();
            bool online=c.online();
            show(s.slider,inView && online);
            EnableWindow(s.mute,online);
            int level = static_cast<int>(std::lround(c.level*100));
            if (!dragging_ && SendMessageW(s.slider,TBM_GETPOS,0,0)!=mix::MaxMixPercent-level)
                SendMessageW(s.slider, TBM_SETPOS, TRUE, mix::MaxMixPercent-level);
            auto label = online ? std::to_wstring(level) + L"%" : std::wstring(L"대기");
            wchar_t previous[80]{}; GetWindowTextW(s.label, previous, 80);
            if (label != previous) SetWindowTextW(s.label, label.c_str());
            setText(s.mute, c.muted ? L"음소거 해제" : L"음소거");
            setText(s.slider, c.name + L" 송출 볼륨");
            if (!c.master) setText(s.remove, c.name + L" 믹서에서 제거");
        }
        const bool canPrevious = page_ > 0, canNext = (page_+1)*AppSlots < channels_.size();
        // Paging controls only exist visually when there is more than one page.
        const bool paged = !soundboxActive_ && channels_.size() > AppSlots;
        for (HWND h : {previous_, next_}) if (((GetWindowLongPtrW(h, GWL_STYLE) & WS_VISIBLE) != 0) != paged) ShowWindow(h, paged ? SW_SHOW : SW_HIDE);
        if (!IsWindowEnabled(previous_) != !canPrevious) EnableWindow(previous_, canPrevious);
        if (!IsWindowEnabled(next_) != !canNext) EnableWindow(next_, canNext);
        keepFocusUsable();
    }
    void drawTab(const DRAWITEMSTRUCT& d, bool selected) {
        using namespace ui;
        POINT p{}; GetCursorPos(&p); ScreenToClient(d.hwndItem, &p);
        const bool hovered = PtInRect(&d.rcItem, p) != FALSE;
        fill(d.hDC, d.rcItem, Card);
        if (selected || hovered) round(d.hDC, d.rcItem, selected ? Raised : Hover, 9, selected ? Raised : Hover);
        wchar_t label[64]{}; GetWindowTextW(d.hwndItem, label, 64);
        RECT t = d.rcItem;
        text(d.hDC, label, t, selected ? strong : body, selected ? Ink : Muted, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        if (selected) {
            const int cx = (d.rcItem.left + d.rcItem.right) / 2;
            RECT bar{cx - px(14), d.rcItem.bottom - px(4), cx + px(14), d.rcItem.bottom - px(2)};
            round(d.hDC, bar, Accent, 2, Accent);
        }
        if ((d.itemState & ODS_FOCUS) && !(d.itemState & ODS_NOFOCUSRECT)) { RECT f = d.rcItem; InflateRect(&f, -1, -1); focusRing(d.hDC, f, 9); }
    }
    void drawButton(const DRAWITEMSTRUCT& d) {
        const UINT id = d.CtlID;
        if (id == LiveTab || id == SoundboxTab) { drawTab(d, (id == SoundboxTab) == soundboxActive_); return; }
        if (soundboard_ui::Box::owns(static_cast<int>(id))) {
            ui::drawButton(d,box_.role(static_cast<int>(id)),box_.onCard(static_cast<int>(id)) ? Card : Canvas); return;
        }
        if (id == RecordButton) { ui::drawButton(d, recording_ ? ui::Button::Danger : ui::Button::Secondary, Canvas); return; }
        const bool mute = id >= 40 && id < 44, remove = id >= 50 && id < 54, onCard = mute || remove;
        auto* channel = mute ? channelAt(id-40) : nullptr;
        ui::Button kind = ui::Button::Secondary;
        if (id == 904) kind = running_ ? ui::Button::Danger : ui::Button::Primary;
        else if (id == 3 || id == 4 || remove) kind = ui::Button::Quiet;
        else if (mute && channel && channel->muted) kind = ui::Button::Danger;
        else if (id == 70 && monitor_->enabled.load()) kind = ui::Button::Active;
        ui::drawButton(d, kind, onCard ? Card : Canvas, remove ? L"×" : nullptr);
    }
    void drawSlider(HDC dc, HWND slider) {
        using namespace ui;
        size_t index = static_cast<size_t>(GetDlgCtrlID(slider)-30);
        RECT r{}, thumb{}; GetClientRect(slider,&r);
        SendMessageW(slider, TBM_GETTHUMBRECT, 0, reinterpret_cast<LPARAM>(&thumb));
        fill(dc, r, Card);
        int center = (thumb.left+thumb.right)/2;
        int top = px(10), bottom = r.bottom-px(10), y=(thumb.top+thumb.bottom)/2;
        COLORREF accent = color(index);
        auto* channel=channelAt(index);
        if(channel && channel->muted) accent=Dim;
        RECT rail{center-px(3),top,center+px(3),bottom};
        round(dc,rail,Border,6,Border);
        RECT filled{rail.left,std::clamp(y,top,bottom),rail.right,bottom};
        if(filled.bottom>filled.top) round(dc,filled,accent,6,accent);
        const int unity=(top+bottom)/2;
        fill(dc,RECT{center-px(9),unity,center+px(9),unity+px(1)},Dim);
        RECT handle{center-px(14),y-px(6),center+px(14),y+px(6)};
        round(dc,handle,Text,6,Text);
        fill(dc,RECT{center-px(7),y-px(1),center+px(7),y+px(1)},accent);
        if(GetFocus()==slider && !focusHidden(slider)) { RECT ring=handle; InflateRect(&ring,px(4),px(4)); focusRing(dc,ring,10); }
    }
    void paint(HDC dc) {
        using namespace ui;
        RECT r{}; GetClientRect(hwnd_, &r); fill(dc, r, Canvas);
        brand::draw(dc,px(20),px(14),px(32));
        text(dc,L"송출 믹서",rect(62,12,250,36),titleFont_,Text);
        const Live state=live();
        pill(dc,rect(420,17,104,26),state==Live::Live ? L"송출 중" : state==Live::Connecting ? L"연결 중" : L"대기 중",
            state==Live::Live ? Green : state==Live::Connecting ? Amber : Muted,
            state==Live::Live ? GreenTint : state==Live::Connecting ? AmberTint : MutedTint);
        round(dc,rect(20,59,232,34),Card,12,Border);
        const bool micMuted=microphone_.find(L"음소거")!=std::wstring::npos;
        const bool micOff=microphone_.find(L"꺼짐")!=std::wstring::npos || microphone_.find(L"선택")!=std::wstring::npos;
        const COLORREF micInk=micMuted ? Amber : micOff ? Dim : Green;
        round(dc,rect(20,105,7,7),micInk,7,micInk);
        text(dc,microphone_.c_str(),rect(34,97,392,24),small,Text,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS);
        text(dc,soundboxActive_ ? L"클립 + 마이크" : L"앱 + 마이크",rect(434,97,186,24),small,Muted,
            DT_RIGHT|DT_SINGLELINE|DT_VCENTER);
        for(size_t i=0;i<strips_.size();++i) {
            if(soundboxActive_ && i<AppSlots) continue;
            auto* channel=channelAt(i); if(!channel) continue;
            auto& c=*channel;
            const int x=20+static_cast<int>(i)*153;
            const size_t index=page_*AppSlots+i;
            const auto accent=color(i);
            const bool online=c.online();
            round(dc,rect(x,ContentTop,141,ContentHeight),Card,14,c.master ? RGB(69,87,116) : Border);
            if(!c.master && index<icons_.size() && icons_[index] && icons_[index]->handle)
                DrawIconEx(dc,px(x+58),px(174),icons_[index]->handle,px(24),px(24),0,nullptr,DI_NORMAL);
            else {
                round(dc,rect(x+58,174,24,24),Raised,8,Raised);
                text(dc,c.master ? L"↗" : L"♪",rect(x+58,174,24,24),strong,accent,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
            }
            auto name=c.name; auto ext=name.rfind(L".exe");
            if(ext!=std::wstring::npos && ext+4==name.size()) name.resize(ext);
            if(!name.empty()) name[0]=static_cast<wchar_t>(towupper(name[0]));
            text(dc,name.c_str(),rect(x+8,201,125,17),nameFont_,online ? Text : Dim,DT_CENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
            if(!online) {
                text(dc,L"앱을 열면 다시 연결됩니다",rect(x+12,269,117,48),small,Dim,DT_CENTER|DT_WORDBREAK);
                continue;
            }
            text(dc,L"100",rect(x+6,280,26,18),small,Dim,DT_RIGHT|DT_VCENTER|DT_SINGLELINE);
            for(int n=0;n<13;++n) fill(dc,rect(x+106,323-n*5,4,3),!c.muted && c.peak>static_cast<float>(n)/13
                ? (c.master && n>=11 ? Danger : accent) : Border);
        }
        if(soundboxActive_) {
            if(soundboard_) box_.paint(dc);
        } else {
            if(channels_.empty()) {
                round(dc,rect(20,ContentTop,447,ContentHeight),Card,14,Border);
                text(dc,L"추가한 앱이 없습니다",rect(36,236,415,28),heading,Text,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
                text(dc,L"소리가 나는 브라우저나 프로그램을 ‘앱 추가’에서 고르세요.",
                    rect(36,270,415,22),small,Dim,DT_CENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
            }
            if(channels_.size()>AppSlots) {
                const auto pages=(channels_.size()+AppSlots-1)/AppSlots;
                const auto pagination=std::to_wstring(page_+1)+L" / "+std::to_wstring(pages);
                text(dc,pagination.c_str(),rect(330,126,59,30),small,Dim,DT_RIGHT|DT_SINGLELINE|DT_VCENTER);
            }
        }
        std::wstring message=error_.empty() ? runStatus_ : error_;
        int tone=error_.empty() ? 0 : 3;
        if(error_.empty() && soundboxActive_ && soundboard_) {
            int clipTone=0;
            auto clipMessage=box_.status(clipTone);
            if(clipTone!=0) { message=std::move(clipMessage); tone=clipTone; }
        } else if(error_.empty() && !soundboxActive_ && !clipStatus_.empty() &&
                  (recording_ || GetTickCount64()<clipMessageUntil_)) {
            message=clipStatus_; tone=recording_ ? 3 : 0;
        }
        const auto noteInk=tone==3 ? Danger : tone==2 ? Amber : tone==1 || state==Live::Live ? Green : Dim;
        fill(dc,rect(20,389,600,1),Border);
        round(dc,rect(20,406,7,7),noteInk,7,noteInk);
        text(dc,message.c_str(),rect(34,StatusTop,586,28),small,tone==3 ? Danger : Text,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS);
    }
    LRESULT message(UINT msg, WPARAM wp, LPARAM lp) {
        switch (msg) {
        case WM_CREATE: fonts(); controls(); refresh(); applyTab(); SetTimer(hwnd_, 1, 100, nullptr); return 0;
        case WM_DRAWITEM: {
            auto& d = *reinterpret_cast<DRAWITEMSTRUCT*>(lp);
            if (d.CtlType == ODT_LISTBOX) return box_.draw(d);
            if (d.CtlType == ODT_BUTTON) drawButton(d);
            return TRUE;
        }
        case WM_MEASUREITEM: return box_.measure(*reinterpret_cast<MEASUREITEMSTRUCT*>(lp));
        case WM_VKEYTOITEM:
            if (box_.list() && reinterpret_cast<HWND>(lp) == box_.list()) {
                const LRESULT handled = box_.key(wp); invalidateBanner(); return handled;
            }
            return -1;
        case WM_HOTKEY:
            // While Soundbox is selected, the same key works with or without sending.
            if(soundboard_ && soundboxActive_ && wp>=Soundboard::HotkeyBase && wp<Soundboard::HotkeyBase+Soundboard::Slots) {
                error_.clear();
                box_.hotkey(static_cast<int>(wp)-Soundboard::HotkeyBase,running_);
                box_.refresh(); invalidateBanner();
            }
            return 0;
        case WM_TIMER:
            syncMonitor();
            if(clipMessageUntil_ && GetTickCount64()>=clipMessageUntil_) { clipMessageUntil_=0; invalidateBanner(); }
            if (soundboxActive_ && soundboard_) { box_.refresh(); if (tick_ % 3 == 0) invalidateBanner(); }
            if (++tick_ % 20 == 0 && !dragging_) refresh(); else {
                // Values, faders, activity dots and peak meters.
                sync(); RECT r = ui::rect(20, ContentTop, 600, ContentHeight); InvalidateRect(hwnd_, &r, FALSE);
            }
            return 0;
        case WM_VSCROLL:
            for (size_t i = 0; i < strips_.size(); ++i) if (reinterpret_cast<HWND>(lp) == strips_[i].slider && channelAt(i)) {
                dragging_ = LOWORD(wp) == TB_THUMBTRACK;
                int pos = static_cast<int>(SendMessageW(strips_[i].slider, TBM_GETPOS, 0, 0));
                if (FAILED(channelAt(i)->setLevel((mix::MaxMixPercent-pos)/100.0f))) error_ = L"볼륨 변경에 실패했습니다. 새로고침 후 다시 시도하세요.";
                sync(); InvalidateRect(hwnd_, nullptr, FALSE); break;
            }
            return 0;
        case WM_HSCROLL:
            if(soundboard_ && box_.scroll(reinterpret_cast<HWND>(lp),LOWORD(wp))) return 0;
            break;
        case WM_COMMAND: {
            int id = LOWORD(wp);
            if (id == 904) { SendMessageW(GetParent(hwnd_),WM_COMMAND,904,0); return 0; }
            if (id == SettingsButton) { SendMessageW(GetParent(hwnd_),WM_COMMAND,905,0); return 0; }
            if (id == LiveTab || id == SoundboxTab) { selectTab(id == SoundboxTab); return 0; }
            if (id == RecordButton) { SendMessageW(GetParent(hwnd_),WM_COMMAND,RecordButton,0); return 0; }
            if (soundboard_ && soundboard_ui::Box::owns(id)) { error_.clear(); box_.command(id, HIWORD(wp)); invalidateBanner(); return 0; }
            if (id == 70) {
                auto& listen=soundboxActive_ ? listenClips_ : listenMix_;
                listen=!listen; monitor_->enable(listen,soundboxActive_ ? MixMonitor::Feed::Clips : MixMonitor::Feed::FullMix);
                syncMonitor(); InvalidateRect(listenButton_,nullptr,FALSE); return 0;
            }
            if (id == 1) {
                mixer_dialogs::Program selected;
                if (mixer_dialogs::pickProgram(hwnd_, selected,added_.keys())) {
                    added_.add(selected.key,selected.name);
                    selectedIcons_[selected.key]=selected.icon;
                    refresh();
                    for (size_t i = 0; i < channels_.size(); ++i) if (channels_[i].id == selected.key) { page_ = i/AppSlots; break; }
                }
            } else if (id == 2) refresh();
            else if (id == 3 && page_) { --page_; error_.clear(); }
            else if (id == 4 && (page_+1)*AppSlots < channels_.size()) { ++page_; error_.clear(); }
            else if(id>=50 && id<53 && page_*AppSlots+id-50<channels_.size()) {
                size_t index=page_*AppSlots+id-50;
                SetFocus(GetDlgItem(hwnd_,1));
                selectedIcons_.erase(channels_[index].id);
                added_.remove(index); refresh();
            }
            else if (id >= 40 && id < 44 && channelAt(id-40)) {
                auto& c = *channelAt(id-40); c.read();
                if (FAILED(c.setMute(!c.muted))) error_ = L"음소거 변경에 실패했습니다. 새로고침 후 다시 시도하세요.";
                for (auto& strip : strips_) InvalidateRect(strip.slider, nullptr, FALSE);
            }
            sync(); InvalidateRect(hwnd_, nullptr, FALSE); return 0;
        }
        case WM_CTLCOLORSTATIC: {
            HDC dc = reinterpret_cast<HDC>(wp); HWND control = reinterpret_cast<HWND>(lp);
            COLORREF ink = Text;
            if (control == listenStatus_) {
                static HBRUSH background=CreateSolidBrush(Canvas);
                SetTextColor(dc,monitor_->enabled.load() ? ui::Green : Dim); SetBkColor(dc,Canvas);
                return reinterpret_cast<LRESULT>(background);
            }
            else for (size_t i = 0; i < strips_.size(); ++i) if (control == strips_[i].label) {
                auto* channel = channelAt(i);
                if (channel && (channel->muted || !channel->online())) ink = Dim;
            }
            SetTextColor(dc, ink); SetBkColor(dc, Card);
            return reinterpret_cast<LRESULT>(cardBrush_);
        }
        case WM_CTLCOLORLISTBOX: {
            HDC dc = reinterpret_cast<HDC>(wp); SetTextColor(dc, Text); SetBkColor(dc, Card);
            return reinterpret_cast<LRESULT>(cardBrush_);
        }
        case WM_UPDATEUISTATE: {
            // Focus cues toggled (mouse vs keyboard); repaint custom-drawn controls.
            const LRESULT result = DefWindowProcW(hwnd_, msg, wp, lp);
            for (auto& strip : strips_) InvalidateRect(strip.slider, nullptr, FALSE);
            if (box_.list()) InvalidateRect(box_.list(), nullptr, FALSE);
            return result;
        }
        case WM_ERASEBKGND: return 1;
        case WM_PRINTCLIENT: paint(reinterpret_cast<HDC>(wp)); return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps{}; HDC dc = BeginPaint(hwnd_, &ps); RECT r{}; GetClientRect(hwnd_, &r);
            HDC buffer = CreateCompatibleDC(dc); HBITMAP bitmap = CreateCompatibleBitmap(dc, r.right, r.bottom);
            auto old = SelectObject(buffer, bitmap); paint(buffer);
            BitBlt(dc, 0, 0, r.right, r.bottom, buffer, 0, 0, SRCCOPY);
            SelectObject(buffer, old); DeleteObject(bitmap); DeleteDC(buffer); EndPaint(hwnd_, &ps); return 0;
        }
        case WM_DESTROY:
            KillTimer(hwnd_, 1); monitor_->enable(false); channels_.clear();
            if(soundboard_) { box_.shutdown(); soundboard_->detach(); }
            return 0;
        }
        return DefWindowProcW(hwnd_, msg, wp, lp);
    }
    static LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
        auto* self = reinterpret_cast<SessionPanel*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        if (msg == WM_NCCREATE) {
            self = static_cast<SessionPanel*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            self->hwnd_ = h; SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        return self ? self->message(msg, wp, lp) : DefWindowProcW(h, msg, wp, lp);
    }
public:
    void setRunState(bool running,const std::wstring& status) {
        const bool changed=running_!=running || runStatus_!=status;
        running_=running; runStatus_=status;
        const wchar_t* label=running ? L"■ 송출 중지" : L"▶ 송출 시작";
        wchar_t old[100]{}; GetWindowTextW(mixToggle_,old,100);
        if(wcscmp(old,label)) SetWindowTextW(mixToggle_,label);
        if(changed) {
            invalidateBanner();
            RECT r=ui::rect(420,17,104,26); InvalidateRect(hwnd_,&r,FALSE);
            InvalidateRect(mixToggle_,nullptr,FALSE);
        }
    }
    // Clip recording (app audio only, up to 5 minutes) is driven by the parent via 908.
    void setClipRecording(bool recording,const std::wstring& status) {
        const bool changed=recording_!=recording || clipStatus_!=status;
        recording_=recording; clipStatus_=status;
        if(!hwnd_ || !changed) return;
        clipMessageUntil_=GetTickCount64()+7500;
        setText(recordButton_, recording ? L"■ 녹음 중지" : L"● 앱 소리 녹음");
        InvalidateRect(recordButton_,nullptr,FALSE);
        invalidateBanner();
        if(!recording && soundboard_) box_.refresh();  // a finished clip registers itself
    }
    // Current microphone description (device, muted or off); shown on both tabs.
    void setMicrophoneStatus(const std::wstring& status) {
        const std::wstring next=status.empty() ? std::wstring(L"마이크 · 설정에서 선택") : status;
        if(next==microphone_) return;
        microphone_=next;
        if(hwnd_) { RECT r=ui::rect(20,97,600,24); InvalidateRect(hwnd_,&r,FALSE); }
    }
    bool soundboxActive() const { return soundboxActive_; }
    void refreshApps() { if(!soundboxActive_) refresh(); }
    void selectRecordedClip(int slot) { box_.selectSlot(slot); }
    void stopClipPreview() { box_.stopPreview(); }
    ~SessionPanel() {
        for(auto f : {titleFont_, valueFont_, nameFont_}) if(f) DeleteObject(f);
        DeleteObject(cardBrush_);
    }
    HWND create(HWND owner, mix::OutputControl& output, MixMonitor& monitor, mix::Inputs& inputs,
                Soundboard* soundboard=nullptr,const std::wstring& soundboardConfig=L"") {
        monitor_ = &monitor;
        inputs_ = &inputs;
        soundboard_=soundboard;
        master_.master=true; master_.id=L"<mix-output>"; master_.name=L"믹스 출력"; master_.output=&output;
        WNDCLASSW wc{}; wc.lpfnWndProc = proc; wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"PortableMixerSessionPanel"; wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        RegisterClassW(&wc);
        HWND result=CreateWindowExW(WS_EX_CONTROLPARENT, wc.lpszClassName, L"송출 오디오 믹서", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN,
            0, 0, ui::px(Width), ui::px(Height), owner, nullptr, wc.hInstance, this);
        if(result && soundboard_) {
            soundboard_->attach(result,soundboardConfig);
            // attach() registers every clip hotkey; keep them off until the soundbox tab opens.
            soundboard_->suspendHotkeys(!soundboxActive_);
            box_.refresh();
        }
        return result;
    }
    void dpiChanged() {
        syncMonitor();
        if(soundboard_) box_.prepareDpiChange();
        // Recreate only controls, retaining COM sessions and current page.
        HWND child = GetWindow(hwnd_, GW_CHILD);
        while (child) { HWND next = GetWindow(child, GW_HWNDNEXT); DestroyWindow(child); child = next; }
        fonts();
        SetWindowPos(hwnd_, nullptr, 0, 0, ui::px(Width), ui::px(Height), SWP_NOZORDER);
        controls(); applyTab(); setRunState(running_,runStatus_); InvalidateRect(hwnd_, nullptr, TRUE);
    }
};
