# ClearPhone

[Download for Windows x64](https://github.com/NingKingStar/ClearPhone/releases/download/v0.13.0/ClearPhone-Windows-x64-0.13.0.zip) · [中文](README.md) · [All releases](https://github.com/NingKingStar/ClearPhone/releases) · [Download Android 0.12.1 preview APK](https://github.com/NingKingStar/ClearPhone/releases/download/v0.12.1-preview/ClearPhone-Android-0.12.1-preview.apk)

View and control your own Android phone on Windows. ClearPhone 0.13.0 rewrites the desktop application with **Qt 6.8 Quick and C++20**. It no longer depends on Node.js, Edge, Chrome, or .NET/C#. The existing Android 0.12.1 APK, protocol, and installation model are unchanged and continue to work with this Qt desktop application.

The desktop app keeps two main workflows:

- **Direct control**: connect over wireless or USB debugging and use the bundled scrcpy and adb. It supports remembered devices, automatic startup connection, quality and frame rate, audio, lock recovery, screen controls, the system tray, and hide shortcuts.
- **LAN mirroring**: does not require ADB. It supports nearby discovery, QR or pairing codes, pasting a phone CP02 pairing code, trusted devices, touch input, synchronized audio, lock recovery, and a 90-second connection retry window.

## Quick start

1. Extract the complete Windows x64 portable ZIP, then run `ClearPhone.exe`. Keep the Qt and FFmpeg DLLs, the `platforms`, `qml`, and other Qt runtime directories, and the `scrcpy` folder beside it. GitHub source archives do not include the runtime.
2. Choose a connection method. Direct control requires Android 12 or later with Developer options enabled. LAN mirroring can use the ClearPhone app on Android 10 or later.
3. Authorize only computers you trust. Do not expose pairing codes, QR codes, debugging ports, or the local data directory.

## Direct control

Select **手机直控** (direct control) on the PC, refresh the device list as needed, set the quality and maximum frame rate and audio destination, then start control.

| Method | First connection |
| --- | --- |
| Same-network wireless | Put the phone and PC on the same trusted network. Enable Wireless debugging on the phone and choose Pair device with pairing code. On the PC, expand **首次配对或手动连接** and enter the pairing IP:port and six-digit code shown on the phone. Pairing and connection ports can differ. If the device does not appear, enter the IP:port shown at the top of the main Wireless debugging screen. |
| USB fallback | Enable USB debugging, connect a data cable, and verify this PC before approving the debugging prompt on the unlocked phone. |

### My devices

On the first direct connection, enable **记住此设备** (Remember device) and **启动时自动连接** (Auto-connect at startup) as needed. Automatic startup connects only to the device last marked for automatic connection and verifies its authorized ADB identity plus the saved transport, quality, frame rate, and audio settings. Ending the session explicitly suppresses automatic reconnection for the rest of that launch. **忘记** (Forget) deletes only ClearPhone's local preferences; it does not revoke Android debugging authorization.

### Audio, lock recovery, and windows

Direct-control audio plays on the phone by default and can be sent to the PC before starting. For LAN mirroring, allow media audio on the phone's session screen and grant Android's recording permission, then select PC playback in the desktop connection settings. This handles only media and game audio that the phone permits sharing and does not use the microphone. Older phone clients support phone playback only.

Video and input pause while the phone is locked or sharing permission is unavailable. Direct control resumes after the phone is unlocked and online while debugging authorization, device identity, and the connection remain valid. Explicitly ending the session, revoking authorization, or changing the device prevents automatic recovery. After manually hiding the window, restore it with the global hide shortcut shown in the UI or the tray icon.

The custom title bar provides minimize, hide to tray, and exit. The viewer bar provides Recents, Home, Back, and connection settings. The window limits its initial size to the current display and can be resized during direct control.

## LAN mirroring

### Nearby connection

1. On the PC, open **局域网投屏 → 附近连接** (LAN mirroring → Nearby connection). Waiting starts automatically with a single eligible private IPv4 adapter. With multiple adapters, select the one on the phone's LAN and click **开启附近连接** (Start nearby connection).
2. Open ClearPhone on the phone and select this computer within the same Wi-Fi subnet.
3. Compare the confirmation identifiers on both screens. After confirming the device is trusted, click **允许连接** (Allow connection) on the PC, then approve Android's screen-sharing prompt.

Discovery uses local UDP port 47731 on the PC and a temporary TLS port on the selected adapter. Discovery packets carry no authorization token. Only after PC approval is a one-session token sent over certificate-pinned TLS. The waiting window lasts two minutes and each approval request can wait up to 30 seconds. Enterprise Wi-Fi, guest isolation, VPNs, or firewalls may block discovery; use the pairing methods below instead. Use trusted networks only. Do not disable the firewall or forward these ports to the internet.

Enable **记住手机** (Remember phone) during first approval if desired. The PC stores the phone's public-key fingerprint, and the phone signs the identifier for each new connection with Android Keystore. A remembered phone with a valid signature is allowed automatically only while the PC is actively waiting for a nearby connection. Forget phones in **我的设备** (My devices). Android always remains responsible for the system screen-sharing grant.

### QR codes, pairing codes, and CP02

The desktop app can also generate a QR code and computer pairing code for scanning or manual entry on the phone. Alternatively, copy the complete CP02 pairing code from the phone, paste it into **局域网投屏 → 粘贴配对码** (LAN mirroring → Paste pairing code), and approve sharing on the phone. Older Android clients can still use the QR or pairing-code path. First-time wireless ADB pairing still follows Android's separate authorization flow.

Viewing does not require an accessibility service. For touch input, enable ClearPhone's accessibility service and its in-app control switch on the phone. While sharing permission and the control connection remain valid, video resumes automatically after unlock. If Android revokes the media-projection grant on lock, approve sharing on the phone first. Nearby, QR, and computer-code sessions retry a dropped control connection for up to 90 seconds when both ends detect a lock or pending sharing consent. Explicit disconnection, timeout, or an address change requires a new pairing. Pasting a phone CP02 code extends only the lock heartbeat wait; a lost control connection still requires pairing again.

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
$env:QT_QPA_PLATFORM = "offscreen"
& .\desktop\build\Release\ClearPhoneTests.exe
```

QtTest covers pairing codes and binary packet parsing, device storage, certificate and RSA/P-256 identity, TLS loopback, mirroring and input in both connection directions, nearby approval, H.264 decoding, and the media flow. On the development machine with an OpenH264 encoder, the current tree passes 12 entries including QtTest initialization and cleanup. Without that encoder, the two tests that require encoding report an explicit skip.

### Build the portable package

```powershell
powershell -ExecutionPolicy Bypass -File .\desktop\package-windows.ps1
```

The script builds Release, runs `windeployqt` to collect Qt runtime libraries and QML plugins, copies the four FFmpeg DLLs, scrcpy, documentation, and licenses, performs an offscreen startup check on the staged files, and then produces:

```text
dist\ClearPhone-Windows-x64-0.13.0.zip
dist\SHA256SUMS.txt
```

Use `-QtDir` to select another Qt installation or `-SkipBuild` to reuse an existing Release build. Before publishing, fully extract the package on a Windows machine without Qt or FFmpeg development paths and verify real-window, device, and network workflows.

### Verification scope

Automation currently covers protocols, identity and authentication, TLS, both mirroring directions, nearby approval, video decoding, and the main media flow. The real Windows GUI has been checked for startup layout, adapter enumeration, page transitions, QR code and countdown, scrolling settings, waiting state, and return flow. The standalone portable package also receives a clean-environment startup smoke test.

The verification environment has no physical Android phone, so this project does not claim that wireless debugging, background retention, accessibility, audio capture, and MediaProjection behavior have passed on every vendor's system. Vendor implementations differ; verify these system features on each target phone before release.

## Project layout

- `desktop/src/`: Qt/C++ desktop core, protocol, TLS, device storage, control, video, and window logic.
- `desktop/qml/`: Qt Quick UI, connection pages, viewer controls, and custom controls.
- `desktop/tests/`: QtTest automated tests.
- `desktop/third_party/`: qrcodegen source and locally placed FFmpeg development files.
- `desktop/licenses/`: third-party license texts shipped with the desktop app.
- `android/`: Android 0.12.1 source, tests, and build scripts with unchanged business behavior and protocol.
- `scrcpy/`: scrcpy 5.1, adb, and runtime files used by direct control.
- `docs/history/`: historical connection and wireless design notes; they do not describe the current Qt implementation.
- `dist/`: locally generated portable packages and checksums; excluded from Git.

## Licensing and third-party components

ClearPhone's own source code uses the [MIT license](LICENSE). Third-party components retain their own licenses, with texts shipped in the portable package:

- **Qt 6.8.3**: LGPLv3, dynamically linked. Qt is deployed as replaceable shared libraries. Source is published in the [official Qt archive](https://download.qt.io/official_releases/qt/6.8/6.8.3/submodules/), and the license text is `desktop/licenses/Qt-LGPL-3.0.txt`. A user can replace the bundled Qt DLLs with a compatible build and restart the application.
- **FFmpeg**: the current build provides LGPLv3 shared libraries and identifies itself as `N-130365-g34cdb7c1ee-20261220`. Source can be obtained from the [FFmpeg download page](https://ffmpeg.org/download.html), and the license text is `desktop/third_party/ffmpeg/LICENSE.txt`. The four FFmpeg DLLs can be replaced separately.
- **qrcodegen**: Project Nayuki's MIT-licensed QR code implementation, covered by `desktop/third_party/qrcodegen/LICENSE.txt`.
- **scrcpy 5.1**: standalone program and runtime files, covered by `scrcpy/LICENSE.txt`.

The Android preview APK keeps the separate `net.clearphone.mirror.link121` application ID and original test signature. Updating an existing 0.10 APK in place still requires the original publisher's application ID and private signing key.
