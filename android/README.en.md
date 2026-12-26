# ClearPhone Android 0.13.0 preview source

[中文](README.md)

This directory contains the Android project for ClearPhone 0.13.0-preview, including the native UI, pairing, screen sharing, resume logic and build scripts. It does not contain the private key that signed the original 0.10 APK, so a public build cannot update that APK in place.

## Start LAN mirroring from either device

Use Windows 0.16.0 and Android 0.13.0. Keep the PC app running in the main window or tray and the phone unlocked with ClearPhone in the foreground. Both devices need a mutually reachable private IPv4 subnet, with the phone on Wi-Fi. Backgrounding or locking the phone stops discovery and cancels pending requests, except during system consent. A foreground service maintains active sharing. Quitting, guest isolation, VPNs or firewalls can prevent discovery. No internet relay or waiting page is required.

1. On the PC, open **局域网投屏** and click **请求投屏** beside an online phone. On the phone, tap a nearby PC to initiate instead. Only one request runs at a time.
2. Compare identifiers and allow or decline on the PC. Optionally select **记住手机**. Automatic approval requires a valid Android Keystore signature matching the stored public-key fingerprint. Forget a phone in **我的设备**. Phone address history is only a display hint.
3. Confirm on the phone and approve Android screen sharing for this session. Either side can cancel. Requests and approvals expire after about 30 seconds each. Connection must follow approval within 45 seconds. Click **断开** on the PC or **断开连接** at the bottom of the sharing page or in the phone notification. Ending stops video, audio, touch and retries while preserving trust. Return to the foreground to initiate again from either side, with fresh system consent.

Discovery uses UDP 47731, broadcasts the phone model and a temporary ID, and probes the local Wi-Fi gateway. The PC uses an ephemeral TLS port and sends one-time grants only over the pinned channel. Use trusted networks and never forward these ports to the internet. Older versions can use a two-minute fallback QR or pairing code, or CP02.

## USB and wireless ADB direct control

Direct control requires independent Android debugging authorization and scrcpy. On the PC select an authorized, unlocked phone. The updated phone app with its default package ID can accept or reject in the foreground. The PC can cancel. In the background existing ADB authorization applies. In single-screen mode press power to take over, then tap **断开 ADB 直控** in ClearPhone. The PC can also end control. Keep the same PC process and ADB connection available. Tap **请求上次的电脑重新直控** on the phone. PC approval triggers a fresh identity check. The phone can cancel and the PC can decline.

Status is polled over authorized ADB. Stop takes effect at the next successful poll. An offline transport cannot notify the other endpoint immediately. For older versions, different package IDs, shell restrictions or unverifiable identities, use the PC to control or restart. Direct bitrate stays fixed unless adaptive mode is explicitly enabled.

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

- The default application ID in `build.gradle` is `net.clearphone.mirror.preview`, with version `0.13.0-preview` and `versionCode 18`.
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
  -PackageId net.clearphone.mirror.preview `
  -Output .\out\ClearPhone-Android-0.13.0-local-debug.apk
```

The script changes only the application ID in a temporary manifest. It runs `aapt2` compilation and linking, ECJ compilation, D8, ZIP alignment, APK v3 signing and signature verification, then deletes its build directory. Use signing material you are authorized to use and never commit a private key.

`build-android.sh` provides the Linux build workflow. It outputs the current 0.13.0 project and generates an ephemeral self-signed certificate unless publisher signing material is supplied.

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

The Windows 0.16.0 client and the Android 0.13.0 debug build completed two round trips on an Android 12 emulator. The PC started sharing, then the phone disconnected and initiated again. The phone started sharing, then the PC disconnected and initiated again. Checks covered live video, touch, audio capture and playback state, rejection, timeout, projection release and remaining idle after a deliberate stop. Both ADB modes exercised phone-initiated stop and restart requests.

A temporary relay forwarded discovery and TCP traffic across emulator NAT. The actual clients handled TLS, authorization and media. The emulator did not enter the locked state. Native LAN broadcast, physical USB and wireless debugging, lock recovery, audible output and upgrades with a production signature still need verification.

The earlier public build was checked in an Android emulator for the home screen, scanner/paste modes, paste validation, the system sharing prompt, session status, quality settings, lock pause and automatic resume, and LAN mirroring through the complete TLS and authentication path. Continuous gesture segments perform a real drag that scrolls the Settings list, and Android Home navigation returns to the launcher; toggling the accessibility service immediately flips the touch-ready state reported to the PC; software encoding is used when no hardware encoder is available. Pair-code decoding and stroke geometry were also exercised by JVM checks. An emulator cannot replace testing camera, torch, projection revocation and touch behavior across Android vendors and versions.

The default 0.13.0 app ID is `net.clearphone.mirror.preview` with `versionCode 18`. The older 0.12.1 preview used `net.clearphone.mirror.link121`. Both can coexist with separate data and permissions. In-place updates require a matching ID and signature and an increased version code. Keep the old installation and data when signatures differ. Debug builds are for local testing only.

Project-owned source is covered by the repository’s MIT license. ZXing remains under its included license.
