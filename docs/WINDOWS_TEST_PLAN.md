# Windows 11 acceptance plan

This is a test procedure, not evidence that every check ran. Record the app version and SHA256, Windows build, microphone and speaker models, Windows display scaling, driver version, and Discord version.

## Automated checks

Run `scripts/build-windows.ps1` with the Visual Studio 2022 C++ Build Tools and Windows SDK. CTest verifies the mixer, WAV and PCM helpers, mixer-panel commands and faders, WAV/MP3/MP4 soundboard decoding and shortcut settings, the monitoring state machine, app selection, simulated device lifecycle, and the EXE's resources. It does not install VB-CABLE, capture a physical microphone, or join Discord.

From the Release build directory, run these optional checks on an interactive Windows desktop with working audio endpoints:

```powershell
.\process_capture_tests.exe
.\process_capture_tests.exe --preview-smoke
.\mix_monitor_tests.exe --hardware-smoke
```

The first plays a quiet generated tone and checks actual process loopback, outgoing mute, and unchanged Windows session settings. The preview check captures the test process's own quiet speaker signal before and after stopping and restarting the preview. The monitoring check exercises speaker rendering and rejects the outgoing endpoint as a monitoring route. If one standard VB-CABLE is already enabled on a test PC, `.\process_capture_tests.exe --virtual-output` also exercises sustained, silent, microphone-free rendering to it. This executable does not enable or disable the device.

## Manual checks

Use an isolated test session for driver installation and Discord. Prefer headphones when monitoring a physical mic. At least one input (a selected app, a ready clip, or an enabled mic) is required to start.

| Area | Procedure | Expected |
|---|---|---|
| Clean installation | Launch without VB-CABLE and decline. Open Output Settings and accept the bundled installer. Follow the vendor's reboot guidance. | Declining leaves configuration available. Installation is explicit. The app reports the detected device/cleanup state before exiting. |
| Device lifecycle | Launch, then close. Repeat with tray hide/show and with termination of only the main process. | Launch enables the standard cable. Hiding keeps it active. Closing disables it. The surviving guard attempts cleanup after main-process termination. |
| Process isolation | Play one generated tone in each of two apps. Add only the first and inspect the saved WAV. Add the second while mixing, then test its fader and mute. | Only selected signals reach the mix. Faders/mute are independent. Original app session levels are unchanged. |
| App reconnect | Close and restart a selected app while another source keeps playing. | The closed app goes quiet without stopping the mix. The same executable reconnects and retains its mix gain and mute. |
| Mic and full-mix WAV | Choose a physical mic and enable the full-mix WAV option. Start with an app and speak. Switch to Soundbox while continuing to speak, then play a clip and stop. | The same mic stays live on both tabs. Live sends app + mic, Soundbox sends clip + mic, and Soundbox between clips sends only the mic. The WAV is stereo PCM16 at 48 kHz. |
| Record and replay | While Live is sending an app and the mic, record some app audio while speaking, then switch tabs. Assign a shortcut to the saved recording. | The mic is audible to the listener during the recording, but absent from the saved clip. The WAV is added to Soundbox and the new shortcut plays it with the current mic input. |
| Soundbox | Import WAV, MP3 and MP4. Test shortcut conflict, gain, simultaneous clips, repeat-to-stop, EOF, stop-all, removal and restart. Repeat from another app while the mixer is in the tray. | Only the MP4 audio track is used. Registered hotkeys work while Soundbox is sending, not while Live is selected. Reopening restores paths, shortcuts and gains. Removing a registration leaves the file intact. |
| Local clip preview | With sending stopped, select a clip and press **나만 듣기**. Move the clip volume slider, then repeat while sending with the physical mic muted. Compare with **송출 재생**. | Local playback uses the selected clip volume and does not enter the outgoing or WAV mix. Actual send uses **송출 재생**. A default VB-CABLE output must be rejected for local preview. |
| Monitoring and receiving applications | Listen on default speakers. In a private Discord or game voice test choose CABLE Output as the input and check both tabs. Toggle monitoring and briefly set CABLE Input as the default output before restoring your normal device. | Monitoring uses the final mix and can stop independently. The app refuses to monitor through the outgoing endpoint. Discord and game reception are checked separately. |
| Failures and recovery | Unplug a selected mic or output, deny mic access, cancel the WAV picker, and test an unwritable output location. | No fall back to unrelated input/output. Failures are visible. A canceled WAV picker does not start the mix. |
| Keyboard, DPI and tray | Try the mixer, app picker, soundboard, shortcut dialog and output settings at 100%, 125%, 150% and on a second display. Navigate with Tab, arrows, Space and Escape. Restart Explorer while hidden. | Controls remain visible and usable. Focus is clear. The tray icon returns after Explorer restarts. |
| Extended run | Run several sources for at least one hour. Repeat start/stop with WAV, monitor clip/overflow counters, and check CPU, memory and timing. | A stopped run finalizes its WAV. Record any gaps, drift or clipping rather than assuming sample-accurate synchronization. |

When testing capture isolation, disable speaker-to-microphone pickup or mute the mic digitally. Do not open the WAV until mixing has stopped and its RIFF header has been finalized.
