# Windows x64 direct player validation · 0.14.0

**scrcpy 5.1 remains the default.** Select the separate ClearPhoneNative test player for one launch with `CLEARPHONE_DIRECT_CORE=native`. Exit fully from the tray before switching. The variable is never stored in device records. Both players ship together. Use one session per device. LAN mirroring, Android software and pairing protocols are unchanged.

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
- Hardware initialization or format failure permits software decode. A failed keyframe can be retried with a software decoder. Unrecoverable decode or rendering errors trigger a device check and one attempt with the stable player. Disconnection uses the existing standby flow. PC sound uses server output, Opus and Qt audio with a Windows playback check against the player PID. Audio failure stops the session. DirectKeyboard continues handling keyboard and Chinese IME input. The new player sends single-pointer, wheel and panel power commands.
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
