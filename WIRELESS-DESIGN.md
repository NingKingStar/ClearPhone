# 轻投屏 0.8：为什么首选无线直控

## 参考流程

1. **确认引擎有没有无线直控**：读 [Genymobile scrcpy 5.1 连接文档](https://github.com/Genymobile/scrcpy/blob/v5.1/doc/connection.md)、[鼠标模式](https://github.com/Genymobile/scrcpy/blob/v5.1/doc/mouse.md)和 [5.1 客户端输入源码](https://github.com/Genymobile/scrcpy/blob/v5.1/app/src/input_manager.c)。鼠标可以直接走引擎的按下/移动/抬起路径，并不依赖 USB 本身；USB 和预先授权的无线 ADB 都能承载同一个引擎。
2. **对比 Android 官方连接与镜像**：[Android ADB 文档](https://developer.android.com/tools/adb#wireless-android11-command-line)把临时六位码配对和正式连接分开；同网设备可发现，必要时用主页面端口手动连接。[Android Studio 设备镜像](https://developer.android.com/studio/run/device/#device-mirroring)也先接入已授权的 USB 或无线调试设备再镜像；不照搬整个 IDE。
3. **看开源图形入口和成品交互**：[QtScrcpy](https://github.com/barry-ran/QtScrcpy#wireless-connection-steps-ensure-that-the-mobile-phone-and-pc-are-on-the-same-lan)证明可以把 scrcpy 的设备选择和连线放进图形界面；其 README 的传统无线流程先接 USB，不照搬。[Microsoft Phone Link 的手机屏幕](https://support.microsoft.com/en-US/Windows/Apps/PhoneLink/setting-up-and-using-phone-screen-in-the-phone-link)作为同网连接、明确授权和设备提示的体验参照；它受型号限制，内部输入实现没有据此推断或复制。
4. **决定不继续微调旧手势**：0.7 的自有局域网触控要通过 Android 无障碍组合手势，模拟符合不等于能消除 OPPO 的误长按。主路线直接复用 scrcpy 的 SDK 鼠标输入，USB 只备用；不触碰普通权限无法提供的输入和受保护画面。两种轻投屏配对模式保留，旧触控不称已修复。
5. **快捷键**：照 [Win32 RegisterHotKey](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-registerhotkey)注册 Alt+W，不连发，被占用时显示状态；精确匹配本次创建的窗口，不隐藏其它应用。旧局域网触控在隐藏时结束，本地输入拒绝；独立直控如正在按住鼠标，等松手再隐藏，避免保留半个手势。

## 如何使用

1. Windows 完整解压 `ClearPhone.exe` 所在目录，打开「无线控制」，保持默认「同网无线」。手机需要 Android 12 或更高、解锁、与电脑同一局域网。首次系统无线调试授权请只给你信任的电脑。这个入口不用安装或更新轻投屏 Android APK。
2. 手机「开发者选项 → 无线调试 → 使用配对码配对」。把弹窗的临时 IPv4:端口与六位系统码分别输入并点击「配对」。软件不保存这个六位码。
3. 发现后，选择手机打开小窗。如果配对成功而列表没有设备，展开「配对后还找不到设备？手动连接」，输入手机**无线调试主页面**的 IPv4:端口，不是临时端口。这个版本只接收同网段私有 IPv4；没有旧 5555、共享服务器或跨网回退。
4. Alt+W 隐藏，再按恢复；保持原会话。原生直控鼠标按住时先松手。快捷键如已被占用，不会接管别的程序。在软件中看到“未找到本窗口”时仍可正常操作，不会在后台替你发送输入。
5. 「USB 备用」是明确手动切换；普通的轻投屏「扫码连接／输入配对码」依旧用于原本的局域网投屏，配对机制与 Android 系统无线调试不同。

保留官方 scrcpy 5.1 的实际二进制。此包未启用音频、普通键盘转发或自动剪贴板同步；不要把文件或 APK 拖到官方独立直控窗口，因为上游默认支持拖放文件/安装 APK，此版本不为它增加按钮。120 帧是上限，静止画面没有新帧时实际值较低；不得把上限写成实际帧数。
