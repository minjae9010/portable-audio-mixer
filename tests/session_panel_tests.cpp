#include "session_panel.hpp"
#include "wav_writer.hpp"
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool ok,const char* message) { if(!ok) throw std::runtime_error(message); }
bool visibleStyle(HWND h) { return (GetWindowLongPtrW(h,GWL_STYLE)&WS_VISIBLE)!=0; }
int parentCommand=0;
LPARAM parentValue=0;
LRESULT CALLBACK parentProc(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
    if(msg==WM_COMMAND) { parentCommand=LOWORD(wp); parentValue=lp; }
    return DefWindowProcW(h,msg,wp,lp);
}
void checkLayout(HWND panel) {
    RECT area{}; GetClientRect(panel,&area);
    for(HWND h=GetWindow(panel,GW_CHILD); h; h=GetWindow(h,GW_HWNDNEXT)) {
        if(!visibleStyle(h)) continue;
        RECT bounds{}; GetWindowRect(h,&bounds);
        MapWindowPoints(nullptr,panel,reinterpret_cast<POINT*>(&bounds),2);
        require(bounds.left>=0 && bounds.top>=0 && bounds.right<=area.right && bounds.bottom<=area.bottom,
                "Visible mixer controls must fit within the scaled client");
    }
}
struct ShortcutCheck {
    soundboard_ui::KeyEdit edit;
    bool rejectsPlain=false, capturesChord=false, automatic=false;
};
INT_PTR CALLBACK testShortcut(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
    if(msg==WM_INITDIALOG) {
        auto* test=reinterpret_cast<ShortcutCheck*>(lp);
        SetPropW(h,L"ShortcutCheck",test);
        const auto result=soundboard_ui::keyProc(h,msg,wp,reinterpret_cast<LPARAM>(&test->edit));
        SetWindowPos(h,nullptr,-2000,-2000,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
        SetTimer(h,90,1,nullptr);
        return result;
    }
    if(msg==WM_TIMER && wp==90) {
        KillTimer(h,90);
        auto* test=static_cast<ShortcutCheck*>(GetPropW(h,L"ShortcutCheck"));
        if(test->automatic) {
            soundboard_ui::keyProc(h,WM_COMMAND,soundboard_ui::KeyAuto,0);
            if(!test->edit.key || !test->edit.warning.empty()) EndDialog(h,IDCANCEL);
            return TRUE;
        }
        HWND field=GetDlgItem(h,soundboard_ui::KeyField);
        BYTE previous[256]{}, keys[256]{};
        GetKeyboardState(previous); SetKeyboardState(keys);
        SendMessageW(field,WM_KEYDOWN,VK_F7,0);
        test->rejectsPlain=!IsWindowEnabled(GetDlgItem(h,IDOK)) && !test->edit.changed;
        for(int key:{VK_CONTROL,VK_MENU,VK_SHIFT}) keys[key]=0x80;
        SetKeyboardState(keys); SendMessageW(field,WM_SYSKEYDOWN,VK_F7,0); SetKeyboardState(previous);
        test->capturesChord=IsWindowEnabled(GetDlgItem(h,IDOK)) && test->edit.key==VK_F7 &&
            test->edit.modifiers==(MOD_CONTROL|MOD_ALT|MOD_SHIFT) && mixer_dialogs::value(h,soundboard_ui::KeyField).find(L"F7")!=std::wstring::npos;
        if(!test->capturesChord || soundboard_ui::keyProc(h,WM_COMMAND,IDOK,0)==FALSE || !test->edit.warning.empty())
            EndDialog(h,IDCANCEL);
        return TRUE;
    }
    if(msg==WM_NCDESTROY) RemovePropW(h,L"ShortcutCheck");
    return soundboard_ui::keyProc(h,msg,wp,lp);
}
}
int main() {
    CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    try {
        INITCOMMONCONTROLSEX init{sizeof(init),ICC_BAR_CLASSES|ICC_HOTKEY_CLASS}; InitCommonControlsEx(&init);
        ui::fonts(); WNDCLASSW wc{}; wc.lpfnWndProc=parentProc; wc.hInstance=GetModuleHandleW(nullptr); wc.lpszClassName=L"PanelTest";
        RegisterClassW(&wc);
        HWND parent=CreateWindowExW(0,wc.lpszClassName,L"PanelTest",WS_OVERLAPPEDWINDOW,0,0,640,654,nullptr,nullptr,wc.hInstance,nullptr);
        mix::OutputControl output; MixMonitor monitor; mix::Inputs inputs; Soundboard board;
        SessionPanel panel;
        HWND child=panel.create(parent,output,monitor,inputs,&board,std::filesystem::absolute(L"panel-test.ini").wstring());
        require(child!=nullptr,"Mixer panel must be created");
        for(const auto& item:board.items()) board.remove(item.slot);
        HWND live=GetDlgItem(child,909), soundbox=GetDlgItem(child,905);
        require(live && soundbox && !panel.soundboxActive(),"Start on the Live tab with Soundbox available");
        HWND record=GetDlgItem(child,908), boxList=GetDlgItem(child,soundboard_ui::Box::List);
        require(record && boxList && visibleStyle(record) && !visibleStyle(boxList),"Live shows recording, not the embedded clip list");
        SendMessageW(record,BM_CLICK,0,0);
        require(parentCommand==908,"The record button must forward its command");
        panel.setClipRecording(true,L"녹음 중");
        wchar_t recordLabel[80]{}; GetWindowTextW(record,recordLabel,80);
        require(std::wstring(recordLabel).find(L"녹음 중지")!=std::wstring::npos,"Recording state must update the action label");
        HWND settings=GetDlgItem(child,906);
        require(settings && visibleStyle(settings),"Output settings entry point must be visible");
        SendMessageW(settings,BM_CLICK,0,0);
        require(parentCommand==905,"Output settings must notify the main window");
        SendMessageW(GetDlgItem(child,904),BM_CLICK,0,0);
        require(parentCommand==904,"Mix start/stop must notify the main window");
        HWND remove=GetDlgItem(child,53),slider=GetDlgItem(child,33);
        require(remove && !visibleStyle(remove),"Master remove button must start hidden");
        bool flashed=false;
        SetWindowSubclass(remove,[](HWND h,UINT m,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR data)->LRESULT {
            if(m==WM_SHOWWINDOW && w) *reinterpret_cast<bool*>(data)=true;
            return DefSubclassProc(h,m,w,l);
        },2,reinterpret_cast<DWORD_PTR>(&flashed));
        for(int i=0;i<60;++i) SendMessageW(child,WM_TIMER,1,0);
        require(!flashed && !visibleStyle(remove),"Refresh must never briefly show the master remove button");
        SendMessageW(slider,TBM_SETPOS,TRUE,61);
        SendMessageW(child,WM_VSCROLL,TB_THUMBTRACK,reinterpret_cast<LPARAM>(slider));
        require(std::abs(output.gain.load()-1.39f)<.0001f,"Slider must retain the 139 percent boost mapping");
        SendMessageW(child,WM_VSCROLL,TB_ENDTRACK,reinterpret_cast<LPARAM>(slider));
        for(int i=0;i<10;++i) SendMessageW(child,WM_TIMER,1,0);
        require(!flashed,"Moving the fader must not show the removed master button");
        checkLayout(child);
        SendMessageW(soundbox,BM_CLICK,0,0);
        require(panel.soundboxActive() && parentCommand==907 && parentValue==1,"Soundbox must notify an explicit route switch");
        require(mixer_dialogs::value(child,70)==L"클립만 듣기","Soundbox offers clips-only listening");
        SendMessageW(GetDlgItem(child,70),BM_CLICK,0,0);
        require(monitor.enabled.load() && mixer_dialogs::value(child,70)==L"클립 듣기 끄기",
                "Enabling clips-only listening updates the control");
        require(visibleStyle(boxList) && !visibleStyle(record) && visibleStyle(slider),
                "Soundbox shows its embedded library and shared master, not the app recorder");
        require(visibleStyle(GetDlgItem(child,soundboard_ui::Box::Import)) &&
                !visibleStyle(GetDlgItem(child,soundboard_ui::Box::More)),
                "Empty Soundbox offers file add without showing unused clip actions");
        checkLayout(child);
        for(UINT dpi:{120u,144u,192u,96u}) {
            ui::dpi=dpi; ui::fonts(); panel.dpiChanged();
            checkLayout(child);
            require(panel.soundboxActive() && visibleStyle(GetDlgItem(child,soundboard_ui::Box::List)),
                    "DPI changes must keep the Soundbox tab and its library visible");
            require(visibleStyle(GetDlgItem(child,906)) && !visibleStyle(GetDlgItem(child,53)),
                    "DPI changes must keep settings available and the master remove button hidden");
            require(SendMessageW(GetDlgItem(child,33),TBM_GETPOS,0,0)==61,
                    "DPI changes must keep the mixer gain");
        }
        const auto fixture=std::filesystem::absolute(L"panel-qa.wav");
        { mix::WavWriter writer(fixture); mix::Block block{}; writer.write(block); writer.finish(); }
        std::wstring error;
        const auto deadline=GetTickCount64()+3000;
        while(board.loading() && GetTickCount64()<deadline) Sleep(5);
        require(board.add(fixture.wstring(),0,0,error),"A clip can be added without assigning a shortcut");
        while(board.loading() && GetTickCount64()<deadline) Sleep(5);
        require(!board.loading() && board.items()[0].ready,"The preview fixture must decode");
        SendMessageW(child,WM_TIMER,1,0);
        require(visibleStyle(GetDlgItem(child,soundboard_ui::Box::More)),"The More menu appears when there is a clip");
        const HWND gain=GetDlgItem(child,soundboard_ui::Box::GainSlider);
        require(visibleStyle(gain),"The selected clip has a volume slider outside the More menu");
        require(IsWindowEnabled(GetDlgItem(child,soundboard_ui::Box::Preview)) &&
                !IsWindowEnabled(GetDlgItem(child,soundboard_ui::Box::Play)),
                "Local preview is enabled while actual sending is off");
        SendMessageW(gain,TBM_SETPOS,TRUE,137);
        SendMessageW(child,WM_HSCROLL,TB_THUMBTRACK,reinterpret_cast<LPARAM>(gain));
        SendMessageW(child,WM_HSCROLL,TB_ENDTRACK,reinterpret_cast<LPARAM>(gain));
        require(std::abs(board.items()[0].gain-1.37f)<.0001f,"The slider keeps exact, per-clip volume");
        require(mixer_dialogs::value(child,soundboard_ui::Box::GainValue)==L"137%","Volume stays visible alongside the selected clip");
        require(visibleStyle(GetDlgItem(child,soundboard_ui::Box::Hotkey)),"Shortcut editing is visible for the selected clip");
        ShortcutCheck shortcut{{&board,board.items()[0].slot,L"panel-qa.wav",0,0,false,{}}};
        require(mixer_dialogs::modal(parent,testShortcut,&shortcut,158)==IDOK &&
                shortcut.rejectsPlain && shortcut.capturesChord && board.items()[0].registered,
                "Shortcut dialog captures and saves the complete chord without accepting a plain key");
        const auto reserved=RegisterHotKey(parent,25000,Soundboard::QuickModifiers,'1');
        ShortcutCheck quick{{&board,board.items()[0].slot,L"panel-qa.wav",shortcut.edit.modifiers,shortcut.edit.key,false,{}}};
        quick.automatic=true;
        const bool usedAuto=mixer_dialogs::modal(parent,testShortcut,&quick,158)==IDOK;
        if(reserved) UnregisterHotKey(parent,25000);
        require(usedAuto && quick.edit.key!='1' && quick.edit.modifiers==Soundboard::QuickModifiers &&
                board.items()[0].registered && board.items()[0].key==quick.edit.key,
                "One-click assignment skips an unavailable combination and registers a usable key");

        output.active=true;
        const auto hotkeyId=Soundboard::HotkeyBase+board.items()[0].slot;
        SendMessageW(child,WM_HOTKEY,hotkeyId,0);
        require(board.items()[0].playing,"A shortcut starts actual sending when output is running");
        SendMessageW(child,WM_HOTKEY,hotkeyId,0);
        mix::Block block{}; board.render(block);
        require(!board.items()[0].playing,"The same shortcut stops sending the clip");
        SendMessageW(child,WM_HOTKEY,hotkeyId,0);
        require(board.items()[0].playing,"The same shortcut can start the clip again");
        output.active=false;
        SendMessageW(child,WM_COMMAND,soundboard_ui::Box::Remove,0);
        require(board.items().empty() && std::filesystem::exists(fixture),"More can unregister a clip without deleting its file");
        while(board.loading() && GetTickCount64()<deadline) Sleep(5);
        std::error_code cleanup;
        std::filesystem::remove(fixture,cleanup);
        SendMessageW(GetDlgItem(child,909),BM_CLICK,0,0);
        require(!panel.soundboxActive() && parentCommand==907 && parentValue==0,"Return to Live must restore the live route");
        require(!monitor.enabled.load() && mixer_dialogs::value(child,70)==L"내 스피커로 듣기",
                "Clips-only listening does not turn on Live microphone monitoring");
        require(visibleStyle(GetDlgItem(child,908)) && !visibleStyle(GetDlgItem(child,soundboard_ui::Box::List)),
                "Returning to Live must restore only the app controls");
        DestroyWindow(parent); ui::release(); CoUninitialize();
        std::cout << "PASS: Live/Soundbox routes, embedded clip list, recording command, settings, DPI and shared master\n"; return 0;
    } catch(const std::exception& e) { std::cerr << "FAIL: " << e.what() << '\n'; CoUninitialize(); return 1; }
}
