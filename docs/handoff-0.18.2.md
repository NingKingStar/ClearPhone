# 换设备继续开发 ClearPhone 0.18.2

[English](handoff-0.18.2.en.md) · [GitHub 下载](https://github.com/NingKingStar/ClearPhone/releases/tag/v0.18.2) · [现场记录](pc-acceptance-0.18.2.md)

这是跨设备开发阶段版。Windows 0.18.2 x64 和 Android 0.14.1（20）可用于继续测试，现场验收尚未完成。实际程序沿用已复核的 `a2aa1f7` 构建。后续提交补充了记录、交接说明和打包检查。Windows ZIP 随说明更新，下载校验以本次发布的 `SHA256SUMS.txt` 为准。现场记录中的旧 ZIP 哈希仅用于追溯测试。

## 在另一台电脑开始

1. 从同一版本下载所需附件和校验清单。使用 `Get-FileHash -Algorithm SHA256 文件路径` 逐项比对。
2. 仅运行时，完整解压 Windows ZIP，在手机上安装签名 APK。不要删除原应用数据。新电脑需要单独配对，旧设备的授权和密钥不会迁移。
3. 继续开发时，建议克隆仓库并以 `v0.18.2` 为起点。离线时可从 `ClearPhone-History-0.18.2.bundle` 恢复开发分支和提交历史。以下两种方式任选其一。`--config core.autocrlf=input` 仅作用于新仓库，保留 Git 原文中的 LF 换行。

```powershell
git clone --config core.autocrlf=input -b v0.18.2 https://github.com/NingKingStar/ClearPhone.git ClearPhone
git -C ClearPhone switch -c continue-0.18.2
```

```powershell
git clone --config core.autocrlf=input -b kettu/clearphone-android-windows .\ClearPhone-History-0.18.2.bundle ClearPhone
git -C ClearPhone remote set-url origin https://github.com/NingKingStar/ClearPhone.git
```

## 已下载开发 ZIP 时修复脚本换行

已发布的 `ClearPhone-Development-0.18.2.zip` 中，5 个 `.sh` 脚本和 `android/gradlew` 使用 CRLF。部分 Shell 会在 `set -eu` 处报 `Illegal option`。仅运行 Windows 便携包或 APK 无需处理。

若已按上面的命令从 Git 或 bundle 克隆，保留克隆出的脚本即可。若直接使用解压的源码，在源码根目录用 Git Bash 或 Linux 上的 GNU sed 执行以下命令。第一条仅将这些脚本的 CRLF 转为 LF，第二条运行无需手机的刷新率策略测试。退出码为 0 表示通过。

```bash
sed -i 's/\r$//' android/build-android.sh android/checks/*.sh android/gradlew desktop/res/prepare-refresh.sh desktop/tests/refresh-policy.sh
sh desktop/tests/refresh-policy.sh
```

后续开发提交通过 `.gitattributes` 固定这些脚本的 LF 换行。已有的 `v0.18.2` 标签和附件保持原样。

## 构建文件

`ClearPhone-Development-0.18.2.zip` 含该版本全部受版本控制的文件、匹配的 FFmpeg 头文件、四个 MSVC 导入库和许可证。使用 Git 时，只从开发包复制 `desktop/third_party/ffmpeg` 到源码相同位置。再从 Windows 运行包复制完整 `scrcpy` 目录到源码根目录，并将运行包根目录下的 `avcodec-63.dll`、`avutil-61.dll`、`swresample-7.dll`、`swscale-10.dll` 放入 `desktop/third_party/ffmpeg/bin`。

按仓库根目录和 `android` 目录的 README 准备 Qt、MSVC、CMake、JDK 和 Android SDK。首次构建可能需要下载依赖。Android 签名私钥、个人配置、临时设备文件和原始测试日志未随包提供。自行编译的调试包无法直接覆盖正式签名应用。

## 从哪里接着测

先看[待验项和逐段数据](pc-acceptance-0.18.2.md)及[电脑直控说明](pc-control.md)。PJZ110 已完成签名升级、独立被控模块短时听音和手机息屏断连。下一项是原手机投屏锁屏期间中断控制连接，解锁后检查是否恢复共享。另需用完整 Windows 程序联调。保留音频欠载、高刷和 MuMu 电源接管等限制。离线局域网与整网中断已暂缓。
