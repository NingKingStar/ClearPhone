# Continue ClearPhone 0.18.2 on another device

[中文](handoff-0.18.2.md) · [GitHub downloads](https://github.com/NingKingStar/ClearPhone/releases/tag/v0.18.2) · [Field notes](pc-acceptance-0.18.2.en.md)

This development snapshot provides Windows 0.18.2 x64 and Android 0.14.1 (20) for continued testing. Field acceptance remains incomplete. The executables and APK come from the reviewed `a2aa1f7` build. Later commits added results, handoff instructions and packaging checks. The Windows ZIP includes updated documentation. Use this release's `SHA256SUMS.txt` for downloads. The earlier ZIP hash in the field notes identifies the original test archive.

## Start on another PC

1. Download the required assets and checksum list from the same release. Check each file with `Get-FileHash -Algorithm SHA256 path-to-file`.
2. To run the apps, extract the entire Windows ZIP and install the signed APK on the phone. Keep existing app data. Pair a new PC separately. Grants and device keys do not migrate.
3. To develop, clone the repository starting at `v0.18.2`. For offline use, transfer `ClearPhone-History-0.18.2.bundle` to restore this development branch and its reachable history. Choose one of these two methods.

```powershell
git clone -b v0.18.2 https://github.com/NingKingStar/ClearPhone.git ClearPhone
git -C ClearPhone switch -c continue-0.18.2
```

```powershell
git clone -b kettu/clearphone-android-windows .\ClearPhone-History-0.18.2.bundle ClearPhone
git -C ClearPhone remote set-url origin https://github.com/NingKingStar/ClearPhone.git
```

## Build files

`ClearPhone-Development-0.18.2.zip` includes all tracked files, matching FFmpeg headers, four MSVC import libraries and the license. Extract it directly if history is unnecessary. With a Git checkout, copy only `desktop/third_party/ffmpeg` from the development archive to the same location in the source tree. Then copy the complete `scrcpy` directory from the Windows runtime ZIP to the source root. Place `avcodec-63.dll`, `avutil-61.dll`, `swresample-7.dll` and `swscale-10.dll` from the runtime ZIP root in `desktop/third_party/ffmpeg/bin`.

Follow the repository and Android READMEs to install Qt, MSVC, CMake, the JDK and Android SDK. Initial builds may download dependencies. Android signing keys, personal settings, temporary device files and raw test logs are excluded. A locally built debug APK cannot update the production-signed app in place.

## Resume testing

Start with the [remaining checks and measurements](pc-acceptance-0.18.2.en.md) and [PC control guide](pc-control.en.md). The PJZ110 completed an in-place signed upgrade, a short listening test with the isolated host module and disconnection on phone screen-off. Next, interrupt the original phone mirroring control connection while locked and check recovery after unlock. Integration with the complete Windows application also remains open. Audio underruns, high-refresh limitations and MuMu power takeover issues remain on record. Offline LAN and whole-network outage tests are deferred.
