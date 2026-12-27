# ClearPhone

[Latest published Windows x64 package](https://github.com/NingKingStar/ClearPhone/releases/latest) · [中文](README.md) · [All releases](https://github.com/NingKingStar/ClearPhone/releases) · [Older Android 0.12.1 preview APK](https://github.com/NingKingStar/ClearPhone/releases/download/v0.12.1-preview/ClearPhone-Android-0.12.1-preview.apk)

**Development snapshot for other devices.** [Resume development](docs/handoff-0.18.2.en.md) · [Field results and open checks](docs/pc-acceptance-0.18.2.en.md). Full device acceptance is still pending.

The ClearPhone 0.18.2 candidate uses Qt 6.8 Quick and C++20. Two-way requests require Android 0.13.0 or later. The older APK linked above lacks these features. In-place updates preserving data require the same package ID and signing key. Never publicly distribute debug-signed APKs.

The desktop app has three connection modes.

- **PC control** requires ClearPhone 0.14.0 or later for Android. The current Android candidate is 0.14.1 (version code 20). Windows hosting is off by default. On first connection, compare the codes on both devices and choose **仅观看** (View only) or **允许操控** (Allow control) on the PC. Both devices remember the grant by default, so the same device can reconnect with the same permissions without another prompt. To confirm every connection, enable **每次连接前询问** (Ask every time) on Windows. Standard and administrator modes require separate grants. Switching from viewing to control requires fresh approval. Existing mirroring trust never grants control of the PC. See [setup, permissions and test limits](docs/pc-control.en.md).
- **Direct control**: connect over wireless or USB debugging and use the bundled scrcpy and adb. It supports remembered devices, automatic startup connection, quality and frame rate, audio, single-screen or dual-screen display, manual reconnect, screen controls, the system tray, and a hide-viewer shortcut.
- **LAN mirroring**: does not require ADB. It supports nearby discovery, QR or pairing codes, pasting a phone CP02 pairing code, trusted devices, touch input, synchronized audio, lock recovery, and a 90-second connection retry window.

The desktop and Android apps share the **Liquid Platinum** visual and interaction system: a silver-mist device stage, white hairline parameter panels, and anodized obsidian primary actions; the video viewer and scanner use a low-reflection dark stage. Simulated keys sit flush directly below the phone picture with the exact same width, with no gap and without covering it. The Android home screen separates nearby computers, touch and accessibility permissions, and fallback connection entries, while quality, frame rate, audio, and diagnostics live in bottom sheets. The 34-pixel-high navigation bar uses logical pixels and shows icons with labels on hover.

Enable “降低显卡占用” (Reduce GPU usage) in Direct control to decode video on the CPU starting with the next USB or wireless debugging connection. The GPU still renders the picture. This computer remembers the setting for automatic connections and retries. Resolution and frame rate limits stay unchanged. If playback stutters at high resolutions or frame rates, turn the switch off and reconnect to restore automatic decoding.

**120 fps with the phone panel off**. Some OPlus systems retain the last refresh interval after the panel turns off. When the current rate is low, the configured peak is at least 120 Hz, battery saver is off and no minimum rate is set, Direct control briefly requests 120 Hz. It removes the request after about 250 ms before turning the panel off. Existing minimum rates are preserved. Actual frame rates still depend on the app, encoder and connection.

**Live FPS**. The native title bar of the Direct control window shows new frames rendered by the PC player each second. A dash means no sample is available yet. A static picture can show 0 FPS. This may differ from the configured cap, phone refresh rate and frames ultimately displayed by the monitor. Both players support it. Run `py desktop/tests/replay.py --fps` to check moving and idle samples.

**Native quality**. Native Direct control preserves the phone's current output resolution and fits the initial window to the desktop work area. Both H.264 and HEVC are lossy and smaller windows downsample the image. For 30, 60 and 120 fps, target bitrates are 12, 16 and 24 Mbps over Wi-Fi or 12, 24 and 40 Mbps over USB. Other resolution presets retain 8 Mbps. On an unstable wireless link, try a lower frame rate or resolution. Manual and automatic connections to saved devices use explicitly selected Direct control quality and FPS preferences, retaining saved values for unset options.

## Quick start

1. Extract the complete Windows x64 portable ZIP, then run `ClearPhone.exe`. Keep the Qt and FFmpeg DLLs, the `platforms`, `qml`, and other Qt runtime directories, and the `scrcpy` folder beside it. GitHub source archives do not include the runtime.
2. Choose a connection method. Direct control of the phone requires Android 12 or later with Developer options enabled. PC control and LAN mirroring use the ClearPhone app on Android 10 or later without ADB.
3. Authorize only computers you trust. Do not expose pairing codes, QR codes, debugging ports, or the local data directory.

## Direct control

### Choosing a player in 0.18.2

The 120 FPS setting caps the rate for phone control. When a video supplies about 60 frames per second, the player shows those frames without interpolation. Version 0.18.1 handled complete pairs. This change also preserves pairs followed by a partial header or payload and reduces display checks during screen-off playback. Session checks now run asynchronously. After five seconds without valid confirmation the PC still stops control. When confirmation is required for each connection, the PC closes a phone-initiated resume prompt after 30 seconds even if the phone disconnects. If the phone replaces a request while you hold down the mouse button or Space on Allow or Decline, releasing it leaves the new request unanswered. Press again to respond. An accessibility press on the currently visible button can allow, decline or cancel a request. See [replay and device checks](docs/direct-core.en.md).

Normal desktop launches now use ClearPhoneNative for USB and wireless debugging. It shares scrcpy Server 5.1 with the bundled stable player. D3D11 averages luma across each reduced pixel with limited detail enhancement. Touch coordinates use the same aspect-fit rectangle. The player keeps only the latest decoded surface and spaces closely arriving frames. While hidden or minimized, it drains packets, skips dependent frames and requests a fresh picture when needed. Audio and phone takeover stay active. LAN mirroring is unchanged.

Under **手机直控 → 视频编码** (Direct control → Video codec), choose H.264 (default) or HEVC / H.265. A failed HEVC video path tries H.264 on the same verified phone. If native playback fails again, the stable player gets one attempt. The saved codec choice stays intact. If the phone identity cannot be confirmed or PC audio fails, reconnect manually.

**自适应码率** (Adaptive bitrate) is off by default. Change it before connecting or while paused. Off always uses the fixed targets above, including retries and fallback. On uses a device echo over ADB during active playback. Four consecutive round trips of at least 140 ms lower the target by one quarter of the fixed rate, down to half. Twelve consecutive samples at or below 60 ms raise it one step, up to the fixed rate. There is a cooldown between changes. Low or static FPS alone cannot lower quality. Resolution and FPS caps stay fixed. Changes restart the player and can briefly interrupt audio and video. Both choices are saved on this PC.

To use the stable scrcpy player for one launch, exit fully from the tray and run the following in PowerShell in the extracted folder. The next normal launch uses the native player. The override leaves preferences and remembered devices intact.

```powershell
$env:CLEARPHONE_DIRECT_CORE = 'stable'
try { Start-Process -FilePath .\ClearPhone.exe } finally { Remove-Item Env:CLEARPHONE_DIRECT_CORE }
```

The native player uses the same scrcpy Server. Automatic mode prefers D3D11VA with FFmpeg software fallback. “Reduce GPU usage” selects software decoding directly. A missing player, startup failure or video failure triggers one attempt with the stable player. PC audio uses Opus and Qt playback. Forwarding failure stops direct control. Check ClearPhoneNative in the Windows volume mixer. Do not launch the helper on its own.

See [measurements, methodology and limitations](docs/direct-core.en.md). Replay measures the local player. Device and network behavior can differ.

Select **手机直控** (direct control) on the PC, refresh the device list as needed, set the quality and maximum frame rate and audio destination, then start control.

Click a phone text field in the direct-control viewer to type with the PC keyboard. Windows IME text is sent when you confirm a candidate. Backspace, Enter, arrow keys and Ctrl+V are supported. Switching windows, hiding the viewer or taking over on the phone stops forwarding. LAN mirroring still supports only touch and navigation.

Non-ASCII text such as Chinese and Ctrl+V use Android paste and replace the phone clipboard. Avoid entering sensitive information this way. Apps or fields that block paste may reject this text. Automatic clipboard sync between the PC and phone stays off.

| Method | First connection |
| --- | --- |
| Same-network wireless | Put the phone and PC on the same trusted network. Enable Wireless debugging on the phone and choose Pair device with pairing code. On the PC, expand **首次配对或手动连接** and enter the pairing IP:port and six-digit code shown on the phone. Pairing and connection ports can differ. If the device does not appear, enter the IP:port shown at the top of the main Wireless debugging screen. |
| USB fallback | Enable USB debugging, connect a data cable, and verify this PC before approving the debugging prompt on the unlocked phone. |

### My devices

On the first direct connection, enable **记住此设备** (Remember device) and **启动时自动连接** (Auto-connect at startup) as needed. At startup, ClearPhone connects only to the last device marked for automatic connection, verifies its authorized ADB identity and uses its saved transport, quality and frame rate. Ending the session explicitly suppresses automatic reconnection for the rest of that launch. **忘记** (Forget) deletes only ClearPhone's local preferences and leaves Android debugging authorization intact. For a remembered wireless phone with automatic connection enabled, discovery and offline recovery retry after 1, 2, 4, 8 and 16 seconds. A matching authorized mDNS name and IP are treated as one phone. A detected lock stops automatic attempts. Unlock and click Resume. Manual disconnect cancels pending retries.

### Audio, lock recovery, and windows

Under **手机直控 → 首选声音输出** (Direct control → Preferred audio output), choose **手机** (Phone, the default) or **电脑** (PC). The speaker button at the bottom of the viewer shows the current output. Click it to switch between Phone and PC while video and controls stay connected. Successful switches are saved for new, saved and automatic connections. Changes made while paused take effect on resume.

With PC selected, supported phones stop local playback and send audio to the computer. Switching to Phone stops forwarding. ClearPhone checks the Windows playback session of a separate scrcpy audio process. If switching to PC fails, playback stays on the phone and the title bar shows an error. If initial PC playback fails or confirmed forwarding breaks, direct control stops with an error. If you hear nothing, check scrcpy in the Windows volume mixer and the selected output device.

For LAN mirroring, allow media audio on the phone's session screen and grant Android's recording permission, then select PC playback in the desktop connection settings. This handles only media and game audio that the phone permits sharing and does not use the microphone. Older phone clients support phone playback only.

Direct control uses one screen by default: while you control the phone from the PC, ClearPhone turns only the display panel off without sleeping the device or triggering the lock screen. Press the phone power button once to take control. The PC window stays in place and replaces the picture and navigation with a phone-in-use message. Click **切回电脑** to turn the phone display off again and resume PC control. A manually hidden window stays hidden until you restore it with the shortcut or tray. ClearPhone retries the non-locking display power command if the first attempt is delayed and never falls back to a sleep key that engages the keyguard. Both screens display at the same time only when **两端同亮 / 两端同时亮屏** (Both screens on) is explicitly enabled on the direct-control page or in Display and hotkeys and the next direct-control session starts.

Video pauses when the phone locks or the debugging connection drops. Single-screen mode keeps the session without automatically reconnecting or popping up a window; dual-screen mode requires clicking **恢复连接** (Reconnect) after the phone is unlocked or the device returns.

The global hide-viewer shortcut controls only the computer-side phone view. It does nothing before a connection starts, and after connection it hides or restores the view without disconnecting. LAN mirroring hides the main viewer page; direct control hides the phone picture and bottom navigation together while keeping the process running. In single-screen mode, hiding the viewer with the shortcut or tray keeps the phone display off. Press the phone power button to take control. Left-clicking the tray icon still shows or hides the whole ClearPhone window.

Once the direct-control picture appears, the setup page hides and only the viewer remains on the taskbar. Opening the desktop shortcut again brings the viewer back. Close the viewer or choose **结束直控并返回** in the tray to return to the original setup page. For LAN mirroring, select **断开** to disconnect and return.

Both direct control and LAN mirroring follow the aspect ratio of the incoming phone image, excluding the title and navigation bars. Drag an edge or corner to resize proportionally. Maximizing fits the entire picture within the current desktop work area. The window follows phone rotation, and returning to setup restores free resizing.

The custom title bar provides minimize, hide to tray, and exit. The direct-control navigation bar (Recents, Home, Back, Return to direct control) shares a window with the phone picture and stays directly below it as the window moves or resizes. The LAN viewer's Recents, Home, and Back buttons likewise sit below the phone picture in the layout rather than over it, and are dimmed until touch is ready. The window limits its initial size to the current display and can be resized during direct control.

## LAN mirroring

### Start LAN mirroring from either device

Use Windows 0.18.2 and Android 0.13.0 or later. Keep the PC app running in the main window or tray and the phone unlocked with ClearPhone in the foreground. Both devices need a mutually reachable private IPv4 subnet, with the phone on Wi-Fi. Backgrounding or locking the phone stops discovery and cancels pending requests, except during system consent. A foreground service maintains active sharing. Quitting, guest isolation, VPNs or firewalls can prevent discovery. No internet relay or waiting page is required.

1. On the PC, open **局域网投屏** and click **请求投屏** beside an online phone. On the phone, tap a nearby PC to initiate instead. Only one request runs at a time.
2. On first use, compare the codes on both screens, approve and leave **记住此手机** enabled. The PC checks the Android Keystore signature. The phone verifies the PC signature over the current request and TLS certificate. Windows protects the computer identity key with user-scoped DPAPI. Names and addresses are display hints. A changed key or forgotten device requires confirmation again.
3. Either device can now initiate directly. Approve the Android system screen sharing prompt on the phone for every session. Either side can cancel. Requests and approvals expire after about 30 seconds each. Connection must follow approval within 45 seconds. Click **断开** on the PC or **断开连接** at the bottom of the sharing page or in the phone notification. Ending stops video, audio, touch and retries while preserving trust. Return to the foreground to initiate again from either side, with fresh system consent.

**每次连接前询问** (Ask before connecting) is off by default on both devices. Each switch controls incoming requests on that device. Enable it under **显示与热键** on Windows or in the phone’s top-right settings menu to allow or decline requests even for paired devices. Forget a phone under **我的设备** or forget paired computers in phone settings.

Discovery uses UDP 47731, broadcasts the phone model and a temporary ID, and probes the local Wi-Fi gateway. The PC uses an ephemeral TLS port and sends one-time grants only over the pinned channel. Use trusted networks and never forward these ports to the internet. Older versions can use a two-minute fallback QR or pairing code, or CP02.

### USB and wireless ADB direct control

Direct control requires independent Android debugging authorization and scrcpy. On the PC select an authorized, unlocked phone. Manual USB, wireless or device selection takes precedence. Select a saved device again to use its recorded transport. An authorized ADB connection starts directly by default. The PC uses the release companion first and tries the preview only if the release provider is absent. A refusal never switches apps. With the phone switch enabled, keep it in the foreground for confirmation. Background requests are declined. In single-screen mode press power to take over, then tap **断开 ADB 直控** in ClearPhone. The PC can also end control. Keep the same PC process and ADB connection available. Tap **请求上次的电脑重新直控** on the phone. The PC verifies the device again and resumes directly by default. When the PC asks first, it can decline and the phone can cancel.

The PC polls the phone over authorized ADB. A supported release or preview app must grant permission before streaming begins. When prompts are enabled, no stream starts while approval is pending. If a query times out, fails or returns an invalid reply, check the debugging connection, open ClearPhone on the phone and try again. The PC uses the original ADB path only after confirming that both supported providers are absent, including on older versions. Stop and restart from the PC in that case. Custom package IDs do not participate in direct control approval.

A stop on the phone takes effect at the next successful poll. After five seconds without a valid status for an established session, the PC stops direct control and cancels automatic retries. Restore the debugging connection and start again from the PC. Direct bitrate stays fixed unless adaptive mode is explicitly enabled.

### QR codes, pairing codes, and CP02

The desktop app can also generate a QR code and computer pairing code for scanning or manual entry on the phone. Alternatively, copy the complete CP02 pairing code from the phone, paste it into **局域网投屏 → 粘贴配对码** (LAN mirroring → Paste pairing code), and approve sharing on the phone. Older Android clients can still use the QR or pairing-code path. First-time wireless ADB pairing still follows Android's separate authorization flow.

Viewing does not require an accessibility service. For touch input, two conditions must both hold on the phone: **允许本次电脑单指触控** (Allow single-finger computer touch) is on in the sharing screen, and **轻投屏触控（ClearPhone）** is enabled in Android's accessibility settings. Touch is executed by the phone-side accessibility service (LAN mode does not inject taps through ADB). When either condition is missing, the top-left of the PC viewer shows the exact reason reported by the phone (for example, computer control disabled or accessibility not enabled); click the hint to re-check immediately. The PC also refreshes touch status automatically after connecting, so enabling it on the phone does not require reconnecting.

While sharing permission and the control connection remain valid, video resumes automatically after unlock. If Android revokes the media-projection grant on lock, approve sharing on the phone first. Nearby, QR, and computer-code sessions retry a dropped control connection for up to 90 seconds when both ends detect a lock or pending sharing consent. Explicit disconnection, timeout, or an address change requires a new request. Pasting a phone CP02 code extends only the lock heartbeat wait; a lost control connection still requires pairing again.

## Source and development

### Requirements

- Windows 10/11 x64
- Visual Studio 2022 (MSVC x64)
- CMake 3.24 or later
- Qt 6.8.3 with `msvc2022_64`, Qt Quick, Quick Controls 2, Multimedia, and Test
- FFmpeg development files from an LGPLv3 shared-library build in `desktop/third_party/ffmpeg`

The FFmpeg directory must contain `bin`, `include`, `lib`, and `LICENSE.txt`. You can use BtbN's `ffmpeg-master-latest-win64-lgpl-shared.zip`. Do not substitute a build with different features or redistribution terms.

### Configure, build, and test

The commands assume Qt is installed in its default location. Change `CMAKE_PREFIX_PATH` otherwise.

```powershell
cmake -S desktop -B desktop/build -G "Visual Studio 17 2022" -A x64 `
  -DCMAKE_PREFIX_PATH=C:\Qt\6.8.3\msvc2022_64
cmake --build desktop/build --config Release --parallel 8

$env:PATH = "C:\Qt\6.8.3\msvc2022_64\bin;$PWD\desktop\third_party\ffmpeg\bin;$env:PATH"
$env:QT_QPA_PLATFORM = "windows"
& .\desktop\build\Release\ClearPhoneTests.exe
```

QtTest covers pairing codes and binary packet parsing, device storage, display preferences, certificate and RSA/P-256 identity, TLS loopback, mirroring and input in both connection directions, nearby approval, H.264 decoding, raw touch events in the video surface, and the media flow. Device tests are skipped by default. Set `CLEARPHONE_TEST_SLOW_CONSENT=1` to exercise the first frame after delayed consent. Set `CLEARPHONE_EMULATOR_SERIAL` for emulator tests and `CLEARPHONE_LAN_CODE_FILE` for the LAN test. Without an OpenH264 encoder, the two tests that require encoding report an explicit skip.

Headless environments can use `QT_QPA_PLATFORM=offscreen`. Window sizing tests still check Qt geometry. Native window drag assertions require the `windows` platform plugin.

### Build the portable package

```powershell
powershell -ExecutionPolicy Bypass -File .\desktop\package-windows.ps1
```

The script builds Release, runs `windeployqt` to collect Qt runtime libraries and QML plugins, copies the four FFmpeg DLLs, scrcpy, documentation, and licenses, performs a startup check on the staged files, and then produces:

```text
dist\ClearPhone-Windows-x64-0.18.2.zip
dist\SHA256SUMS.txt
```

By default, the script creates the Windows package and its SHA-256 checksum file. If `VCToolsRedistDir` contains the `x64\Microsoft.VC143.CRT` runtime, the script bundles those DLLs alongside the application. Otherwise, `windeployqt` handles the compiler runtime. Only an explicit `-AndroidApk` argument copies an APK and adds its checksum to `dist\SHA256SUMS.txt`.

Use `-QtDir` to select another Qt installation or `-SkipBuild` to reuse an existing Release build. The short startup checks in the packaging script and `desktop/tests/verify-package.ps1` load the main UI with an isolated profile. They skip showing the window, registering the tray icon or global hotkey, and automatically connecting to a phone. Before publishing, fully extract the package on a Windows machine without Qt or FFmpeg development paths and verify real-window, device, and network workflows.

### Verification scope

The **Android 0.14.1 (20) candidate** retains the production package ID and signing identity. On an isolated MuMu Android 12 instance we updated 0.14.0 (19) in place to the round eight candidate and then installed the round nine fix with the same version. All three installs launched and matched their APK hashes. The UID, first install time and data directory stayed the same. Individual preferences were not checked. Emulator tests covered the trusted retry limit, stopping automatic retries after a refusal or a one-time grant, and recovery from an invalid initial audio timestamp. Opening the mapping import or export picker while waiting cancels the retry. On return, reconnect manually from the nearby list. File selection remains available during a session. AV correction reduced the timing error for matched events. Some clips still showed merged frames and audio underruns. The PJZ110 was subsequently upgraded in place from 0.14.0 (19) to 0.14.1 (20). The user heard continuous audio for 10 seconds using the isolated Windows host module. Testing with the complete EXE and physical end-to-end timing remain open.

With both current candidates, Windows distinguishes files queued for sending, received by the phone and saved on the phone. If the phone is busy, cancels or fails to save, finish any file operation on the phone and select the file again with **Send file** on Windows. Check the phone before resending after a disconnect or timeout, or when a peer lacks receipt support.

Save files sent from the phone on the PC. Bitrate and screen changes during the same control session leave the save dialog valid. After cancellation or a write failure, retry before disconnecting. After a disconnect, send the file again from the phone.

The earlier production-signed Android **0.14.0** candidate used the same package ID, `net.clearphone.mirror`. Its APK v3 signing certificate matches both 0.13.0 and the repository certificate. Both devices were updated from 0.13.0 (version code 18) to 0.14.0 (version code 19).

- With the user's approval, we updated the app on a **PJZ110 phone (Android 17)** without uninstalling it or clearing its data. Before the update, the installed APK matched the SHA-256 of the retained 0.13.0 file. Afterward, it matched the 0.14.0 candidate used in that test. The app UID, data directory and first install time stayed the same. The app cold-started, opened PC control and connected to Windows 0.18.0. The third-round low-latency build and the fourth-round audio retry fix both installed in place at 0.14.0 (19). Each installed SHA-256 matched its candidate. The UID, data directory and first install time remained unchanged. We did not check every previous preference. The user heard the test sound on the phone with the PC muted in round three. Round four measured audio writes and playback timestamps with silent data on the phone. Listening for continuity and measuring end-to-end AV latency are still pending. The earlier 0.14.0 audio-clock build was installed in place. The installed APK matched the signed candidate, with the same first install time and data directory. Background AV timing results are in the PC control verification table.
- On an **Android 12 emulator**, the update preserved the app UID, first install time and the settings we checked for connection prompts, 1080p and 60 FPS.

See [PC control test results and pending checks](docs/pc-control.en.md).

#### Android 0.13.0 verification history

On a OnePlus 13 running Android 17, the installed release APK matched the distributed SHA-256. The packaged Windows client initiated a session, the phone stopped and restarted it, then the PC stopped and restarted it. All three sessions showed a live timer. Each stop released projection, the service and both connections without an automatic restart. On both USB and wireless ADB the phone stopped direct control and requested a fresh live session with fixed bitrate. Both preview apps were installed at the time of that test.

Windows 0.16.0 and an Android 0.13.0 debug build discovered each other directly on the same LAN with a OnePlus 13 running Android 17. The PC initiated, then the phone disconnected and initiated again. The phone initiated, then the PC disconnected and initiated again. All three sessions showed live video and required fresh system consent. Each deliberate stop released the projection, foreground service and connections. Both endpoints stayed online without reconnecting automatically. Each device also rejected a request with the switch enabled. With both switches off, paired devices went directly to system consent. Locking the phone revoked projection and cleared the PC display. After unlocking, tapping **重新授权屏幕** on the phone and granting system consent restored live video in the same session without pairing again. In one retest, the PC displayed a frame about 1.1 seconds after system confirmation. Both physical USB and wireless ADB testing covered stopping and requesting a restart from the phone. USB testing also confirmed direct restart with prompts off.

Additional tests on an Android 12 emulator covered touch, audio capture and playback state, rejection, timeout, stale consent, USB mode and wireless ADB mode. A temporary relay handled emulator NAT. The clients handled TLS, authorization and media. Emulator checks cannot verify accessibility permissions on a physical phone or audible output. Version 0.13.0 was the first release under this production package name, so no earlier production build was available for an in-place upgrade test at the time.

#### Phone control and mirroring regression tests

Direct audio tests cover stale device preferences, automatic connections, switching back to Phone, forwarding errors and Windows playback session detection. To verify on hardware, play continuous media on a saved device and switch from Phone to PC and back to Phone within one session. Check that only the selected device is audible each time. A playback session cannot confirm speaker volume or whether the phone is actually silent.

On Windows, run `desktop/tests/input-probe/build.ps1` and install `desktop/build/input-probe/probe.apk` on the test emulator. Set `CLEARPHONE_EMULATOR_SERIAL` and `CLEARPHONE_INPUT_PROBE=1`, then run `ClearPhoneTests.exe directEmulatorPolicy` to check English and Chinese input, editing keys, touch and wheel coordinates with the panel off, after resizing, after handover and with both displays on. With Windows Pinyin active, also set `CLEARPHONE_PINYIN_PROBE=1` to verify that typing nihao and pressing Space commits “你好”. Tests move the pointer, send keystrokes, replace the emulator clipboard and change display power. Keep the viewer unobstructed and avoid switching focus. The test field logs its contents on the emulator. Do not enter personal information.

Set `CLEARPHONE_RECENTS_TEST_SERIAL` to the same emulator serial and `CLEARPHONE_SETTINGS_SCROLL=1`, then run `ClearPhoneTests.exe directRecentsOnDevice` to check Settings scrolling and two consecutive Recents actions.

Existing project automation covers protocols, identity and authentication, TLS, both mirroring directions, nearby approval, video decoding, raw gesture events, and the main media flow. The real Windows GUI has been checked for startup layout, adapter enumeration, page transitions, QR code and countdown, scrolling settings, waiting state, and return flow. The Android emulator LAN test (`lanEmulatorFlow`, a mock PC TLS server plus the real APK) exercises the complete pairing and TLS path, video frames, touch-capability flips when accessibility is toggled, continuous real drag gestures scrolling the Settings list, and Android Home navigation. The direct-control emulator policy test (`directEmulatorPolicy`) covers single/dual-screen arguments, one-power-press takeover of the phone, turning the phone display off when returning to the PC, shortcut hide/restore, lock pause and manual recovery, and the navigation bar attaching flush below the video frame with matching width and no overlap. The standalone portable package also receives a clean-environment startup smoke test.

Input events were checked on a physical phone. List scrolling and switching between recent apps still need full device testing. Wireless debugging, background operation, accessibility, audio capture and MediaProjection behavior may vary by vendor.

## Project layout

- `desktop/src/`: Qt/C++ desktop core, protocol, TLS, device storage, control, video, and window logic.
- `desktop/qml/`: Qt Quick UI, connection pages, viewer controls, and custom controls.
- `desktop/tests/`: QtTest automated tests.
- `desktop/third_party/`: qrcodegen source and locally placed FFmpeg development files.
- `desktop/licenses/`: third-party license texts shipped with the desktop app.
- `android/` contains the source, tests and build scripts for ClearPhone 0.14.1 for Android. It retains the original protocol and software encoding fallback.
- `scrcpy/`: scrcpy 5.1, adb, and runtime files used by direct control.
- `docs/history/`: historical connection and wireless design notes; they do not describe the current Qt implementation.
- `dist/`: locally generated portable packages and checksums; excluded from Git.

## Licensing and third-party components

ClearPhone's own source code uses the [MIT license](LICENSE). Third-party components retain their own licenses, with texts shipped in the portable package:

- **Qt 6.8.3**: LGPLv3, dynamically linked. Qt is deployed as replaceable shared libraries. Source is published in the [official Qt archive](https://download.qt.io/official_releases/qt/6.8/6.8.3/submodules/), and the license text is `desktop/licenses/Qt-LGPL-3.0.txt`. A user can replace the bundled Qt DLLs with a compatible build and restart the application.
- **FFmpeg**: ClearPhone's desktop decoder uses four individually replaceable LGPLv3 shared libraries from build `N-130772-g8f210b5753-20261225`. Qt and scrcpy each bundle their own versions. Source is available from the [FFmpeg download page](https://ffmpeg.org/download.html). The license text is in `desktop/third_party/ffmpeg/LICENSE.txt` in the source tree and `licenses/FFmpeg-LICENSE.txt` in the portable package.
- **qrcodegen**: Project Nayuki's MIT-licensed QR code implementation, covered by `desktop/third_party/qrcodegen/LICENSE.txt`.
- **scrcpy 5.1**: standalone program and runtime files, covered by `scrcpy/LICENSE.txt`.

An earlier **轻投屏** APK was `ClearPhone-Android-0.13.0.apk` (`net.clearphone.mirror`, version code 18). It coexists with `net.clearphone.mirror.preview` and `net.clearphone.mirror.link121`. When migrating from a preview, pair again in the release app and grant permissions separately. After checking the release app and backing up any data you need, you can remove unused previews. In-place updates require a matching ID and signature and an increased version code. Keep the old installation and data when signatures differ. Debug builds are for local testing only.
