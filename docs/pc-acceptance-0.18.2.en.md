# PC control 0.18.2 field checks

[中文](pc-acceptance-0.18.2.md) · [Per-run data](pc-capture-0.18.2.csv) · [Original verification table](pc-control.en.md)

**2026-12-27. Release remains blocked.** Checks cover the round 13 Windows capture module, original mirroring recovery logic and a PC control connection using the signed APK on a physical phone. The Windows host module ran in a separate launcher for this connection. A joint test with the full candidate EXE remains open. The packages, checksum list, original verification table and desktop installation are unchanged.

## Versions checked

Source commit `a2aa1f766c3056bcca27f7af51afb2b8207668b4`. Both packages in `dist/review-0.18.2-r13` passed SHA-256 and CRC checks. Both executables in the ZIP matched the corresponding Release build byte for byte. The PJZ110 originally ran 0.14.0 (19), matching the retained public release by hash. After user approval, an in-place upgrade to 0.14.1 (20) yielded the installed APK hash listed below. The app ID, data directory and first installation time stayed unchanged. There was no uninstall or data reset. Individual preferences were not compared.

| Candidate | SHA-256 |
| --- | --- |
| Windows x64 0.18.2 ZIP | `9009ae2880c6f39bdc9098fec15f9a27ac3319c688f5355fdb65f1c907e83c95` |
| Android 0.14.1 (20) APK | `35884bd0a2dfaddb9b31899c8d2368ae3037a3f9526c2ea2a2d7abe307593427` |

## Live desktop capture and local decoding

The probe linked `clearphone_core.lib` from that build on Windows 11. It used a single 2560×1440 display, an RTX 5070 Ti, DXGI desktop duplication, D3D11 NV12 and H.264 NVENC. A separate thread decoded the output locally in software with FFmpeg and checked dimensions and error flags. Media stayed in memory. No audio or video was saved or sent to a phone. This excludes network transport, Android hardware decoding and panel presentation. The first probe used QCoreApplication, enumerated 2048×1152 and stopped early with no frames in the first run. Using QApplication as in the main executable yielded the correct dimensions. Both natural-update runs logged a Qt warning about setting DPI awareness. Both controlled runs and the subsequent diagnostic reported per-monitor DPI awareness V2.

Each segment ran for about 9.2 seconds. Counts cover the 8 seconds from second 1 inclusive to second 9 exclusive after segment start. Each segment restarted the capture threads and retained the audio timeline. All three rows below used 1080p60, 1440p60, 1080p120 and 1080p60 in order, targeting 16, 24, 24 and 16 Mbps. Controlled runs updated a fully transparent, non-interactive 2×2 pixel area to encourage desktop updates, calling `Sleep(4)` after each redraw. The two controlled runs recorded 1789–1892 updates per segment. Counts do not measure distinct visible content or frames displayed on a phone.

| Run | Desktop updates | Frames in the four windows | Total frames decoded over full segments | PCM packets |
| --- | --- | --- | ---: | ---: |
| live | Natural | 451 / 446 / 590 / 423 | 2167 | 3681 |
| paced | Controlled | 480 / 474 / 683 / 479 | 2385 | 3690 |
| repeat | Controlled repeat | 479 / 479 / 789 / 480 | 2520 | 3688 |

Two additional runs provided context. Without a silent stream, `idle-live` decoded 1878 frames across four segments. Loopback produced no data and the audio check failed. A copy of the capture source with timing instrumentation, `detail`, ran two 1440p60 segments followed by two 1080p60 segments. The windows contained 479 / 479 / 479 / 478 frames. The probe decoded 2167 frames and received 3692 PCM packets. Across all five runs and 20 segments, all 11117 frames decoded locally without probe queue drops. Millisecond timestamps increased strictly within each stream. Audio exceptions are detailed below.

The four controlled 1080p60 windows each contained 479–480 frames. The two 1080p120 windows averaged 85.375 and 98.625 FPS, below sustained 120 FPS. The maximum callback gap across the first controlled 1440p60 segment was 66.298 milliseconds. The CSV reports P50 and P95 for callback QPC time minus the video packet's millisecond timestamp within the measurement window. The maximum gap covers the full segment. All three columns use microseconds. These values cannot establish end-to-end audiovisual latency.

## System audio loopback

The probe sent digital silence to the default render endpoint and captured through shared WASAPI loopback at 48 kHz stereo PCM16. It left the PC mute setting unchanged. In the CSV, `pcmFuturePts` counts packets whose first sample timestamp in milliseconds was ahead of the callback. `pcmStepErrorOver1ms` counts differences over 1 millisecond between adjacent timestamps and the preceding packet's duration. Both fields are blank when no packets arrived.

- In segment two of `paced`, 2 of 925 audio packets had first sample timestamps ahead of the callback. This failed the strict check for that run. Only the count was logged, so the magnitude and cause remain unknown. Neither `repeat` nor `detail` reproduced it. The first `live` segment recorded one deviation over 1 millisecond without its magnitude. Both controlled runs had one startup jump of about 8 milliseconds in their first segment. The diagnostic run showed about 9 milliseconds.
- Separate instrumented copies ran 6 segments of about 5.1 seconds in each group. Segments 3 and 6 delayed reading by 32 milliseconds every 20 packets. With immediate logging, the first segment had 8 deviations above 1 millisecond, reaching about 220 milliseconds, with WASAPI discontinuity flags. Buffered logging showed one startup deviation of about 8.761 milliseconds across 3052 packets. One raw first sample timestamp was 35 microseconds ahead of the read time and the estimate was 26 microseconds ahead. The millisecond packet timestamp was no longer ahead at delivery. Neither group reproduced the 2 packet anomaly. Logging may have affected scheduling. The cause remains open.
- Overlap handling trimmed 116 stereo sample frames across the four `detail` segments. Prior audio underruns, long video update gaps and high-refresh final-frame variability remain on record. Digital silence cannot establish continuous audible playback, audio loss or physical synchronization.

## Original LAN mirroring

The test used MirrorSession from the same build, a temporary port on a local private IPv4 address and a simulated phone over TLS. Discovery was disabled. Initial content was synthetic 160×96 H.264 at epoch 7.

- The control channel disconnected twice while locked and once after unlocking while awaiting consent. Each reconnect verified the original certificate and resumed the original session. All three 350 millisecond observation windows showed no video requests or taps. Another 300 milliseconds after renewed consent and before the new frame showed no tap. After a new frame at epoch 8, the tap also carried epoch 8.
- A manual cancellation left the session disconnected and the entry available after a further 450 milliseconds. With the original 90 second limit, another run was still recovering at 85 seconds. Expiration, one notice and a cleared pairing code were observed at 90056 milliseconds. Cancellation and triple reconnect both passed a second time. The test did not lock a real phone or invoke Android screen sharing consent.

## Emulator audio and sleep checks

On a separate MuMu Android 15 instance, a test class called PcAudio and PcLink.AudioOutput from the signed APK's original DEX. It supplied one packet of 48 kHz stereo PCM16 every 10 milliseconds within the emulator. The 1000 Hz test tone faded in and out over 20 milliseconds each. Windows collected only digital loopback statistics from the default playback endpoint. No microphone was recorded and PC volume was left unchanged.

MuMu logged that it disabled audio automatically when hidden. The first three runs completed their writes, but Windows detected no tone. A 2 second reference played directly on Windows yielded 1.96 seconds of continuous detection. Next, scrcpy 5.1 forwarded only the emulator's raw audio with a 170 millisecond buffer. Both 6 second runs at −38 dBFS peak wrote all 1152000 bytes and reached a playback head position of 288000 frames. Each 20 millisecond window required a peak of at least −84 dBFS at the target frequency, at least 12 dB above the strongest neighboring test frequency, and at least −6 dB relative to residual power.

| Return path | Performance mode reading | Buffer frames | Consecutive hits | Detected duration | Underruns at end of input / close |
| --- | ---: | ---: | ---: | ---: | ---: |
| output | 0 | 4104 | 298 | 5.96 s | 0 / 1 |
| playback + audio-dup | 1 | 3078 | 295 | 5.90 s | 2 / 3 |

Neither run had a full missed window between its first and last hits. Detection was shorter than the input. Brief gaps, loss at either end and effects of underruns remain possible. The return path changed the audio track mode. This confirms the emulator signal reached the PC playback endpoint. It excludes the PC control LAN transport, physical speakers, listening on the phone and audiovisual latency.

The same temporary instance also ran the hash-matched candidate APK. With the PC control page disconnected, the emulator reported Asleep and display power off about 2.1 seconds after the sleep key. After wake it reported Awake and display power on at about 3.2 seconds from the start. At about 5.4 seconds the UI tree showed “锁屏已断开” (disconnected on lock). The UI dump command wrote XML but exited with 139. A separate power key event left the device Awake. Timing includes deliberate waits and sampling. Recovery with an active connection and manual unlock time remain unmeasured.

The unchanged directEmulatorPolicy test failed at direct control startup both before and after APK installation, before reaching the power takeover assertion. Independent Android content commands printed replies including live but exited with 139 or 135. Querying the system settings provider also returned 139. Logs showed a crash in the app_process shutdown thread. The controller still rejects nonzero exits. The temporary instance and test binaries were removed, leaving the original 4 instances intact. Evidence is in `desktop/build/r14sound`, `desktop/build/r14playback` and `desktop/build/r14signal`.

## Short PC control test on the PJZ110

The extracted Windows application launched, but the test tools could not open its host panel. An isolated launcher then linked `PcHost.cpp.obj` and related modules from the same Release build. The phone discovered the PC on a real LAN. The test program matched the connection source and both confirmation codes and granted control for this session only. The phone requested 1080p, a 60 FPS cap and fixed 16 Mbps with audio and PC mute enabled. Windows logged D3D11 NV12 capture. Actual frame rate was not measured.

The PC played a 10-second sweep at 48 kHz in stereo PCM16 with a peak near −20 dBFS. Default output mute read 0 before connection and 1 at all 10 samples during playback. The phone app had an active 48 kHz audio track during playback. The user reported “连续，没有变音” (“continuous, no change in tone”). This confirms audible continuity during the short phone test.

The source was designed to sweep from 420 Hz to 980 Hz. The WAV regenerated in memory matched the original source SHA-256. Zero-crossing estimates near 0.2, 5.0 and 9.8 seconds were approximately 431, 700 and 969 Hz respectively. Phone speaker output was not recorded, so the actual pitch change on the phone and physical end-to-end audiovisual offset remain unverified. Windows logged one warning about a dropped overlapping or untimed capture packet during the session. The warning could not be tied to a particular part of the sound. Brief audio loss remains possible.

The phone received one sleep key event in the PC control page. Checks began about 1.1 seconds later. The phone reported Dozing, PC default output mute returned to 0 and the test process had only a listening TCP socket. The test host then closed. After wake, the phone showed “已停止后台连接” (background connection stopped). The temporary “Mute PC” selection was restored to off. This checks PC control disconnection on phone screen-off only. Secure lock timing, original phone mirroring recovery after lock, Windows locking and input release were not checked.

The separate launcher, temporary identity, test tone and extracted copy were removed. The phone retains the signed in-place upgrade. Evidence in `desktop/build/r14listen` includes `installation.log`, `link2.log`, `link2.err`, `check.log`, `source-freq.log`, `heard.log` and `restore.log`. Sleep-time power, mute and TCP states came from live command output.

## Field conditions and remaining work

| Area | Evidence and gaps |
| --- | --- |
| Physical phone | A joint test with the full candidate EXE, physical end-to-end audiovisual timing, real wireless congestion, original mirroring recovery after lock, input in everyday apps, in-game multitouch and held inputs across locking still need field checks. |
| Displays | DXGI and Windows each reported one active output. None of the 468 enumerated primary display modes reached 3840×2160. Virtual adapters provided no active extended display. Real monitor switching, source aspect changes, physical 4K, virtual displays and wireless second-screen use remain open. |
| Peripherals and drivers | The signed ViGEmBus 1.17.333.0 was running. The portable ZIP contains no optional ViGEmClient.dll or driver installer files. All 4 XInput slots reported disconnected. No driver was installed, controller created or input injected. Physical keyboards, mice, gamepads and enhancements remain untested. |
| Wake and power | The active wired link ran at 1 Gbps. The adapter was armed for wake with both magic packet and S5 wake properties set to 1. No wake packet was sent and the computer was not put to sleep. The prior MuMu power-key takeover failure still requires an environment with actual power-state transitions. |
| Network and release | The user deferred offline LAN and whole-network interruption tests. Other open checks from the original table remain open. No push, publication or distribution as a finished product took place. |

Local evidence includes the named runs, `wasapi.log`, `buffered.log`, `hardware.log` and `device.log` in `desktop/build/r14`, plus `actual.log` and `repeat.log` in `desktop/build/r14mirror`. These local records are excluded from the candidate packages.
