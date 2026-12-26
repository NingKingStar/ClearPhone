# 轻投屏 Android 0.12.5 预览源码

[English](README.en.md)

这是轻投屏 0.12.5-preview 的 Android 工程。界面、配对、屏幕共享、恢复逻辑和构建脚本都在本目录。此工程不包含原 0.10 APK 的签名私钥，因此公开构建不能覆盖安装原包。

## 手动断开连接

局域网投屏时，打开手机上的轻投屏，点共享页底部固定的「断开连接」。等待重新授权时也能断开。也可展开共享通知，点「断开连接」。Android 13 及以上可在共享页点「允许在通知栏断开连接」开启通知。断开会停止画面、声音和触控，作废本次配对码，解锁后不会恢复。USB 和无线 ADB 直控请在电脑上点「结束直控」。

## 开发中的附近连接

新版电脑在「局域网投屏」页面等待时，手机首页自动发现同一 Wi-Fi 子网中的电脑，可点击名称直接发起连接。请在两端核对确认标识，在电脑批准后再在手机确认系统屏幕共享；无需输入或扫描任何配对码。只在手机前台且未共享时搜索。找不到电脑请刷新、确认同网与防火墙许可，或使用原有二维码/配对码备用入口。

该功能需要两端新版源码。桌面 TLS/UDP 回环测试已覆盖发现与批准流程，0.12.4 预览 APK 也在 Android 模拟器上通过完整 TLS、鉴权、视频和触控链路（含真实点击、拖拽和导航）；发布前仍应验证真实 Windows + Android 局域网环境。

## 本版改动

- 采用原生 Java 实现「浅铂金 · Liquid Platinum」界面，不依赖第三方界面库。
- 首页分层显示附近电脑、触控与无障碍权限、备用连接入口；画质、帧率、声音、手机配对码和诊断日志位于圆角底部弹层。
- 扫码态使用纯黑光学取景界面与真实后置相机。画面只在本机解码，不保存、不上传，有硬件支持时提供真实手电筒开关。
- 扫码和粘贴都会调用 `ReversePair.parse` 校验完整的 `CP03R` 配对码，只接受私有局域网地址、格式正确的端口、证书固定值和配对令牌。
- 共享页显示会话时间、实际 TLS 协议、编码上限、无障碍状态和诊断信息。停止共享会立即作废本次配对。
- 锁屏时立即停止编码和触控并清空待发送画面。Android 保留共享授权时，解锁无需确认即可恢复原会话。
- Android 在锁屏期间撤销 `MediaProjection` 授权时，系统强制要求用户再次确认屏幕共享。应用会保留原电脑配对并启用「重新授权屏幕」，无需重新扫码或粘贴配对码。应用不会尝试绕过这个系统限制。
- 编码器优先使用硬件 H.264；设备没有可用硬件编码器或初始化失败时，自动改用同画质的软件编码，便于模拟器和特殊设备建立投屏。
- 共享页「允许本次电脑单指触控」和系统无障碍服务（「轻投屏触控（ClearPhone）」）必须同时就绪才能远程触控。任一未就绪时，状态回报会带上具体原因（`controlMessage`），并随无障碍开关实时刷新，电脑端会直接显示该原因，开启后无需重连。
- 触控状态回报携带当前画面 `epoch`，无障碍服务切换或画面重建后，电脑端会同步到最新状态，避免旧手势命令被静默丢弃。
- 拖拽按位移拆分为连续的原生手势分段并采用 24–96 毫秒时长，慢速链路合并移动事件时仍能可靠完成滚动；点击、长按和拖拽共用同一套触摸权限检查。

## 直接构建预览 APK

正常开发可打开本目录的 Gradle 工程并使用 Android Studio 的调试签名。

- `build.gradle` 默认生成包名 `net.clearphone.mirror.preview`、版本 `0.12.5-preview`、`versionCode 17`。
- 可加入 `-PclearPhoneApplicationId=net.clearphone.mirror.next` 生成可并排安装的独立包。
- 要在原设备上覆盖原 0.10 APK，发布者必须使用原签名私钥并保持原包名 `net.clearphone.mirror.preview`。公开源码和调试签名不能满足覆盖安装要求。

没有 Gradle 时，可使用 SDK Build-Tools、ECJ 与 ZXing Core 3.5.4：

```powershell
.\build-android.ps1 `
  -BuildTools "$env:LOCALAPPDATA\Android\Sdk\build-tools\35.0.0" `
  -Platform "$env:LOCALAPPDATA\Android\Sdk\platforms\android-35" `
  -EcjJar .\tools\ecj-3.40.0.jar `
  -ZxingJar .\tools\zxing-core-3.5.4.jar `
  -Keystore "$HOME\.android\debug.keystore" `
  -KeyAlias androiddebugkey -StorePass android `
  -PackageId net.clearphone.mirror.next `
  -Output .\out\ClearPhone-Android-0.12.5-preview.apk
```

脚本只给修改后的暂存清单更换包名。它执行 `aapt2` 编译与链接、ECJ 编译、D8、ZIP 对齐、APK v3 签名与签名校验，并在结束时删除构建临时目录。请使用自己有权使用的签名材料，不要把私钥提交到仓库。

`build-android.sh` 提供 Linux 构建流程。它面向原工具布局，输出当前 0.12.5 工程，默认生成临时自签名。如需分发升级包，应向它提供发布签名材料。

## 目录

- `android/src/net/clearphone/mirror/MainActivity.java` 首页与共享会话界面。
- `PairScanActivity.java` 相机扫码和剪贴板配对页。
- `MirrorService.java` TLS、退出式配对、局域网监听与反向连接、屏幕捕获、锁屏恢复。
- `TouchService.java`、`StrokePlan.java` 经用户授权的触控与手势规划。
- `ReversePair.java` 配对码严格解析与证书固定。
- `LanDiscovery.java` 前台同网 UDP 发现与显式批准后的临时授权。
- `android/res` 与 `android/assets` 含无障碍声明和 ZXing 许可。
- `android/checks` 与 `checks` 提供选定的纯 JVM 或模拟用例，不代表所有真机已通过。

## 验证边界

公开版本在 Android 模拟器检查了首页、扫码页切换、粘贴校验、系统共享确认、共享状态页、画质设置、锁屏暂停与自动恢复，以及经完整 TLS 和鉴权链路连接的局域网投屏。连续手势分段在系统设置页完成真实拖拽滚动，系统 Home 导航可返回桌面；无障碍服务开关后电脑端收到的触控可用状态会实时翻转；没有硬件编码器时会改用软件编码。配对解码与触控几何另由纯 JVM 用例检查。模拟器不能替代所有厂商和 Android 版本的相机、手电筒、投影撤销及触控兼容性测试。

预览包升级必须保持同一签名并递增 `versionCode`。如果手机上安装的是由其他测试密钥签名的旧包，首次切换需要卸载一次；之后使用同一密钥发布的更高版本可以正常覆盖安装。

项目自有源码适用仓库根目录的 MIT 许可，第三方 ZXing 适用其随附许可。
