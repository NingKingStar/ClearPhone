# ClearPhone Android 0.12.5 preview source

[中文](README.md)

This directory contains the Android project for ClearPhone 0.12.5-preview, including the native UI, pairing, screen sharing, resume logic and build scripts. It does not contain the private key that signed the original 0.10 APK, so a public build cannot update that APK in place.

## Disconnect manually

For LAN sharing, open ClearPhone on your phone and tap the fixed Disconnect (断开连接) button at the bottom, even while waiting for a new screen capture grant. You can also expand the sharing notification and tap Disconnect. On Android 13 or later, use 允许在通知栏断开连接 on the sharing screen to enable notifications. Disconnecting stops video, audio and touch, invalidates the session code and prevents resuming after unlock. For USB or wireless ADB direct control, end the session on the PC.

## Nearby connection in development

While the updated PC waits on its LAN sharing page, the phone automatically discovers computers within the same Wi-Fi subnet; tap a name to request connection. Compare the confirmation identifier on both screens, approve on the PC, and then approve Android's system screen-sharing prompt on the phone. No pairing-code entry or QR scanning is required. Discovery runs only while the phone app is in the foreground and not sharing. If no PC appears, refresh, check the network and firewall permissions, or use the original QR/code fallback.

The feature requires updated source on both devices. Desktop TLS/UDP loopback tests cover discovery and approval, and the 0.12.4 preview APK completed the full TLS, authentication, video and touch path in an Android emulator, including real taps, drags and navigation. The real Windows + Android LAN flow should still be validated before release.

## Changes in this build

- A native Java **Liquid Platinum** interface with no third-party UI library.
- The home screen separates nearby computers, touch and accessibility permissions, and fallback connection entries. Quality, frame rate, audio, the phone pairing code, and diagnostics live in rounded bottom sheets.
- The scanner uses a pure-dark optical viewfinder and the actual rear camera. Frames are decoded locally and are never saved or uploaded. A torch control appears only when the camera reports support.
- Both scanning and paste call `ReversePair.parse` to require a complete `CP03R` code with a private LAN address, valid port, certificate pin and pairing token.
- The sharing screen shows the session timer, negotiated TLS protocol, encoder cap, accessibility state and diagnostics. Stopping a session invalidates its pairing immediately.
- Locking stops encoding and touch immediately and clears queued images. When Android retains the sharing grant, unlocking resumes the original session without another confirmation.
- If Android revokes the `MediaProjection` grant during lock, the operating system requires the user to confirm sharing again. The app keeps the original computer pairing and offers 重新授权屏幕, so no new QR scan or pairing-code entry is needed. The app does not attempt to evade this platform rule.
- Hardware H.264 encoding is preferred. When a device has no usable hardware encoder or initialization fails, the app falls back to software encoding at the same quality so emulators and other devices can still start mirroring.
- Remote touch requires both **允许本次电脑单指触控** (Allow single-finger computer touch) on the sharing screen and Android's **轻投屏触控（ClearPhone）** accessibility service. When either is missing, status reports carry the exact reason (`controlMessage`) and refresh immediately as accessibility is toggled, so the desktop shows that reason directly and no reconnect is needed after enabling it.
- Touch status reports carry the current picture `epoch`. After an accessibility-service change or picture rebuild, the desktop synchronizes to the latest state so stale gesture commands are not silently discarded.
- Drag gestures are split into continuous native segments based on distance with 24–96 ms durations, so scrolling remains reliable when a slower link coalesces movement events. Tap, long-press, and drag all use the same touch-permission checks.

## Build a preview APK

Android Studio can open this Gradle project and sign a debug build with a new local key.

- The default application ID in `build.gradle` is `net.clearphone.mirror.preview`, with version `0.12.5-preview` and `versionCode 17`.
- Pass `-PclearPhoneApplicationId=net.clearphone.mirror.next` to build a side-by-side application.
- Updating an installed 0.10 APK in place requires its original application ID and the publisher’s original private signing key. Public source and a new debug key cannot satisfy that requirement.

Without Gradle, use Android SDK Build-Tools, ECJ and ZXing Core 3.5.4:

```powershell
.\build-android.ps1 `
  -BuildTools "$env:LOCALAPPDATA\Android\Sdk\build-tools\35.0.0" `
  -Platform "$env:LOCALAPPDATA\Android\Sdk\platforms\android-35" `
  -EcjJar .\tools\ecj-3.40.0.jar `
  -ZxingJar .\tools\zxing-core-3.5.4.jar `
  -Keystore "$HOME\.android\debug.keystore" `
  -KeyAlias androiddebugkey -StorePass android `
  -PackageId net.clearphone.mirror.next `
  -Output .\out\ClearPhone-Android-0.12.5-preview.apk
```

The script changes only the application ID in a temporary manifest. It runs `aapt2` compilation and linking, ECJ compilation, D8, ZIP alignment, APK v3 signing and signature verification, then deletes its build directory. Use signing material you are authorized to use and never commit a private key.

`build-android.sh` provides the Linux build workflow. It outputs the current 0.12.5 project and generates an ephemeral self-signed certificate unless publisher signing material is supplied.

## Layout

- `android/src/net/clearphone/mirror/MainActivity.java` contains the home and active-session screens.
- `PairScanActivity.java` contains the camera scanner and clipboard pairing screen.
- `MirrorService.java` handles TLS, outbound pairing, LAN listen and reverse connections, capture and lock recovery.
- `TouchService.java` and `StrokePlan.java` implement user-authorized touch and gesture planning.
- `ReversePair.java` strictly parses pairing codes and pins certificates.
- `LanDiscovery.java` handles foreground same-subnet UDP discovery and temporary authorization after explicit approval.
- `android/res` and `android/assets` contain the accessibility declaration and ZXing notice.
- `android/checks` and `checks` contain selected JVM and simulated checks. They do not establish compatibility with every physical phone.

## Verification scope

The public build was checked in an Android emulator for the home screen, scanner/paste modes, paste validation, the system sharing prompt, session status, quality settings, lock pause and automatic resume, and LAN mirroring through the complete TLS and authentication path. Continuous gesture segments perform a real drag that scrolls the Settings list, and Android Home navigation returns to the launcher; toggling the accessibility service immediately flips the touch-ready state reported to the PC; software encoding is used when no hardware encoder is available. Pair-code decoding and stroke geometry were also exercised by JVM checks. An emulator cannot replace testing camera, torch, projection revocation and touch behavior across Android vendors and versions.

Preview updates must keep the same signing key and increment `versionCode`. If the phone has an older package signed by a different test key, uninstall it once before switching. Later releases signed by the same key can then update in place normally.

Project-owned source is covered by the repository’s MIT license. ZXing remains under its included license.
