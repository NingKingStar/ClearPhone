# ClearPhone 轻投屏

[下载 Windows x64 便携包](https://github.com/NingKingStar/ClearPhone/releases/download/v0.13.7/ClearPhone-Windows-x64-0.13.7.zip) · [English](README.en.md) · [全部版本](https://github.com/NingKingStar/ClearPhone/releases) · [下载 Android 0.12.1 预览 APK](https://github.com/NingKingStar/ClearPhone/releases/download/v0.12.1-preview/ClearPhone-Android-0.12.1-preview.apk)

在 Windows 上查看并操作自己的 Android 手机。ClearPhone 0.13.7 使用 **Qt 6.8 Quick 与 C++20** 重写桌面端，不再依赖 Node.js、Edge、Chrome 或 .NET/C#。直控成功后任务栏只保留投屏窗口，结束直控后自动返回原设置页。本次发布 Windows 便携包和 Android 0.12.4 源码。由于本地 APK 的签名与已发布的 0.12.1 不同，本次不分发新 APK。已安装的安卓端可继续使用。Android 0.12.4 采用「浅铂金 · Liquid Platinum」双端改版界面，继续兼容原有局域网配对与投屏协议，并在没有硬件 H.264 编码器时改用同画质的软件编码。

桌面端保留了两条主要使用路径：

- **手机直控**：通过同网无线或 USB 调试连接，使用随包附带的 scrcpy 与 adb。支持设备记忆、自动连接、画质和帧率、声音、默认单端或双端亮屏、手动恢复连接、画面控制、托盘与隐藏投屏快捷键。
- **局域网投屏**：不要求开启 ADB。支持附近发现、二维码或配对码、粘贴手机 CP02 配对码、可信设备、触控、同步声音、锁屏恢复和 90 秒断线重连。

电脑端和 Android 端统一采用「浅铂金 · Liquid Platinum」视觉与交互：银雾灰设备陈列台、白色发丝线参数面板和阳极氧化黑曜石主按钮；视频观看器与扫码取景使用低反光暗色舞台。模拟按键紧贴手机画面正下方并与其左右等宽对齐，不留间隙、不遮挡画面。Android 首页将附近电脑、触控与无障碍权限、备用连接入口分层呈现，画质、帧率、声音和诊断集中在底部弹层。底栏高度为 34 个逻辑像素，仅显示图标，悬停可查看按键名称。

## 快速开始

1. 完整解压 Windows x64 便携包，再运行 `ClearPhone.exe`。必须保留同目录的 Qt 与 FFmpeg DLL、`platforms`、`qml` 等 Qt 运行目录，以及 `scrcpy` 文件夹。GitHub 自动生成的源码压缩包不含运行环境。
2. 选择一种连接方式。直控需要 Android 12 或更高版本并开启开发者选项；局域网投屏可以使用 Android 10 或更高版本上的 ClearPhone 应用。
3. 首次只授权给自己信任的电脑。不要公开配对码、二维码、调试端口或本地数据目录。

## 手机直控

在电脑选择「手机直控」，按需刷新设备，设置画质与帧率上限、声音播放，然后开始直控。

点击直控画面里的手机输入框，即可用电脑键盘打字。用 Windows 输入法选字后，确认的文字会发送到手机。支持退格、回车、方向键和 Ctrl+V。切换到其他窗口、隐藏直控或用手机接管后会停止转发。局域网投屏仍只支持触控与导航。

中文等非 ASCII 文字及 Ctrl+V 会使用手机的粘贴功能，覆盖手机剪贴板。请避免用此方式输入敏感信息。禁止粘贴的应用或输入框可能无法接收这类文字。电脑和手机之间的剪贴板自动同步保持关闭。

| 方式 | 首次连接步骤 |
| --- | --- |
| 同网无线 | 手机和电脑接入同一个可信网络。手机开启「无线调试」，选择「使用配对码配对」，在电脑展开「首次配对或手动连接」，填写手机显示的配对 IP:端口和六位码。配对端口与连接端口可能不同；若设备没有自动出现，再填写无线调试主页面顶部的 IP:端口。 |
| USB 备用 | 手机开启 USB 调试，连接数据线，在已解锁的手机上核对并同意这台电脑的调试授权。 |

### 我的设备

首次直控时可勾选「记住此设备」和「启动时自动连接」。自动连接只会选择最后标记自动连接的设备，并核对已授权的 ADB 身份以及保存的连接方式、画质、帧率和声音设置。主动「结束直控」后，本次启动不再自动重连。点击「忘记」只删除 ClearPhone 的本地偏好，不会撤销 Android 的调试授权。

### 声音、锁屏和窗口

直控声音默认由手机播放，也可以在开始前改为电脑播放。局域网投屏需在手机共享页允许媒体声音并同意 Android 录音权限，再在电脑连接与设置中选择电脑播放；它只处理允许共享的媒体和游戏播放声音，不使用麦克风。旧版手机端只支持手机播放。

直控默认只使用一端：在电脑上直控时仅关闭手机显示面板，不让设备休眠，也不触发锁屏。按一下手机电源键即可接管。电脑窗口保持原位，画面和导航栏由「正在使用手机」提示及「切回电脑」按钮替代。点击按钮后，手机再次熄屏，电脑恢复画面和控制。手动隐藏的窗口不会自动弹出，用快捷键或托盘恢复窗口后再点击按钮。程序只使用无锁定的显示电源命令，偶发一次未熄灭时会重试，绝不回退到会锁屏的休眠键。只有在「手机直控」页或「显示与热键」页显式开启「两端同亮 / 两端同时亮屏」，并且在下一次开始直控时，才会让手机和电脑两端同时显示。

手机锁屏或调试连接中断时画面会暂停：单端模式保持原连接，不再自动重连或弹出电脑窗口；双端模式在手机解锁或设备恢复后，需要点击界面上的「恢复连接」才会重新打开画面。

全局隐藏投屏快捷键只控制电脑端的手机画面页：连接前按键不生效，连接后隐藏或恢复画面页且不会断开连接。局域网投屏隐藏主投屏页面；直控模式同时隐藏投屏画面和底部导航，进程保持运行。单端息屏时，快捷键或托盘隐藏不会点亮手机。按手机电源键仍可接管。托盘左键仍用于显示或隐藏整个 ClearPhone 窗口。

直控画面显示后，设置页自动隐藏，任务栏只保留投屏窗口。再次打开桌面快捷方式会唤回投屏。关闭投屏窗口或从托盘选择「结束直控并返回」，即可回到原设置页。局域网投屏可点「断开」返回。

直控和局域网投屏会按当前手机画面的宽高比缩放，标题栏和底部导航栏不计入画面比例。拖动窗口边缘或角落即可等比调整大小。最大化时，完整画面会放大到当前屏幕工作区能容纳的最大尺寸。手机旋转时窗口会跟随调整，回到设置页后解除比例限制。

顶部自绘标题栏提供最小化、隐藏到托盘和退出。直控导航条（多任务、桌面、返回、回到直控）与投屏画面共用一个窗口，随窗口移动和缩放，紧贴画面下边缘。局域网投屏的最近任务、桌面、返回按钮同样位于手机画面下方的布局中，不覆盖投屏内容；触控未就绪时按钮置灰。窗口会根据当前屏幕限制初始尺寸，直控窗口可以缩放。

## 局域网投屏

### 附近连接

1. 电脑打开「局域网投屏 → 附近连接」。只有一块可用的专用 IPv4 网卡时会自动等待；有多块网卡时，选择与手机同网的网卡，再点「开启附近连接」。
2. 手机打开 ClearPhone，在同一 Wi-Fi 子网内选择这台电脑。
3. 核对两端显示的确认标识，确认设备可信后在电脑点「允许连接」，再同意 Android 的屏幕共享请求。

发现使用电脑本地 UDP 47731 和所选网卡上的临时 TLS 端口。发现报文不携带授权令牌；只有电脑批准后，才通过固定证书的 TLS 通道发送一次性会话令牌。等待窗口有效期为两分钟，每次审批最多等待 30 秒。企业 Wi-Fi、访客隔离、VPN 或防火墙可能阻止发现，此时改用下方配对方式。请只在可信网络中使用，不要关闭防火墙，也不要把这些端口转发到公网。

首次批准时可勾选「记住手机」。电脑保存手机公钥指纹，手机使用 Android Keystore 为新连接的标识签名；只有电脑正在等待附近连接时才会自动允许已记住且签名有效的手机。可在「我的设备」中忘记手机。系统屏幕共享授权始终由 Android 管理。

### 二维码、配对码和 CP02

也可以让桌面端生成二维码和电脑配对码，由手机扫码或手动输入；或者从手机复制完整 CP02 配对码，粘贴到「局域网投屏 → 粘贴配对码」后在手机上确认共享。旧版 Android 客户端仍可使用二维码或配对码路径，首次无线 ADB 配对仍须遵守 Android 自身的授权流程。

局域网查看无需无障碍服务。需要触控时，手机上必须同时满足：共享页打开「允许本次电脑单指触控」，并在系统无障碍设置中启用「轻投屏触控（ClearPhone）」。触控由手机端无障碍服务执行（局域网模式不通过 ADB 注入点击）。任一条件未满足时，电脑端画面左上角会显示来自手机的具体原因（例如控制开关未开或无障碍未启用），点击提示可立即重新检测；连接后电脑端也会自动刷新触控状态，在手机上开启后无需重连。

共享授权有效且控制连接仍在时，解锁后会自动恢复画面；如果 Android 在锁屏时撤销媒体投影授权，则必须先在手机上重新确认共享。附近、二维码或电脑配对码会话在双方都检测到锁屏或等待共享授权时，会为断开的控制连接重试最多 90 秒；主动断开、超时或地址变化后需要重新配对。粘贴 CP02 码只延长锁屏心跳等待，控制连接断开后仍需重新配对。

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

QtTest 覆盖配对码和二进制包解析、设备存储、显示偏好、证书与 RSA/P-256 身份、TLS 回环、反向与手机发起的投屏和控制、附近审批、H.264 解码、投屏画面手势与媒体流程。设备测试默认跳过。设置 `CLEARPHONE_EMULATOR_SERIAL` 可运行模拟器测试，局域网测试还需 `CLEARPHONE_LAN_CODE_FILE`。缺少 OpenH264 编码器时，两个需要编码的流程测试会明确跳过。

### 生成便携包

```powershell
powershell -ExecutionPolicy Bypass -File .\desktop\package-windows.ps1
```

脚本会构建 Release 程序，调用 `windeployqt` 收集 Qt 运行库和 QML 插件，复制四个 FFmpeg DLL、scrcpy、文档和许可，先对暂存目录执行离屏启动检查，再生成：

```text
dist\ClearPhone-Windows-x64-0.13.7.zip
dist\SHA256SUMS.txt
```

脚本会把当前 Android 预览 APK 一并复制到 `dist`，并将 Windows 包与 APK 的 SHA-256 同时写入 `dist\SHA256SUMS.txt`；可用 `-AndroidApk` 指定另一份 APK。

可用 `-QtDir` 指定 Qt 安装目录，`-SkipBuild` 复用已经构建的 Release 程序。正式发布前还应在没有 Qt/FFmpeg 开发环境路径的 Windows 机器上完整解压并验证真实窗口、设备和网络流程。

### 验证范围

在 Windows 上运行 `desktop/tests/input-probe/build.ps1`，将生成的 `desktop/build/input-probe/probe.apk` 安装到测试模拟器。设置 `CLEARPHONE_EMULATOR_SERIAL` 和 `CLEARPHONE_INPUT_PROBE=1` 后运行 `ClearPhoneTests.exe directEmulatorPolicy`，检查熄屏、缩放、切换和双端亮屏时的中英文输入、编辑键、触控和滚轮坐标。启用 Windows 中文拼音后可加设 `CLEARPHONE_PINYIN_PROBE=1`，验证键入 nihao 再按空格能提交「你好」。测试会移动鼠标、发送按键、更新模拟器剪贴板并切换亮屏状态，请保持窗口无遮挡且不要切换焦点。测试输入框会将测试内容写入模拟器日志，请勿输入私人信息。

设置 `CLEARPHONE_RECENTS_TEST_SERIAL` 为同一模拟器序列号，并设置 `CLEARPHONE_SETTINGS_SCROLL=1`，运行 `ClearPhoneTests.exe directRecentsOnDevice` 检查设置列表滚动和连续两次多任务操作。

当前自动化已覆盖协议、身份认证、TLS、两个投屏方向、附近审批、视频解码、手势原始事件和主要媒体流程。真实 Windows GUI 已验证启动布局、网卡枚举、页面切换、二维码与倒计时、滚动设置、等待状态和返回流程。Android 模拟器上的局域网测试（`lanEmulatorFlow`，模拟电脑端 TLS 服务 + 真实 APK）验证了完整配对、TLS、视频帧、无障碍开关后触控状态切换、连续手势分段完成真实拖拽并滚动系统设置列表，以及系统 Home 导航。直控模拟器策略测试（`directEmulatorPolicy`）覆盖单端/双端参数、一次电源键接管手机、切回电脑后熄灭手机屏、快捷键隐藏/恢复、锁屏暂停与手动恢复，以及导航条紧贴手机画面下方、与画面等宽对齐且不遮挡画面。

已在部分真机上检查输入事件。真机列表滚动和多任务切换尚未完整验证。无线调试、后台保活、无障碍、音频采集和 MediaProjection 的表现可能因厂商而异。

## 目录结构

- `desktop/src/`：Qt/C++ 桌面核心、协议、TLS、设备存储、控制、视频与窗口逻辑。
- `desktop/qml/`：Qt Quick 界面、连接页、投屏控制栏和自定义控件。
- `desktop/tests/`：QtTest 自动测试。
- `desktop/third_party/`：qrcodegen 源码及本地放置的 FFmpeg 开发文件。
- `desktop/licenses/`：桌面端随包第三方许可文本。
- `android/`：Android 0.12.4 源码、测试与构建脚本；保留原协议并增加软件编码回退。
- `scrcpy/`：直控使用的 scrcpy 5.1、adb 和运行文件。
- `docs/history/`：早期连接和无线方案设计记录，不代表当前 Qt 实现。
- `dist/`：本地生成的便携包与校验文件，不纳入 Git。

## 许可与第三方组件

ClearPhone 自有源码采用 [MIT 许可](LICENSE)。第三方组件分别遵循其许可，便携包内提供对应文本：

- **Qt 6.8.3**：LGPLv3，动态链接。Qt 以可替换的动态库部署；源码发布在 [Qt 官方归档](https://download.qt.io/official_releases/qt/6.8/6.8.3/submodules/)，许可文本为 `desktop/licenses/Qt-LGPL-3.0.txt`。用户可以用兼容构建替换包内 Qt DLL，重新运行即可生效。
- **FFmpeg**：当前构建为 LGPLv3 动态库，版本行 `N-130365-g34cdb7c1ee-20261220`。可从 [FFmpeg 官方下载页](https://ffmpeg.org/download.html) 获取对应源码；许可文本为 `desktop/third_party/ffmpeg/LICENSE.txt`。四个 FFmpeg DLL 可单独替换。
- **qrcodegen**：Project Nayuki 的 MIT 许可二维码实现，见 `desktop/third_party/qrcodegen/LICENSE.txt`。
- **scrcpy 5.1**：独立程序及运行文件，见 `scrcpy/LICENSE.txt`。

Android 预览 APK 继续使用独立的 `net.clearphone.mirror.link121` 包名。每次发布必须提高 `versionCode`，并始终使用同一把签名私钥；从其他测试签名切换过来时，需要先卸载旧包一次，之后即可覆盖安装。若要从原 0.10 APK 覆盖升级，仍需保留其原包名和原发布私钥。
