# 轻投屏 Android 0.12.1 预览源码

[English](README.en.md)

这是轻投屏 0.12.1-preview 的 Android 工程。界面、配对、屏幕共享、恢复逻辑和构建脚本都在本目录。此工程不包含原 0.10 APK 的签名私钥，因此公开构建不能覆盖安装原包。

## 开发中的附近连接

新版电脑在「局域网投屏」页面等待时，手机首页自动发现同一 Wi-Fi 子网中的电脑，可点击名称直接发起连接。请在两端核对确认标识，在电脑批准后再在手机确认系统屏幕共享；无需输入或扫描任何配对码。只在手机前台且未共享时搜索。找不到电脑请刷新、确认同网与防火墙许可，或使用原有二维码/配对码备用入口。

该功能需要两端新版源码。桌面 TLS/UDP 回环测试已覆盖发现与批准流程；仍需编译 Android APK 并验证真实 Windows + Android 局域网环境后才能发布。

## 本版改动

- 采用暖白与深色石墨配色的原生 Android 界面，不依赖第三方界面库。
- 首页显示真实的局域网地址、共享画质与帧率选择、连接诊断、无障碍状态和证书指纹。
- 扫码页使用真实后置相机。画面只在本机解码，不保存、不上传，有硬件支持时提供真实手电筒开关。
- 扫码和粘贴都会调用 `ReversePair.parse` 校验完整的 `CP03R` 配对码，只接受私有局域网地址、格式正确的端口、证书固定值和配对令牌。
- 共享页显示会话时间、实际 TLS 协议、编码上限、无障碍状态和诊断信息。停止共享会立即作废本次配对。
- 锁屏时立即停止编码和触控并清空待发送画面。Android 保留共享授权时，解锁无需确认即可恢复原会话。
- Android 在锁屏期间撤销 `MediaProjection` 授权时，系统强制要求用户再次确认屏幕共享。应用会保留原电脑配对并启用「重新授权屏幕」，无需重新扫码或粘贴配对码。应用不会尝试绕过这个系统限制。

## 直接构建预览 APK

正常开发可打开本目录的 Gradle 工程并使用 Android Studio 的调试签名。

- `build.gradle` 默认生成包名 `net.clearphone.mirror.preview`、版本 `0.12.1-preview`、`versionCode 13`。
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
  -Output .\out\ClearPhone-Android-0.12.1-preview.apk
```

脚本只给修改后的暂存清单更换包名。它执行 `aapt2` 编译与链接、ECJ 编译、D8、ZIP 对齐、APK v3 签名与签名校验，并在结束时删除构建临时目录。请使用自己有权使用的签名材料，不要把私钥提交到仓库。

`build-android.sh` 提供 Linux 构建流程。它面向原工具布局，输出当前 0.12.1 工程，默认生成临时自签名。如需分发升级包，应向它提供发布签名材料。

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

公开版本在 Android 模拟器检查了首页、扫码页切换、粘贴校验、系统共享确认、共享状态页、画质设置以及锁屏暂停和自动恢复。配对解码与触控几何由纯 JVM 用例检查。模拟器不能替代所有厂商和 Android 版本的相机、手电筒、投影撤销及触控兼容性测试。

项目自有源码适用仓库根目录的 MIT 许可，第三方 ZXing 适用其随附许可。
