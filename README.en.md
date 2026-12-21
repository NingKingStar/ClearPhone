# ClearPhone

[Download for Windows x64](https://github.com/NingKingStar/ClearPhone/releases/download/v0.12.2-preview/ClearPhone-Windows-x64-0.12.2-preview.zip) · [Download Android 0.12.1 preview](https://github.com/NingKingStar/ClearPhone/releases/download/v0.12.1-preview/ClearPhone-Android-0.12.1-preview.apk) · [中文](README.md) · [All releases](https://github.com/NingKingStar/ClearPhone/releases)

View and control your Android phone on Windows. The centered setup window appears in the foreground when launched. It uses a custom frameless ClearPhone title bar that shows the current application version and replaces Edge's native title bar. The setup page stays at an adapted 434 × 544 size and scrolls internally, so changing connection methods or opening options does not move or resize the window. Drag the custom title bar to move the window; use its controls to minimize, hide or exit. Recents, Home and Back follow the bottom edge of the picture. For automatic resume after unlock, use **direct control**. This mode needs no phone app.

**My devices** — Enable Remember device and Auto-connect at startup on the first direct connection. The last device selected for automatic connection is checked against authorized ADB devices. Saved settings include transport, quality, frame rate, audio and window bounds. Stop suppresses reconnection until the next launch. Forget removes local preferences, leaving Android debugging permissions unchanged. LAN mode supports adaptive quality and local WebSocket touch with HTTP fallback.

## Quick start

1. Extract the full Windows ZIP. Run `ClearPhone.exe` on a PC with Edge or Chrome. Keep `PhoneWindow.exe`, `node.exe`, the scripts and the `scrcpy` directory together. GitHub’s automatic source archives omit the runtime.
2. Enable developer options on Android 12 or later. Choose a direct control method below. Authorize only a trusted computer. Refresh the device list, select your phone and click 开始直控.

| Method | First connection |
| --- | --- |
| 手机直控 → 同网无线 (wireless) | Join the same trusted network. Enable wireless debugging and choose pairing by code. Open 首次配对或手动连接 on the PC and enter the pairing address and six digits from the phone’s dialog. If the device does not appear, connect manually using the address on the main wireless debugging screen. The connection and pairing ports can differ. |
| 手机直控 → USB 备用 (USB) | Enable USB debugging, connect a data cable and verify the PC before approving the prompt on the unlocked phone. |

**Audio** defaults to the phone. For direct control, select the phone or PC before starting. The choice survives unlock. For LAN mirroring, connect first, enable media audio sharing on the phone's session screen and grant the Android recording permission. Choose PC playback in the desktop connection settings. This captures eligible playback from media and games without using the microphone. The phone may keep playing too. Switch back to phone playback to stop forwarding. Older Android clients support phone playback only.

Locking pauses video and input. With debugging still authorized, the PC checks the original device after unlock and resumes at the previous quality and frame rate. It waits while the phone is offline. Ending a session, revoking authorization or changing device identity prevents automatic restart. Use the shortcut shown on the setup page to restore a manually hidden window. Right-click the bottom bar for direct control settings.

## LAN sharing

### Nearby connection (update both devices)

1. On the PC, open 局域网投屏 (LAN sharing). With a single eligible private IPv4 adapter, waiting starts automatically. With several adapters, select the one on the phone's LAN and click 开启附近连接 (enable nearby connection).
2. Open ClearPhone on the phone. The home screen searches for waiting computers within the same Wi-Fi subnet. Tap a computer name; no QR scan or pairing-code entry is required.
3. Compare the confirmation identifier on both screens. Only if it matches and the device is trusted, click 允许连接 (allow connection) on the PC, then approve Android's screen-sharing prompt on the phone.

Discovery uses local UDP port 47731 on the PC and a temporary TLS port on the selected private IPv4 adapter. The discovery query and offer carry no authorization token. After PC approval, the one-session token is delivered to the requesting phone over certificate-pinned TLS. Only explicitly remembered phones can skip desktop approval. Waiting lasts two minutes, with up to 30 seconds for PC approval per request. If enterprise Wi-Fi, guest isolation, VPNs or firewall rules block discovery, expand 备用：二维码或电脑配对码 (backup QR or computer code). Use trusted networks only; do not disable your firewall or forward these ports to the internet. Older Android builds can still use QR/code pairing. First-time wireless ADB pairing retains Android's separate authorization requirement.

Check 记住手机 during approval to trust a phone. The PC keeps a public key fingerprint, and the phone signs each new offer via Android Keystore. Only an open nearby waiting window accepts requests. Forget devices in 我的设备. Android still controls screen sharing.


To use LAN sharing without enabling debugging, install the [0.12.1 preview APK](https://github.com/NingKingStar/ClearPhone/releases/download/v0.12.1-preview/ClearPhone-Android-0.12.1-preview.apk) on Android 10 or later. The preview uses a separate application ID, `net.clearphone.mirror.link121`, and a new local test signature. It can be installed alongside 0.10 but cannot update it in place. Connect both devices to a trusted LAN that allows peer traffic. Select 局域网投屏 on the PC. Scan or paste the complete pairing code, then approve sharing on the phone. Keep pairing codes and QR codes private. Viewing needs no accessibility service. Touch control requires enabling the accessibility service and the in-app control switch. Press Esc or move to the lower right of the picture for settings.

With both apps updated, nearby, QR and PC-code sessions retry a dropped control connection for up to 90 seconds when both ends have detected a lock or pending sharing consent. Keep both apps running on the same network interface and addresses. Ending the session, a timeout or an address change requires pairing again. Pasting a phone CP02 code provides longer idle tolerance during lock, but a lost control socket requires pairing again.

Video resumes automatically after unlock while the control connection and sharing permission remain valid. If [Android stops screen sharing on lock](https://developer.android.com/media/grow/media-projection), approve sharing again on the phone. A live control connection does not require a new pairing code.

## Releases

| Version | Contents |
| --- | --- |
| [v0.12.2-preview](https://github.com/NingKingStar/ClearPhone/releases/tag/v0.12.2-preview) | Windows desktop window revision. The displayed version matches the release, startup centers and shows the window, the custom frameless frame replaces the native title bar, and the fixed-size setup page stays in place during transitions. |
| [v0.12.1-preview](https://github.com/NingKingStar/ClearPhone/releases/tag/v0.12.1-preview) | Trusted devices, automatic recovery, WebSocket input, adaptive quality and audio. |
| [v0.11.1-dev](https://github.com/NingKingStar/ClearPhone/releases/tag/v0.11.1-dev) | Rebuilds the native Android interface to follow the approved design, including the sculptural home page, primary scanner entry, paired two-column actions, bottom scan switcher, warm paste sheet and sharing instrument panel. |
| [v0.11-dev](https://github.com/NingKingStar/ClearPhone/releases/tag/v0.11-dev) | Native Android interface redesign, real scanner and torch, strict pairing validation, session details, automatic lock-recovery path and an independently signed preview APK. Includes the complete Android project. |
| [v0.10.2](https://github.com/NingKingStar/ClearPhone/releases/tag/v0.10.2) | Fixes the hidden-on-launch and upper-left placement failures. The setup page now uses a fixed window with internal scrolling, so switching modes does not change its position or size. Uses the unmodified Android 0.10-dev build. |
| [v0.10.1](https://github.com/NingKingStar/ClearPhone/releases/tag/v0.10.1) | Windows revision with compact setup, bottom navigation and improved resume. The app still displays 0.10 and uses the original Android 0.10-dev build. |
| [v0.10-dev](https://github.com/NingKingStar/ClearPhone/releases/tag/v0.10-dev) | Complete original Windows package and matching APK before the desktop changes. |
| [v0.2-dev](https://github.com/NingKingStar/ClearPhone/releases/tag/v0.2-dev) | Archived launcher and APK. The launcher cannot run alone because the matching scripts and runtime are missing. |

Each release includes `SHA256SUMS.txt`. Run `Get-FileHash .\ClearPhone-Windows-x64-0.12.2-preview.zip` in PowerShell and compare the SHA-256 with the corresponding entry.

## Source and development

`clear-phone.cjs` starts the local service. `index.html` implements setup and the LAN viewer. `scrcpy.cjs` and `wireless-adb.cjs` manage devices and direct control sessions. `phone-tls.cjs` and `reverse-lan.cjs` handle the two LAN connection directions. `PhoneWindow.cs` shows and centers the frameless window, clips its rounded outline, handles dragging and minimizing, preserves setup bounds, sizes the viewer, and positions the direct control navigation bar. The setup header and footer stay fixed while only the main content scrolls, so option changes do not request window resizing. The viewer follows the actual phone aspect ratio and restores the previous setup bounds when returning.

The Android 0.12.1 project is in [`android`](android/README.en.md). It includes the native Java UI, scanner, sharing service, recovery logic, side-by-side build script and bilingual documentation. The preview is signed with a new key. Updating an original 0.10 APK in place still requires the publisher’s original private key and application ID. Android decides whether to retain the media-projection grant across lock. If it does, video resumes automatically after unlock. If the system revokes the grant, Android requires sharing confirmation again. The app retains the original pairing, so no new pairing code is needed.

Use Node.js 24. Install dependencies, run simulated device and loopback tests, then start the local preview. Device compatibility still requires physical testing.

```powershell
npm ci --ignore-scripts
node --test checks/*.test.cjs
node clear-phone.cjs --no-browser
```

Full desktop features require the matching Windows portable release. Extract it separately and copy your edited scripts and UI into that directory. With the app closed, rebuild the helper from the source root using the .NET Framework C# compiler and copy the output into the portable folder.

```powershell
& "$env:WINDIR\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo /target:winexe /platform:x64 /out:PhoneWindow.exe PhoneWindow.cs
```

The [MIT license](LICENSE) covers the project’s own published source code, including the Windows scripts, window helper and Android 0.11 project. The Go launcher `ClearPhone.exe` remains a binary release without source in this repository. Third-party terms apply separately to [Node.js](NODE-LICENSE.txt), [Go](GO-LICENSE.txt), the [QR library](QRCODE-LICENSE.txt) and [scrcpy](scrcpy/LICENSE.txt). The portable package uses [scrcpy 5.1](https://github.com/Genymobile/scrcpy/releases/tag/v5.1).

The [connection notes](docs/history/CONNECTIONS.md) and [wireless design](docs/history/WIRELESS-DESIGN.md) preserve historical design records in Chinese from 0.8. Use this page for current instructions.

## Project layout

- `android/` contains the Android 0.12.1 source, tests and build scripts.
- `checks/` contains the desktop automated tests.
- `docs/history/` contains historical design records.
- `dist/` contains current locally built release assets and is excluded from Git.
- `archive/android-0.10/` contains the original 0.10 APK and source archive supplied by the user and is excluded from Git.
- Windows runtime files stay in the project root, preserving the portable launch entry and runtime paths.
