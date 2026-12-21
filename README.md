# ClearPhone 轻投屏

[下载 Windows x64 便携包](https://github.com/NingKingStar/ClearPhone/releases/download/v0.13.0/ClearPhone-Windows-x64-0.13.0.zip) · [English](README.en.md) · [全部版本](https://github.com/NingKingStar/ClearPhone/releases) · [下载 Android 0.12.1 预览 APK](https://github.com/NingKingStar/ClearPhone/releases/download/v0.12.1-preview/ClearPhone-Android-0.12.1-preview.apk)

在 Windows 上查看并操作自己的 Android 手机。ClearPhone 0.13.0 使用 **Qt 6.8 Quick 与 C++20** 重写桌面端，不再依赖 Node.js、Edge、Chrome 或 .NET/C#。Android 0.12.1 的现有 APK、协议和安装方式保持不变，可以继续配合这个 Qt 桌面端使用。

桌面端保留了两条主要使用路径：

- **手机直控**：通过同网无线或 USB 调试连接，使用随包附带的 scrcpy 与 adb。支持设备记忆、自动连接、画质和帧率、声音、锁屏恢复、画面控制、托盘与隐藏快捷键。
- **局域网投屏**：不要求开启 ADB。支持附近发现、二维码或配对码、粘贴手机 CP02 配对码、可信设备、触控、同步声音、锁屏恢复和 90 秒断线重连。

## 快速开始

1. 完整解压 Windows x64 便携包，再运行 `ClearPhone.exe`。必须保留同目录的 Qt 与 FFmpeg DLL、`platforms`、`qml` 等 Qt 运行目录，以及 `scrcpy` 文件夹。GitHub 自动生成的源码压缩包不含运行环境。
2. 选择一种连接方式。直控需要 Android 12 或更高版本并开启开发者选项；局域网投屏可以使用 Android 10 或更高版本上的 ClearPhone 应用。
3. 首次只授权给自己信任的电脑。不要公开配对码、二维码、调试端口或本地数据目录。

## 手机直控

在电脑选择「手机直控」，按需刷新设备，设置画质与帧率上限、声音播放，然后开始直控。

| 方式 | 首次连接步骤 |
| --- | --- |
| 同网无线 | 手机和电脑接入同一个可信网络。手机开启「无线调试」，选择「使用配对码配对」，在电脑展开「首次配对或手动连接」，填写手机显示的配对 IP:端口和六位码。配对端口与连接端口可能不同；若设备没有自动出现，再填写无线调试主页面顶部的 IP:端口。 |
| USB 备用 | 手机开启 USB 调试，连接数据线，在已解锁的手机上核对并同意这台电脑的调试授权。 |

### 我的设备

首次直控时可勾选「记住此设备」和「启动时自动连接」。自动连接只会选择最后标记自动连接的设备，并核对已授权的 ADB 身份以及保存的连接方式、画质、帧率和声音设置。主动「结束直控」后，本次启动不再自动重连。点击「忘记」只删除 ClearPhone 的本地偏好，不会撤销 Android 的调试授权。

### 声音、锁屏和窗口

直控声音默认由手机播放，也可以在开始前改为电脑播放。局域网投屏需在手机共享页允许媒体声音并同意 Android 录音权限，再在电脑连接与设置中选择电脑播放；它只处理允许共享的媒体和游戏播放声音，不使用麦克风。旧版手机端只支持手机播放。

锁屏或共享授权失效时，画面和输入会暂停。直控会在调试授权仍有效、设备身份一致且手机重新在线后恢复；主动结束连接、撤销授权或更换设备时不会自动恢复。手动隐藏窗口后，可使用界面显示的全局隐藏快捷键或托盘图标恢复。

顶部自绘标题栏提供最小化、隐藏到托盘和退出；投屏底栏提供最近任务、桌面、返回以及连接设置。窗口会根据当前屏幕限制初始尺寸，直控窗口可以缩放。

## 局域网投屏

### 附近连接

1. 电脑打开「局域网投屏 → 附近连接」。只有一块可用的专用 IPv4 网卡时会自动等待；有多块网卡时，选择与手机同网的网卡，再点「开启附近连接」。
2. 手机打开 ClearPhone，在同一 Wi-Fi 子网内选择这台电脑。
3. 核对两端显示的确认标识，确认设备可信后在电脑点「允许连接」，再同意 Android 的屏幕共享请求。

发现使用电脑本地 UDP 47731 和所选网卡上的临时 TLS 端口。发现报文不携带授权令牌；只有电脑批准后，才通过固定证书的 TLS 通道发送一次性会话令牌。等待窗口有效期为两分钟，每次审批最多等待 30 秒。企业 Wi-Fi、访客隔离、VPN 或防火墙可能阻止发现，此时改用下方配对方式。请只在可信网络中使用，不要关闭防火墙，也不要把这些端口转发到公网。

首次批准时可勾选「记住手机」。电脑保存手机公钥指纹，手机使用 Android Keystore 为新连接的标识签名；只有电脑正在等待附近连接时才会自动允许已记住且签名有效的手机。可在「我的设备」中忘记手机。系统屏幕共享授权始终由 Android 管理。

### 二维码、配对码和 CP02

也可以让桌面端生成二维码和电脑配对码，由手机扫码或手动输入；或者从手机复制完整 CP02 配对码，粘贴到「局域网投屏 → 粘贴配对码」后在手机上确认共享。旧版 Android 客户端仍可使用二维码或配对码路径，首次无线 ADB 配对仍须遵守 Android 自身的授权流程。

局域网查看无需无障碍服务。需要触控时，要在手机开启 ClearPhone 的无障碍服务及应用内控制开关。共享授权有效且控制连接仍在时，解锁后会自动恢复画面；如果 Android 在锁屏时撤销媒体投影授权，则必须先在手机上重新确认共享。附近、二维码或电脑配对码会话在双方都检测到锁屏或等待共享授权时，会为断开的控制连接重试最多 90 秒；主动断开、超时或地址变化后需要重新配对。粘贴 CP02 码只延长锁屏心跳等待，控制连接断开后仍需重新配对。

## 源码与开发

### 环境

- Windows 10/11 x64
- Visual Studio 2022（MSVC x64）
- CMake 3.24 或更高版本
- Qt 6.8.3，安装 `msvc2022_64`、Qt Quick、Quick Controls 2、Multimedia 和 Test 组件
- FFmpeg 开发文件：LGPLv3 动态库构建，放入 `desktop/third_party/ffmpeg`

FFmpeg 目录需要包含 `bin`、`include`、`lib` 和 `LICENSE.txt`。可使用 BtbN 的 `ffmpeg-master-latest-win64-lgpl-shared.zip`；不要替换成功能或再分发条件不同的构建。

### 配置、构建和测试

以下命令假定 Qt 安装在默认目录；其他位置请修改 `CMAKE_PREFIX_PATH`。

```powershell
cmake -S desktop -B desktop/build -G "Visual Studio 17 2022" -A x64 `
  -DCMAKE_PREFIX_PATH=C:\Qt\6.8.3\msvc2022_64
cmake --build desktop/build --config Release --parallel 8

$env:PATH = "C:\Qt\6.8.3\msvc2022_64\bin;$PWD\desktop\third_party\ffmpeg\bin;$env:PATH"
$env:QT_QPA_PLATFORM = "offscreen"
& .\desktop\build\Release\ClearPhoneTests.exe
```

QtTest 覆盖配对码和二进制包解析、设备存储、证书与 RSA/P-256 身份、TLS 回环、反向与手机发起的投屏和控制、附近审批、H.264 解码以及媒体流程。当前仓库在具有 OpenH264 编码器的开发机上通过了 12 项（含 QtTest 初始化和清理）；缺少该编码器时，两个需要编码的流程测试会明确跳过。

### 生成便携包

```powershell
powershell -ExecutionPolicy Bypass -File .\desktop\package-windows.ps1
```

脚本会构建 Release 程序，调用 `windeployqt` 收集 Qt 运行库和 QML 插件，复制四个 FFmpeg DLL、scrcpy、文档和许可，先对暂存目录执行离屏启动检查，再生成：

```text
dist\ClearPhone-Windows-x64-0.13.0.zip
dist\SHA256SUMS.txt
```

可用 `-QtDir` 指定 Qt 安装目录，`-SkipBuild` 复用已经构建的 Release 程序。正式发布前还应在没有 Qt/FFmpeg 开发环境路径的 Windows 机器上完整解压并验证真实窗口、设备和网络流程。

### 验证范围

当前自动化已覆盖协议、身份认证、TLS、两个投屏方向、附近审批、视频解码和主要媒体流程；真实 Windows GUI 已验证启动布局、网卡枚举、页面切换、二维码与倒计时、滚动设置、等待状态和返回流程。独立便携包也会用干净环境做启动冒烟测试。

验证环境没有实体 Android 手机，因此未声称所有厂商系统上的无线调试、后台保活、无障碍、音频采集或 MediaProjection 行为都已真机通过。厂商启用这些系统能力的方式不同，发布前仍应使用目标手机逐项验证。

## 目录结构

- `desktop/src/`：Qt/C++ 桌面核心、协议、TLS、设备存储、控制、视频与窗口逻辑。
- `desktop/qml/`：Qt Quick 界面、连接页、投屏控制栏和自定义控件。
- `desktop/tests/`：QtTest 自动测试。
- `desktop/third_party/`：qrcodegen 源码及本地放置的 FFmpeg 开发文件。
- `desktop/licenses/`：桌面端随包第三方许可文本。
- `android/`：未改变业务和协议的 Android 0.12.1 源码、测试与构建脚本。
- `scrcpy/`：直控使用的 scrcpy 5.1、adb 和运行文件。
- `docs/history/`：早期连接和无线方案设计记录，不代表当前 Qt 实现。
- `dist/`：本地生成的便携包与校验文件，不纳入 Git。

## 许可与第三方组件

ClearPhone 自有源码采用 [MIT 许可](LICENSE)。第三方组件分别遵循其许可，便携包内提供对应文本：

- **Qt 6.8.3**：LGPLv3，动态链接。Qt 以可替换的动态库部署；源码发布在 [Qt 官方归档](https://download.qt.io/official_releases/qt/6.8/6.8.3/submodules/)，许可文本为 `desktop/licenses/Qt-LGPL-3.0.txt`。用户可以用兼容构建替换包内 Qt DLL，重新运行即可生效。
- **FFmpeg**：当前构建为 LGPLv3 动态库，版本行 `N-130365-g34cdb7c1ee-20261220`。可从 [FFmpeg 官方下载页](https://ffmpeg.org/download.html) 获取对应源码；许可文本为 `desktop/third_party/ffmpeg/LICENSE.txt`。四个 FFmpeg DLL 可单独替换。
- **qrcodegen**：Project Nayuki 的 MIT 许可二维码实现，见 `desktop/third_party/qrcodegen/LICENSE.txt`。
- **scrcpy 5.1**：独立程序及运行文件，见 `scrcpy/LICENSE.txt`。

Android 预览 APK 继续使用独立的 `net.clearphone.mirror.link121` 包名和原测试签名。若要覆盖更新原 0.10 APK，发布者仍须使用原包名和原签名私钥。
