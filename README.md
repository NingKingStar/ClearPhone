# ClearPhone 轻投屏

[下载 Windows x64 便携包](https://github.com/NingKingStar/ClearPhone/releases/download/v0.12.2-preview/ClearPhone-Windows-x64-0.12.2-preview.zip) · [下载 Android 0.12.1 预览 APK](https://github.com/NingKingStar/ClearPhone/releases/download/v0.12.1-preview/ClearPhone-Android-0.12.1-preview.apk) · [English](README.en.md) · [全部版本](https://github.com/NingKingStar/ClearPhone/releases)

在 Windows 上查看和操作自己的 Android 手机。启动后，居中的连接窗口会直接显示在前台。窗口使用轻投屏自绘的无边框标题栏，顶部显示当前程序版本，不再出现 Edge 的原生标题栏。连接页固定为 434 × 544 的适配大小，在窗口内滚动，切换连接方式或展开选项不会移动或缩放窗口。自绘标题栏可以拖动窗口，并提供最小化、隐藏和退出操作。最近任务、桌面和返回键跟随画面下边缘。要在解锁后继续操作，推荐使用**手机直控**。此模式无需安装手机应用。

**我的设备**　首次直控时可勾选「记住此设备」和「启动时自动连接」。每次启动只自动连接最后指定的设备，核对已授权的 ADB 身份后恢复连接方式、画质、帧率、声音和窗口位置。主动断开后本次不再自动连接。忘记设备会删除本地偏好，不会撤销 Android 调试授权。局域网支持智能画质，触控使用本机 WebSocket 通道，失败时回退 HTTP。

## 快速开始

1. 完整解压 Windows ZIP，在安装有 Edge 或 Chrome 的电脑上运行 `ClearPhone.exe`。保留同目录的 `PhoneWindow.exe`、`node.exe`、脚本和 `scrcpy` 文件夹。GitHub 自动生成的源码压缩包不含运行环境。
2. 在 Android 12 或更高版本的手机上开启开发者选项，按下表选择一种直控方式。只授权给可信电脑。刷新设备列表，选中自己的手机，然后点「开始直控」。

| 方式 | 首次连接 |
| --- | --- |
| 手机直控 → 同网无线 | 两端接入同一可信网络。手机开启无线调试，选择用配对码配对。在电脑展开「首次配对或手动连接」，输入手机弹窗里的配对地址和六位码。如果设备未出现，用无线调试主页的连接地址手动连接。配对端口和连接端口可能不同。 |
| 手机直控 → USB 备用 | 打开 USB 调试，接入数据线，在已解锁的手机上核对并同意本机调试授权。 |

**声音播放**默认选手机。直控时，在开始前选择手机或电脑，解锁恢复时沿用原选择。局域网投屏连接后，在手机共享页打开「允许本次共享媒体声音」并同意系统录音权限，在电脑的连接与设置中选择「电脑（同步播放）」。此功能只采集允许共享的媒体和游戏播放声音，不使用麦克风。手机可能继续出声。切回手机可停止转发。旧版手机端仅支持手机播放。

锁屏会暂停画面和输入。保持调试授权，解锁后电脑会核对原设备，并用原画质和帧率恢复。设备离线时会等待。主动结束、撤销授权或设备身份不符时不会自动重连。手动隐藏窗口后，用首页显示的快捷键恢复。直控时右键点击底栏可以打开设置。

## 局域网投屏

### 附近连接（请同时更新双端）

1. 电脑打开「局域网投屏」。只有一块可用的专用 IPv4 网卡时自动开启等待；多块网卡时选择与手机同网的网卡，再点「开启附近连接」。
2. 手机打开轻投屏，首页会自动搜索同一 Wi-Fi 子网内处于等待状态的电脑。点击电脑名称，不用扫描二维码或输入配对码。
3. 核对手机弹窗与电脑显示的确认标识，确认一致且设备可信后，在电脑点「允许连接」，再在手机同意 Android 的屏幕共享请求。

发现使用本地 UDP 47731（电脑接收）及选定私有 IPv4 网卡上的临时 TLS 端口。广播查询与响应不包含授权令牌；仅在电脑批准后，通过固定证书的 TLS 通道向发起请求的手机发送一次性会话令牌。不会记住或自动授权陌生设备。等待窗口为两分钟，单次请求最多等待电脑批准 30 秒。企业 Wi-Fi、访客隔离、VPN 或防火墙阻止广播时，可展开「备用：二维码或电脑配对码」。请仅使用可信网络，不要为此关闭防火墙，也不要转发该端口到公网。旧版本 Android 仍可走二维码/配对码路径。无线 ADB 首次配对仍必须遵守 Android 原有授权流程。

首次批准附近连接时可勾选「记住手机」。电脑保存公钥指纹，手机用 Android Keystore 对每次新连接的标识签名。仅在电脑开启附近等待时自动允许已记住的手机。在「我的设备」可忘记手机。系统共享授权仍由 Android 管理。


如果不想开启调试，可在 Android 10 及以上安装 [0.12.1 预览 APK](https://github.com/NingKingStar/ClearPhone/releases/download/v0.12.1-preview/ClearPhone-Android-0.12.1-preview.apk)。预览包使用独立包名 `net.clearphone.mirror.link121` 和新的本地测试签名，可与原 0.10 并排安装，不能直接覆盖旧版。两端接入同一可互访的可信局域网，在电脑选择「局域网投屏」。用手机应用扫码或粘贴完整配对码，然后在手机确认共享。不要公开配对码或二维码。仅观看无需无障碍服务，触控还需主动开启无障碍服务和应用内的控制开关。按 Esc 或移到画面右下角可打开设置。

双端更新后，附近连接、扫码或输入电脑配对码的会话，在双方已检测到锁屏或等待共享授权时，若控制连接断开，会尝试在 90 秒内重连。手机须保留原应用进程、会话和局域网地址，电脑须保持运行和原网卡。主动断开、超时或地址改变后需重新配对。粘贴手机 CP02 码的连接只延长锁屏心跳等待，控制通道断开后仍需重新配对。

控制连接和共享授权都有效时，解锁后会自动恢复画面。如果 [Android 在锁屏时停止共享](https://developer.android.com/media/grow/media-projection)，需在手机上重新确认。原控制连接有效时无需重新输码。

## 发行记录

| 版本 | 内容 |
| --- | --- |
| [v0.12.2-preview](https://github.com/NingKingStar/ClearPhone/releases/tag/v0.12.2-preview) | Windows 桌面窗口修订。顶部版本与发行版一致，启动自动居中并显示，改用自绘无边框窗口，连接页固定大小且切换时不再移动。 |
| [v0.12.1-preview](https://github.com/NingKingStar/ClearPhone/releases/tag/v0.12.1-preview) | 可信设备、自动恢复、WebSocket 触控、智能画质和声音选择。 |
| [v0.11.1-dev](https://github.com/NingKingStar/ClearPhone/releases/tag/v0.11.1-dev) | 按照 Android 设计定稿重做原生界面，包括雕塑首页、主扫描入口、双列配对入口、底部扫码切换器、暖白粘贴页和共享仪表盘。 |
| [v0.11-dev](https://github.com/NingKingStar/ClearPhone/releases/tag/v0.11-dev) | Android 原生界面重做、真实扫码与手电筒、配对校验、会话信息、锁屏自动恢复路径和独立签名预览 APK。附完整 Android 工程。 |
| [v0.10.2](https://github.com/NingKingStar/ClearPhone/releases/tag/v0.10.2) | 修复启动后未显示和窗口偏左上，连接页采用固定窗口与内部滚动，切换模式不再改变窗口位置或大小。沿用未修改的 Android 0.10-dev。 |
| [v0.10.1](https://github.com/NingKingStar/ClearPhone/releases/tag/v0.10.1) | Windows 桌面修订版，改进连接页、底栏和解锁恢复。程序内仍显示 0.10，沿用原版 Android 0.10-dev。 |
| [v0.10-dev](https://github.com/NingKingStar/ClearPhone/releases/tag/v0.10-dev) | 优化前的完整 Windows 原包和配套 APK。 |
| [v0.2-dev](https://github.com/NingKingStar/ClearPhone/releases/tag/v0.2-dev) | 历史启动器和 APK。缺少对应脚本及运行环境，启动器无法单独运行。 |

每个版本附 `SHA256SUMS.txt`。在 PowerShell 运行 `Get-FileHash .\ClearPhone-Windows-x64-0.12.2-preview.zip`，将 SHA-256 与清单中的对应行比对。

## 源码与开发

`clear-phone.cjs` 启动本地服务，`index.html` 包含连接页和局域网投屏界面。`scrcpy.cjs` 和 `wireless-adb.cjs` 管理设备与直控会话，`phone-tls.cjs` 和 `reverse-lan.cjs` 负责两种局域网连接方向。`PhoneWindow.cs` 负责启动时显示与居中无边框窗口、裁剪圆角外框、处理拖动和最小化、保存连接页位置、为投屏调整窗口，以及定位直控底栏。连接页的页眉和页脚固定，只有主要内容滚动，页面不会根据选项内容请求修改窗口大小。投屏按实际手机画面比例调整窗口，返回连接页时恢复之前的位置和尺寸。

Android 0.12.1 工程位于 [`android`](android/README.md)。它包含原生 Java 界面、扫码页、共享服务、恢复逻辑、独立包名构建脚本和双语文档。可并排安装的预览包重新签名。要覆盖更新原 0.10 APK，发布者仍须使用原签名私钥和原包名。锁屏后是否保留媒体投影授权由 Android 决定。保留时解锁会自动恢复。系统撤销授权时，安卓强制重新确认共享，应用保留原配对，无需重新输码。

使用 Node.js 24 安装依赖，运行模拟设备和回环测试，再启动本地预览服务。真机兼容性仍需验证。

```powershell
npm ci --ignore-scripts
node --test checks/*.test.cjs
node clear-phone.cjs --no-browser
```

完整桌面功能还需要同版本 Windows 便携包。把便携包解压到单独目录，将修改过的脚本和界面复制到该目录。退出应用后，可在源码根目录用 .NET Framework 的 C# 编译器重新生成窗口助手，再将生成的文件放入便携包。

```powershell
& "$env:WINDIR\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo /target:winexe /platform:x64 /out:PhoneWindow.exe PhoneWindow.cs
```

[MIT 许可](LICENSE)适用于本仓库公开的项目自有源码，包括 Windows 脚本、窗口助手和 Android 0.11 工程。Go 启动器 `ClearPhone.exe` 仍为二进制文件，仓库没有它的源码。第三方组件沿用各自许可，见 [Node.js](NODE-LICENSE.txt)、[Go](GO-LICENSE.txt)、[二维码库](QRCODE-LICENSE.txt) 和 [scrcpy](scrcpy/LICENSE.txt)。便携包使用 [scrcpy 5.1](https://github.com/Genymobile/scrcpy/releases/tag/v5.1)。

[早期连接说明](docs/history/CONNECTIONS.md)和[无线方案记录](docs/history/WIRELESS-DESIGN.md)保留了 0.8 时期的中文设计记录。当前操作步骤见本页。

## 项目目录

- `android/` 存放 Android 0.12.1 源码、测试和构建脚本。
- `checks/` 存放桌面端自动测试。
- `docs/history/` 存放早期设计记录。
- `dist/` 存放当前本地构建的发行附件，不纳入 Git。
- `archive/android-0.10/` 存放用户提供的原 0.10 APK 和源码压缩包，不纳入 Git。
- Windows 运行文件保留在项目根目录，便携包启动入口和运行路径不变。
