# ClearPhone Android 0.14.1 source

[中文](README.md)

This directory contains the Android project for ClearPhone 0.14.1, including the native UI, pairing, screen sharing, resume logic and build scripts. It does not contain the private key that signed the original 0.10 APK, so a public build cannot update that APK in place.

The PC control candidates are Windows 0.18.2 and Android 0.14.1 (version code 20). See [setup and test limits](../docs/pc-control.en.md). Earlier builds paired Windows 0.18.0 or 0.18.1 with Android 0.14.0 (version code 19).

## Start LAN mirroring from either device

Earlier two-way mirroring tests used Windows 0.16.0 and Android 0.13.0. Keep the PC app running in the main window or tray and the phone unlocked with ClearPhone in the foreground. Both devices need a mutually reachable private IPv4 subnet, with the phone on Wi-Fi. Backgrounding or locking the phone stops discovery and cancels pending requests, except during system consent. A foreground service maintains active sharing. Quitting, guest isolation, VPNs or firewalls can prevent discovery. No internet relay or waiting page is required.

1. On the PC, open **局域网投屏** and click **请求投屏** beside an online phone. On the phone, tap a nearby PC to initiate instead. Only one request runs at a time.
2. On first use, compare the codes on both screens, approve and leave **记住此手机** enabled. The PC checks the Android Keystore signature. The phone verifies the PC signature over the current request and TLS certificate. Windows protects the computer identity key with user-scoped DPAPI. Names and addresses are display hints. A changed key or forgotten device requires confirmation again.
3. Either device can now initiate directly. Approve the Android system screen sharing prompt on the phone for every session. Either side can cancel. Requests and approvals expire after about 30 seconds each. Connection must follow approval within 45 seconds. Click **断开** on the PC or **断开连接** at the bottom of the sharing page or in the phone notification. Ending stops video, audio, touch and retries while preserving trust. Return to the foreground to initiate again from either side, with fresh system consent.

**每次连接前询问** (Ask before connecting) is off by default on both devices. Each switch controls incoming requests on that device. Enable it under **显示与热键** on Windows or in the phone’s top-right settings menu to allow or decline requests even for paired devices. Forget a phone under **我的设备** or forget paired computers in phone settings.

Discovery uses UDP 47731, broadcasts the phone model and a temporary ID, and probes the local Wi-Fi gateway. The PC uses an ephemeral TLS port and sends one-time grants only over the pinned channel. Use trusted networks and never forward these ports to the internet. Older versions can use a two-minute fallback QR or pairing code, or CP02.

## USB and wireless ADB direct control

Direct control requires independent Android debugging authorization and scrcpy. On the PC select an authorized, unlocked phone. Manual USB, wireless or device selection takes precedence. Select a saved device again to use its recorded transport. An authorized ADB connection starts directly by default. The PC uses the release companion first and tries the preview only if the release provider is absent. A refusal never switches apps. With the phone switch enabled, keep it in the foreground for confirmation. Background requests are declined. In single-screen mode press power to take over, then tap **断开 ADB 直控** in ClearPhone. The PC can also end control. Keep the same PC process and ADB connection available. Tap **请求上次的电脑重新直控** on the phone. The PC verifies the device again and resumes directly by default. When the PC asks first, it can decline and the phone can cancel.

The PC polls the phone over authorized ADB. A supported release or preview app must grant permission before streaming begins. When prompts are enabled, no stream starts while approval is pending. If a query times out, fails or returns an invalid reply, check the debugging connection, open ClearPhone on the phone and try again. The PC uses the original ADB path only after confirming that both supported providers are absent, including on older versions. Stop and restart from the PC in that case. Custom package IDs do not participate in direct control approval.

A stop on the phone takes effect at the next successful poll. After five seconds without a valid status for an established session, the PC stops direct control and cancels automatic retries. Restore the debugging connection and start again from the PC. Direct bitrate stays fixed unless adaptive mode is explicitly enabled.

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

## Sign a release

1. Increase the version code and update both version names in the Android manifest and Gradle configuration. Keep `net.clearphone.mirror`. Review the changes and merge them into `main`.
2. In GitHub Actions, run **ClearPhone Android release** on `main`. The build job creates an unsigned APK without secrets. The repository owner reviews the exact commit, workflow and build before approving the `android-release` environment. Only its isolated signing job needs `CLEARPHONE_KEYSTORE_B64` and `CLEARPHONE_STORE_PASSWORD`. Do not approve untrusted changes. Never commit the key or share passwords in chat.
3. Download **ClearPhone-Android** and verify `SHA256SUMS.txt` and the signer with `apksigner verify --print-certs`. Compare the certificate SHA-256 with `release-cert.der` and the value below. Test the installed package before publishing. The workflow does not publish a release.
4. For local signing, use the PowerShell example below with the protected PKCS12 file, alias `clearphone`, package ID `net.clearphone.mirror` and release filename. Omit `-StorePass` and provide `CLEARPHONE_STORE_PASSWORD` via a secret manager. Back up the key and recovery information separately outside Git. GitHub environment secrets cannot be downloaded for recovery.

Certificate SHA-256 `3858aafe91afcd8d7fb2a2189c8a6a8332b62547aa51e4b8bab37fed4de9094a`

## Build a preview APK

Android Studio can open this Gradle project and sign a debug build with a new local key.

- The default application ID in `build.gradle` is `net.clearphone.mirror.preview`, with version `0.14.1-preview` and `versionCode 20`.
- Pass `-PclearPhoneApplicationId=net.clearphone.mirror.next` to build a side-by-side application.
- Updating an installed 0.10 APK in place requires its original application ID and the publisher’s original private signing key. Public source and a new debug key cannot satisfy that requirement.

Without Gradle, use Android SDK Build-Tools, ECJ and ZXing Core 3.5.4:

```powershell
.\build-android.ps1 `
  -BuildTools "$env:LOCALAPPDATA\Android\Sdk\build-tools\35.0.0" `
  -Platform "$env:LOCALAPPDATA\Android\Sdk\platforms\android-35" `
  -EcjJar .\tools\ecj-3.38.0.jar `
  -ZxingJar .\tools\zxing-core-3.5.4.jar `
  -Keystore "$HOME\.android\debug.keystore" `
  -KeyAlias androiddebugkey -StorePass android `
  -PackageId net.clearphone.mirror.preview `
  -Output .\out\ClearPhone-Android-0.14.1-local-debug.apk
```

The script sets the app ID and provider authority in a temporary manifest and removes the preview suffix for the production ID. It runs `aapt2` compilation and linking, ECJ compilation, D8, ZIP alignment, APK v3 signing and signature verification, then deletes its build directory. Use signing material you are authorized to use and never commit a private key.

`build-android.sh` provides the Linux build workflow. It outputs the current 0.14.1 project and generates an ephemeral self-signed certificate unless publisher signing material is supplied.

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

The **Android 0.14.1 (20) candidate** retains the production package ID and signing identity. On an isolated MuMu Android 12 instance we updated 0.14.0 (19) in place to the round eight candidate and then installed the round nine fix with the same version. All three installs launched and matched their APK hashes. The UID, first install time and data directory stayed the same. Individual preferences were not checked. Emulator tests covered the trusted retry limit, stopping automatic retries after a refusal or a one-time grant, and recovery from an invalid initial audio timestamp. Opening the mapping import or export picker while waiting cancels the retry. On return, reconnect manually from the nearby list. File selection remains available during a session. AV correction reduced the timing error for matched events. Some clips still showed merged frames and audio underruns. The PJZ110 was subsequently upgraded in place from 0.14.0 (19) to 0.14.1 (20). The user heard continuous audio for 10 seconds using the isolated Windows host module. Testing with the complete EXE and physical end-to-end timing remain open.

With both current candidates, Windows distinguishes files queued for sending, received by the phone and saved on the phone. If the phone is busy, cancels or fails to save, finish any file operation on the phone and select the file again with **Send file** on Windows. Check the phone before resending after a disconnect or timeout, or when a peer lacks receipt support.

Save files sent from the phone on the PC. Bitrate and screen changes during the same control session leave the save dialog valid. After cancellation or a write failure, retry before disconnecting. After a disconnect, send the file again from the phone.

The earlier production-signed Android **0.14.0** candidate used the same package ID, `net.clearphone.mirror`. Its APK v3 signing certificate matches both 0.13.0 and the repository certificate. Both devices were updated from 0.13.0 (version code 18) to 0.14.0 (version code 19).

- With the user's approval, we updated the app on a **PJZ110 phone (Android 17)** without uninstalling it or clearing its data. Before the update, the installed APK matched the SHA-256 of the retained 0.13.0 file. Afterward, it matched the 0.14.0 candidate used in that test. The app UID, data directory and first install time stayed the same. The app cold-started, opened PC control and connected to Windows 0.18.0. The third-round low-latency build and the fourth-round audio retry fix both installed in place at 0.14.0 (19). Each installed SHA-256 matched its candidate. The UID, data directory and first install time remained unchanged. We did not check every previous preference. The user heard the test sound on the phone with the PC muted in round three. Round four measured audio writes and playback timestamps with silent data on the phone. Listening for continuity and measuring end-to-end AV latency are still pending. The earlier 0.14.0 audio-clock build was installed in place. The installed APK matched the signed candidate, with the same first install time and data directory. Background AV timing results are in the PC control verification table.
- On an **Android 12 emulator**, the update preserved the app UID, first install time and the settings we checked for connection prompts, 1080p and 60 FPS.

See [PC control test results and pending checks](../docs/pc-control.en.md).

### Android 0.13.0 verification history

On a OnePlus 13 running Android 17, the installed release APK matched the distributed SHA-256. The packaged Windows client initiated a session, the phone stopped and restarted it, then the PC stopped and restarted it. All three sessions showed a live timer. Each stop released projection, the service and both connections without an automatic restart. On both USB and wireless ADB the phone stopped direct control and requested a fresh live session with fixed bitrate. Both preview apps were installed at the time of that test.

Windows 0.16.0 and an Android 0.13.0 debug build discovered each other directly on the same LAN with a OnePlus 13 running Android 17. The PC initiated, then the phone disconnected and initiated again. The phone initiated, then the PC disconnected and initiated again. All three sessions showed live video and required fresh system consent. Each deliberate stop released the projection, foreground service and connections. Both endpoints stayed online without reconnecting automatically. Each device also rejected a request with the switch enabled. With both switches off, paired devices went directly to system consent. Locking the phone revoked projection and cleared the PC display. After unlocking, tapping **重新授权屏幕** on the phone and granting system consent restored live video in the same session without pairing again. In one retest, the PC displayed a frame about 1.1 seconds after system confirmation. Both physical USB and wireless ADB testing covered stopping and requesting a restart from the phone. USB testing also confirmed direct restart with prompts off.

Additional tests on an Android 12 emulator covered touch, audio capture and playback state, rejection, timeout, stale consent, USB mode and wireless ADB mode. A temporary relay handled emulator NAT. The clients handled TLS, authorization and media. Emulator checks cannot verify accessibility permissions on a physical phone or audible output. Version 0.13.0 was the first release under this production package name, so no earlier production build was available for an in-place upgrade test at the time.

The earlier public build was checked in an Android emulator for the home screen, scanner/paste modes, paste validation, the system sharing prompt, session status, quality settings, lock pause and automatic resume, and LAN mirroring through the complete TLS and authentication path. Continuous gesture segments perform a real drag that scrolls the Settings list, and Android Home navigation returns to the launcher; toggling the accessibility service immediately flips the touch-ready state reported to the PC; software encoding is used when no hardware encoder is available. Pair-code decoding and stroke geometry were also exercised by JVM checks. An emulator cannot replace testing camera, torch, projection revocation and touch behavior across Android vendors and versions.

An earlier **轻投屏** APK was `ClearPhone-Android-0.13.0.apk` (`net.clearphone.mirror`, version code 18). It coexists with `net.clearphone.mirror.preview` and `net.clearphone.mirror.link121`. When migrating from a preview, pair again in the release app and grant permissions separately. After checking the release app and backing up any data you need, you can remove unused previews. In-place updates require a matching ID and signature and an increased version code. Keep the old installation and data when signatures differ. Debug builds are for local testing only.

Project-owned source is covered by the repository’s MIT license. ZXing remains under its included license.
