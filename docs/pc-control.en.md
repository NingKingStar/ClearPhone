# PC control test guide

[中文](pc-control.md) · Windows 0.18.0 / Android 0.14.0 (19)

Validation is in progress. Do not publish, replace the installed desktop app or distribute test APKs.

## Connect and revoke

1. Connect the phone to Wi-Fi. In **电脑直控** on Windows, select an address on the same private IPv4 subnet, choose optional features and click **开启被控**. Hosting starts disabled on every launch. Phone control and LAN mirroring keep their own permissions.
2. Open **电脑直控** on Android. Select a nearby address or scan the QR code. Viewing is the default. Select **请求操控权限** before connecting if you need input. Discovery uses UDP 47732. TLS pins the certificate on a temporary TCP port at the selected address. Do not forward ports. No account or public service is required.
3. Compare all three groups of characters on both devices. Reject any mismatch. Within 30 seconds choose **仅观看** for viewing or **允许操控** for control. Remembering this grant is optional. All sessions can see your desktop and, if enabled, hear playback. Control allows desktop input as the logged-in user and file transfers. Only authorize your own devices.
4. Windows protects a separate identity key with user-scoped DPAPI. Android signs the TLS fingerprint and fresh challenge with a separate Keystore key. Automatic approval requires both remembered identities and an existing grant covering the request. Revoke a selected device on Windows. Forget the PC in the Android trusted list and also revoke on Windows.
5. Disconnect from the floating menu or go back. On Windows, use emergency disconnect, close the panel or press **Ctrl + Alt + F12** to stop hosting. Disconnects, display changes and mode changes release inputs. Locking Windows, losing the interface or turning off the phone display ends the session. A trusted foreground phone retries unexpected disconnects up to three times. Rediscover after restarting the listener.

## Video and input

- DXGI Desktop Duplication uses D3D11 NV12 conversion where possible, with CPU conversion as fallback. H.264 requires available NVENC, QSV or AMF hardware and a compatible hardware decoder on Android. Select a short-edge cap, frame limit and fixed bitrate target. Lower-resolution sources retain their size and aspect ratio. Defaults are 1080, 60 FPS and 16 Mbps. Static desktops may produce no new frames. Only enabled adaptive mode adjusts the bitrate for queue pressure, between half and all of the target. Reconfiguration briefly interrupts playback.
- Use the floating menu to switch active screens, show statistics or enter system picture-in-picture. Statistics show decoder frames submitted for rendering, received and target rates and round-trip time. WASAPI captures the default playback endpoint. Android AudioTrack drops severely late audio by video timestamp. Optional PC mute requires control and is restored on normal shutdown. Some devices silence loopback when muted.
- Direct touch supports dragging and two-finger zoom and pan. Relative mode supports tap, hold and drag, and two-finger scrolling at original scale. Use the menu for right click, scrolling, Chinese input and shortcuts. In game mode use the left WASD stick, swipe on the right for relative movement and hold multiple circular keys. Games requiring raw input and elevated windows may ignore synthetic input.
- Enter one key and X and Y percentages per line, such as `SPACE 82 73`. Use A–Z, 0–9 or SPACE, coordinates 1–99 and up to 24 keys. Save mappings and import or export local text files through the system picker. Android forwards common external keyboard and mouse events.

## Options and limits

- File transfers require control, with a limit of 1 B to 16 MiB each. Choose where to save on receipt. Windows proposes a random .bin name for incoming files. Both sides must enable clipboard sharing. It transfers up to 4096 plain text characters while the phone app has focus. Avoid sensitive data.
- Microphone return defaults off. Select the Windows playback endpoint, then enable the microphone on Android and grant permission. To use it in Windows apps, supply a virtual audio cable, play into its input and select the paired recording endpoint in your app. The privacy screen is a black overlay on the selected display using capture exclusion. Windows and driver support vary. Test with non-sensitive content first. Secure desktops and exclusive fullscreen apps may remain visible.
- Wireless second-screen mode streams an extended Windows desktop. For a separate virtual display, install a trusted display driver and create the display, use **扩展显示设置** to enable extension and switch displays after connecting. The app does not provision or remove drivers. To map an external controller to a virtual Xbox 360 controller, provide a compatible ViGEmBus and trusted x64 ViGEmClient.dll beside the executable, then enable **虚拟手柄**. Drivers are excluded from the portable package.
- Send a local wake packet from the trusted PC list. Firmware, network adapter and power policy must support wake. Hosting still requires local activation.

## Validation on 2026-12-26

| Area | Result and scope |
| --- | --- |
| Build | Qt 6.8.3, MSVC x64 Release, Android SDK 35, JDK 17. Windows default tests passed 71 and skipped three device cases. JVM checks passed for address validation, separate QR modes, 11 touch geometry cases and valid and invalid certificate pins on TLS 1.2 and 1.3. |
| Signing and update | Installed the PJZ110 production 0.13.0 APK on a fresh Android 12 emulator and updated in place with production-signed 0.14.0. The v3 certificate matches the repository. Version code went from 18 to 19. UID, first install time, prompt, 1080p and 60 FPS settings persisted. The daily phone kept its production installation. |
| PC control | Windows 11, RTX 5070 Ti, 2560×1440 at about 320 Hz and PJZ110 on Android 17. A development host panel and separate test APK used a direct subnet connection, phone on Wi-Fi, fixed 16 Mbps. Discovery, code comparison, rejection, view-only, disconnect, trusted viewing reconnect, repeat approval for control and tapping a test button passed. |
| Capture and playback | Moving counter, D3D11 NV12 → NVENC → c2.qti.avc.decoder. At 1080p60, 14 consecutive one-second samples averaged 60.1, range 59–61. At 1440p120, 15 one-second samples after the first second averaged 120, range 114–126. These are OplusMediaMonitor renderFps readings. Panel refresh was not measured. No 4K source. |
| Pending | Retest with both final packages, isolated LAN without internet, camera pairing, revocation and emergency disconnect, input release on lock, recovery after network loss, multiple displays and aspect changes, end-to-end AV latency, mute restoration, adaptive mode, zoom and scroll, Chinese and shortcuts, multi-touch gaming, mapping files, peripherals, file transfers, clipboard, microphone, privacy overlay, virtual display and controller, wireless extension, picture-in-picture, wake, bidirectional mirroring requests and recovery. Independent review remains pending. |
| Additional checks | An isolated host test passed signed challenge, rejection of a bad signature, downgrading control to viewing, 720p encoding and rejecting uploads from a viewer. The phone-control Recents check passed with a visible emulator after failing with a hidden one. |
| Failed or blocked | Power-button handoff failed on the MuMu Android 12 emulator. Power and sleep events outside the app also left Android Awake. Retest on hardware that emits real power events. Later the phone had an active VPN and binding Wi-Fi returned EPERM, blocking full retesting of the update. System network policy was left intact. |
| Existing LAN mirroring | An isolated Android 12 instance used its local emulator gateway. TLS, video, toggling accessibility off and on, touch recovery, upward scrolling in Settings and Home navigation passed. The first measured drag moved 303 pixels. This did not exercise a physical wireless link. |
