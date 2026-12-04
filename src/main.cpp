#include "audio_engine.hpp"
#include "virtual_microphone.hpp"
#include "cable_installer.hpp"
#include "ui_theme.hpp"
#include "brand.hpp"
#include "mixer_dialogs.hpp"
#include "session_panel.hpp"
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>
#include <propsys.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <wrl/client.h>
#include <algorithm>
#include <cwchar>
#include <memory>
#include <vector>

using Microsoft::WRL::ComPtr;
namespace {
SessionPanel sessionPanel;
HWND sessionPanelWindow{};
constexpr UINT TrayMessage = WM_APP + 1;
enum : int { Refresh = 100, Microphones, ProcessGain, MicGain, Stop, Exit, Show, MuteProcess, MuteMic, Details, RecordWav, CableHelp };
constexpr int BackToMixer = 902, ToggleMix = 904, OpenSettings = 905, ChangeRoute = 907, ToggleClipRecording = 908;
struct Mic { std::wstring id, name; };
std::unique_ptr<AudioEngine> engine;
HWND window{}, micCombo{}, processSlider{}, micSlider{}, processLabel{}, micLabel{}, meterLabel{};
HWND refreshButton{};
HWND processMute{}, micMute{}, detailsButton{};
HWND recordCheck{}, virtualStatus{};
std::unique_ptr<virtual_mic::Device> virtualDevice;
bool detailsVisible = false, mixerVisible = true;
int savedProcessGain = 100, savedMicGain = 100;
std::wstring outputPath;
bool clipSession=false;
std::wstring clipStatus;
std::vector<int16_t> unsavedClip;
std::vector<Mic> microphones;
NOTIFYICONDATAW tray{};
bool trayAdded = false;
UINT taskbarCreated = 0;

HWND control(const wchar_t* type, const wchar_t* text, DWORD style, int x, int y, int w, int h, int id = 0) {
    HWND c = CreateWindowExW(0, type, text, WS_CHILD | WS_VISIBLE | style, ui::px(x), ui::px(y), ui::px(w), ui::px(h),
                            window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
    SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(ui::body), TRUE);
    if(wcscmp(type,L"BUTTON")==0 && (style & BS_TYPEMASK)==BS_OWNERDRAW)
        SetWindowSubclass(c,dialog_theme::hover,1,0);
    if(wcscmp(type,L"BUTTON")==0 && (style & BS_TYPEMASK)==BS_AUTOCHECKBOX) {
        if(HMODULE theme=LoadLibraryW(L"uxtheme.dll")) {
            using SetTheme=HRESULT (WINAPI*)(HWND,LPCWSTR,LPCWSTR);
            auto set=reinterpret_cast<SetTheme>(GetProcAddress(theme,"SetWindowTheme"));
            if(set) set(c,L"",L"");
            FreeLibrary(theme);
        }
    }
    ui::controls.push_back({c, x, y, w, h});
    return c;
}
void showAdvanced(bool visible) {
    for(HWND h:{processLabel,processSlider,processMute,meterLabel}) ShowWindow(h,visible ? SW_SHOW : SW_HIDE);
}
void showMixer(bool visible) {
    mixerVisible=visible;
    if(!visible && sessionPanelWindow) sessionPanel.stopClipPreview();
    dialog_theme::titleBar(window);
    // Both screens share one compact size so switching does not resize the window.
    RECT bounds{0, 0, ui::px(SessionPanel::Width), ui::px(SessionPanel::Height)};
    AdjustWindowRectExForDpi(&bounds, static_cast<DWORD>(GetWindowLongPtrW(window, GWL_STYLE)), FALSE, 0, ui::dpi);
    SetWindowPos(window, nullptr, 0, 0, bounds.right-bounds.left, bounds.bottom-bounds.top, SWP_NOMOVE | SWP_NOZORDER);
    for (const auto& c : ui::controls) ShowWindow(c.hwnd, visible ? SW_HIDE : SW_SHOW);
    showAdvanced(!visible && detailsVisible);
    ShowWindow(sessionPanelWindow, visible ? SW_SHOW : SW_HIDE);
    SetWindowTextW(window, visible ? L"Portable Mixer — 송출 믹서" : L"Portable Mixer — 설정");
    SetFocus(visible ? GetDlgItem(sessionPanelWindow,sessionPanel.soundboxActive() ? 905 : 909)
        : IsWindowEnabled(micCombo) ? micCombo : GetDlgItem(window,BackToMixer));
    InvalidateRect(window, nullptr, TRUE);
}
void refresh() {
    const int oldMic = static_cast<int>(SendMessageW(micCombo, CB_GETCURSEL, 0, 0));
    const std::wstring selectedId = oldMic >= 0 && oldMic < static_cast<int>(microphones.size()) ? microphones[oldMic].id : L"";
    microphones.clear(); SendMessageW(micCombo, CB_RESETCONTENT, 0, 0);
    microphones.push_back({L"",L"마이크 사용 안 함"});
    SendMessageW(micCombo,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(microphones.front().name.c_str()));
    SendMessageW(micCombo,CB_SETCURSEL,0,0);
    ComPtr<IMMDeviceEnumerator> enumerator; ComPtr<IMMDeviceCollection> collection;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator))) ||
        FAILED(enumerator->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE, &collection))) return;
    const auto cables = virtual_mic::cables();
    UINT count = 0; collection->GetCount(&count);
    int selected = 0;
    for (UINT i = 0; i < count; ++i) {
        ComPtr<IMMDevice> device; ComPtr<IPropertyStore> properties;
        if (FAILED(collection->Item(i, &device))) continue;
        LPWSTR id = nullptr;
        if (FAILED(device->GetId(&id))) continue;
        Mic mic{id, L"Microphone"}; CoTaskMemFree(id);
        if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &properties))) {
            PROPVARIANT name{};
            if (SUCCEEDED(properties->GetValue(PKEY_Device_FriendlyName, &name)) && name.vt == VT_LPWSTR && name.pwszVal)
                mic.name = name.pwszVal;
            PropVariantClear(&name);
        }
        if (std::any_of(cables.begin(), cables.end(), [&](const auto& cable) {
            return virtual_mic::endpointBelongsTo(device.Get(), enumerator.Get(), cable);
        })) continue;
        if (mic.id == selectedId) selected = static_cast<int>(microphones.size());
        microphones.push_back(std::move(mic));
        SendMessageW(micCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(microphones.back().name.c_str()));
    }
    SendMessageW(micCombo, CB_SETCURSEL, selected, 0);
}
void updateGains() {
    const int p = static_cast<int>(SendMessageW(processSlider, TBM_GETPOS, 0, 0));
    const int m = static_cast<int>(SendMessageW(micSlider, TBM_GETPOS, 0, 0));
    engine->processGain = p/100.0f; engine->micGain = m/100.0f;
    SetWindowTextW(processLabel, (std::to_wstring(p) + L"%").c_str());
    SetWindowTextW(micLabel, (std::to_wstring(m) + L"%").c_str());
    SetWindowTextW(processMute, p ? L"음소거" : L"음소거 해제");
    SetWindowTextW(micMute, m ? L"음소거" : L"음소거 해제");
}
void finishClip() {
    if(clipSession) {
        unsavedClip=engine->clipCapture.take();
        clipSession=false;
        if(unsavedClip.empty()) { clipStatus=L"저장할 오디오가 없습니다. 앱을 재생한 뒤 녹음하세요."; return; }
    }
    if(unsavedClip.empty()) return;
    std::wstring warning;
    const auto path=engine->soundboard.saveRecording(unsavedClip,warning);
    if(path.empty()) {
        clipStatus=warning+L" 녹음 버튼으로 다시 저장할 수 있습니다.";
        return;
    }
    std::vector<int16_t>().swap(unsavedClip);
    if(sessionPanelWindow && warning.empty()) {
        const auto clips=engine->soundboard.items();
        const auto found=std::find_if(clips.begin(),clips.end(),[&](const auto& clip) { return clip.path==path; });
        if(found!=clips.end()) sessionPanel.selectRecordedClip(found->slot);
    }
    clipStatus=warning.empty() ? L"사운드박스에 추가했습니다. 클립을 선택해 단축키를 지정하세요."
        : warning+L" recordings 폴더에서 WAV를 찾아 다시 추가할 수 있습니다.";
}
void toggleClipRecording() {
    if(clipSession || !unsavedClip.empty()) { finishClip(); return; }
    if(engine->route.load()!=mix::Route::Live || !engine->output.active.load() || engine->inputs.snapshot().empty()) {
        clipStatus=L"바로 송출에서 앱을 추가하고 송출을 시작한 뒤 녹음하세요.";
        return;
    }
    if(engine->soundboard.items().size()>=Soundboard::Slots) {
        clipStatus=L"사운드박스가 가득 찼습니다. 필요 없는 등록을 해제하고 다시 녹음하세요.";
        return;
    }
    try { engine->clipCapture.start(); clipSession=true; }
    catch(...) { clipStatus=L"녹음을 시작하지 못했습니다. 사용 가능한 메모리를 확인하세요."; }
}
std::wstring microphoneStatus() {
    const auto index=SendMessageW(micCombo,CB_GETCURSEL,0,0);
    if(index<=0 || static_cast<size_t>(index)>=microphones.size()) return L"마이크 꺼짐 · 설정에서 선택";
    const auto name=L"마이크: "+microphones[static_cast<size_t>(index)].name;
    return engine->micGain.load()==0 ? name+L" (음소거)" : name;
}
void update() {
    bool active = engine->active.load();
    if (active && (!virtualDevice || !virtualDevice->ready())) { engine->stop(); active = false; }
    const bool soundbox=engine->route.load()==mix::Route::Soundbox;
    const auto status = engine->statusText();
    for (HWND c : {micCombo, refreshButton, recordCheck}) EnableWindow(c, !active);
    if (virtualDevice) SetWindowTextW(virtualStatus, virtualDevice->status().c_str());
    std::wstring friendly = status;
    if (status.rfind(L"Idle.", 0) == 0) friendly = soundbox ? L"단축키나 ‘나만 듣기’로 클립을 들을 수 있습니다." : L"앱을 추가하거나 설정에서 마이크를 선택하세요.";
    else if (status == L"Starting capture...") friendly = L"오디오 입력을 연결하고 있습니다…";
    else if (status.rfind(L"Mixing", 0) == 0) friendly = status == L"Mixing to virtual microphone and WAV." ? L"CABLE Output 송출 중 · 전체 믹스 WAV 저장 중" : L"CABLE Output 송출 중 · Discord나 게임에서 마이크 입력으로 선택";
    else if (status == L"Stopped. WAV finalized.") friendly = L"녹음 완료 · WAV 파일을 저장했습니다.";
    else if (status == L"Stopped.") friendly = L"송출을 중지했습니다.";
    const auto capture=engine->clipCapture.state();
    if(clipSession && (!capture.recording || !engine->output.active.load())) finishClip();
    if(sessionPanelWindow) {
        const auto notice=!unsavedClip.empty() ? clipStatus
            : !active && virtualDevice && !virtualDevice->ready() ? virtualDevice->status() : friendly;
        sessionPanel.setRunState(active,notice);
        sessionPanel.setMicrophoneStatus(microphoneStatus());
        if(clipSession) {
            const auto seconds=capture.frames/mix::Rate;
            wchar_t time[96]{};
            swprintf_s(time,L"앱 소리 녹음 중 · %02u:%02u / 05:00 · 마이크 제외",
                static_cast<unsigned>(seconds/60),static_cast<unsigned>(seconds%60));
            sessionPanel.setClipRecording(true,time);
        } else sessionPanel.setClipRecording(false,clipStatus);
    }
    wchar_t meter[450]{};
    swprintf_s(meter, L"앱 %.0f%%   마이크 %.0f%%   출력 %.0f%%\n클리핑 %llu   지연 %llu   누락 %llu\n초과 %llu   끊김 %llu   시간 보정 %llu",
        engine->processPeak.load()*100, engine->micPeak.load()*100, engine->outputPeak.load()*100,
        static_cast<unsigned long long>(engine->clips.load()), static_cast<unsigned long long>(engine->late.load()),
        static_cast<unsigned long long>(engine->missing.load()), static_cast<unsigned long long>(engine->overflows.load()),
        static_cast<unsigned long long>(engine->discontinuities.load()),
        static_cast<unsigned long long>(engine->timestampErrors.load()));
    SetWindowTextW(meterLabel, meter);
    if(!mixerVisible) {
        RECT micMeter = ui::rect(36, 178, 568, 7); InvalidateRect(window, &micMeter, FALSE);
        RECT badge = ui::rect(420,17,104,26); InvalidateRect(window, &badge, FALSE);
    }
}
void mute(HWND slider, int& saved) {
    int gain = static_cast<int>(SendMessageW(slider, TBM_GETPOS, 0, 0));
    if (gain) saved = gain;
    SendMessageW(slider, TBM_SETPOS, TRUE, gain ? 0 : saved);
    updateGains();
}
void addTray() {
    tray = {}; tray.cbSize = sizeof(tray); tray.hWnd = window; tray.uID = 1;
    tray.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP; tray.uCallbackMessage = TrayMessage;
    tray.hIcon = brand::icon(GetSystemMetrics(SM_CXSMICON));
    wcscpy_s(tray.szTip, L"Portable Mixer · 앱 오디오 + 마이크 믹스");
    trayAdded = Shell_NotifyIconW(NIM_ADD, &tray) != FALSE;
    if (trayAdded) { tray.uVersion = NOTIFYICON_VERSION_4; Shell_NotifyIconW(NIM_SETVERSION, &tray); }
}
void show() { ShowWindow(window, SW_SHOWNORMAL); SetForegroundWindow(window); }
void trayMenu() {
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, Show, L"믹서 열기");
    AppendMenuW(menu, MF_STRING | (engine->active.load() ? 0 : MF_GRAYED), Stop, L"믹스 중지");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr); AppendMenuW(menu, MF_STRING, Exit, L"종료");
    POINT p{}; GetCursorPos(&p); SetForegroundWindow(window);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON, p.x, p.y, 0, window, nullptr);
    PostMessageW(window, WM_NULL, 0, 0); DestroyMenu(menu);
}
void begin() {
    if (engine->active.load()) return;
    const int micIndex = static_cast<int>(SendMessageW(micCombo, CB_GETCURSEL, 0, 0));
    if (micIndex < 0 || micIndex >= static_cast<int>(microphones.size())) {
        MessageBoxW(window, L"설정에서 마이크 또는 마이크 사용 안 함을 선택하세요.", L"입력 선택", MB_ICONINFORMATION); showMixer(false); SetFocus(micCombo); return;
    }
    const auto micId = microphones[micIndex].id;
    const auto files = engine->soundboard.items();
    const bool readyFile = std::any_of(files.begin(), files.end(), [](const auto& file) { return file.ready; });
    const auto soundbox=engine->route.load()==mix::Route::Soundbox;
    if (micId.empty() && !(soundbox ? readyFile : !engine->inputs.snapshot().empty())) {
        const auto tip = soundbox
            ? engine->soundboard.loading() ? L"파일을 불러오는 중입니다. 완료된 뒤 다시 시작하세요."
              : L"재생할 클립을 추가하거나 설정에서 마이크를 선택하세요."
            : L"바로 송출에서 앱을 추가하거나 설정에서 마이크를 선택하세요.";
        MessageBoxW(window, tip, L"믹스 입력", MB_ICONINFORMATION);
        return;
    }
    if (!virtualDevice || !virtualDevice->ready()) {
        const auto reason=virtualDevice ? virtualDevice->status() : L"가상 마이크를 준비하지 못했습니다.";
        MessageBoxW(window, reason.c_str(), L"가상 마이크 준비 필요", MB_ICONINFORMATION); showMixer(false); return;
    }
    const bool saveWav = SendMessageW(recordCheck, BM_GETCHECK, 0, 0) == BST_CHECKED;
    wchar_t path[32768] = L"mix.wav";
    OPENFILENAMEW save{}; save.lStructSize = sizeof(save); save.hwndOwner = window;
    save.lpstrFilter = L"PCM WAV (*.wav)\0*.wav\0\0"; save.lpstrFile = path; save.nMaxFile = 32768;
    save.lpstrDefExt = L"wav"; save.lpstrTitle = L"녹음할 WAV 파일 위치 선택";
    save.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (saveWav && !GetSaveFileNameW(&save)) return;
    if (!saveWav) path[0] = 0;
    try {
        sessionPanel.stopClipPreview();
        engine->start(micId, path, virtualDevice->renderId());
        outputPath = path;
        InvalidateRect(window, nullptr, FALSE);
    }
    catch (...) { MessageBoxW(window, L"오디오 작업을 시작하지 못했습니다. 믹스를 다시 시작해 보세요.", L"시작 실패", MB_ICONERROR); }
    update();
}
void paint(HDC dc) {
    using namespace ui;
    RECT client{}; GetClientRect(window, &client); fill(dc, client, Background);
    brand::draw(dc, px(20), px(14), px(32));
    text(dc, L"설정", rect(62, 12, 300, 36), title);
    const bool active = engine->active.load();
    const bool starting = active && engine->statusText() == L"Starting capture...";
    pill(dc, rect(420,17,104,26), starting ? L"연결 중" : active ? L"송출 중" : L"대기 중",
        starting ? Amber : active ? Green : Muted, starting ? AmberTint : active ? GreenTint : MutedTint);
    round(dc,rect(20,62,600,132),Surface,14,Line);
    text(dc,L"마이크",rect(36,71,180,28),heading);
    text(dc,active ? L"장치를 바꾸려면 송출을 중지하세요" : L"두 탭에서 같은 마이크를 사용합니다",
        rect(256,74,348,22),small,Muted,DT_RIGHT|DT_SINGLELINE|DT_VCENTER);
    meter(dc,36,181,568,active ? engine->micPeak.load() : 0,Green);
    round(dc,rect(20,205,600,121),Surface,14,Line);
    text(dc,L"가상 마이크",rect(36,214,240,28),heading);
    text(dc,L"Discord · 게임 입력: CABLE Output",rect(278,217,326,22),small,Muted,DT_RIGHT|DT_SINGLELINE|DT_VCENTER);
    if(!outputPath.empty())
        text(dc,outputPath.c_str(),rect(36,305,568,17),small,Muted,DT_SINGLELINE|DT_VCENTER|DT_PATH_ELLIPSIS);
    if(detailsVisible) {
        round(dc,rect(20,375,291,88),Surface,12,Line);
        round(dc,rect(329,375,291,88),Surface,12,Line);
        text(dc,L"앱 전체 음량",rect(36,381,156,26),strong);
        text(dc,L"송출 진단",rect(345,381,220,26),strong);
    }
}
void drawButton(const DRAWITEMSTRUCT& item) {
    // Same painter as the mixer panel and dialogs; roles follow each button's weight.
    ui::Button kind = ui::Button::Secondary;
    if (item.CtlID == Details) kind = ui::Button::Quiet;
    ui::drawButton(item, kind, item.CtlID == BackToMixer || item.CtlID == Details ? ui::Background : ui::Surface);
}
void closeMixer() {
    engine->stop(); finishClip();
    if(!unsavedClip.empty() && MessageBoxW(window,L"녹음 WAV를 저장하지 못했습니다. 저장하지 않고 종료할까요?",
            L"저장하지 못한 녹음",MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2)!=IDYES) { update(); return; }
    DestroyWindow(window);
}
LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (taskbarCreated && msg == taskbarCreated) { addTray(); return 0; }
    switch (msg) {
    case WM_CREATE:
        window = hwnd;
        ui::dpi = GetDpiForWindow(hwnd); ui::fonts();
        control(L"BUTTON", L"← 믹서", BS_OWNERDRAW | WS_TABSTOP, 532, 14, 88, 32, BackToMixer);
        micCombo = control(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL | WS_TABSTOP, 36, 106, 408, 220, Microphones);
        ui::darkTheme(micCombo, L"DarkMode_CFD");
        refreshButton = control(L"BUTTON", L"장치 새로고침", BS_OWNERDRAW | WS_TABSTOP, 454, 102, 150, 30, Refresh);
        micSlider = control(TRACKBAR_CLASSW, L"마이크 볼륨", TBS_HORZ | TBS_NOTICKS | WS_TABSTOP, 36, 143, 388, 30, MicGain);
        micLabel = control(L"STATIC", L"100%", SS_RIGHT | SS_CENTERIMAGE, 430, 145, 60, 26);
        micMute = control(L"BUTTON", L"음소거", BS_OWNERDRAW | WS_TABSTOP, 500, 143, 104, 30, MuteMic);
        virtualStatus = control(L"STATIC", L"가상 마이크 준비 중…", SS_LEFT | SS_ENDELLIPSIS | SS_CENTERIMAGE, 36, 242, 568, 24);
        recordCheck = control(L"BUTTON", L"전체 믹스 WAV로 저장", BS_AUTOCHECKBOX | WS_TABSTOP, 36, 270, 290, 30, RecordWav);
        control(L"BUTTON", L"VB-CABLE 설치 / 안내", BS_OWNERDRAW | WS_TABSTOP, 420, 270, 184, 30, CableHelp);
        detailsButton = control(L"BUTTON", L"고급 설정 ▾", BS_OWNERDRAW | WS_TABSTOP, 20, 333, 128, 32, Details);
        processLabel = control(L"STATIC", L"100%", SS_RIGHT | SS_CENTERIMAGE, 231, 380, 64, 29);
        processSlider = control(TRACKBAR_CLASSW, L"앱 전체 볼륨", TBS_HORZ | TBS_NOTICKS | WS_TABSTOP, 36, 415, 155, 30, ProcessGain);
        processMute = control(L"BUTTON", L"음소거", BS_OWNERDRAW | WS_TABSTOP, 199, 415, 96, 30, MuteProcess);
        meterLabel = control(L"STATIC", L"", SS_NOPREFIX, 345, 409, 260, 50);
        SendMessageW(meterLabel,WM_SETFONT,reinterpret_cast<WPARAM>(ui::small),TRUE);
        for (HWND slider : {processSlider, micSlider}) {
            SendMessageW(slider, TBM_SETRANGE, TRUE, MAKELPARAM(0, 200));
            SendMessageW(slider, TBM_SETPOS, TRUE, 100);
            SendMessageW(slider, TBM_SETPAGESIZE, 0, 10);
        }
        showAdvanced(false);
        refresh(); updateGains(); update(); addTray(); SetTimer(hwnd, 1, 100, nullptr);
        sessionPanelWindow = sessionPanel.create(hwnd,engine->output,engine->monitor,engine->inputs,&engine->soundboard);
        engine->soundboard.suspendHotkeys(true);
        if (sessionPanelWindow) showMixer(true);
        return 0;
    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case BackToMixer: showMixer(true); break;
        case OpenSettings: showMixer(false); break;
        case ChangeRoute:
            if(lParam) {
                if(clipSession) finishClip();
                engine->route=mix::Route::Soundbox;
                engine->soundboard.suspendHotkeys(false);
            } else {
                engine->route=mix::Route::Live;
                engine->soundboard.suspendHotkeys(true);
                engine->soundboard.stopAll();
            }
            update();
            break;
        case ToggleClipRecording: toggleClipRecording(); update(); break;
        case ToggleMix:
            if(engine->active.load()) { engine->stop(); if(clipSession) finishClip(); update(); }
            else begin();
            break;
        case Refresh: refresh(); update(); break;
        case CableHelp:
            if (virtual_mic::cables().empty()) {
                if (cable_installer::offer(hwnd)) DestroyWindow(hwnd);
            } else ShellExecuteW(hwnd, L"open", L"https://vb-audio.com/Cable/", nullptr, nullptr, SW_SHOWNORMAL);
            break;

        case MuteProcess: mute(processSlider, savedProcessGain); break;
        case MuteMic: mute(micSlider, savedMicGain); break;
        case Details:
            detailsVisible = !detailsVisible;
            showAdvanced(!mixerVisible && detailsVisible);
            SetWindowTextW(detailsButton, detailsVisible ? L"고급 설정 ▴" : L"고급 설정 ▾");
            { RECT diagnostics = ui::rect(20, 372, 600, 94); InvalidateRect(hwnd, &diagnostics, FALSE); }
            break;
        case Stop: engine->stop(); if(clipSession) finishClip(); update(); break;
        case Show: show(); break;
        case Exit: closeMixer(); break;
        }
        return 0;
    case WM_HSCROLL: updateGains(); return 0;
    case WM_MEASUREITEM: reinterpret_cast<MEASUREITEMSTRUCT*>(lParam)->itemHeight=ui::px(22); return TRUE;
    case WM_DRAWITEM: {
        auto& d=*reinterpret_cast<DRAWITEMSTRUCT*>(lParam);
        if(d.CtlType==ODT_COMBOBOX) {
            ui::fill(d.hDC,d.rcItem,(d.itemState&ODS_SELECTED) ? ui::Soft : ui::Surface);
            std::wstring name=L"마이크를 선택하세요";
            if(d.itemID<microphones.size()) name=microphones[d.itemID].name;
            RECT r=d.rcItem; r.left+=ui::px(8); r.right-=ui::px(5);
            ui::text(d.hDC,name.c_str(),r,ui::body,ui::Ink,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS);
            if((d.itemState&ODS_FOCUS) && !(d.itemState&ODS_NOFOCUSRECT)) ui::focusRing(d.hDC,d.rcItem,6);
        } else drawButton(d);
        return TRUE;
    }
    case WM_NOTIFY: {
        auto* n=reinterpret_cast<NMCUSTOMDRAW*>(lParam);
        if(n->hdr.code==NM_CUSTOMDRAW && (n->hdr.hwndFrom==processSlider || n->hdr.hwndFrom==micSlider)) {
            if(n->dwDrawStage!=CDDS_PREPAINT) return CDRF_DODEFAULT;
            RECT r{},thumb{}; GetClientRect(n->hdr.hwndFrom,&r);
            SendMessageW(n->hdr.hwndFrom,TBM_GETTHUMBRECT,0,reinterpret_cast<LPARAM>(&thumb));
            ui::fill(n->hdc,r,ui::Surface);
            int y=(thumb.top+thumb.bottom)/2, x=(thumb.left+thumb.right)/2;
            RECT track{ui::px(10),y-ui::px(2),r.right-ui::px(10),y+ui::px(2)};
            ui::round(n->hdc,track,ui::Line,4,ui::Line);
            track.right=x; ui::round(n->hdc,track,ui::Accent,4,ui::Accent);
            RECT knob{x-ui::px(5),y-ui::px(9),x+ui::px(5),y+ui::px(9)};
            ui::round(n->hdc,knob,ui::Ink,5,ui::Ink);
            if(GetFocus()==n->hdr.hwndFrom && !ui::focusHidden(n->hdr.hwndFrom)) { InflateRect(&knob,ui::px(3),ui::px(3)); ui::focusRing(n->hdc,knob,8); }
            return CDRF_SKIPDEFAULT;
        }
        break;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX: {
        HDC dc = reinterpret_cast<HDC>(wParam); const HWND from = reinterpret_cast<HWND>(lParam);
        const bool secondary = from == virtualStatus || from == meterLabel;
        SetTextColor(dc, secondary ? ui::Muted : ui::Ink); SetBkColor(dc, ui::Surface);
        return reinterpret_cast<LRESULT>(ui::surface);
    }
    case WM_ERASEBKGND: return 1;
    case WM_PRINTCLIENT: paint(reinterpret_cast<HDC>(wParam)); return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps{}; HDC dc = BeginPaint(hwnd, &ps);
        RECT r{}; GetClientRect(hwnd, &r); HDC buffer = CreateCompatibleDC(dc);
        HBITMAP bitmap = CreateCompatibleBitmap(dc, r.right, r.bottom);
        auto old = SelectObject(buffer, bitmap); paint(buffer);
        BitBlt(dc, 0, 0, r.right, r.bottom, buffer, 0, 0, SRCCOPY);
        SelectObject(buffer, old); DeleteObject(bitmap); DeleteDC(buffer); EndPaint(hwnd, &ps); return 0;
    }
    case WM_DPICHANGED: {
        ui::dpi = HIWORD(wParam); ui::fonts(); ui::layout();
        SendMessageW(meterLabel,WM_SETFONT,reinterpret_cast<WPARAM>(ui::small),TRUE);
        for (WPARAM index : {WPARAM{0}, static_cast<WPARAM>(-1)})
            SendMessageW(micCombo, CB_SETITEMHEIGHT, index, ui::px(22));
        if (sessionPanelWindow) sessionPanel.dpiChanged();
        auto r = reinterpret_cast<RECT*>(lParam);
        SetWindowPos(hwnd, nullptr, r->left, r->top, r->right-r->left, r->bottom-r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        InvalidateRect(hwnd, nullptr, TRUE); return 0;
    }
    case WM_SIZE: if (wParam == SIZE_MINIMIZED && trayAdded) ShowWindow(hwnd, SW_HIDE); return 0;
    case WM_TIMER: update(); return 0;
    case TrayMessage:
        if (LOWORD(lParam) == WM_CONTEXTMENU) trayMenu();
        else if (LOWORD(lParam) == NIN_SELECT || LOWORD(lParam) == NIN_KEYSELECT) show();
        return 0;
    case WM_CLOSE: closeMixer(); return 0;
    case WM_QUERYENDSESSION: return TRUE;
    case WM_ENDSESSION: if (wParam) { engine->stop(); finishClip(); DestroyWindow(hwnd); } return 0;
    case WM_DESTROY:
        KillTimer(hwnd, 1);
        // Release the child's WASAPI session references before asking PnP to
        // disable the adapter. Child WM_DESTROY normally runs after this one.
        if (IsWindow(sessionPanelWindow)) DestroyWindow(sessionPanelWindow);
        engine.reset();
        virtualDevice.reset();
        if (trayAdded) Shell_NotifyIconW(NIM_DELETE, &tray);
        PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}
}
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCommand) {
    const int guard = virtual_mic::guardCommandLine();
    if (guard >= 0) return guard;
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(com)) return 1;
    int code = 1;
    try {
        if (virtual_mic::cables().empty() && cable_installer::offer(nullptr)) { CoUninitialize(); return 0; }
        virtualDevice = std::make_unique<virtual_mic::Device>();
        engine = std::make_unique<AudioEngine>();
        INITCOMMONCONTROLSEX init{sizeof(init), ICC_BAR_CLASSES|ICC_HOTKEY_CLASS}; InitCommonControlsEx(&init);
        taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
        WNDCLASSEXW wc{}; wc.cbSize = sizeof(wc); wc.lpfnWndProc = wndProc; wc.hInstance = instance;
        wc.lpszClassName = L"PortableMixerCapturePrototype"; wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = brand::icon(GetSystemMetrics(SM_CXICON));
        wc.hIconSm = brand::icon(GetSystemMetrics(SM_CXSMICON));
        if (RegisterClassExW(&wc)) {
            ui::dpi = GetDpiForSystem();
            RECT rect{0, 0, ui::px(SessionPanel::Width), ui::px(SessionPanel::Height)}; AdjustWindowRectExForDpi(&rect, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, FALSE, 0, ui::dpi);
            HWND h = CreateWindowExW(0, wc.lpszClassName, L"Portable Mixer",
                WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT,
                rect.right-rect.left, rect.bottom-rect.top, nullptr, nullptr, instance, nullptr);
            if (h) {
                ShowWindow(h, showCommand); MSG msg{}; BOOL result;
                while ((result = GetMessageW(&msg, nullptr, 0, 0)) > 0) {
                    if(msg.message==WM_KEYDOWN && msg.wParam==VK_F5 && IsChild(h,msg.hwnd)) {
                        if(mixerVisible && sessionPanelWindow) sessionPanel.refreshApps();
                        else if(!mixerVisible && !engine->active.load()) { refresh(); update(); }
                    } else if (!IsDialogMessageW(h, &msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
                }
                code = result < 0 ? 1 : static_cast<int>(msg.wParam);
            }
        }
    } catch (...) { MessageBoxW(nullptr, L"Portable Mixer could not initialize.", L"Error", MB_ICONERROR); }
    engine.reset(); virtualDevice.reset(); ui::release(); CoUninitialize(); return code;
}
