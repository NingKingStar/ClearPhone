# ClearPhone Android 0.12.1 preview source

[中文](README.md)

This directory contains the Android project for ClearPhone 0.12.1-preview, including the native UI, pairing, screen sharing, resume logic and build scripts. It does not contain the private key that signed the original 0.10 APK, so a public build cannot update that APK in place.

## Nearby connection in development

While the updated PC waits on its LAN sharing page, the phone automatically discovers computers within the same Wi-Fi subnet; tap a name to request connection. Compare the confirmation identifier on both screens, approve on the PC, and then approve Android's system screen-sharing prompt on the phone. No pairing-code entry or QR scanning is required. Discovery runs only while the phone app is in the foreground and not sharing. If no PC appears, refresh, check the network and firewall permissions, or use the original QR/code fallback.

The feature requires updated source on both devices. Desktop TLS/UDP loopback tests cover discovery and approval; the Android APK still needs to be built and the real Windows + Android LAN flow validated before release.

## Changes in this build

- A native warm-alabaster and graphite interface with no third-party UI library.
- The home screen shows the real LAN address, saved quality and frame-rate choices, diagnostics, accessibility state and certificate fingerprint.
- The scanner uses the actual rear camera. Frames are decoded locally and are never saved or uploaded. A torch control appears only when the camera reports support.
- Both scanning and paste call `ReversePair.parse` to require a complete `CP03R` code with a private LAN address, valid port, certificate pin and pairing token.
- The sharing screen shows the session timer, negotiated TLS protocol, encoder cap, accessibility state and diagnostics. Stopping a session invalidates its pairing immediately.
- Locking stops encoding and touch immediately and clears queued images. When Android retains the sharing grant, unlocking resumes the original session without another confirmation.
- If Android revokes the `MediaProjection` grant during lock, the operating system requires the user to confirm sharing again. The app keeps the original computer pairing and offers 重新授权屏幕, so no new QR scan or pairing-code entry is needed. The app does not attempt to evade this platform rule.

## Build a preview APK

Android Studio can open this Gradle project and sign a debug build with a new local key.

- The default application ID in `build.gradle` is `net.clearphone.mirror.preview`, with version `0.12.1-preview` and `versionCode 13`.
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
  -Output .\out\ClearPhone-Android-0.12.1-preview.apk
```

The script changes only the application ID in a temporary manifest. It runs `aapt2` compilation and linking, ECJ compilation, D8, ZIP alignment, APK v3 signing and signature verification, then deletes its build directory. Use signing material you are authorized to use and never commit a private key.

`build-android.sh` provides the Linux build workflow. It outputs the current 0.12.1 project and generates an ephemeral self-signed certificate unless publisher signing material is supplied.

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

The public build was checked in an Android emulator for the home screen, scanner/paste modes, paste validation, the system sharing prompt, session status, quality settings, lock pause and automatic resume. Pair-code decoding and stroke geometry were exercised by JVM checks. An emulator cannot replace testing camera, torch, projection revocation and touch behavior across Android vendors and versions.

Project-owned source is covered by the repository’s MIT license. ZXing remains under its included license.
