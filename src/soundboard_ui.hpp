#pragma once
#include "soundboard.hpp"
#include "mix_monitor.hpp"
#include "mixer_dialogs.hpp"
#include <filesystem>

namespace soundboard_ui {
inline std::wstring keyLabel(UINT modifiers,UINT key) {
    if(!key) return L"단축키 없음";
    std::wstring label;
    if(modifiers & MOD_CONTROL) label+=L"Ctrl + ";
    if(modifiers & MOD_ALT) label+=L"Alt + ";
    if(modifiers & MOD_SHIFT) label+=L"Shift + ";
    wchar_t name[80]{};
    LONG scan=static_cast<LONG>(MapVirtualKeyW(key,MAPVK_VK_TO_VSC)<<16);
    if(key==VK_INSERT || key==VK_DELETE || key==VK_HOME || key==VK_END ||
       key==VK_PRIOR || key==VK_NEXT || (key>=VK_LEFT && key<=VK_DOWN)) scan|=1<<24;
    GetKeyNameTextW(scan,name,80); label+=*name ? name : L"?";
    return label;
}
inline bool conflict(const Soundboard::Item& item) { return item.key && !item.registered; }
inline int percent(float gain) { return static_cast<int>(std::lround(gain*100)); }
inline std::wstring itemStatus(const Soundboard::Item& item) {
    if(!item.error.empty()) return L"오류";
    if(!item.ready) return L"불러오는 중";
    if(item.playing) return L"송출 중";
    return conflict(item) ? L"단축키 충돌" : L"준비됨";
}

enum : int { KeyField=10, KeyTip=11, KeyClear=12, KeyAuto=13 };
struct KeyEdit {
    Soundboard* board;
    int slot;
    std::wstring name;
    UINT modifiers,key;
    bool changed=false;
    std::wstring warning;
};
inline void keyFeedback(HWND h,const wchar_t* text,dialog_theme::Tone tone) {
    SetDlgItemTextW(h,KeyTip,text);
    dialog_theme::tone(h,KeyTip,tone);
}
inline UINT heldModifiers() {
    return ((GetKeyState(VK_CONTROL)&0x8000) ? MOD_CONTROL : 0) |
        ((GetKeyState(VK_MENU)&0x8000) ? MOD_ALT : 0) | ((GetKeyState(VK_SHIFT)&0x8000) ? MOD_SHIFT : 0);
}
inline bool dialogKey(UINT key,UINT modifiers) {
    return key==VK_TAB || ((key==VK_RETURN || key==VK_ESCAPE) && !modifiers);
}
inline bool justModifier(UINT key) {
    return key==VK_CONTROL || key==VK_SHIFT || key==VK_MENU || key==VK_LWIN || key==VK_RWIN ||
           (key>=VK_LSHIFT && key<=VK_RMENU);
}
inline LRESULT CALLBACK recordKey(HWND field,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR data) {
    auto* choice=reinterpret_cast<KeyEdit*>(data);
    if(msg==WM_GETDLGCODE && lp) {
        auto* incoming=reinterpret_cast<MSG*>(lp);
        if((incoming->message==WM_KEYDOWN || incoming->message==WM_SYSKEYDOWN) &&
           !dialogKey(static_cast<UINT>(incoming->wParam),heldModifiers())) return DLGC_WANTMESSAGE;
    }
    if(msg==WM_KEYDOWN || msg==WM_SYSKEYDOWN) {
        const auto key=static_cast<UINT>(wp), modifiers=heldModifiers();
        HWND dialog=GetParent(field);
        if(dialogKey(key,modifiers)) return DefSubclassProc(field,msg,wp,lp);
        if(justModifier(key)) {
            keyFeedback(dialog,L"누른 상태에서 다른 키를 누르세요.",dialog_theme::Hint); return 0;
        }
        if(!modifiers || key==VK_F12) {
            keyFeedback(dialog,key==VK_F12 ? L"F12는 Windows가 예약한 키입니다." :
                L"Ctrl, Alt, Shift 중 하나 이상과 키를 함께 누르세요.",dialog_theme::Error);
            return 0;
        }
        choice->key=key; choice->modifiers=modifiers; choice->changed=true;
        SetWindowTextW(field,keyLabel(modifiers,key).c_str());
        EnableWindow(GetDlgItem(dialog,IDOK),TRUE);
        EnableWindow(GetDlgItem(dialog,KeyClear),TRUE);
        keyFeedback(dialog,L"저장을 누르면 이 클립의 송출 단축키로 등록합니다.",dialog_theme::Good);
        return 0;
    }
    if(msg==WM_CHAR || msg==WM_SYSCHAR) return 0;
    if(msg==WM_NCDESTROY) RemoveWindowSubclass(field,recordKey,2);
    return DefSubclassProc(field,msg,wp,lp);
}
inline INT_PTR CALLBACK keyProc(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
    using namespace mixer_dialogs;
    auto* choice=reinterpret_cast<KeyEdit*>(GetWindowLongPtrW(h,DWLP_USER));
    if(msg==WM_INITDIALOG) {
        choice=reinterpret_cast<KeyEdit*>(lp); SetWindowLongPtrW(h,DWLP_USER,lp);
        SetWindowTextW(h,L"클립 단축키"); dialog_theme::initialize(h,158);
        HWND heading=item(h,L"STATIC",choice->name.c_str(),SS_ENDELLIPSIS,12,10,316,20);
        SendMessageW(heading,WM_SETFONT,reinterpret_cast<WPARAM>(ui::strong),TRUE); dialog_theme::tone(heading,dialog_theme::Title);
        dialog_theme::tone(item(h,L"STATIC",L"자동 지정하거나 Ctrl, Alt, Shift 중 하나와 키를 누르세요.",0,12,36,316,16),dialog_theme::Hint);
        HWND field=item(h,L"BUTTON",choice->key ? keyLabel(choice->modifiers,choice->key).c_str() : L"여기에 키 조합 입력",
            WS_TABSTOP,12,56,316,32,KeyField);
        SetWindowSubclass(field,recordKey,2,reinterpret_cast<DWORD_PTR>(choice));
        item(h,L"STATIC",L"같은 키로 재생 → 정지 → 처음부터 재생",0,12,96,316,19,KeyTip);
        dialog_theme::tone(h,KeyTip,dialog_theme::Hint);
        item(h,L"BUTTON",L"자동 지정",WS_TABSTOP,12,124,84,24,KeyAuto);
        HWND clear=item(h,L"BUTTON",L"지우기",WS_TABSTOP,101,124,65,24,KeyClear);
        dialog_theme::tone(clear,dialog_theme::Quiet);
        EnableWindow(clear,choice->key!=0);
        EnableWindow(item(h,L"BUTTON",L"저장",WS_TABSTOP,176,124,70,24,IDOK),FALSE);
        item(h,L"BUTTON",L"취소",WS_TABSTOP,258,124,70,24,IDCANCEL);
        SetFocus(field); return FALSE;
    }
    if(msg==WM_COMMAND && choice) {
        switch(LOWORD(wp)) {
        case KeyAuto:
            choice->board->suspendHotkeys(false);
            if(const auto key=choice->board->assignShortcut(choice->slot,choice->warning)) {
                choice->modifiers=Soundboard::QuickModifiers; choice->key=key;
                EndDialog(h,IDOK); return TRUE;
            }
            choice->board->suspendHotkeys(true);
            keyFeedback(h,choice->warning.c_str(),dialog_theme::Error);
            SetFocus(GetDlgItem(h,KeyField)); return TRUE;
        case KeyClear:
            choice->key=choice->modifiers=0; choice->changed=true;
            SetDlgItemTextW(h,KeyField,L"단축키 없음");
            EnableWindow(GetDlgItem(h,IDOK),TRUE);
            SetFocus(GetDlgItem(h,KeyField));
            EnableWindow(GetDlgItem(h,KeyClear),FALSE);
            keyFeedback(h,L"저장을 누르면 현재 단축키를 해제합니다.",dialog_theme::Hint);
            return TRUE;
        case IDOK:
            if(!choice->changed) return TRUE;
            // Restore other registered clips before checking for a conflict.
            choice->board->suspendHotkeys(false);
            if(choice->board->changeHotkey(choice->slot,choice->modifiers,choice->key,choice->warning)) {
                EndDialog(h,IDOK); return TRUE;
            }
            choice->board->suspendHotkeys(true);
            keyFeedback(h,choice->warning.empty() ? L"단축키를 변경하지 못했습니다." : choice->warning.c_str(),dialog_theme::Error);
            SetFocus(GetDlgItem(h,KeyField)); return TRUE;
        case IDCANCEL: EndDialog(h,IDCANCEL); return TRUE;
        }
    }
    if(msg==WM_CLOSE) { EndDialog(h,IDCANCEL); return TRUE; }
    return dialog_theme::handle(h,msg,wp,lp);
}
inline bool chooseKey(HWND owner,KeyEdit& choice) {
    choice.board->suspendHotkeys(true);
    const bool saved=mixer_dialogs::modal(GetAncestor(owner,GA_ROOT),keyProc,&choice,158)==IDOK;
    choice.board->suspendHotkeys(false);
    return saved;
}

class Box {
public:
    enum : int { List=200, Play=201, Hotkey=202, Remove=203, Import=205, StopAll=206, More=207,
                 Preview=208, GainSlider=209, GainValue=210, ClipTitle=211 };
    static bool owns(int id) { return id>=List && id<=ClipTitle; }

    void create(HWND parent,Soundboard& board,mix::OutputControl& output,int x,int y,int w,int h) {
        parent_=parent; board_=&board; output_=&output; x_=x; y_=y; w_=w; h_=h;
        controls_.clear(); listText_.clear();
        make(L"BUTTON",L"+ 파일 추가",WS_TABSTOP,x,y-40,108,30,Import);
        make(L"BUTTON",L"더 보기",WS_TABSTOP,x+116,y-40,74,30,More);
        list_=make(WC_LISTBOXW,L"사운드박스 클립",WS_VSCROLL|WS_TABSTOP|LBS_NOTIFY|LBS_NOINTEGRALHEIGHT|
            LBS_OWNERDRAWFIXED|LBS_HASSTRINGS|LBS_WANTKEYBOARDINPUT,x+7,y+7,w-188-14,h-14,List);
        SendMessageW(list_,LB_SETITEMHEIGHT,0,ui::px(42));
        ui::darkTheme(list_);
        dialog_theme::setEmptyText(list_,L"클립이 없습니다.\n파일을 추가하거나 앱 소리를 녹음하세요.");

        const int left=x+w-167;
        make(L"STATIC",L"",SS_LEFT|SS_CENTERIMAGE|SS_ENDELLIPSIS|SS_NOPREFIX,left,y+10,155,22,ClipTitle);
        make(L"BUTTON",L"단축키 설정",WS_TABSTOP,left,y+38,155,28,Hotkey);
        make(L"STATIC",L"",SS_RIGHT|SS_CENTERIMAGE,left+91,y+71,64,20,GainValue);
        HWND slider=make(TRACKBAR_CLASSW,L"선택한 클립 음량",WS_TABSTOP|TBS_HORZ|TBS_NOTICKS,
            left,y+93,155,24,GainSlider);
        SendMessageW(slider,TBM_SETRANGE,TRUE,MAKELPARAM(0,200));
        SendMessageW(slider,TBM_SETLINESIZE,0,1);
        SendMessageW(slider,TBM_SETPAGESIZE,0,10);
        make(L"BUTTON",L"▶ 나만 듣기",WS_TABSTOP,left,y+124,155,30,Preview);
        make(L"BUTTON",L"▶ 송출 재생",WS_TABSTOP,left,y+162,155,30,Play);
        refresh();
    }
    void prepareDpiChange() { pendingSelect_=selectedSlot(); }
    void show(bool visible) {
        if(!visible && visible_) { stopPreview(); flushGain(); }
        visible_=visible; updateVisibility();
    }
    void shutdown() {
        stopPreview(); flushGain();
        board_=nullptr; list_=nullptr;
    }
    void stopPreview() {
        const bool wasPreviewing=previewSlot_>=0;
        preview_.stop(); previewSlot_=-1;
        if(wasPreviewing && list_) InvalidateRect(list_,nullptr,FALSE);
    }
    HWND list() const { return list_; }
    void paint(HDC dc) const {
        using namespace ui;
        round(dc,rect(x_,y_,w_-188,h_),Surface,14,Line);
        round(dc,rect(x_+w_-179,y_,179,h_),Surface,14,Line);
        if(!find(selectedSlot())) {
            text(dc,L"클립을 선택하세요",rect(x_+w_-169,y_+91,159,28),small,Muted,
                DT_CENTER|DT_SINGLELINE|DT_VCENTER);
        } else {
            text(dc,L"클립 음량",rect(x_+w_-167,y_+71,80,20),small,Muted);
        }
    }
    std::wstring status(int& tone) const {
        const auto* it=find(selectedSlot());
        tone=0;
        if(preview_.active()) {
            tone=1;
            return preview_.state()==ClipPreview::State::Opening ? L"미리 듣기를 연결하는 중입니다." :
                output_->active.load() ? L"나만 듣는 중 · 마이크를 켰다면 헤드폰을 사용하세요." :
                L"나만 듣는 중 · Windows 기본 출력으로 재생합니다.";
        }
        if(!message_.empty() && GetTickCount64()-messageTime_<6000) { tone=messageTone_; return message_; }
        if(it && !it->error.empty()) { tone=3; return it->error; }
        if(board_->loading()) { tone=2; return L"클립을 불러오는 중입니다."; }
        if(it && conflict(*it)) { tone=2; return L"이미 사용 중인 단축키입니다. 다른 조합을 지정하세요."; }
        if(anyPlaying()) { tone=1; return L"클립을 송출하는 중입니다."; }
        return {};
    }
    void refresh() {
        if(!list_ || !board_) return;
        if(gainSaveDue_ && GetTickCount64()>=gainSaveDue_) flushGain();
        if(previewSlot_>=0 && !preview_.active()) {
            const auto state=preview_.state();
            stopPreview();
            if(state==ClipPreview::State::Blocked) say(L"미리 듣기는 기본 출력을 스피커나 헤드폰으로 설정한 뒤 사용할 수 있습니다.",3);
            else if(state==ClipPreview::State::Failed) say(L"미리 듣기를 시작하지 못했습니다. Windows 기본 출력을 확인하세요.",3);
        }
        const int selected=selectedSlot();
        auto items=board_->items();
        std::wstring text;
        for(const auto& item:items) {
            text+=std::to_wstring(item.slot)+L":"+item.path+L":"+std::to_wstring(percent(item.gain))+L":"+
                std::to_wstring(item.modifiers)+L"/"+std::to_wstring(item.key)+
                (item.ready ? L"R" : L"L")+(item.playing ? L"P" : L"S")+(item.registered ? L"K" : L"N")+item.error+L"\n";
        }
        if(text!=listText_) {
            const bool requested=pendingSelect_>=0;
            items_=std::move(items); listText_=std::move(text);
            SendMessageW(list_,WM_SETREDRAW,FALSE,0);
            const auto top=SendMessageW(list_,LB_GETTOPINDEX,0,0);
            SendMessageW(list_,LB_RESETCONTENT,0,0);
            int index=0,select=-1;
            for(const auto& item:items_) {
                auto label=filename(item)+L", "+keyLabel(item.modifiers,item.key)+L", 음량 "+
                    std::to_wstring(percent(item.gain))+L"%, "+itemStatus(item);
                SendMessageW(list_,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(label.c_str()));
                if(item.slot==(requested ? pendingSelect_ : selected)) select=index;
                ++index;
            }
            if(select<0 && !items_.empty()) select=0;
            if(select>=0) pendingSelect_=-1;
            if(!requested && top>=0) SendMessageW(list_,LB_SETTOPINDEX,top,0);
            SendMessageW(list_,LB_SETCURSEL,select,0);
            SendMessageW(list_,WM_SETREDRAW,TRUE,0);
            InvalidateRect(list_,nullptr,TRUE);
        }
        syncControls();
    }
    bool command(int id,int code) {
        if(!owns(id)) return false;
        if(!visible_) return true;
        const int slot=selectedSlot();
        if(id==List) {
            if(code==LBN_SETFOCUS || code==LBN_KILLFOCUS) InvalidateRect(list_,nullptr,FALSE);
            if(code==LBN_DBLCLK) playPreview(slot);
            if(code!=LBN_SELCHANGE && code!=LBN_DBLCLK) return true;
            if(previewSlot_>=0 && previewSlot_!=slot) stopPreview();
        } else if(id==Play) transmit(slot);
        else if(id==Preview) playPreview(slot);
        else if(id==Hotkey && slot>=0) editHotkey(slot);
        else if(id==Remove || id==StopAll) clipAction(id,slot);
        else if(id==Import) import();
        else if(id==More) more(slot);
        refresh(); return true;
    }
    void transmit(int slot) {
        if(slot<0) return;
        if(!output_->active.load()) { say(L"클립을 보내려면 먼저 송출을 시작하세요.",3); return; }
        stopPreview();
        board_->toggle(slot);
    }
    void hotkey(int slot,bool connecting) {
        if(output_->active.load()) transmit(slot);
        else if(connecting) say(L"송출을 연결하는 중입니다. 연결되면 다시 눌러 주세요.",2);
        else playPreview(slot);
    }
    LRESULT key(WPARAM wp) {
        if(LOWORD(wp)==VK_DELETE && selectedSlot()>=0) { clipAction(Remove,selectedSlot()); refresh(); return -2; }
        if(LOWORD(wp)==VK_SPACE && selectedSlot()>=0) { playPreview(selectedSlot()); refresh(); return -2; }
        return -1;
    }
    bool scroll(HWND sender,UINT reason) {
        if(!sender || sender!=GetDlgItem(parent_,GainSlider) || !visible_) return false;
        const int slot=selectedSlot();
        if(slot<0) return true;
        const auto gain=static_cast<float>(SendMessageW(sender,TBM_GETPOS,0,0))/100.0f;
        board_->setGain(slot,gain,false);
        if(previewSlot_==slot) preview_.setGain(gain);
        gainSaveDue_=GetTickCount64()+220;
        if(reason==TB_ENDTRACK) flushGain();
        refresh();
        return true;
    }
    bool measure(MEASUREITEMSTRUCT& m) const {
        if(m.CtlID!=List) return false;
        m.itemHeight=ui::px(42); return true;
    }
    bool draw(const DRAWITEMSTRUCT& d) const {
        if(d.CtlID!=List) return false;
        auto s=[&](int v){ return ui::px(v); };
        ui::fill(d.hDC,d.rcItem,ui::Surface);
        if(d.itemID==static_cast<UINT>(-1) || d.itemID>=items_.size()) return true;
        const auto& item=items_[d.itemID];
        const bool selected=(d.itemState&ODS_SELECTED)!=0;
        RECT r=d.rcItem; InflateRect(&r,-s(3),-s(2));
        const auto fill=selected ? ui::AccentTint : ui::Surface;
        ui::round(d.hDC,r,fill,8,fill);
        const bool local=previewSlot_==item.slot && preview_.active();
        const COLORREF fg=!item.error.empty() ? ui::Danger : item.playing || local ? ui::Green : ui::Muted;
        const LONG mid=r.top+(r.bottom-r.top)/2;
        RECT first{r.left+s(8),r.top+s(1),r.right-s(8),mid+s(1)};
        RECT second{first.left,mid+s(1),first.right,r.bottom-s(2)};
        ui::text(d.hDC,filename(item).c_str(),first,ui::strong,ui::Ink,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS);
        const auto gain=std::to_wstring(percent(item.gain))+L"%";
        RECT db=second; db.left=db.right-s(40);
        second.right=db.left-s(3);
        const auto info=local ? L"나만 듣는 중" : item.playing || !item.ready ? itemStatus(item) : keyLabel(item.modifiers,item.key);
        ui::text(d.hDC,info.c_str(),second,ui::small,conflict(item) ? ui::Amber : fg,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS);
        ui::text(d.hDC,gain.c_str(),db,ui::small,ui::Ink,DT_RIGHT|DT_SINGLELINE|DT_VCENTER);
        if((d.itemState&ODS_FOCUS) && !ui::focusHidden(d.hwndItem)) ui::focusRing(d.hDC,r,8);
        return true;
    }
    ui::Button role(int id) const {
        const auto* selected=find(selectedSlot());
        if(id==Play) return selected && selected->playing ? ui::Button::Danger : ui::Button::Primary;
        if(id==Preview && preview_.active() && previewSlot_==selectedSlot()) return ui::Button::Active;
        return id==More ? ui::Button::Quiet : ui::Button::Secondary;
    }
    bool onCard(int id) const { return id==Hotkey || id==Preview || id==Play; }
    void selectSlot(int slot) { pendingSelect_=slot; listText_.clear(); refresh(); }
private:
    HWND parent_{}, list_{};
    Soundboard* board_{};
    mix::OutputControl* output_{};
    ClipPreview preview_;
    int previewSlot_=-1, pendingSelect_=-1, messageTone_=0;
    int x_=0, y_=0, w_=447, h_=211;
    std::vector<HWND> controls_;
    std::vector<Soundboard::Item> items_;
    std::wstring listText_, message_;
    ULONGLONG messageTime_=0, gainSaveDue_=0;
    bool visible_=true;
    static std::wstring filename(const Soundboard::Item& item) { return std::filesystem::path(item.path).filename().wstring(); }
    void say(std::wstring text,int tone) { message_=std::move(text); messageTone_=tone; messageTime_=GetTickCount64(); }
    void flushGain() {
        if(!gainSaveDue_ || !board_) return;
        gainSaveDue_=0;
        if(!board_->saveSettings()) say(L"클립 음량을 설정 파일에 저장하지 못했습니다.",3);
    }
    void updateVisibility() {
        for(HWND h:controls_) {
            const int id=GetDlgCtrlID(h);
            const bool on=visible_ && (!items_.empty() || id==List || id==Import);
            if(!on && visible_ && GetFocus()==h) SetFocus(GetDlgItem(parent_,Import));
            if(((GetWindowLongPtrW(h,GWL_STYLE)&WS_VISIBLE)!=0)!=on) ShowWindow(h,on ? SW_SHOW : SW_HIDE);
        }
    }
    HWND make(const wchar_t* type,const wchar_t* label,DWORD style,int x,int y,int w,int h,int id) {
        const bool button=wcscmp(type,L"BUTTON")==0;
        if(button) style|=BS_OWNERDRAW;
        HWND c=CreateWindowExW(0,type,label,WS_CHILD|(visible_ ? WS_VISIBLE : 0)|style,ui::px(x),ui::px(y),ui::px(w),ui::px(h),
            parent_,reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),GetModuleHandleW(nullptr),nullptr);
        SendMessageW(c,WM_SETFONT,reinterpret_cast<WPARAM>(id==ClipTitle || id==GainValue ? ui::strong : ui::body),TRUE);
        if(button) SetWindowSubclass(c,dialog_theme::hover,1,0);
        if(id==GainSlider) SetWindowSubclass(c,drawSlider,3,0);
        controls_.push_back(c); return c;
    }
    static void sliderPaint(HWND h,HDC dc) {
        using namespace ui;
        RECT client{},thumb{}; GetClientRect(h,&client);
        SendMessageW(h,TBM_GETTHUMBRECT,0,reinterpret_cast<LPARAM>(&thumb));
        fill(dc,client,Surface);
        const int y=(client.top+client.bottom)/2, x=(thumb.left+thumb.right)/2;
        const int start=px(9), end=client.right-px(9);
        round(dc,RECT{start,y-px(2),end,y+px(2)},Raised,4,Raised);
        if(x>start) round(dc,RECT{start,y-px(2),std::min<int>(x,end),y+px(2)},Accent,4,Accent);
        fill(dc,RECT{(start+end)/2,y-px(5),(start+end)/2+1,y+px(5)},Muted);
        RECT knob{x-px(5),y-px(8),x+px(5),y+px(8)};
        round(dc,knob,IsWindowEnabled(h) ? Ink : Faint,5);
        if(GetFocus()==h && !focusHidden(h)) { InflateRect(&knob,px(3),px(3)); focusRing(dc,knob,8); }
    }
    static LRESULT CALLBACK drawSlider(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR) {
        if(msg==WM_ERASEBKGND) return 1;
        if(msg==WM_PRINTCLIENT) { sliderPaint(h,reinterpret_cast<HDC>(wp)); return 0; }
        if(msg==WM_PAINT) {
            InvalidateRect(h,nullptr,FALSE);
            PAINTSTRUCT paint{}; auto dc=BeginPaint(h,&paint);
            sliderPaint(h,dc); EndPaint(h,&paint); return 0;
        }
        if(msg==WM_NCDESTROY) RemoveWindowSubclass(h,drawSlider,3);
        auto result=DefSubclassProc(h,msg,wp,lp);
        if(msg==TBM_SETPOS || msg==WM_SETFOCUS || msg==WM_KILLFOCUS || msg==WM_ENABLE) InvalidateRect(h,nullptr,FALSE);
        return result;
    }
    int selectedSlot() const {
        if(!list_) return -1;
        const auto index=SendMessageW(list_,LB_GETCURSEL,0,0);
        return index>=0 && static_cast<size_t>(index)<items_.size() ? items_[static_cast<size_t>(index)].slot : -1;
    }
    const Soundboard::Item* find(int slot) const {
        const auto it=std::find_if(items_.begin(),items_.end(),[&](const auto& item){return item.slot==slot;});
        return it==items_.end() ? nullptr : &*it;
    }
    bool anyPlaying() const {
        return std::any_of(items_.begin(),items_.end(),[](const auto& item){return item.playing;});
    }
    void clipAction(int action,int slot) {
        if(action==StopAll) { stopPreview(); board_->stopAll(); }
        else if(action==Remove && slot>=0) {
            if(previewSlot_==slot) stopPreview();
            board_->remove(slot);
        }
    }
    void more(int slot) {
        HMENU menu=CreatePopupMenu();
        if(!menu) return;
        AppendMenuW(menu,MF_STRING|(find(slot) ? MF_ENABLED : MF_GRAYED),Remove,L"선택한 클립 제거");
        AppendMenuW(menu,MF_STRING|(anyPlaying() || preview_.active() ? MF_ENABLED : MF_GRAYED),StopAll,L"모든 클립 정지");
        RECT anchor{}; GetWindowRect(GetDlgItem(parent_,More),&anchor);
        const int picked=TrackPopupMenu(menu,TPM_LEFTALIGN|TPM_TOPALIGN|TPM_NONOTIFY|TPM_RETURNCMD,
            anchor.left,anchor.bottom,0,parent_,nullptr);
        DestroyMenu(menu); clipAction(picked,slot);
    }
    void playPreview(int slot) {
        if(slot<0) return;
        if(previewSlot_==slot && preview_.active()) { stopPreview(); return; }
        const auto* item=find(slot);
        if(!item || !item->ready) return;
        if(preview_.play(board_->previewAudio(slot),item->gain)) {
            previewSlot_=slot; message_.clear();
        } else say(L"미리 듣기를 시작하지 못했습니다.",3);
        InvalidateRect(list_,nullptr,FALSE);
    }
    void editHotkey(int slot) {
        const auto* item=find(slot); if(!item) return;
        KeyEdit choice{board_,slot,filename(*item),item->modifiers,item->key,false,{}};
        if(chooseKey(parent_,choice)) {
            if(!choice.warning.empty()) say(choice.warning,3);
            else say(choice.key ? keyLabel(choice.modifiers,choice.key)+L" · 재생 / 정지" : L"단축키를 해제했습니다.",1);
        }
    }
    void import() {
        wchar_t path[32768]{}; OPENFILENAMEW file{}; file.lStructSize=sizeof(file); file.hwndOwner=GetAncestor(parent_,GA_ROOT);
        file.lpstrTitle=L"사운드박스 파일 추가";
        file.lpstrFilter=L"오디오 / 동영상\0*.mp3;*.mp4;*.wav;*.m4a;*.aac;*.wma;*.flac\0모든 파일\0*.*\0\0";
        file.lpstrFile=path; file.nMaxFile=32768; file.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;
        if(!GetOpenFileNameW(&file)) return;
        const auto before=board_->items();
        std::wstring error;
        if(!board_->add(path,MOD_CONTROL|MOD_ALT,0,error)) { say(error.empty() ? L"파일을 가져오지 못했습니다." : error,3); return; }
        for(const auto& item:board_->items())
            if(std::none_of(before.begin(),before.end(),[&](const auto& b){return b.slot==item.slot && b.path==item.path;})) pendingSelect_=item.slot;
        stopPreview(); listText_.clear();
        say(error.empty() ? L"파일을 추가했습니다." : error,error.empty() ? 1 : 3);
        SetFocus(list_);
    }
    void syncControls() {
        const auto* it=find(selectedSlot());
        updateVisibility();
        auto enable=[&](int id,bool on) {
            HWND h=GetDlgItem(parent_,id);
            if(!h) return;
            if(!on && visible_ && GetFocus()==h) SetFocus(list_);
            if(static_cast<bool>(IsWindowEnabled(h))!=on) EnableWindow(h,on);
        };
        auto caption=[&](int id,const std::wstring& text) {
            if(mixer_dialogs::value(parent_,id)!=text) SetDlgItemTextW(parent_,id,text.c_str());
        };
        enable(Hotkey,it!=nullptr); enable(More,it || anyPlaying()); enable(GainSlider,it!=nullptr);
        enable(Play,it && it->ready && output_->active.load());
        enable(Preview,it && it->ready);
        enable(Import,!board_->loading() && items_.size()<static_cast<size_t>(Soundboard::Slots));
        const bool local=it && previewSlot_==it->slot && preview_.active();
        caption(ClipTitle,it ? filename(*it) : L"");
        caption(Hotkey,!it || !it->key ? L"단축키 설정" : L"단축키 · "+keyLabel(it->modifiers,it->key));
        caption(Preview,local ? L"■ 미리 듣기 중지" : L"▶ 나만 듣기");
        caption(Play,it && it->playing ? L"■ 송출 정지" : L"▶ 송출 재생");
        const int gain=it ? percent(it->gain) : 100;
        caption(GainValue,std::to_wstring(gain)+L"%");
        HWND slider=GetDlgItem(parent_,GainSlider);
        if(SendMessageW(slider,TBM_GETPOS,0,0)!=gain) SendMessageW(slider,TBM_SETPOS,TRUE,gain);
    }
};
}
