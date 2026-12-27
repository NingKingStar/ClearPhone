package net.clearphone.mirror;

import android.content.*;
import android.media.*;
import android.os.SystemClock;
import android.view.Surface;
import android.util.Base64;
import org.json.*;
import java.net.*;
import java.io.*;
import java.nio.*;
import java.security.*;
import java.nio.charset.StandardCharsets;
import java.util.*;
import java.util.concurrent.*;
import java.util.function.Consumer;
import javax.net.ssl.SSLSocket;

final class PcLink {
    static final int MAX = PcFileReceiver.LIMIT;
    final PcActivity ui;
    final SharedPreferences prefs;
    final JSONObject options;
    final String offer;
    private volatile Socket socket;
    private volatile boolean closed;
    private final BlockingQueue<byte[]> outgoing = new ArrayBlockingQueue<>(160);
    // A 16 MiB upload must not fill the interactive queue ahead of key-up.
    private final Semaphore fileSlots = new Semaphore(2);
    private volatile boolean active;
    volatile boolean control, clip, mic, pad, remembered;
    boolean higherPrivilege;
    boolean administrator;
    String[] screens;
    String host, mac;
    private int width, height, rate;
    private final java.util.concurrent.atomic.AtomicInteger frames =
        new java.util.concurrent.atomic.AtomicInteger();
    private long bytes, last, delay;
    private String encoder;
    private MediaCodec codec;
    private final PcAudio audio;
    private final PcPlaybackClock playbackClock = new PcPlaybackClock();
    private final PcFileReceiver files = new PcFileReceiver();
    private volatile long nextBusyNotice;
    private final Surface surface;
    private final Consumer<String> notice;
    PcLink(PcActivity a, Surface s, String address, JSONObject settings) {
        this(a, s, address, settings, a::toast);
    }
    PcLink(PcActivity a, Surface s, String address, JSONObject settings, Consumer<String> notice) {
        ui = a;
        surface = s;
        offer = address;
        options = settings;
        this.notice = notice;
        audio = new PcAudio(() -> new AudioOutput(playbackClock), SystemClock::elapsedRealtime,
                            message -> android.util.Log.i("PcAudio", message),
                            () -> post(() -> notice.accept("电脑声音播放失败，请断开后重连")));
        prefs = a.getSharedPreferences("pc-hosts", 0);
    }
    static JSONObject json(Object... fields) {
        JSONObject j = new JSONObject();
        try {
            for (int i = 0; i < fields.length; i += 2)
                j.put((String)fields[i], fields[i + 1]);
        } catch (Exception e) {
            throw new IllegalArgumentException(e);
        }
        return j;
    }
    static List<String> find(Context c) throws Exception {
        LanDiscovery.Wifi w = LanDiscovery.wifi(c);
        if (w == null)
            throw new IOException("请连接 Wi-Fi");
        Set<String> result = new LinkedHashSet<>();
        try (DatagramSocket socket = new DatagramSocket(null)) {
            w.network.bindSocket(socket);
            socket.bind(new InetSocketAddress(w.ip, 0));
            socket.setBroadcast(true);
            socket.setSoTimeout(250);
            byte[] q = "CPPC1?".getBytes(StandardCharsets.US_ASCII);
            for (int i = 0; i < 4; i++) {
                socket.send(new DatagramPacket(q, q.length, w.broadcast(), 47732));
                long end = SystemClock.elapsedRealtime() + 320;
                while (SystemClock.elapsedRealtime() < end) {
                    DatagramPacket p = new DatagramPacket(new byte[256], 256);
                    try {
                        socket.receive(p);
                    } catch (SocketTimeoutException e) {
                        break;
                    }
                    String value = new String(p.getData(), 0, p.getLength(), StandardCharsets.US_ASCII);
                    try {
                        ReversePair target = ReversePair.pc(value);
                        if (w.contains(target.address) && w.contains(p.getAddress()) && result.size() < 24)
                            result.add(value);
                    } catch (IllegalArgumentException ignored) {
                    }
                }
            }
        }
        return new ArrayList<>(result);
    }
    static void wake(Context c, String address) throws Exception {
        LanDiscovery.Wifi w = LanDiscovery.wifi(c);
        if (w == null || !address.matches("(?i)[0-9a-f]{2}(:[0-9a-f]{2}){5}"))
            throw new IOException();
        byte[] data = new byte[102];
        Arrays.fill(data, 0, 6, (byte)255);
        String[] parts = address.split(":");
        for (int i = 6; i < 102; i++)
            data[i] = (byte)Integer.parseInt(parts[i % 6], 16);
        try (DatagramSocket s = new DatagramSocket(null)) {
            w.network.bindSocket(s);
            s.bind(new InetSocketAddress(w.ip, 0));
            s.setBroadcast(true);
            s.send(new DatagramPacket(data, data.length, w.broadcast(), 9));
        }
    }
    static String hash(byte[] bytes) throws Exception {
        return LanDiscovery.hex(MessageDigest.getInstance("SHA-256").digest(bytes));
    }
    private String login(JSONObject challenge, DataOutputStream out, ReversePair endpoint) throws Exception {
        String pin = LanDiscovery.hex(endpoint.pin), nonce = challenge.getString("nonce");
        if (!nonce.matches("[0-9a-f]{32}"))
            throw new IOException();
        host = LanDiscovery.verifyComputer(challenge, pin, nonce);
        if (host.isEmpty())
            throw new GeneralSecurityException();
        mac = challenge.optString("mac");
        String alias = "ClearPhone.pc.control.v1";
        KeyStore store = KeyStore.getInstance("AndroidKeyStore");
        store.load(null);
        if (!store.containsAlias(alias)) {
            KeyPairGenerator gen = KeyPairGenerator.getInstance("EC", "AndroidKeyStore");
            gen.initialize(
                new android.security.keystore.KeyGenParameterSpec
                    .Builder(alias, android.security.keystore.KeyProperties.PURPOSE_SIGN)
                    .setAlgorithmParameterSpec(new java.security.spec.ECGenParameterSpec("secp256r1"))
                    .setDigests(android.security.keystore.KeyProperties.DIGEST_SHA256)
                    .build());
            gen.generateKeyPair();
        }
        byte[] key = store.getCertificate(alias).getPublicKey().getEncoded();
        Signature sig = Signature.getInstance("SHA256withECDSA");
        sig.initSign((PrivateKey)store.getKey(alias, null));
        sig.update(("CPPC1|" + pin + "|" + nonce).getBytes(StandardCharsets.US_ASCII));
        JSONObject hello = new JSONObject(options.toString())
                               .put("name", android.os.Build.MODEL)
                               .put("key", Base64.encodeToString(key, 2))
                               .put("sig", Base64.encodeToString(sig.sign(), 2))
                               .put("fileReceipt", true)
                               .put("deferCheck", challenge.optBoolean("deferCheck"))
                               .put("known", prefs.contains(host));
        out.write(frame('J', hello.toString().getBytes(StandardCharsets.UTF_8)));
        out.flush();
        return LanDiscovery.check(pin, nonce + hash(key));
    }
    private void post(Runnable action) {
        ui.runOnUiThread(() -> {
            if (ui.link == this && !closed)
                action.run();
        });
    }
    void close() {
        closed = true;
        files.close();
        audio.close();
        Socket s = socket;
        if (s != null)
            new Thread(() -> {
                try {
                    s.close();
                } catch (IOException ignored) {
                }
            }).start();
    }
    private static byte[] frame(char type, byte[] data) {
        return ByteBuffer.allocate(data.length + 5).putInt(data.length + 1).put((byte)type).put(data).array();
    }
    void send(Object... fields) {
        if (active && control && fields.length >= 2 && "op".equals(fields[0])) {
            switch (String.valueOf(fields[1])) {
            case "move":
            case "button":
            case "key":
            case "scroll":
            case "text":
            case "pad":
                playbackClock.interaction(System.nanoTime());
                break;
            }
        }
        if (active && !closed &&
            !outgoing.offer(frame('J', json(fields).toString().getBytes(StandardCharsets.UTF_8))))
            close();
    }
    void fileStatus(String id, String state) {
        if (!id.isEmpty()) {
            send("op", "fileStatus", "id", id, "state", state);
        } else if ("busy".equals(state)) {
            // Older hosts don't understand receipts. Limit repeated notices.
            long now = SystemClock.elapsedRealtime();
            if (now >= nextBusyNotice) {
                nextBusyNotice = now + 3000;
                post(() -> notice.accept("手机正在处理文件，请稍后在电脑上重发"));
            }
        }
    }
    synchronized void upload(byte[] bytes) throws Exception {
        if (!active || !control || bytes.length == 0 || bytes.length > MAX)
            throw new IOException();
        try {
            send("op", "file", "size", bytes.length);
            for (int i = 0; i < bytes.length; i += 32768)
                binary('F', Arrays.copyOfRange(bytes, i, Math.min(bytes.length, i + 32768)));
        } catch (Exception failure) {
            // Never let a later upload complete a partially queued file.
            close();
            throw failure;
        }
    }
    void binary(char type, byte[] data) throws Exception {
        if (type == 'F' && !fileSlots.tryAcquire(1, TimeUnit.SECONDS))
            throw new IOException();
        if (!control || closed || !outgoing.offer(frame(type, data), 1, TimeUnit.SECONDS))
            throw new IOException();
    }
    byte[] nextPacket() throws InterruptedException {
        byte[] msg = outgoing.poll(100, TimeUnit.MILLISECONDS);
        if (msg != null && msg[4] == 'F')
            fileSlots.release();
        return msg;
    }
    private void write(DataOutputStream out) {
        try {
            long ping = 0;
            while (!closed) {
                long now = SystemClock.elapsedRealtime();
                if (now - ping >= 800) {
                    ping = now;
                    out.write(frame(
                        'J', json("op", "ping", "time", now).toString().getBytes(StandardCharsets.UTF_8)));
                }
                byte[] msg = nextPacket();
                if (msg != null)
                    out.write(msg);
                out.flush();
            }
        } catch (Exception failure) {
            close();
        }
    }
    private byte[] read(DataInputStream in) throws Exception {
        int n = in.readInt();
        if (n < 2 || n > (active ? 8 * 1024 * 1024 : 16384))
            throw new IOException("数据长度无效");
        byte[] data = new byte[n];
        in.readFully(data);
        bytes += n;
        return data;
    }
    private JSONObject object(byte[] data) throws Exception {
        if (data[0] != 'J' && data[0] != 'C')
            throw new IOException();
        return new JSONObject(new String(data, 1, data.length - 1, StandardCharsets.UTF_8));
    }
    void run() {
        String reason = "连接被拒绝或已断开";
        boolean requested = false;
        Exception failure = null;
        try {
            ReversePair target = ReversePair.pc(offer);
            LanDiscovery.Wifi wifi = LanDiscovery.wifi(ui);
            if (wifi == null || !wifi.contains(target.address))
                throw new IOException("请接入同一 Wi-Fi 子网");
            try (Socket raw = wifi.network.getSocketFactory().createSocket()) {
                socket = raw;
                if (closed)
                    return;
                raw.setTcpNoDelay(true);
                raw.connect(new InetSocketAddress(target.address, target.port), 4500);
                try (SSLSocket tls =
                         (SSLSocket)target.context(new SecureRandom())
                             .getSocketFactory()
                             .createSocket(raw, target.address.getHostAddress(), target.port, true)) {
                    tls.setSoTimeout(5000);
                    tls.startHandshake();
                    DataOutputStream out = new DataOutputStream(tls.getOutputStream());
                    DataInputStream in =
                        new DataInputStream(new BufferedInputStream(tls.getInputStream(), 65536));
                    JSONObject challenge = object(read(in));
                    // login sends the request. A refusal may close TLS without an approval frame.
                    requested = true;
                    String check = login(challenge, out, target);
                    tls.setSoTimeout(33000);
                    Runnable prompt = () -> ui.message("请在电脑核对确认码  " + check);
                    boolean deferred = challenge.optBoolean("deferCheck");
                    if (!deferred)
                        post(prompt);
                    JSONObject ok = object(read(in));
                    if (deferred && "approval".equals(ok.optString("op"))) {
                        post(prompt);
                        ok = object(read(in));
                    }
                    if (!"ok".equals(ok.getString("op")))
                        throw new IOException();
                    control = options.optBoolean("control") && ok.optBoolean("control");
                    mic = control && ok.optBoolean("mic");
                    clip = control && ok.optBoolean("clip");
                    pad = control && ok.optBoolean("pad");
                    JSONArray names = ok.getJSONArray("screens");
                    screens = new String[Math.min(32, names.length())];
                    for (int i = 0; i < screens.length; i++)
                        screens[i] = names.getString(i);
                    administrator = ok.optBoolean("administrator");
                    remembered = ok.optBoolean("trusted");
                    if (remembered) {
                        prefs.edit().putString(host, mac).apply();
                        ui.getPreferences(0).edit().putBoolean("pcAdmin." + host, administrator).apply();
                    } else if (prefs.contains(host)) {
                        prefs.edit().remove(host).apply();
                        ui.getPreferences(0).edit().remove("pcAdmin." + host).apply();
                    }
                    tls.setSoTimeout(6000);
                    active = true;
                    if (options.optBoolean("audio"))
                        audio.prepare();
                    new Thread(() -> write(out), "pc-writer").start();
                    post(() -> ui.connected(this));
                    last = SystemClock.elapsedRealtime();
                    while (!closed)
                        dispatch(read(in));
                }
            }
        } catch (Exception e) {
            failure = e;
            android.util.Log.w("PcLink", e.getClass().getSimpleName() + " " + e.getMessage());
            if (e instanceof GeneralSecurityException)
                reason = "电脑身份校验失败";
            else if (e instanceof MediaCodec.CodecException)
                reason = "硬解失败，请降低分辨率或帧率";
            else if (e instanceof SocketTimeoutException)
                reason = "等待电脑超时";
            else if (e instanceof SocketException && String.valueOf(e.getMessage()).contains("EPERM"))
                reason = "系统拒绝 Wi-Fi 连接，请检查 VPN 和本地网络权限";
            else if (!active && LanDiscovery.wifi(ui) == null)
                reason = "请连接同一 Wi-Fi";
        } finally {
            close();
            stopDecoder();
            surface.release();
            String text = reason;
            PcRetry.Disconnect cause = PcRetry.interrupted(requested, active, remembered, failure);
            ui.runOnUiThread(() -> {
                if (ui.link == this)
                    ui.disconnected(text, cause);
            });
        }
    }
    static final class AudioOutput implements PcAudio.Sink {
        private final AudioTrack track = startAudio();
        private final PcPlaybackClock clock;
        private final AudioTimestamp stamp = new AudioTimestamp();
        private long submitted, lastPosition = -1, nextSample;

        AudioOutput(PcPlaybackClock clock) {
            this.clock = clock;
        }

        @Override
        public int write(byte[] data, int offset, int length) {
            int accepted = track.write(data, offset, length, AudioTrack.WRITE_NON_BLOCKING);
            if (accepted > 0) {
                long now = System.nanoTime();
                if (now >= nextSample) {
                    nextSample = now + 20_000_000L;
                    boolean available;
                    try {
                        available = track.getTimestamp(stamp);
                    } catch (RuntimeException unavailable) {
                        // Timing is optional. The audio write already succeeded.
                        clock.reset();
                        nextSample = now + 500_000_000L;
                        available = false;
                    }
                    if (available && stamp.framePosition > lastPosition && stamp.framePosition <= submitted
                        && submitted - stamp.framePosition <= 9600 && now - stamp.nanoTime < 200_000_000L) {
                        lastPosition = stamp.framePosition;
                        long ptsUs = ByteBuffer.wrap(data, 1, 8).getLong() * 1000
                            + (offset - PcAudio.HEADER) * 1000L / 192;
                        long playNs = stamp.nanoTime + (submitted - stamp.framePosition) * 1_000_000L / 48;
                        clock.sample(ptsUs, playNs, now);
                    }
                }
                submitted += accepted / 4;
            }
            return accepted;
        }

        @Override
        public void close() {
            clock.reset();
            try {
                track.pause();
                track.flush();
            } finally {
                track.release();
            }
        }
    }

    static AudioTrack startAudio() {
        int min = AudioTrack.getMinBufferSize(48000, AudioFormat.CHANNEL_OUT_STEREO,
                                              AudioFormat.ENCODING_PCM_16BIT);
        // Keep the original allocation for routes that need the full buffer.
        int bytes = Math.max(11520, min);
        AudioTrack track = null;
        try {
            track = new AudioTrack.Builder()
                        .setAudioAttributes(new AudioAttributes.Builder()
                                                .setUsage(AudioAttributes.USAGE_MEDIA)
                                                .setContentType(AudioAttributes.CONTENT_TYPE_MOVIE)
                                                .build())
                        .setAudioFormat(new AudioFormat.Builder()
                                            .setSampleRate(48000)
                                            .setChannelMask(AudioFormat.CHANNEL_OUT_STEREO)
                                            .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                                            .build())
                        .setBufferSizeInBytes(bytes)
                        .setTransferMode(AudioTrack.MODE_STREAM)
                        .setPerformanceMode(AudioTrack.PERFORMANCE_MODE_LOW_LATENCY)
                        .build();
            // Leave room for short-write retries without stacking a full extra
            // software queue on top of a large low-latency output buffer.
            int target = 48 * 80;
            if (track.getPerformanceMode() == AudioTrack.PERFORMANCE_MODE_LOW_LATENCY
                && track.getBufferSizeInFrames() > target && track.setBufferSizeInFrames(target) < 0)
                android.util.Log.w("PcAudio", "Using device buffer size");
            track.play();
            return track;
        } catch (UnsupportedOperationException | IllegalArgumentException | IllegalStateException e) {
            if (track != null)
                track.release();
        }
        // Some vendor routes reject the low-latency request.
        track = new AudioTrack(AudioManager.STREAM_MUSIC, 48000, AudioFormat.CHANNEL_OUT_STEREO,
                               AudioFormat.ENCODING_PCM_16BIT, bytes, AudioTrack.MODE_STREAM);
        try {
            track.play();
            return track;
        } catch (RuntimeException e) {
            track.release();
            throw e;
        }
    }
    void dispatch(byte[] data) throws Exception {
        switch (data[0]) {
        case 'J':
            JSONObject j = object(data);
            switch (j.getString("op")) {
            case "cursor":
                float x = (float)j.optDouble("x", -1), y = (float)j.optDouble("y", -1);
                post(() -> ui.touch.cursor(x, y));
                break;
            case "inputPrivilege":
                boolean higher = j.optBoolean("higher");
                if (control)
                    post(() -> {
                        higherPrivilege = higher;
                        ui.showPrivilegeHint();
                    });
                break;
            case "pointerBlocked":
                if (control)
                    post(() -> {
                        ui.ime.close();
                        if (!higherPrivilege)
                            notice.accept("电脑未能定位或操作鼠标，请检查当前窗口或切换到相对鼠标");
                    });
                break;
            case "screenBlocked":
                String message = "privacy".equals(j.optString("reason"))
                                     ? "电脑已开启隐私屏，暂时无法切换屏幕"
                                     : "目标屏幕不可用，已保留当前画面";
                post(() -> notice.accept(message));
                break;
            case "fileBusy":
                post(() -> notice.accept("电脑还有文件待保存，请稍后重发"));
                break;
            case "received":
                post(() -> notice.accept("电脑已收到文件，请在电脑另存"));
                break;
            case "pong":
                delay = SystemClock.elapsedRealtime() - j.optLong("time");
                break;
            case "clip":
                if (clip)
                    post(() -> ui.receiveClip(j.optString("text")));
                break;
            case "file":
                if (!control)
                    throw new IOException();
                files.begin(j.optString("id", ""), j.getString("name"), j.getInt("size"), ui::fileBusy);
                break;
            }
            break;
        case 'C':
            configure(object(data));
            break;
        case 'V':
            if (codec == null || data.length < 10)
                throw new IOException();
            long videoTime = ByteBuffer.wrap(data, 1, 8).getLong();
            if (videoTime < 0 || videoTime > Long.MAX_VALUE / 1000)
                throw new IOException("视频时间戳无效");
            audio.video(videoTime);
            if (pacer == null)
                submitVideo(data, videoTime * 1000);
            else if (!pacer.offer(data, videoTime * 1000))
                throw new IOException("解码器拥塞");
            break;
        case 'A':
            if (!options.optBoolean("audio"))
                return;
            if (data.length < PcAudio.HEADER)
                throw new IOException("声音数据头不完整");
            audio.offer(data, ByteBuffer.wrap(data, 1, 8).getLong());
            break;
        case 'F':
            PcFileReceiver.Transfer complete = files.append(data);
            if (complete == null)
                break;
            if (complete.data == null) {
                fileStatus(complete.id, "busy");
            } else {
                post(() -> {
                    try {
                        ui.receiveFile(this, complete);
                    } finally {
                        files.delivered();
                    }
                });
            }
            break;
        default:
            throw new IOException();
        }
        long now = SystemClock.elapsedRealtime();
        if (now - last >= 1000) {
            String line = String.format(Locale.US, "%d×%d  %d FPS  %.1f/%d Mbps  RTT %d ms  %s", width,
                                        height, frames.getAndSet(0) * 1000 / (now - last),
                                        bytes * .008 / (now - last), rate, delay, encoder);
            post(() -> ui.stats.setText(line));
            bytes = 0;
            last = now;
        }
    }
    private volatile boolean draining;
    private Thread feeder, output;
    private volatile PcVideoPacer pacer;
    volatile PcRetry playback;

    void textureUpdated(long timestampNs, long nowNs) {
        PcVideoPacer current = pacer;
        if (current != null)
            current.textureUpdated(timestampNs, nowNs);
        PcRetry progress = playback;
        if (progress != null && ui.link == this && ui.attempts > 0 && !closed &&
            progress.presented(nowNs) && progress == playback)
            ui.attempts = 0;
    }

    private void submitVideo(byte[] data, long ptsUs) throws IOException {
        int slot = codec.dequeueInputBuffer(50000);
        if (slot < 0)
            throw new IOException("解码器拥塞");
        codec.getInputBuffer(slot).put(data, 9, data.length - 9);
        if (pacer != null)
            pacer.submitting(ptsUs, System.nanoTime());
        codec.queueInputBuffer(slot, 0, data.length - 9, ptsUs, 0);
    }

    private void feedVideo() {
        try {
            while (draining && !closed) {
                PcVideoPacer.Frame frame = pacer.take();
                if (frame == null || !draining || closed)
                    return;
                submitVideo(frame.data, frame.ptsUs);
            }
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
            close();
        } catch (IOException | RuntimeException e) {
            if (draining) {
                android.util.Log.w("PcLink", "Video input failed", e);
                close();
            }
        }
    }

    private void stopDecoder() {
        draining = false;
        playback = null;
        if (pacer != null)
            pacer.close();
        boolean interrupted = false;
        for (Thread thread : new Thread[]{feeder, output}) {
            while (thread != null && thread.isAlive()) {
                try {
                    thread.join();
                } catch (InterruptedException ignored) {
                    interrupted = true;
                }
            }
        }
        if (interrupted)
            Thread.currentThread().interrupt();
        feeder = output = null;
        pacer = null;
        if (codec != null) {
            codec.release();
            codec = null;
        }
    }
    private void configure(JSONObject j) throws Exception {
        stopDecoder();
        width = j.getInt("w");
        height = j.getInt("h");
        rate = j.optInt("rate");
        encoder = j.optString("encoder");
        if (width < 2 || height < 2 || width > 3840 || height > 3840 || width * height > 3840 * 2160)
            throw new IOException();
        MediaFormat format = MediaFormat.createVideoFormat("video/avc", width, height);
        format.setInteger(MediaFormat.KEY_MAX_INPUT_SIZE, Math.max(1048576, width * height));
        for (MediaCodecInfo info : new MediaCodecList(MediaCodecList.REGULAR_CODECS).getCodecInfos()) {
            if (info.isEncoder() || !info.isHardwareAccelerated())
                continue;
            if (!Arrays.asList(info.getSupportedTypes()).contains("video/avc"))
                continue;
            MediaCodecInfo.CodecCapabilities caps = info.getCapabilitiesForType("video/avc");
            if (!caps.isFormatSupported(format))
                continue;
            if (android.os.Build.VERSION.SDK_INT >= 30 && caps.isFeatureSupported("low-latency"))
                format.setInteger("low-latency", 1);
            codec = MediaCodec.createByCodecName(info.getName());
            break;
        }
        if (codec == null)
            throw new IOException("没有兼容硬解");
        codec.configure(format, surface, null, 0);
        codec.start();
        PcRetry progress = new PcRetry();
        playback = progress;
        android.util.Log.i("PcLink", encoder + " -> " + codec.getName() + " " + width + "x" + height);
        post(() -> ui.size(width, height, j.optInt("fps", 60)));
        draining = true;
        if (options.optBoolean("audio")) {
            pacer = new PcVideoPacer(playbackClock, control, j.optInt("fps", 60));
            feeder = new Thread(this::feedVideo, "pc-video-input");
            feeder.start();
        }
        output = new Thread(() -> {
            MediaCodec.BufferInfo info = new MediaCodec.BufferInfo();
            try {
                while (draining) {
                    int index = codec.dequeueOutputBuffer(info, 15000);
                    if (index >= 0) {
                        if (pacer != null)
                            pacer.decoded(info.presentationTimeUs, System.nanoTime());
                        codec.releaseOutputBuffer(index, true);
                        progress.releasedFrame();
                        frames.incrementAndGet();
                    }
                }
            } catch (RuntimeException e) {
                close();
            }
        }, "pc-render");
        output.start();
    }
}
