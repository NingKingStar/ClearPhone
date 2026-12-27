# Windows x64 direct phone player validation

## Screen-off playback and session checks after 0.18.1

On a PJZ110 playing Hongguo Short Drama over wireless ADB with the phone panel off, version 0.18.1 used native resolution, a 120 FPS cap, software HEVC decoding and a fixed 24 Mbps. The phone refresh period was about 8.33 ms and the video decoded at about 60 FPS. Excluding the first four seconds of the first sample, the phone encoded and Windows displayed about 58 FPS each. Several encoder gaps over 40 ms recurred close to the 450 ms panel check interval. In a separate sample the phone continued decoding after the control stream ended. The status command result at that moment was unavailable.

The changes retain the 120 FPS cap, fixed bitrate, phone takeover and disconnect safeguards. The player shows decoded frames without interpolation.

- Each new session compares a compact display query with the full physical panel reading. It uses the compact query once both confirm that the panel is off. Physical and virtual display sections are parsed separately so an active virtual display cannot supply the internal panel's state. Missing or ambiguous results restore the original check. Power button and system sleep reasons are checked separately.
- Only one asynchronous status request runs at a time. A valid reply must belong to the current session and the command must exit successfully with no error output. A query has up to three seconds. Five seconds without confirmation still stops control and retries. When a simulated command printed a valid reply and exited successfully after 2.3 seconds, the old player stopped the session and the new one stayed connected. A nonzero exit or error output cannot renew the session.
- A partial header or payload after two complete video packets no longer causes the first ready frame to be overwritten. During the existing 5 ms minimum drawing interval, the player can hold one compressed packet and resume it when the timer fires. Further complete frames can still coalesce under load. Idle screens and resize redraws do not increase the frame count.

A hidden test window decoded synthetic 1440×3168 HEVC in software at 60 input FPS with source timestamps. Appending 1 or 160 bytes of the next packet to each pair yielded 127/180 draws in each case on the old player and 180/180 on the new one. At 120 input FPS, software HEVC at 1440×3168 and hardware H.264 at 1080×2400 each completed a run with 360/360 draws for both intact and fragmented pairs. Other runs showed occasional coalescing. Intentional 12-frame bursts also dropped frames. These counts use distinct timestamps from successful draws. Monitor presentation and device playback require separate checks. The standard visible-window test `py desktop/tests/replay.py --only native --fps` now includes fragmentation.

### Background checks for the 0.18.2 candidate

When approval is required for each connection, the PC gives a phone-initiated resume request from idle its own 30-second deadline. Repeating the same request does not extend it. If the phone drops out, the prompt closes on expiry and cancels any outstanding query. The controller ignores responses carrying an old request ID. With repeated simulated ADB errors, a request was still pending after 30.4 seconds before the fix. The same check after the fix found the request cleared and the control entry available. Additional checks covered replacement requests, expiry during a query, poll cancellation, unsuccessful exits and slow replies. Even when the UI thread stalls, results processed after the 3-second query deadline are discarded. These tests cannot establish the sole cause of the earlier Hongguo interruption.

This run used simulated ADB and synthetic video over local loopback. A separately compiled hidden test window retained the receive, decode and draw paths, with a change to window visibility checks and logging of the source timestamp after each successful draw. Both decoders used 1440×3168 textures. At 60 FPS, regular delivery, intact pairs and pairs followed by 1 byte, 160 bytes or mixed lengths from the next packet gave 5 cases. Both decoders drew 180/180 frames in every case. The table counts distinct source timestamps drawn at 120 FPS out of 360 frames per run. Mixed lengths cycled through 1, 6, 11, 12, 15, 50 and 107 bytes.

| Decoder and run | Pairs | Plus 1 byte | Plus 160 bytes | Mixed |
| --- | ---: | ---: | ---: | ---: |
| Software HEVC, first | 357 | 360 | 354 | 351 |
| Software HEVC, repeat | 360 | 360 | 360 | 359 |
| Hardware H.264, first | 360 | 346 | 360 | 360 |
| Hardware H.264, repeat | 360 | 360 | 360 | 360 |

When 4 frames arrived in about 3 ms, HEVC and H.264 drew 4 and 3 frames respectively. With deliberate bursts of 12, the counts were 107/120 and 33/120. All 30 segments drew the final frame with no duplicate or out-of-order timestamps. The FPS counter returned to zero at idle. Invalid lengths and control-channel closure triggered the expected exits. Frames can still coalesce at high refresh rates or under load. These measurements cannot establish a sustained monitor frame rate. The device observations below come from an earlier test.

At 60 FPS, independent review also found 180/180 draws in each of the same cases. In one burst test with 12 HEVC frames per batch, the last frame had not appeared at the 170 ms checkpoint after the final send. Observation ended there, so it is unknown whether that frame was late or never drawn. All 10 additional burst runs drew the last frame before that checkpoint. Two separate 120 FPS HEVC runs drew 313/360 and 311/360 frames, with the last frame appearing about 178 and 288 ms after the final write. With send timing recorded, the 4 paired and fragmented delivery patterns each took about 2.99 seconds to send. HEVC drew 358–360/360 frames and hardware H.264 drew 360/360 each time. These repeats cannot guarantee sustained full frame rates.

In round 11 the Windows offscreen suite had 88 passes, 0 failures and 4 skips (native child windows and 3 device checks). The separate file save regression passed across 22 dialogs and 293 checks, including bitrate changes and simulated screen switching. Android code was unchanged. All 10 entries from an unsigned source rebuild matched the retained signed APK. We did not retest the daily phone, MuMu power takeover or a real network outage.

### Resume prompt checks in round 12

The PC resumes directly with existing authorization by default. When per-connection confirmation is enabled, the prompt records the phone request ID at press time. A replacement request, cancellation, closing the prompt, hiding or minimizing the window, or expiry invalidates the held press. A new request needs a separate approval or refusal. Repeated notifications for the same ID preserve the press. Space key repeats cannot select a new request. If the phone request has expired by release time, the PC dismisses the prompt without sending a decision, even if the timer callback is still queued.

An offscreen test loaded the actual main window and controller and recorded commands using simulated ADB. It tested Allow and Decline with both the mouse and Space. When B replaced A during a press, the old UI answered B in all 4 combinations. Checks of the new UI also covered cancellation and reissue, closing and reopening, changing the ID and returning to the original, hiding and showing the window, dragging out and back in, Space key repeats, both orderings of release and expiry handling, and cancellation of a PC-initiated request. A separate comparison ran both UIs with the same controller and 1.8-second idle polls. The simulated phone changed IDs between polls. Across 2 runs of the new UI, all 8 presses lasted about 312–380 ms. Releasing the old press sent no decision. A fresh press and release sent exactly 1 matching command for B in each case. The simulated endpoint returned busy. No phone control session started.

The Windows offscreen suite had 92 passes, 0 failures and 4 skips, with the same exclusions as in round 11. Android code and the signed APK were unchanged. All 10 entries of an independent unsigned rebuild again matched byte for byte. This round did not repeat physical device or player tests. The replay variability and limits of the device checks above still apply.

### Approval expiry and accessibility in round 13

If the single-shot timer fires before the approval deadline, the PC checks again after the remaining time, waiting at least 1 ms. The follow-up checks both the request ID and the original deadline. Cancellation or replacement invalidates the old check. A new request still gets 30 seconds. Direct resumption by default, the 3-second status query limit and the 5-second active session safeguard are unchanged.

The controller polled every 1.8 seconds. Simulated ADB printed a valid status and exited with error code 1. With the full 30-second deadline, the test delivered an early timer event at about 29 seconds. The old version still held the request after 34.36 seconds and 18 failed queries. The fixed controller cleared the request at 30000.618 ms with the early event and 30000.156 ms with normal timing. With a 500 ms timer and a deadline set to 520 ms, the fixed controller cleared it at 521.269 ms. With 140 microseconds left when triggering the early event, the old version remained occupied in 20 cases at the 36 ms check. All 20 fixed cases retained the request when the early callback returned and had cleared it by that check. In another 20 cases the old callback did not affect a replacement request. These injected events test recovery and cannot establish how often the timer fires early in use.

The offscreen main window used Qt 6.8.3 Basic with platform accessibility enabled in the test process. Calling `pressAction()` through `QAccessibleActionInterface` in the old UI emitted only a click. Allow, Decline and Cancel all failed. The new UI handles accessibility activation immediately and separately, checking the current ID, deadline, dialog, window and button state. Ordinary clicks still require the ID captured at press time. Qt listed `Press` twice in the action list. Each invocation was handled only once.

All 9 input cases passed with both the source UI and the compiled resources from the candidate build. Tests covered Allow and Decline with a mouse, Space and simulated touch, plus accessible Allow, Decline and Cancel. After a request changed during a physical press, accessibility could answer the new request. Releasing the old press did not answer a subsequent request. Further checks covered disabled and hidden controls, minimization, closing, expiry and repeated invocation. The simulated endpoint returned busy on a decision. No phone, physical touchscreen or screen reader was used.

The Windows offscreen suite had 97 passes, 0 failures and 4 skips (native child windows and 3 device checks). A focused run on approvals, wireless recovery and files passed all 26 checks including setup and cleanup. The existing 1200 ms limit on prompt cleanup was unchanged. Android code did not change. All 10 entries in an independent rebuild matched the retained signed APK. The reported replay variability and limits on physical device and peripheral checks still apply.

### Local retest

The retest used the same phone and settings with the other components from 0.18.1. During the first trial, the phone reported the internal panel off and a virtual display on. The compact query omitted the virtual display boundary and fell back to the full query. In one second of Windows desktop composition the player submitted 56 frames and Windows displayed 24. After the boundary fix, the user reported smooth playback of the same Hongguo video. No session confirmation timeout recurred during observation.

The following PresentMon samples come from the same connection after that fix. Each excludes the first second and the partial final second. Frames are grouped by submission time. Only frames with a display timestamp count as displayed. The first two samples used hardware independent flip. The third includes partial occlusion and window changes. Scene and window conditions varied across the samples.

| Sample | Full seconds | Submitted / displayed | Displayed FPS range | Display interval P95 / maximum (ms) |
| --- | ---: | ---: | ---: | ---: |
| 1 | 27 | 1561 / 1561 | 55–60 | 28.92 / 89.47 |
| 2 | 23 | 1352 / 1352 | 54–61 | 29.91 / 109.15 |
| 3 | 46 | 2713 / 2707 | 55–61 | 25.91 / 105.60 |

In the first two samples the phone compositor period was 16.67 ms and video decoded at about 60 FPS. Long encoder intervals no longer recurred at roughly 450 ms. The longest display gap in the second sample coincided with a roughly 109 ms phone encoder gap. Some other stalls appeared only downstream. Occasional long intervals remain. These checks cannot guarantee smooth playback in every window state, rule out longer-term timeouts or establish 120 FPS for this video.

## Historical 0.15.0 validation

The desktop entry now selects ClearPhoneNative. For a single stable-player run, exit via the tray and set `CLEARPHONE_DIRECT_CORE=stable` as described in the [README](../README.en.md). Both use scrcpy Server 5.1. H.264 and fixed bitrate are the defaults. Select HEVC or adaptive bitrate in Direct control. Neither setting changes the LAN protocol.

## Local replay

[Measurements](direct-core-0.15.csv) compare the bundled scrcpy player (previous desktop default) and the new native path. Two runs per player used the same synthetic 1080×2400 H.264 fixture at 120 FPS in a 360×800 viewport, without audio. The table averages the two software-decoding runs. PresentMon counts submissions and non-dropped presentations separately. Only the player counts newly rendered frames for the title bar. A redraw after resizing does not increment it.

| Metric | scrcpy | Native |
|---|---:|---:|
| Dynamic submissions / displayed in 3 seconds | 360 / 360 | 360 / 360 |
| Dynamic P95 interval between displayed frames, ms | 9.08 | 9.04 |
| P95 with 5 ms delay every third packet, ms | 14.13 | 13.38 |
| Dynamic CPU, % of one logical core | 39.84 | 39.84 |
| Hidden CPU, % of one logical core | 40.62 | 2.34 |
| Hidden submissions in one second | 120 | 0 |
| First-frame RGB mean absolute error, 0–255 | 1.040 | 0.709 |
| Local mouse down to control packet, ms | 0.100 | 0.232 |

The reference is a full-size FFmpeg BT.709 decode averaged over 3×3 pixels with Pillow. It measures downscaling on one frame. It cannot establish lossless reproduction or subjective text quality. The short samples do not establish lasting power savings. These measurements preceded the final pointer packing and client-size cache changes. Local click latency was higher. Coalescing targets buffered moves under load. No end-to-end input speedup is established.

The repository file `docs/direct-input-0.15.csv` records a separate retest of the extracted release candidate, identified by ZIP SHA-256. Run `py desktop/tests/replay.py --package <directory> --bench --mode disabled` to reproduce it. Each value is the median of 12 local mouse-down messages to loopback control packets. Compare the mean of two medians per player, in stable/native/native/stable order. This excludes phone processing and visual response.

The controller tests refresh or cancel discovery during a dual-alias lookup, stop while releasing the wake lock for bitrate or codec changes, and simulate a disconnect before the first frame. Automatic wireless attempts share the original device identity and five backoff intervals. A lock or manual stop cancels pending retries.

For replication use the environment and commands below, plus `py desktop/tests/replay.py --fps`, `--hevc --audio`, and `--bench --mode disabled --jitter` in separate runs. Use `py desktop/tests/summarize_replay.py --jitter` for the delayed runs. HEVC smoke uses intra frames without reordering. Synthetic ADB covers delayed discovery, duplicate aliases, lock, different identities, rate switching and retry failures. An authorized OnePlus reported 1440×3168, 120 Hz and an 8,333,333 ns compositor period. The existing session was left running. New live USB and Wi-Fi sessions, audible routing, physical lock handover and real network recovery remain unverified.

---

## Historical measurements and implementation · 0.14.0

The remainder describes the previous test player and its original defaults. For current behavior see the [README](../README.en.md).

## Results on this PC

Both dynamic runs displayed approximately 120 FPS with all 360 submissions displayed each time. Across four first-frame screenshot pairs, mean absolute RGB channel error was about 0.00014 and the maximum was 1 on the 0–255 scale. Motion sequences were not compared frame by frame. These are arithmetic means across two dynamic runs per group. The CSV retains the individual measurements.

| Player | CPU % of one core | 3D % | Copy % | Video decode % | MiB | Present to display ms | Local control ms |
|---|---:|---:|---:|---:|---:|---:|---:|
| Stable hardware | 9.37 | 0.902 | 0.023 | 6.732 | 106.00 | 0.754 | 0.096 |
| Native hardware | 4.69 | 0.782 | 0.023 | 6.460 | 105.98 | 0.772 | 0.210 |
| Stable software | 38.28 | 1.988 | 0.054 | 0 | 19.09 | 0.411 | 0.166 |
| Native software | 33.85 | 2.063 | 0.049 | 0 | 19.09 | 0.440 | 0.437 |

Native software decoding had higher 3D usage and local control times. During scaled hardware playback the stable player displayed 238 frames per run and the native player displayed 237. Neither submitted during static intervals. While hidden, native submissions fell from 120 per second to zero, but hardware decode engine readings rose from 6.42–7.03% on stable to 9.64–13.03%. Engine readings depend on clocks and system load. They do not establish overall power use. Two short runs cannot show sustained gains. After measurement, the first-frame notification was gated on a successful Present and startup and restoration were retested.

After adjusting first-frame notification, [a second independent series](direct-core-package.csv) used the extracted players. Short CPU readings vary substantially between runs. Consider both datasets. Both series used audio off. A subsequent audio-only fix distinguishes isolated audio EOF from simultaneous channel disconnection. The latter prioritizes transport loss so the session can be resumed. Separate regression checks cover both orderings on the final package.

In the second series, dynamic software 3D readings were 1.966% and 1.990% for native versus 2.082% and 1.993% for stable, while mean native CPU use was higher. The direction of the differences changed between series. In a separate offline FFmpeg check, hardware and software output converted to yuv420p yielded matching framemd5 values for all 120 frames. That check reads GPU frames back only for testing and does not establish frame-by-frame display equivalence.

## Implementation and failure handling

During reconnection, if the native player fails and the stable player cannot launch, exits abnormally before the first frame or times out, ClearPhone retains the original device identity and session options and re-enables Resume. Retrying checks the identity on the same transport and rejects a different phone. Controller tests with simulated ADB and a simulated stable player cover USB and wireless recovery, identity mismatch, another retry and successful fallback.

- Checked DesktopConnection, Streamer, Options, control_msg and decoder code in [scrcpy v5.1](https://github.com/Genymobile/scrcpy/tree/v5.1), commit 3d624f8. Bundled Server SHA-256 is `7adb82c9634e015df3b34d7eef44a2a0fde4cd2a5d302a886e438e47f15c1739`.
- The helper uses the existing private ADB service, selected serial and a random scid. It opens video, optional audio and control in order. It reads the dummy byte on the first channel, disables device name metadata and retains the four-byte codec ID and 12-byte big-endian session or packet headers. H.264 configuration precedes the next frame. The default 8 Mbps server rate, size and FPS options are retained. Automatic downsizing on encoder error is disabled.
- The video thread processes bursts of up to four records at a time, preserving inter-frame dependencies and retaining the newest output. D3D11VA and rendering share one device. The visible NV12 region is copied to a reusable GPU texture without CPU readback. Software frames use three reusable staging planes copied to shader textures. The two-buffer flip-discard chain limits frame latency to one and follows SDL's interval-zero presentation with tearing allowed where supported. Hidden windows keep decoding without presenting. Restoration can display the latest hidden frame. Unchanged frames at unchanged dimensions do not trigger another submission.
- Hardware initialization or format failure permits software decode. A failed keyframe can be retried with a software decoder. Unrecoverable decode or rendering errors trigger a device check and one attempt with the stable player. Disconnection uses the existing standby flow. Both video backends use a separate scrcpy audio process. Windows playback is checked against its PID. A failed live switch to PC leaves playback on the phone and displays an error. Initial PC audio failure or loss of confirmed forwarding stops the session. DirectKeyboard continues handling keyboard and Chinese IME input. The new player sends single-pointer, wheel and panel power commands.
- The native player targets 8-bit 4:2:0 H.264, single-pointer mouse control and stereo Opus. Other codecs, virtual two-finger gestures and the full scrcpy shortcut set are outside this implementation. Calls without a Qt host continue using the stable player.

## Reproduction

Windows 10.0.26300, Ryzen 7 9800X3D, RTX 5070 Ti, driver 32.0.16.1742, 319 Hz reported by Windows. Configure Qt 6.8.3, FFmpeg and MSVC x64 Release per README. Install Python 3 and Pillow and place the signed PresentMon 2.6.1 x64 console binary at `desktop/build/PresentMon.exe`. Keep Qt and FFmpeg bin directories on the test PATH. Leave device-test variables unset. Replay briefly displays synthetic bars and captures the client area. Keep it unobstructed. Replay uses only SyntheticAdb and loopback connections.

```powershell
cmake --build desktop/build --config Release --parallel 8
ctest --test-dir desktop/build -C Release --output-on-failure
py desktop/tests/replay.py
py desktop/tests/replay.py --audio
py desktop/tests/replay.py --bench
py desktop/tests/summarize_replay.py | Set-Content -Encoding ascii desktop/build/results.csv
```

After packaging, `desktop/tests/verify-package.ps1` checks the archive, AMD64 binaries and isolated startup, then returns the extraction path. Replay accepts `--package <extracted-directory>`. The test helper and FFmpeg used to generate a landscape frame still come from the worktree. The existing fixture is `desktop/tests/test.h264`, SHA-256 `6994cdf485a6870c310cbd35fd46f17236192ed6df9fb97166c987a04d36cb28`. Both players receive the same synthetic 1080×2400 stream at 120 FPS. First-frame screen RGB is compared separately. Identical bitstreams cannot establish equivalent scaling, color or motion quality.

## Measurement scope

Before editing f450895, the existing stub, feed and bench ran the same fixture in standalone windows 800 pixels high with three-second counter deltas. Hardware and software used 7.29% and 46.88% of one CPU core, 0.495% and 6.711% 3D, 0.028% and 0.311% Copy, and 6.542% and 0% Video Decode. In separate eight-second PresentMon traces, samples with display times averaged 0.238 and 0.182 ms inside Present. Hardware video busy time averaged 0.572 ms. Occlusion left incomplete display records, so these are preliminary measurements. Copy counters omit work performed on the 3D engine. Process CPU includes work beyond software decoding.

[Final per-run data](direct-core.csv) uses matching embedded windows for both real players. Within each group, hardware auto then software disabled, order was stable, native, native, stable. After one second of warm-up, the sequence was dynamic 360×800 for three seconds, static with no packets for one, scaled 270×600 for two, hidden for one and restored for two. Only the player process was measured with audio off. Inputs were 360, 0, 240, 120 and 240 frames respectively. In-flight frames and resize submissions can cross boundaries.

- CPU measures elapsed process kernel plus user time as a percentage of one logical core. 3D, Copy and VideoDecode are PDH engine percentages. MiB is dedicated GPU memory at phase end. CPU timing granularity, frequency changes and desktop composition affect short samples.
- PresentMon events are grouped by QPC. Submitted counts calls, displayed counts events without a Dropped flag and dropped counts discards after submission. Compare against input counts for missing submissions. Display FPS uses the phase duration. P95 intervals in milliseconds exclude each phase's first interval. Hidden composition events do not imply visible frames. Local latency is the median of 12 window button-down messages to loopback control packets, excluding device processing and visual response. Mean time to display starts at Present.
- Separate native checks cover fragmentation, oversized packets, pointer and wheel coordinates, panel power messages, landscape change while hidden, restoration without another frame, silent Opus and audio loss. Physical USB and wireless sessions, sustained A/V sync, actual phone sound routing, Chinese IME, screen handover, reconnection, complete failure recovery, end-to-end interaction latency, other drivers and long-run power still require designated device tests. The criteria for changing the default remain unmet.
