# ClearPhone

[Download for Windows x64](https://github.com/NingKingStar/ClearPhone/releases/download/v0.15.1/ClearPhone-Windows-x64-0.15.1.zip) · [中文](README.md) · [All releases](https://github.com/NingKingStar/ClearPhone/releases) · [Download Android 0.12.1 preview APK](https://github.com/NingKingStar/ClearPhone/releases/download/v0.12.1-preview/ClearPhone-Android-0.12.1-preview.apk)

View and control your own Android phone on Windows. ClearPhone 0.15.1 uses **Qt 6.8 Quick and C++20** and no longer depends on Node.js, Edge, Chrome, or .NET/C#. During direct control, only the viewer appears on the taskbar. Ending the session restores the original setup page. This release includes the Windows portable build and Android 0.12.5 source. The local APK signature differs from the published 0.12.1 signature, so no new APK is distributed. Existing Android installations can continue to be used. Android 0.12.5 introduces the shared Liquid Platinum redesign, remains compatible with the existing LAN pairing and mirroring protocol, and falls back to software encoding at the same quality when a hardware H.264 encoder is unavailable.

The desktop app keeps two main workflows:

- **Direct control**: connect over wireless or USB debugging and use the bundled scrcpy and adb. It supports remembered devices, automatic startup connection, quality and frame rate, audio, single-screen or dual-screen display, manual reconnect, screen controls, the system tray, and a hide-viewer shortcut.
- **LAN mirroring**: does not require ADB. It supports nearby discovery, QR or pairing codes, pasting a phone CP02 pairing code, trusted devices, touch input, synchronized audio, lock recovery, and a 90-second connection retry window.

The desktop and Android apps share the **Liquid Platinum** visual and interaction system: a silver-mist device stage, white hairline parameter panels, and anodized obsidian primary actions; the video viewer and scanner use a low-reflection dark stage. Simulated keys sit flush directly below the phone picture with the exact same width, with no gap and without covering it. The Android home screen separates nearby computers, touch and accessibility permissions, and fallback connection entries, while quality, frame rate, audio, and diagnostics live in bottom sheets. The 34-pixel-high navigation bar uses logical pixels and shows icons with labels on hover.

Enable “降低显卡占用” (Reduce GPU usage) in Direct control to decode video on the CPU starting with the next USB or wireless debugging connection. The GPU still renders the picture. This computer remembers the setting for automatic connections and retries. Resolution and frame rate limits stay unchanged. If playback stutters at high resolutions or frame rates, turn the switch off and reconnect to restore automatic decoding.

**120 fps with the phone panel off**. Some OPlus systems retain the last refresh interval after the panel turns off. When the current rate is low, the configured peak is at least 120 Hz, battery saver is off and no minimum rate is set, Direct control briefly requests 120 Hz. It removes the request after about 250 ms before turning the panel off. Existing minimum rates are preserved. Actual frame rates still depend on the app, encoder and connection.

**Live FPS**. The native title bar of the Direct control window shows new frames rendered by the PC player each second. A dash means no sample is available yet. A static picture can show 0 FPS. This may differ from the configured cap, phone refresh rate and frames ultimately displayed by the monitor. Both players support it. Run `py desktop/tests/replay.py --fps` to check moving and idle samples.

**Native quality**. Native Direct control preserves the phone's current output resolution and fits the initial window to the desktop work area. Both H.264 and HEVC are lossy and smaller windows downsample the image. For 30, 60 and 120 fps, target bitrates are 12, 16 and 24 Mbps over Wi-Fi or 12, 24 and 40 Mbps over USB. Other resolution presets retain 8 Mbps. On an unstable wireless link, try a lower frame rate or resolution. Manual and automatic connections to saved devices use explicitly selected Direct control quality and FPS preferences, retaining saved values for unset options.

## Quick start

1. Extract the complete Windows x64 portable ZIP, then run `ClearPhone.exe`. Keep the Qt and FFmpeg DLLs, the `platforms`, `qml`, and other Qt runtime directories, and the `scrcpy` folder beside it. GitHub source archives do not include the runtime.
2. Choose a connection method. Direct control requires Android 12 or later with Developer options enabled. LAN mirroring can use the ClearPhone app on Android 10 or later.
3. Authorize only computers you trust. Do not expose pairing codes, QR codes, debugging ports, or the local data directory.

## Direct control

### Choosing a player in 0.15.1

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

Under **手机直控 → 首选声音输出** (Direct control → Preferred audio output), choose **手机** (Phone, the default) or **电脑** (PC). New connections, saved devices and automatic connections at startup all use this preference. To switch during an active session, end direct control, change the preference and reconnect. While paused, change the preference before clicking **恢复直控** (Resume).

With PC selected, supported phones stop local playback and send audio to the computer. Switching back to Phone disables forwarding on the next connection. PC mode requires scrcpy audio forwarding and checks for an active Windows playback session belonging to that player. If forwarding fails or output cannot be confirmed, ClearPhone stops direct control and displays an error. If you hear nothing, check ClearPhoneNative or scrcpy in the Windows volume mixer and the selected output device, or retry with Phone selected.

For LAN mirroring, allow media audio on the phone's session screen and grant Android's recording permission, then select PC playback in the desktop connection settings. This handles only media and game audio that the phone permits sharing and does not use the microphone. Older phone clients support phone playback only.

Direct control uses one screen by default: while you control the phone from the PC, ClearPhone turns only the display panel off without sleeping the device or triggering the lock screen. Press the phone power button once to take control. The PC window stays in place and replaces the picture and navigation with a phone-in-use message. Click **切回电脑** to turn the phone display off again and resume PC control. A manually hidden window stays hidden until you restore it with the shortcut or tray. ClearPhone retries the non-locking display power command if the first attempt is delayed and never falls back to a sleep key that engages the keyguard. Both screens display at the same time only when **两端同亮 / 两端同时亮屏** (Both screens on) is explicitly enabled on the direct-control page or in Display and hotkeys and the next direct-control session starts.

Video pauses when the phone locks or the debugging connection drops. Single-screen mode keeps the session without automatically reconnecting or popping up a window; dual-screen mode requires clicking **恢复连接** (Reconnect) after the phone is unlocked or the device returns.

The global hide-viewer shortcut controls only the computer-side phone view. It does nothing before a connection starts, and after connection it hides or restores the view without disconnecting. LAN mirroring hides the main viewer page; direct control hides the phone picture and bottom navigation together while keeping the process running. In single-screen mode, hiding the viewer with the shortcut or tray keeps the phone display off. Press the phone power button to take control. Left-clicking the tray icon still shows or hides the whole ClearPhone window.

Once the direct-control picture appears, the setup page hides and only the viewer remains on the taskbar. Opening the desktop shortcut again brings the viewer back. Close the viewer or choose **结束直控并返回** in the tray to return to the original setup page. For LAN mirroring, select **断开** to disconnect and return.

Both direct control and LAN mirroring follow the aspect ratio of the incoming phone image, excluding the title and navigation bars. Drag an edge or corner to resize proportionally. Maximizing fits the entire picture within the current desktop work area. The window follows phone rotation, and returning to setup restores free resizing.

The custom title bar provides minimize, hide to tray, and exit. The direct-control navigation bar (Recents, Home, Back, Return to direct control) shares a window with the phone picture and stays directly below it as the window moves or resizes. The LAN viewer's Recents, Home, and Back buttons likewise sit below the phone picture in the layout rather than over it, and are dimmed until touch is ready. The window limits its initial size to the current display and can be resized during direct control.

## LAN mirroring

**Disconnect in Android 0.12.5**

For LAN sharing, open ClearPhone on your phone and tap the fixed Disconnect (断开连接) button at the bottom, even while waiting for a new screen capture grant. You can also expand the sharing notification and tap Disconnect. On Android 13 or later, use 允许在通知栏断开连接 on the sharing screen to enable notifications. Disconnecting stops video, audio and touch, invalidates the session code and prevents resuming after unlock. For USB or wireless ADB direct control, end the session on the PC.

### Nearby connection

1. On the PC, open **局域网投屏 → 附近连接** (LAN mirroring → Nearby connection). Waiting starts automatically with a single eligible private IPv4 adapter. With multiple adapters, select the one on the phone's LAN and click **开启附近连接** (Start nearby connection).
2. Open ClearPhone on the phone and select this computer within the same Wi-Fi subnet.
3. Compare the confirmation identifiers on both screens. After confirming the device is trusted, click **允许连接** (Allow connection) on the PC, then approve Android's screen-sharing prompt.

Discovery uses local UDP port 47731 on the PC and a temporary TLS port on the selected adapter. Discovery packets carry no authorization token. Only after PC approval is a one-session token sent over certificate-pinned TLS. The waiting window lasts two minutes and each approval request can wait up to 30 seconds. Enterprise Wi-Fi, guest isolation, VPNs, or firewalls may block discovery; use the pairing methods below instead. Use trusted networks only. Do not disable the firewall or forward these ports to the internet.

Enable **记住手机** (Remember phone) during first approval if desired. The PC stores the phone's public-key fingerprint, and the phone signs the identifier for each new connection with Android Keystore. A remembered phone with a valid signature is allowed automatically only while the PC is actively waiting for a nearby connection. Forget phones in **我的设备** (My devices). Android always remains responsible for the system screen-sharing grant.

### QR codes, pairing codes, and CP02

The desktop app can also generate a QR code and computer pairing code for scanning or manual entry on the phone. Alternatively, copy the complete CP02 pairing code from the phone, paste it into **局域网投屏 → 粘贴配对码** (LAN mirroring → Paste pairing code), and approve sharing on the phone. Older Android clients can still use the QR or pairing-code path. First-time wireless ADB pairing still follows Android's separate authorization flow.

Viewing does not require an accessibility service. For touch input, two conditions must both hold on the phone: **允许本次电脑单指触控** (Allow single-finger computer touch) is on in the sharing screen, and **轻投屏触控（ClearPhone）** is enabled in Android's accessibility settings. Touch is executed by the phone-side accessibility service (LAN mode does not inject taps through ADB). When either condition is missing, the top-left of the PC viewer shows the exact reason reported by the phone (for example, computer control disabled or accessibility not enabled); click the hint to re-check immediately. The PC also refreshes touch status automatically after connecting, so enabling it on the phone does not require reconnecting.

While sharing permission and the control connection remain valid, video resumes automatically after unlock. If Android revokes the media-projection grant on lock, approve sharing on the phone first. Nearby, QR, and computer-code sessions retry a dropped control connection for up to 90 seconds when both ends detect a lock or pending sharing consent. Explicit disconnection, timeout, or an address change requires a new pairing. Pasting a phone CP02 code extends only the lock heartbeat wait; a lost control connection still requires pairing again.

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

QtTest covers pairing codes and binary packet parsing, device storage, display preferences, certificate and RSA/P-256 identity, TLS loopback, mirroring and input in both connection directions, nearby approval, H.264 decoding, raw touch events in the video surface, and the media flow. Device tests are skipped by default. Set `CLEARPHONE_EMULATOR_SERIAL` for emulator tests and `CLEARPHONE_LAN_CODE_FILE` for the LAN test. Without an OpenH264 encoder, the two tests that require encoding report an explicit skip.

Headless environments can use `QT_QPA_PLATFORM=offscreen`. Window sizing tests still check Qt geometry. Native window drag assertions require the `windows` platform plugin.

### Build the portable package

```powershell
powershell -ExecutionPolicy Bypass -File .\desktop\package-windows.ps1
```

The script builds Release, runs `windeployqt` to collect Qt runtime libraries and QML plugins, copies the four FFmpeg DLLs, scrcpy, documentation, and licenses, performs a startup check on the staged files, and then produces:

```text
dist\ClearPhone-Windows-x64-0.15.1.zip
dist\SHA256SUMS.txt
```

By default, the script creates the Windows package and its SHA-256 checksum file. If `VCToolsRedistDir` contains the `x64\Microsoft.VC143.CRT` runtime, the script bundles those DLLs alongside the application. Otherwise, `windeployqt` handles the compiler runtime. Only an explicit `-AndroidApk` argument copies an APK and adds its checksum to `dist\SHA256SUMS.txt`.

Use `-QtDir` to select another Qt installation or `-SkipBuild` to reuse an existing Release build. Before publishing, fully extract the package on a Windows machine without Qt or FFmpeg development paths and verify real-window, device, and network workflows.

### Verification scope

Direct audio tests cover stale device preferences, automatic connections, switching back to Phone, forwarding errors and Windows playback session detection. To verify on hardware, play continuous media on a saved device and reconnect with Phone, PC and Phone selected in turn. Check that only the selected device is audible each time. A playback session cannot confirm speaker volume or whether the phone is actually silent.

On Windows, run `desktop/tests/input-probe/build.ps1` and install `desktop/build/input-probe/probe.apk` on the test emulator. Set `CLEARPHONE_EMULATOR_SERIAL` and `CLEARPHONE_INPUT_PROBE=1`, then run `ClearPhoneTests.exe directEmulatorPolicy` to check English and Chinese input, editing keys, touch and wheel coordinates with the panel off, after resizing, after handover and with both displays on. With Windows Pinyin active, also set `CLEARPHONE_PINYIN_PROBE=1` to verify that typing nihao and pressing Space commits “你好”. Tests move the pointer, send keystrokes, replace the emulator clipboard and change display power. Keep the viewer unobstructed and avoid switching focus. The test field logs its contents on the emulator. Do not enter personal information.

Set `CLEARPHONE_RECENTS_TEST_SERIAL` to the same emulator serial and `CLEARPHONE_SETTINGS_SCROLL=1`, then run `ClearPhoneTests.exe directRecentsOnDevice` to check Settings scrolling and two consecutive Recents actions.

Automation currently covers protocols, identity and authentication, TLS, both mirroring directions, nearby approval, video decoding, raw gesture events, and the main media flow. The real Windows GUI has been checked for startup layout, adapter enumeration, page transitions, QR code and countdown, scrolling settings, waiting state, and return flow. The Android emulator LAN test (`lanEmulatorFlow`, a mock PC TLS server plus the real APK) exercises the complete pairing and TLS path, video frames, touch-capability flips when accessibility is toggled, continuous real drag gestures scrolling the Settings list, and Android Home navigation. The direct-control emulator policy test (`directEmulatorPolicy`) covers single/dual-screen arguments, one-power-press takeover of the phone, turning the phone display off when returning to the PC, shortcut hide/restore, lock pause and manual recovery, and the navigation bar attaching flush below the video frame with matching width and no overlap. The standalone portable package also receives a clean-environment startup smoke test.

Input events were checked on a physical phone. List scrolling and switching between recent apps still need full device testing. Wireless debugging, background operation, accessibility, audio capture and MediaProjection behavior may vary by vendor.

## Project layout

- `desktop/src/`: Qt/C++ desktop core, protocol, TLS, device storage, control, video, and window logic.
- `desktop/qml/`: Qt Quick UI, connection pages, viewer controls, and custom controls.
- `desktop/tests/`: QtTest automated tests.
- `desktop/third_party/`: qrcodegen source and locally placed FFmpeg development files.
- `desktop/licenses/`: third-party license texts shipped with the desktop app.
- `android/`: Android 0.12.5 source, tests, and build scripts; the original protocol is preserved and a software-encoding fallback is included.
- `scrcpy/`: scrcpy 5.1, adb, and runtime files used by direct control.
- `docs/history/`: historical connection and wireless design notes; they do not describe the current Qt implementation.
- `dist/`: locally generated portable packages and checksums; excluded from Git.

## Licensing and third-party components

ClearPhone's own source code uses the [MIT license](LICENSE). Third-party components retain their own licenses, with texts shipped in the portable package:

- **Qt 6.8.3**: LGPLv3, dynamically linked. Qt is deployed as replaceable shared libraries. Source is published in the [official Qt archive](https://download.qt.io/official_releases/qt/6.8/6.8.3/submodules/), and the license text is `desktop/licenses/Qt-LGPL-3.0.txt`. A user can replace the bundled Qt DLLs with a compatible build and restart the application.
- **FFmpeg**: ClearPhone's desktop decoder uses four individually replaceable LGPLv3 shared libraries from build `N-130772-g8f210b5753-20261225`. Qt and scrcpy each bundle their own versions. Source is available from the [FFmpeg download page](https://ffmpeg.org/download.html). The license text is in `desktop/third_party/ffmpeg/LICENSE.txt` in the source tree and `licenses/FFmpeg-LICENSE.txt` in the portable package.
- **qrcodegen**: Project Nayuki's MIT-licensed QR code implementation, covered by `desktop/third_party/qrcodegen/LICENSE.txt`.
- **scrcpy 5.1**: standalone program and runtime files, covered by `scrcpy/LICENSE.txt`.

The Android preview APK keeps the separate `net.clearphone.mirror.link121` application ID. Every release must increment `versionCode` and use the same signing key. Switching from a different test signature requires uninstalling the old app once; later releases can then update in place. Updating an existing 0.10 APK still requires its original application ID and private signing key.
