# 轻投屏 0.8：怎么连，为什么这么选

主路线为同网无线 scrcpy 直控（见 [无线方案与取舍](WIRELESS-DESIGN.md)）；下文配对码是保留的旧局域网通道，不是 Android 系统无线调试六位码。

## 这次修什么

0.2 的 `[CP-TCP-TIMEOUT]` 是电脑没能在规定时间内建立到手机地址和端口的 TCP 连接。还没到 TLS（Transport Layer Security，传输层安全协议）握手、配对认证或视频解码。它不证明哪一端的防火墙、路由、热点或监听有问题，也不能用重新输授权码来解决。

### 参考了哪些做法

- [Microsoft Phone Link｜同一 Wi‑Fi 仍连接失败](https://support.microsoft.com/en-us/windows/apps/phonelink/troubleshooting-the-phone-link)：同一个 Wi‑Fi 名称不代表两个设备一定能直通；访客网/接入点隔离会阻止设备互访。
- [scrcpy｜连接](https://github.com/Genymobile/scrcpy/blob/master/doc/connection.md)和[开发说明](https://github.com/Genymobile/scrcpy/blob/master/doc/develop.md)：通过 ADB（Android Debug Bridge，安卓调试桥）连 USB 或 TCP/IP，也能在调试通道里选择连接方向。这里只借鉴「一侧不能入站，交换主动连接方」，不使用 ADB 或打开 USB 调试。
- [OPPO｜跨屏互联设备要求](https://www.oppo.com/cn/smartphones/series-reno/reno8-pro/)：该机型的说明明确提到电脑 Wi‑Fi Direct 无线网卡，靠近连接还涉及蓝牙。这并不证明现有 OPPO 互联只采用哪条链路。我们借鉴的是保留一条独立于原路由器的近场本地通道。
- [WebRTC｜对等连接](https://webrtc.org/getting-started/peer-connections)：常见实现尝试直接路径，也可能用 TURN（Traversal Using Relays around NAT，通过中继穿越 NAT）转发。这里是两个自有设备，优先不出本地网络，不引入远程中继、账号或端口转发。

## 推荐顺序

1. **普通直连：电脑连手机。** 安卓生成 `CP02` 码；电脑粘贴。保留这一模式，正常局域网无需改用别的。
2. **反向直连：手机连电脑。** Windows 打开「手机连电脑」，选实际和手机相通的 Wi‑Fi/有线/热点网卡，再生成短期 `CP03R` 码；Android 可以扫码或粘贴，并在系统弹窗中同意本次屏幕共享。Android 的 TCP socket 明确属于匹配的 Wi‑Fi 网络，不自动通过蜂窝流量绕路。[Android Network.getSocketFactory](https://developer.android.com/reference/android/net/Network#getSocketFactory())
3. **保持既有局域网。** 0.7 不创建热点，不自动改防火墙；避免访客网络隔离，两端仍可按各自的错误阶段排查。


反向只在用户明确生成配对码时开启。监听绑定一个选定的本地地址，限制本地网段；电脑临时证书的 SHA-256 指纹被写入配对码，手机只有匹配指纹后才发送本次随机凭据。控制和画面分别加密，画面通道还须对应已验证的控制会话；断开、撤销或等候超时就关闭监听、作废旧码。Windows 防火墙如果提示，先读清操作，不必为了投屏全局开放或更改公共网络。配对码只在自己的两台设备间使用，不要发给客服或聊天机器人。

画质仍是独立的「原生 / 4K / 2K（QHD 1440p）/ 1080p / 720p」，帧率仍选 30、60、120；120 是目标，不是手机捕获、编码、网络和电脑解码能兑现的承诺。鼠标仍只做用户另外授权的单指操作。

## 真机验收口径

先在手机的轻投屏自身页面测试，避免显示个人内容。看「控制连接成功 → 真的出第一帧 → 手机停止共享后画面和触控撤销」。正常局域网的正向、反向两个路径分别记录，不能把模拟设备或普通电脑同时跑两端记成 OPPO 真机通过。测高画质时以实际接收/绘制数字为准；反向连接仅改变谁先敲门，不会自行提升帧率。

## 之后怎么减少配对动作

- **同一局域网记住自己的电脑**：首次扫码建立双方信任，之后用局域网服务发现找回已信任设备、验证证书和挑战，撤销后必须重新配对。发现设备不等于授予控制；始终保留安卓本次共享同意。0.7 未实现持久信任、自动发现或免授权。
- **不同网络**：扫码不是网络通道，需要双方已有可达的可信网络路径，或者另做经过授权的加密信令与中继。0.7 不连接外部中继。
- **USB 直控**：0.7 打包官方 scrcpy 5.1，可选 Android 12+。用 USB 数据线，并由你在手机上开启、确认对这台电脑的调试授权。它独立于轻投屏的配对码；原局域网模式仍不需要 USB 调试。已由 Android 进行无线调试配对的设备可由官方 ADB 发现；0.8 的 Windows 无线控制页可以直接完成首配。
