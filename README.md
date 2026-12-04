<p align="center">
  <img src="assets/portable-mixer.png" width="112" alt="Portable Audio Mixer icon">
</p>
<h1 align="center">Portable Audio Mixer</h1>
<p align="center"><strong>Mix your audio. Shape your sound.</strong></p>
<p align="center">
  <img src="https://img.shields.io/badge/version-0.7.3-a78bfa?style=flat-square" alt="Version 0.7.3">
  <img src="https://img.shields.io/badge/platform-Windows_11_x64-60a5fa?style=flat-square" alt="Windows 11 x64">
  <img src="https://img.shields.io/badge/audio-48_kHz_%C2%B7_stereo-5eead4?style=flat-square" alt="48 kHz stereo">
  <a href="LICENSE"><img src="https://img.shields.io/badge/source-MIT-a78bfa?style=flat-square" alt="Source license: MIT"></a>
</p>
<p align="center">
  <a href="https://github.com/minjae9010/portable-audio-mixer/releases/latest/download/PortableMixer.exe"><img src="https://img.shields.io/badge/Download-PortableMixer.exe-7c3aed?style=for-the-badge&logo=windows&logoColor=white" alt="Download PortableMixer.exe"></a>
</p>
<p align="center">
  <a href="README.md">English</a> · <a href="README.ko.md">한국어</a> · <a href="README.ja.md">日本語</a> · <a href="README.zh-CN.md">简体中文</a>
</p>

---

## Your app audio and microphone, together

Send either your selected browser/apps or your soundbox clips to Discord or a game's voice chat through **VB-CABLE**. The same microphone remains live when you switch tabs. App faders affect only the outgoing mix, and you can monitor or save that mix separately.

| Mix | Control | Listen |
|:---|:---|:---|
| Live tab · apps + mic | Independent outgoing app gains | Hear the final mix through default speakers |
| Soundbox tab · clips + mic | Global clip shortcuts | Monitor independently of output |

> [!IMPORTANT]
> The bundled VB-CABLE installer requires your consent and administrator access. Actual process capture and speaker monitoring passed on Windows. Driver installation, real VB-CABLE output and Discord reception were not tested for this build.

## Quick start

1. **[Download PortableMixer.exe](https://github.com/minjae9010/portable-audio-mixer/releases/latest/download/PortableMixer.exe)**, run it on Windows 11 x64, and approve the UAC prompt.
2. If VB-CABLE is missing, select `예` (Yes) to open the bundled official installer, then choose **Install Driver**. After the installer closes, the app disables the device and exits. Reboot if the manufacturer requests it, then launch the app again.
3. In `설정` (Output Settings), choose your physical microphone. It is off initially. In `바로 송출` (Live), add a browser or app and start output. Browsers are captured as an app, not by individual tab.
4. Select **CABLE Output (VB-Audio Virtual Cable)** as the microphone input in Discord or the game. If the game follows Windows' default microphone and has no input selector, set that default to CABLE Output and restart the game. Keep your usual speakers or headphones as the output.
5. Close the app with **X** or **Exit** to disable the VB-CABLE device. The next launch enables it again.

The EXE includes the complete official Pack45 package and its original readme. No separate ZIP download or runtime network connection is needed. If you decline installation, you can configure the mixer but cannot start output. Use `VB-CABLE 설치 / 안내` (VB-CABLE Installation / Guide) to try again later. The app UI uses Korean labels.

### Audio path

```text
Selected apps OR soundbox clips
          + microphone in both modes
          │
     Portable Mixer ──────► WAV file (optional)
          │
      CABLE Input         playback side
          │
      CABLE Output        recording side
          │
        Discord
```

Output uses WASAPI shared mode at **48 kHz / stereo / PCM16**. Keep your usual speakers or headphones as the Windows default output. Main-screen app faders and mute change only each captured contribution to the mix, preserving the original Windows session settings. Apps can be added or removed while mixing; closed inputs become silent and reconnect after the same app restarts. Other apps sending directly to CABLE can also be heard at its capture endpoint.

## Record a clip and play it with a shortcut

While Live output is running, start an app recording. It saves the app audio only, without the microphone, up to five minutes. Ending the recording or switching to Soundbox saves a WAV under `%LOCALAPPDATA%\PortableAudioMixer\recordings` and adds it to Soundbox. Assign a shortcut there. In Soundbox, only clips and the microphone go out. The microphone continues even between clips. Output Settings still has a separate full-mix WAV option.

You can also import local WAV, MP3 or MP4 files. For MP4, only the first audio track is used. Select a clip to adjust its volume or assign a shortcut. **자동 지정** assigns an available Ctrl+Alt chord, or you can enter your own. While Soundbox is selected, the shortcut plays locally when output is off and sends the clip when output is on. Press again to stop and a third time to restart from the beginning. **나만 듣기** always previews locally. When sending, **클립만 듣기** monitors only clips on your speakers without your microphone. The box holds up to 16 clips. Imported files stay in their original locations. Windows N needs the Media Feature Pack for Soundbox.

## Hear your current audio

Turn on **`내 스피커로 듣기` (Listen on my speakers)** to send the exact final mix block to the Windows default speakers as well as the virtual microphone. App gains, mute, microphone gain, and the output master all apply. No capture-device selection is needed. You can enable it before starting the mix; turning it off only stops speaker monitoring.

If the Windows default output is the same virtual-cable endpoint, monitoring is blocked. Choose physical speakers as the Windows default and toggle listening off and on. Speaker failure does not stop virtual-microphone output. Original app playback may overlap the monitored mix when both use the same speakers. This monitors local audio before Discord processing.

## Device lifecycle

| Action | What happens |
|:---|:---|
| Launch the app | Enables the standard VB-CABLE device |
| Stop the mix | Stops audio; keeps the device enabled |
| Minimize / hide to tray | Keeps the app and device active |
| Close with X / Exit | Stops audio and disables the device |
| Main app crashes | A separate watcher attempts to disable the device |

<details>
<summary><strong>Device behavior and recovery details</strong></summary>

- Disabling operates on the Windows PnP device, including playback and recording endpoints. It is more than muting audio.
- The driver package stays installed. Disabled entries can remain in Device Manager or Windows settings, and Discord may take time to refresh its list.
- If both the app and its watcher are killed, or power is lost, cleanup cannot run. Relaunch and exit the app, or disable the device manually in Device Manager.
- Only one standard VB-CABLE is supported. CABLE A/B/C/D, Voicemeeter, and other devices are not controlled. Multiple matching devices cause startup to stop.
- Other programs sharing this VB-CABLE also lose access when this app disables it.

</details>

## Validation

Windows Release builds passed seven automated tests. The Windows process-loopback and default-speaker monitoring smoke tests also passed.

| Check | Recorded result |
|:---|:---|
| Windows app build | Passed |
| Mixer / WAV / PCM core tests | Passed |
| Device lifecycle simulations | 11 scenarios passed |
| Bundled package integrity | 31 files matched original sizes and SHA256 hashes |
| Official Pack45 Windows 10/11 x64 catalog | Microsoft signature verified |
| Bundled installer execution on the test PC | **Not tested** |
| Actual device activation / deactivation, WASAPI output, Discord reception | **Not verified** |

[Hardware validation procedure (Korean)](docs/VIRTUAL_CABLE.ko.md) · [Download checksums](downloads/SHA256SUMS.txt)

## Build

Use Visual Studio 2022 C++ Build Tools, Windows SDK, and CMake. Run from the repository root in Developer PowerShell:

```powershell
.\scripts\build-windows.ps1
```

The current app build does not require the WDK. The build checks the original `downloads/VBCABLE_Driver_Pack45.zip` using SHA256 and embeds it as a resource. Distribute the EXE.

For a Linux cross-build, install CMake and Ninja, set `LLVM_MINGW_ROOT` to the extracted LLVM-MinGW toolchain, and run `./scripts/build-cross-linux.sh`. Run the resulting Windows tests on Windows.

## Documentation and licensing

- [Detailed Korean guide](README.ko.md)
- [VB-CABLE verification procedure (Korean)](docs/VIRTUAL_CABLE.ko.md)
- [Release notes (Korean)](docs/EXE_RELEASE.ko.md)

App source is licensed under [MIT](LICENSE). **VB-CABLE is a separate VB-Audio Donationware product**, excluded from this project's MIT license. See the manufacturer's [licensing and distribution terms](https://vb-audio.com/Services/licensing.htm) and [donation / license purchase page](https://shop.vb-audio.com/en/win-apps/11-vb-cable.html).

<details>
<summary>Legacy driver experiments</summary>

`driver/` and `downloads/driver/` preserve the earlier 0.3 custom-driver experiment and unsigned packages. **The current app does not use them; do not install them.** Older WAV prototype documents and UI validation records describe their respective historical versions.

</details>
