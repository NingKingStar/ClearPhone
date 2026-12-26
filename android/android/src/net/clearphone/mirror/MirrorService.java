package net.clearphone.mirror;

import android.media.AudioRecord;
import android.media.AudioFormat;
import android.media.AudioAttributes;
import android.media.AudioPlaybackCaptureConfiguration;
import android.app.Activity;
import android.app.KeyguardManager;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Intent;
import android.content.res.Configuration;
import android.graphics.Rect;
import android.hardware.display.DisplayManager;
import android.hardware.display.VirtualDisplay;
import android.media.MediaCodec;
import android.media.MediaCodecInfo;
import android.media.MediaCodecList;
import android.media.MediaFormat;
import android.media.projection.MediaProjection;
import android.media.projection.MediaProjectionManager;
import android.net.ConnectivityManager;
import android.net.LinkAddress;
import android.net.LinkProperties;
import android.net.Network;
import android.net.NetworkCapabilities;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.IBinder;
import android.os.PowerManager;
import android.os.SystemClock;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;
import android.util.DisplayMetrics;
import android.view.Surface;
import android.view.WindowManager;

import org.json.JSONObject;

import java.io.BufferedInputStream;
import java.io.BufferedOutputStream;
import java.io.ByteArrayOutputStream;
import java.io.DataOutputStream;
import java.io.EOFException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.Inet4Address;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.security.cert.CertificateException;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.security.KeyPairGenerator;
import java.security.KeyStore;
import java.security.MessageDigest;
import java.security.Principal;
import java.security.PrivateKey;
import java.security.SecureRandom;
import java.security.cert.X509Certificate;
import java.security.spec.ECGenParameterSpec;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashSet;
import java.util.Locale;
import java.util.Set;
import java.util.concurrent.ArrayBlockingQueue;
import java.util.concurrent.FutureTask;
import java.util.concurrent.ThreadPoolExecutor;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicReference;
import javax.net.ssl.KeyManager;
import javax.net.ssl.SSLContext;
import javax.net.ssl.SSLEngine;
import javax.net.ssl.SSLServerSocket;
import javax.net.ssl.SSLSocket;
import javax.net.ssl.X509ExtendedKeyManager;
import javax.net.ssl.X509TrustManager;
import javax.security.auth.x500.X500Principal;

public final class MirrorService extends Service {
    public static volatile boolean active=false,allowTouch=false,grantRequired=false;
    public static volatile boolean pausedForLock=false;
    public static volatile long startedAt;
    public static volatile int activeFrameLimit;
    public static volatile String tlsNegotiated="",tlsFingerprint="";
    public static final String RESUME_CAPTURE="net.clearphone.resume_capture";
    private volatile long resumeTicket;
    public static volatile String pairCode="", status="未共享。", diagnostic="连接诊断：未开始。";
    private static final String KEY_ALIAS="clear-phone-local-v2", MIME=MediaFormat.MIMETYPE_VIDEO_AVC;
    private static final String CHANNEL="clear_phone_share", STOP="net.clearphone.stop";
    private static final int NOTICE=17231, PORT=0, MAX_PACKET=8*1024*1024;
    private static volatile MirrorService current;
    private final SecureRandom rng=new SecureRandom();
    private final Object peers=new Object();
    private final Set<SSLSocket> sockets=Collections.synchronizedSet(new HashSet<>());
    private final ThreadPoolExecutor work=new ThreadPoolExecutor(0,6,15,TimeUnit.SECONDS,new java.util.concurrent.SynchronousQueue<>(),r->{
        Thread t=new Thread(r,"ClearPhone-Peer");t.setDaemon(true);return t;
    });
    private HandlerThread mt;
    private Handler media,ui;
    private MediaProjection mp;
    private VirtualDisplay vd;
    private MediaCodec codec;
    private Surface surface;
    private volatile SSLServerSocket listener;
    private volatile SSLSocket control;
    private volatile Video peer;
    private volatile boolean audioPermission,audioRequested;
    private volatile Thread audioWorker;
    static MirrorService audioSession(){
        MirrorService m=current;
        return m!=null&&m.authenticatedControl()&&!grantRequired?m:null;
    }
    boolean audioAllowed(){return audioPermission;}
    void allowAudio(boolean enabled){
        if(current!=this||closing)return;
        audioPermission=enabled;
        media.post(()->{
            if(!audioPermission)audioRequested=false;
            updateAudio();
            report("status","");
        });
    }
    private boolean canStreamAudio(){
        return audioPermission&&audioRequested&&captureVisible&&pictureReady&&!closing&&!pausedForLock&&!grantRequired&&authenticatedControl();
    }
    private void updateAudio(){
        if(!canStreamAudio()||mp==null||peer==null){audioWorker=null;return;}
        if(audioWorker!=null)return;
        final MediaProjection projection=mp;
        final Video dest=peer;
        final int gen=epoch;
        audioWorker=new Thread(()->capturePlayback(projection,dest,gen),"ClearPhone-Playback");
        audioWorker.start();
    }
    private void capturePlayback(MediaProjection projection,Video dest,int gen){
        AudioRecord input=null;
        final Thread worker=Thread.currentThread();
        try{
            AudioPlaybackCaptureConfiguration source=new AudioPlaybackCaptureConfiguration.Builder(projection)
                .addMatchingUsage(AudioAttributes.USAGE_MEDIA).addMatchingUsage(AudioAttributes.USAGE_GAME)
                .addMatchingUsage(AudioAttributes.USAGE_UNKNOWN).build();
            int min=AudioRecord.getMinBufferSize(24000,AudioFormat.CHANNEL_IN_MONO,AudioFormat.ENCODING_PCM_16BIT);
            if(min<=0)throw new IllegalStateException();
            AudioFormat format=new AudioFormat.Builder().setSampleRate(24000).setChannelMask(AudioFormat.CHANNEL_IN_MONO)
                .setEncoding(AudioFormat.ENCODING_PCM_16BIT).build();
            input=new AudioRecord.Builder().setAudioPlaybackCaptureConfig(source).setAudioFormat(format)
                .setBufferSizeInBytes(Math.max(3840,min)).build();
            if(audioWorker!=worker||!canStreamAudio())return;
            input.startRecording();
            byte[] pcm=new byte[960];
            while(audioWorker==worker&&peer==dest&&gen==epoch&&canStreamAudio()){
                int n=input.read(pcm,0,pcm.length,AudioRecord.READ_BLOCKING);
                if(n<=0)throw new IllegalStateException();
                if(n!=pcm.length||audioWorker!=worker||!canStreamAudio())continue;
                synchronized(dest){
                    // Reserve capacity for the next video frame and keyframe recovery.
                    if(!dest.awaitKey&&dest.queue.remainingCapacity()>=4)dest.queue.offer(packet(4,gen,0,pcm));
                }
            }
        }catch(RuntimeException failure){
            media.post(()->{
                if(audioWorker!=worker)return;
                audioWorker=null;audioPermission=false;audioRequested=false;
                report("status","无法共享媒体声音，请检查手机录音权限。");
            });
        }finally{if(input!=null)input.release();}
    }
    private volatile boolean closing,pictureReady,captureVisible=true;
    private volatile int sourceW,sourceH,epoch,drops;
    private volatile String token="";
    private volatile ReversePair reverse;
    private volatile Network reverseNetwork;
    private final String resumeProof=secret();
    private volatile boolean reverseRecovering;
    private volatile SSLContext reverseContext;
    // Accessed under peers. A paused session may reconnect its control socket
    // while the previous socket's video handshake is still in flight.
    static final class PendingVideoDial {
        private Socket owner;
        boolean begin(Socket control){
            if(control==null||owner==control)return false;
            owner=control;
            return true;
        }
        boolean finish(Socket request,Socket current){
            if(request==null||owner!=request)return false;
            owner=null;
            return request==current;
        }
    }
    private final PendingVideoDial videoDial=new PendingVideoDial();
    private int dpi,requested=120,chosen;
    private String quality="native";
    private long lastSync;
    private byte[] extra=new byte[0];

    static boolean controlPreferred(android.content.Context c){
        return c.getSharedPreferences("sharing_preferences",MODE_PRIVATE).getBoolean("control_enabled",true);
    }
    static void setControlPreference(android.content.Context c,boolean enabled){
        c.getSharedPreferences("sharing_preferences",MODE_PRIVATE).edit().putBoolean("control_enabled",enabled).apply();
        setTouch(enabled);
    }
    static String qualityPreferred(android.content.Context c){
        String value=c.getSharedPreferences("sharing_preferences",MODE_PRIVATE).getString("quality","native");
        return "4k".equals(value)||"2k".equals(value)||"1080p".equals(value)||"720p".equals(value)?value:"native";
    }
    static int fpsPreferred(android.content.Context c){
        int value=c.getSharedPreferences("sharing_preferences",MODE_PRIVATE).getInt("frame_limit",120);
        return value==30||value==60||value==120?value:120;
    }
    static void setStreamPreference(android.content.Context c,String quality,int fps){
        if(!("4k".equals(quality)||"2k".equals(quality)||"1080p".equals(quality)||"720p".equals(quality)))quality="native";
        if(fps!=30&&fps!=60&&fps!=120)fps=120;
        c.getSharedPreferences("sharing_preferences",MODE_PRIVATE).edit()
                .putString("quality",quality).putInt("frame_limit",fps).apply();
    }
    private static void setTouch(boolean enabled) {
        MirrorService m=current;
        allowTouch=enabled&&m!=null&&!m.closing&&active;
        if(!allowTouch)TouchService.release();
        if(m!=null)m.report("status",touchStatusMessage());
    }
    static void touchAvailabilityChanged(){
        MirrorService m=current;
        if(m!=null)
            m.report("status",touchStatusMessage());
    }
    private static String touchStatusMessage(){
        if(!allowTouch)return "请在手机开启“允许本次电脑单指触控”。";
        if(!TouchService.available())return "请在手机无障碍设置开启“轻投屏触控”。";
        return "";
    }
    private final Runnable watchLock=new Runnable(){
        @Override public void run(){
            if(closing)return;
            boolean locked=deviceLocked();
            if(locked&&!pausedForLock){
                pausedForLock=true;pictureReady=false;
                Video v=peer;if(v!=null){v.sentFrameEpoch=0;v.queue.clear();}
                TouchService.release();stopCodec();
                show("手机已锁屏，画面和控制已暂停。");
                report("status","手机已锁屏：已暂停画面和控制。");
            }else if(!locked&&pausedForLock){
                pausedForLock=false;
                if(grantRequired){
                    show("手机已解锁。在轻投屏中重新授权共享，原电脑仍已配对。");
                    report("status","手机已解锁，等待在手机重新授权共享。");
                }else if(mp!=null){
                    show("手机已解锁，正在恢复画面。");
                    configure();
                    report("status","手机已解锁。");
                }
            }
            media.postDelayed(this,250);
        }
    };
    static boolean acceptingTouch(){
        MirrorService m=current;return m!=null&&acceptingTouch(m.epoch);
    }
    static boolean acceptingTouch(int expected){
        MirrorService m=current;
        if(m==null)return false;
        synchronized(m.peers){
            SSLSocket control=m.control;Video v=m.peer;
            if(!(active&&allowTouch&&current==m&&!m.closing&&control!=null&&!control.isClosed()&&v!=null
               &&!v.socket.isClosed()&&m.captureVisible&&m.pictureReady&&m.epoch==expected&&expected>0
               &&!m.pausedForLock&&!grantRequired&&v.sentFrameEpoch==expected&&TouchService.available()))return false;
        }
        return active&&allowTouch&&current==m&&!m.closing&&!m.deviceLocked();
    }
    private boolean deviceLocked(){
        KeyguardManager lock=getSystemService(KeyguardManager.class);
        PowerManager power=getSystemService(PowerManager.class);
        return lock==null||power==null||!power.isInteractive()||lock.isKeyguardLocked()||lock.isDeviceLocked();
    }
    public static long resumeConsentTicket(){
        MirrorService m=current;
        return m!=null&&grantRequired&&m.authenticatedControl()&&!m.deviceLocked()?m.resumeTicket:0L;
    }
    private boolean authenticatedControl(){
        SSLSocket c=control;
        return current==this&&active&&!closing&&c!=null&&!c.isClosed();
    }
    static void stopSharing(){
        MirrorService m=current;if(m!=null)m.finish("已停止共享，配对码已作废。",null);
    }
    private void show(String s){status=s;}
    private void finish(String reason,SSLSocket owner){
        synchronized(peers){
            if(closing||(owner!=null&&owner!=control))return;
            closing=true;grantRequired=false;pausedForLock=false;resumeTicket=0;pairCode="";token="";reverse=null;allowTouch=false;pictureReady=false;
            startedAt=0;activeFrameLimit=0;tlsNegotiated="";MirrorService.pausedForLock=false;
            show(reason);
        }
        close(listener);TouchService.release();
        SSLSocket channel=control;
        // Notify a paused peer before closing, so a user stop cannot be
        // mistaken for transient network loss. Never block local teardown.
        if(channel!=null && owner==null) {
            ui.postDelayed(this::stopSelf, 200);
            new Thread(()->{
                try{sendLine(channel,object("event","ended"));}catch(Exception ignored){}
                ui.post(this::stopSelf);
            },"clearphone-end").start();
        } else ui.post(this::stopSelf);
    }
    private static void close(AutoCloseable c){if(c!=null)try{c.close();}catch(Exception ignored){}}
    @Override public IBinder onBind(Intent i){return null;}

    @Override public void onCreate(){
        super.onCreate();ui=new Handler(getMainLooper());
        mt=new HandlerThread("ClearPhone-Projection");mt.start();media=new Handler(mt.getLooper());
    }
    private Notification notification(){
        NotificationManager n=getSystemService(NotificationManager.class);
        n.createNotificationChannel(new NotificationChannel(CHANNEL,"屏幕共享",NotificationManager.IMPORTANCE_LOW));
        PendingIntent open=PendingIntent.getActivity(this,1,new Intent(this,MainActivity.class),PendingIntent.FLAG_IMMUTABLE|PendingIntent.FLAG_UPDATE_CURRENT);
        PendingIntent stop=PendingIntent.getService(this,2,new Intent(this,MirrorService.class).setAction(STOP),PendingIntent.FLAG_IMMUTABLE|PendingIntent.FLAG_UPDATE_CURRENT);
        int smallIcon=getResources().getIdentifier("ic_clear_phone_stat","drawable",getPackageName());
        if(smallIcon==0)smallIcon=android.R.drawable.ic_menu_view;
        return new Notification.Builder(this,CHANNEL).setSmallIcon(smallIcon)
                .setContentTitle(grantRequired?"轻投屏：等待重新授权":"轻投屏：局域网连接")
                .setContentText(grantRequired?"画面和控制已暂停，可重新授权或断开连接。":"点「断开连接」结束共享并作废本次配对码。").setContentIntent(open).setOngoing(true)
                .addAction(new Notification.Action.Builder(null,"断开连接",stop).build()).build();
    }
    private void updateNotice(){
        ui.post(()->{
            if(closing||current!=this)return;
            try{getSystemService(NotificationManager.class).notify(NOTICE,notification());}
            catch(RuntimeException ignored){}
        });
    }
    @Override public int onStartCommand(Intent i,int flags,int startId){
        if(i!=null&&STOP.equals(i.getAction())){finish("已停止共享，配对码已作废。",null);return START_NOT_STICKY;}
        if(i==null||closing)return START_NOT_STICKY;
        boolean resuming=RESUME_CAPTURE.equals(i.getAction());
        if(active&&!resuming)return START_NOT_STICKY;
        Intent grant=Build.VERSION.SDK_INT>=33?i.getParcelableExtra("permissionData",Intent.class):i.getParcelableExtra("permissionData");
        if(resuming){
            final long ticket=i.getLongExtra("resumeTicket",0);
            if(grant!=null&&i.getIntExtra("result",0)==Activity.RESULT_OK&&ticket!=0L)
                media.post(()->resumeProjection(ticket,grant));
            return START_NOT_STICKY;
        }
        if(grant==null||i.getIntExtra("result",0)!=Activity.RESULT_OK){stopSelf();return START_NOT_STICKY;}
        requestedInvitation=i.getStringExtra("invitationCode");
        String reverseCode=i.getStringExtra("reverseCode");
        if(reverseCode!=null)try{reverse=ReversePair.parse(reverseCode);}
        catch(IllegalArgumentException e){show("电脑配对码格式无效。");stopSelf();return START_NOT_STICKY;}
        try{startForeground(NOTICE,notification());}catch(RuntimeException e){show("系统未允许开启可见共享服务。");stopSelf();return START_NOT_STICKY;}
        quality=qualityPreferred(this);requested=fpsPreferred(this);
        active=true;grantRequired=false;pausedForLock=false;resumeTicket=0;current=this;pairCode="";allowTouch=controlPreferred(this);diagnostic="连接诊断：准备 TLS 密钥。";show("正在启动局域网配对…");
        startedAt=SystemClock.elapsedRealtime();activeFrameLimit=0;tlsNegotiated="";tlsFingerprint="";
        if(reverse!=null)tlsFingerprint=hex(reverse.pin);
        MirrorService.pausedForLock=false;
        media.post(()->{
            if(closing)return;
            try{
                attachProjection(grant);
                media.post(watchLock);
                Thread t=new Thread(reverse==null?this::listen:this::reverseControl,"ClearPhone-LAN");t.setDaemon(true);t.start();
            }catch(Exception e){finish("屏幕共享没能启动："+shortError(e),null);}
        });
        return START_NOT_STICKY;
    }
    private void resumeProjection(long ticket,Intent grant){
        if(!grantRequired||resumeTicket!=ticket||!authenticatedControl()||deviceLocked()||mp!=null)return;
        // Consume UI ticket before touching the single-use Android grant.
        resumeTicket=0;
        try{
            attachProjection(grant);
            synchronized(peers){
                if(!authenticatedControl()){dropProjection(true);return;}
                grantRequired=false;pausedForLock=false;
            }
            updateNotice();configure();
            report("status","已重新授权原电脑，正在恢复画面。");
        }catch(RuntimeException e){
            dropProjection(true);
            synchronized(peers){
                if(!authenticatedControl())return;
                renewTicket();grantRequired=true;
            }
            updateNotice();
            show("系统未完成重新授权。请再点一次授权。");
            report("status","等待在手机重新授权共享。");
        }
    }
    private void renewTicket(){
        long t;do{t=rng.nextLong();}while(t==0L);
        resumeTicket=t;
    }
    private void attachProjection(Intent grant){
        MediaProjection next=getSystemService(MediaProjectionManager.class).getMediaProjection(Activity.RESULT_OK,grant);
        if(next==null)throw new IllegalStateException("没有屏幕共享授权。");
        mp=next;captureVisible=true;
        measure();
        next.registerCallback(new MediaProjection.Callback(){
            @Override public void onStop(){
                if(mp!=next||closing)return;
                boolean fromLock=pausedForLock||deviceLocked();
                if(!fromLock||(!authenticatedControl()&&!reverseRecovering)){
                    finish("Android 已结束共享，配对码已作废。",null);
                    return;
                }
                dropProjection(false);
                synchronized(peers){
                    if(!authenticatedControl()&&!reverseRecovering)return;
                    pausedForLock=true;renewTicket();grantRequired=true;
                }
                updateNotice();
                show("Android 已在锁屏时结束共享。解锁后请在手机上重新授权，原电脑仍已配对。");
                report("status","原电脑仍已配对；解锁后请在手机重新授权共享。");
            }
            @Override public void onCapturedContentResize(int w,int h){
                if(mp==next&&w>0&&h>0&&(sourceW!=w||sourceH!=h)){sourceW=w;sourceH=h;configure();}
            }
            @Override public void onCapturedContentVisibilityChanged(boolean visible){
                if(mp!=next)return;
                captureVisible=visible;
                Video v=peer;if(v!=null)v.sentFrameEpoch=0;
                if(!visible){audioWorker=null;pictureReady=false;TouchService.release();}
                else if(codec!=null&&v!=null&&!grantRequired&&!pausedForLock&&!deviceLocked()){pictureReady=true;updateAudio();key();}
            }
        },media);
    }
    private void dropProjection(boolean stop){
        audioPermission=false;audioRequested=false;audioWorker=null;
        MediaProjection old=mp;mp=null;captureVisible=false;pictureReady=false;
        Video v=peer;if(v!=null){v.sentFrameEpoch=0;v.queue.clear();}
        TouchService.release();
        stopCodec();
        if(vd!=null){try{vd.release();}catch(RuntimeException ignored){}vd=null;}
        if(stop&&old!=null)try{old.stop();}catch(RuntimeException ignored){}
    }
    @Override public void onConfigurationChanged(Configuration c){
        super.onConfigurationChanged(c);
        if(Build.VERSION.SDK_INT<34&&media!=null)media.post(()->{measure();configure();});
    }
    private void measure(){
        WindowManager wm=getSystemService(WindowManager.class);
        if(Build.VERSION.SDK_INT>=30&&wm!=null){
            Rect r=wm.getMaximumWindowMetrics().getBounds();sourceW=r.width();sourceH=r.height();
        }else if(wm!=null){DisplayMetrics dm=new DisplayMetrics();wm.getDefaultDisplay().getRealMetrics(dm);sourceW=dm.widthPixels;sourceH=dm.heightPixels;}
        dpi=getResources().getDisplayMetrics().densityDpi;
    }
    private static boolean realWifi(NetworkCapabilities caps){
        return caps!=null&&caps.hasTransport(NetworkCapabilities.TRANSPORT_WIFI)
                &&caps.hasCapability(NetworkCapabilities.NET_CAPABILITY_NOT_VPN);
    }
    private Network reverseWifi(ReversePair p)throws ReverseFailure{
        ConnectivityManager cm=getSystemService(ConnectivityManager.class);
        if(cm==null)throw new ReverseFailure("CP-REV-WIFI");
        Network activeNet=cm.getActiveNetwork(), selected=null;
        int best=-1;boolean present=false, ambiguous=false;
        for(Network n:cm.getAllNetworks()){
            if(!realWifi(cm.getNetworkCapabilities(n)))continue;
            LinkProperties links=cm.getLinkProperties(n);
            if(links==null)continue;
            for(LinkAddress a:links.getLinkAddresses()){
                InetAddress own=a.getAddress();int prefix=a.getPrefixLength();
                if(!(own instanceof Inet4Address)||!own.isSiteLocalAddress()||prefix<8||prefix>30)continue;
                present=true;
                if(!new android.net.IpPrefix(own,prefix).contains(p.address))continue;
                if(prefix>best||(prefix==best&&n.equals(activeNet)&&!n.equals(selected))){
                    selected=n;best=prefix;ambiguous=false;
                }else if(prefix==best&&!n.equals(selected)&&!selected.equals(activeNet))ambiguous=true;
            }
        }
        if(ambiguous)throw new ReverseFailure("CP-REV-SUBNET");
        if(selected==null)throw new ReverseFailure(present?"CP-REV-SUBNET":"CP-REV-WIFI");
        return selected;
    }
    private static final class ReverseFailure extends Exception {
        final String stage;
        ReverseFailure(String stage){this.stage=stage;}
    }
    private SSLSocket reverseDial(ReversePair p,Network network,SSLContext context,String role)throws Exception{
        if(closing||p!=reverse)throw new ReverseFailure("CP-REV-STOP");
        Socket raw=null;SSLSocket secure=null;boolean ok=false;
        String stage="CP-REV-TCP";
        try{
            raw=network.getSocketFactory().createSocket();
            raw.setTcpNoDelay(true);raw.connect(new InetSocketAddress(p.address,p.port),4500);
            stage="CP-REV-TLS";
            secure=(SSLSocket)context.getSocketFactory().createSocket(raw,p.address.getHostAddress(),p.port,true);
            secure.setSoTimeout(5000);
            synchronized(peers){if(closing||p!=reverse)throw new ReverseFailure("CP-REV-STOP");sockets.add(secure);}
            secure.startHandshake();
            tlsNegotiated=secure.getSession().getProtocol();
            stage="CP-REV-PAIR";
            if(closing||p!=reverse)throw new ReverseFailure("CP-REV-STOP");
            sendLine(secure,"control".equals(role)?object("role",role,"token",p.token,"resume",resumeProof):object("role",role,"token",p.token));
            String ack=line(secure.getInputStream());
            if(ack==null||!"accepted".equals(new JSONObject(ack).optString("event")))throw new ReverseFailure(stage);
            ok=true;return secure;
        }catch(ReverseFailure e){throw e;}
        catch(Exception e){
            if("CP-REV-TCP".equals(stage)&&e instanceof java.net.SocketTimeoutException)stage="CP-REV-TIMEOUT";
            if("CP-REV-TLS".equals(stage)){
                for(Throwable x=e;x!=null;x=x.getCause())if(x instanceof CertificateException){stage="CP-REV-CERT";break;}
            }
            throw new ReverseFailure(stage);
        }finally{if(!ok){if(secure!=null)sockets.remove(secure);close(secure);close(raw);}}
    }
    private static String reverseMessage(Exception e){
        final String stage=e instanceof ReverseFailure?((ReverseFailure)e).stage:"CP-REV-INIT";
        switch(stage){
            case "CP-REV-WIFI":return "[CP-REV-WIFI] 未找到可用的 Wi‑Fi IPv4 网络。";
            case "CP-REV-SUBNET":return "[CP-REV-SUBNET] 电脑配对码的地址未匹配到唯一的 Wi‑Fi 子网，请核对电脑所选网卡。";
            case "CP-REV-TIMEOUT":return "[CP-REV-TIMEOUT] 连接电脑超时，未建立安全握手。";
            case "CP-REV-TCP":return "[CP-REV-TCP] 无法在 Wi‑Fi 上连接电脑监听端口。";
            case "CP-REV-CERT":return "[CP-REV-CERT] 电脑证书未通过验证，没有发送配对凭据。";
            case "CP-REV-TLS":return "[CP-REV-TLS] 电脑安全握手未完成。";
            case "CP-REV-PAIR":return "[CP-REV-PAIR] 安全连接已建立，但电脑未接受配对。";
            case "CP-REV-CONTROL":return "[CP-REV-CONTROL] 已连接的电脑控制通道中断。";
            default:return "[CP-REV-INIT] 未能启动反向配对。";
        }
    }
    // Only idle reads on an authenticated, paused session get extra time.
    // Keep partial lines out of the command parser on a timeout.
    private void readControl(BufferedInputStream input)throws Exception{
        long last=SystemClock.uptimeMillis();
        while(!closing){
            String row;
            try{row=line(input);}
            catch(java.net.SocketTimeoutException timeout){
                if((pausedForLock||grantRequired||deviceLocked())&&SystemClock.uptimeMillis()-last<90000)continue;
                throw timeout;
            }
            if(row==null)return;
            last=SystemClock.uptimeMillis();
            command(new JSONObject(row));
        }
    }
    private void reverseControl(){
        final ReversePair p=reverse;
        if(p==null||closing)return;
        long deadline=0;
        int delay=500;
        while(!closing&&p==reverse){
            SSLSocket s=null;
            try{
                diagnostic="连接诊断：正在通过 Wi‑Fi 联系电脑。";
                Network network=reverseWifi(p);
                SSLContext context=p.context(rng);
                s=reverseDial(p,network,context,"control");
                synchronized(peers){
                    if(closing||p!=reverse)return;
                    if(deadline!=0&&SystemClock.elapsedRealtime()>=deadline)throw new ReverseFailure("CP-REV-TIMEOUT");
                    reverseNetwork=network;reverseContext=context;control=s;reverseRecovering=false;
                }
                s.setSoTimeout(15000);
                diagnostic="连接诊断：电脑证书与配对凭据均已验证。";
                show("电脑已配对；等待画面通道。");
                sendLine(s,reportData("connected",""));
                BufferedInputStream input=new BufferedInputStream(s.getInputStream());
                deadline=0;delay=500;
                readControl(input);
                if(!closing)throw new ReverseFailure("CP-REV-CONTROL");
            }catch(Exception e){
                if(closing)return;
                if(deadline==0&&s!=null&&control==s&&(pausedForLock||grantRequired||deviceLocked())){
                    deadline=SystemClock.elapsedRealtime()+90000;
                    synchronized(peers){
                        reverseRecovering=true;control=null;pictureReady=false;
                        if(peer!=null){close(peer.socket);peer=null;}
                    }
                    TouchService.release();
                    media.post(()->{if(peer==null)stopCodec();});
                    show("锁屏期间连接中断，正在重连原电脑。");
                }
                if(deadline==0||SystemClock.elapsedRealtime()>=deadline){
                    reverseRecovering=false;
                    diagnostic="连接诊断："+reverseMessage(s==null?e:new ReverseFailure("CP-REV-CONTROL"));
                    finish("反向连接已结束，请在电脑重新生成配对码。",null);
                    return;
                }
            }finally{if(s!=null){sockets.remove(s);close(s);}}
            SystemClock.sleep(delay);delay=Math.min(4000,delay*2);
        }
    }
    private void reverseVideo(){
        final ReversePair p;final Network network;final SSLContext context;
        final SSLSocket owner;
        synchronized(peers){
            owner=control;
            if(closing||reverse==null||reverseNetwork==null||reverseContext==null||!videoDial.begin(owner))return;
            p=reverse;network=reverseNetwork;context=reverseContext;
        }
        try{work.execute(()->{
            SSLSocket s=null;
            try{
                s=reverseDial(p,network,context,"video");
                final Video v;
                synchronized(peers){
                    if(!videoDial.finish(owner,control)||closing||reverse!=p)return;
                    if(peer!=null)close(peer.socket);
                    v=new Video(s);peer=v;
                }
                diagnostic="连接诊断：反向控制和画面通道均已验证。";
                try{pumpVideo(v);}finally{clearVideo(v);}
            }catch(Exception e){
                if(s==null){
                    synchronized(peers){
                        if(!videoDial.finish(owner,control)||closing)return;
                    }
                    String why=reverseMessage(e);diagnostic="连接诊断：画面通道 "+why;report("notice","画面通道 "+why);
                }
            }finally{
                if(s!=null){sockets.remove(s);close(s);}
            }
        });}catch(RuntimeException e){synchronized(peers){videoDial.finish(owner,control);}}
    }
    private static Inet4Address lan(android.content.Context context){
        ConnectivityManager cm=context.getSystemService(ConnectivityManager.class);
        if(cm==null)return null;
        Network activeNet=cm.getActiveNetwork();
        Inet4Address fallback=null;boolean ambiguous=false;
        for(Network n:cm.getAllNetworks()){
            if(!realWifi(cm.getNetworkCapabilities(n)))continue;
            LinkProperties l=cm.getLinkProperties(n);
            if(l==null)continue;
            for(LinkAddress a:l.getLinkAddresses()){
                InetAddress ip=a.getAddress();
                if(!(ip instanceof Inet4Address)||!ip.isSiteLocalAddress())continue;
                if(n.equals(activeNet))return (Inet4Address)ip;
                if(fallback==null)fallback=(Inet4Address)ip;
                else if(!fallback.equals(ip))ambiguous=true;
            }
        }
        return ambiguous?null:fallback;
    }
    static String currentLanAddress(android.content.Context context){
        try{Inet4Address address=lan(context);return address==null?null:address.getHostAddress();}catch(RuntimeException ignored){return null;}
    }
    private static String hex(byte[] b){
        StringBuilder s=new StringBuilder();for(byte v:b)s.append(String.format(Locale.US,"%02x",v&255));return s.toString();
    }
    private String secret(){
        byte[] b=new byte[20];rng.nextBytes(b);return hex(b);
    }
    private static synchronized SSLContext security(AtomicReference<String> pin,SecureRandom rng)throws Exception{
        KeyStore ks=KeyStore.getInstance("AndroidKeyStore");ks.load(null);
        if(!ks.containsAlias(KEY_ALIAS)){
            KeyPairGenerator kg=KeyPairGenerator.getInstance(KeyProperties.KEY_ALGORITHM_EC,"AndroidKeyStore");
            kg.initialize(new KeyGenParameterSpec.Builder(KEY_ALIAS,KeyProperties.PURPOSE_SIGN|KeyProperties.PURPOSE_VERIFY)
                .setAlgorithmParameterSpec(new ECGenParameterSpec("secp256r1"))
                // Conscrypt sends the already-hashed TLS handshake to NONEwithECDSA.
                // The key is dedicated to our local TLS server; no other signing use.
                .setDigests(KeyProperties.DIGEST_NONE,KeyProperties.DIGEST_SHA256,KeyProperties.DIGEST_SHA384)
                .setCertificateSubject(new X500Principal("CN=ClearPhone Local Pairing")).build());
            kg.generateKeyPair();
        }
        KeyStore.PrivateKeyEntry k=(KeyStore.PrivateKeyEntry)ks.getEntry(KEY_ALIAS,null);
        X509Certificate certificate=(X509Certificate)k.getCertificate();
        pin.set(hex(MessageDigest.getInstance("SHA-256").digest(certificate.getEncoded())));
        tlsFingerprint=pin.get();
        X509ExtendedKeyManager km=new X509ExtendedKeyManager(){
            private boolean matches(String t){return t==null||t.toUpperCase(Locale.US).contains("EC");}
            @Override public String[] getServerAliases(String t,Principal[] i){return matches(t)?new String[]{KEY_ALIAS}:null;}
            @Override public String chooseServerAlias(String t,Principal[] i,Socket s){return matches(t)?KEY_ALIAS:null;}
            @Override public String chooseEngineServerAlias(String t,Principal[] i,SSLEngine s){return matches(t)?KEY_ALIAS:null;}
            @Override public String[] getClientAliases(String t,Principal[] i){return null;}
            @Override public String chooseClientAlias(String[] t,Principal[] i,Socket s){return null;}
            @Override public X509Certificate[] getCertificateChain(String a){return KEY_ALIAS.equals(a)?new X509Certificate[]{certificate}:null;}
            @Override public PrivateKey getPrivateKey(String a){return KEY_ALIAS.equals(a)?k.getPrivateKey():null;}
        };
        SSLContext sc=SSLContext.getInstance("TLS");sc.init(new KeyManager[]{km},null,rng);return sc;
    }

    // Check the actual Android provider, not merely whether the certificate was generated.
    // Loopback only, using the same server key and a client trust manager bound to its fingerprint.
    // No pairing secret exists yet, and no unverified peer gets a cleartext or bypass path.
    private static void tlsProbe(SSLContext server, String pin,String version)throws Exception{
        final InetAddress loop=InetAddress.getByName("127.0.0.1");
        X509TrustManager trust=new X509TrustManager(){
            @Override public void checkClientTrusted(X509Certificate[] c,String x)throws CertificateException{throw new CertificateException("unexpected client certificate");}
            @Override public X509Certificate[] getAcceptedIssuers(){return new X509Certificate[0];}
            @Override public void checkServerTrusted(X509Certificate[] c,String x)throws CertificateException{
                if(c==null||c.length!=1)throw new CertificateException("unexpected certificate chain");
                try {
                    c[0].checkValidity();
                    if(!pin.equals(hex(MessageDigest.getInstance("SHA-256").digest(c[0].getEncoded()))))
                        throw new CertificateException("peer fingerprint mismatch");
                }catch(CertificateException e){throw e;}catch(Exception e){throw new CertificateException(e);}
            }
        };
        SSLContext client=SSLContext.getInstance("TLS");client.init(null,new X509TrustManager[]{trust},null);
        try(SSLServerSocket serverSock=(SSLServerSocket)server.getServerSocketFactory().createServerSocket()){
            serverSock.setSoTimeout(3000);serverSock.setEnabledProtocols(new String[]{version});
            serverSock.bind(new InetSocketAddress(loop,0),1);
            FutureTask<Void> run=new FutureTask<>(()->{
                try(SSLSocket inside=(SSLSocket)serverSock.accept()){
                    inside.setSoTimeout(3000);inside.startHandshake();
                    if(inside.getInputStream().read()!=41)throw new EOFException("TLS check request");
                    inside.getOutputStream().write(73);inside.getOutputStream().flush();
                }return null;
            });
            Thread check=new Thread(run,"ClearPhone-TLS-Check");check.setDaemon(true);check.start();
            try(SSLSocket outside=(SSLSocket)client.getSocketFactory().createSocket()){
                outside.setEnabledProtocols(new String[]{version});outside.setSoTimeout(3000);
                outside.connect(new InetSocketAddress(loop,serverSock.getLocalPort()),2000);outside.startHandshake();
                outside.getOutputStream().write(41);outside.getOutputStream().flush();
                if(outside.getInputStream().read()!=73)throw new EOFException("TLS check response");
                run.get(4,TimeUnit.SECONDS);
            }
        }
    }
    static final long INVITATION_TTL=90000;
    private static final Object inviteLock=new Object();
    private static Invite pendingInvite;
    private String requestedInvitation;
    private static final class Invite{
        final SSLServerSocket socket;final String code,secret;final long deadline;
        Invite(SSLServerSocket s,String c,String k){socket=s;code=c;secret=k;deadline=SystemClock.elapsedRealtime()+INVITATION_TTL;}
    }
    static void prepareInvitation(android.content.Context c,java.util.function.Consumer<String> callback){
        final android.content.Context app=c.getApplicationContext();
        Handler main=new Handler(android.os.Looper.getMainLooper());
        new Thread(()->{
            Invite invite=null;
            try{invite=boundInvitation(app);}catch(Exception ignored){}
            final Invite ready=invite;
            main.post(()->{
                if(ready==null||active){if(ready!=null)close(ready.socket);callback.accept(null);return;}
                synchronized(inviteLock){if(pendingInvite!=null)close(pendingInvite.socket);pendingInvite=ready;}
                main.postDelayed(()->expireInvitation(ready.code),INVITATION_TTL);
                callback.accept(ready.code);
            });
        },"ClearPhone-Prepare-LAN").start();
    }
    static void expireInvitation(String code){
        if(code==null)return;
        synchronized(inviteLock){
            if(pendingInvite!=null&&code.equals(pendingInvite.code)){close(pendingInvite.socket);pendingInvite=null;}
        }
    }
    static boolean invitationIsPending(String code){
        synchronized(inviteLock){return code!=null&&pendingInvite!=null&&code.equals(pendingInvite.code)&&SystemClock.elapsedRealtime()<pendingInvite.deadline;}
    }
    private static Invite takeInvitation(String code){
        if(code==null)return null;
        synchronized(inviteLock){
            Invite result=pendingInvite;
            if(result==null||!code.equals(result.code))return null;
            pendingInvite=null;
            if(SystemClock.elapsedRealtime()>=result.deadline){close(result.socket);return null;}
            return result;
        }
    }
    private static Invite boundInvitation(android.content.Context app)throws Exception{
        Inet4Address ip=lan(app);
        if(ip==null)throw new IllegalStateException("手机需连接有明确私有 IPv4 地址的 Wi‑Fi。");
        SecureRandom rng=new SecureRandom();
        AtomicReference<String> pin=new AtomicReference<>();
        SSLContext context=security(pin,rng);
        ArrayList<String> protocols=new ArrayList<>();
        for(String version:new String[]{"TLSv1.3","TLSv1.2"})
            try{tlsProbe(context,pin.get(),version);protocols.add(version);}catch(Exception ignored){}
        if(protocols.isEmpty())throw new IllegalStateException("安全握手不可用。");
        SSLServerSocket ss=(SSLServerSocket)context.getServerSocketFactory().createServerSocket();
        try{
            ss.setEnabledProtocols(protocols.toArray(new String[0]));ss.bind(new InetSocketAddress(ip,PORT),6);
            byte[] bytes=new byte[20];rng.nextBytes(bytes);String secret=hex(bytes);
            return new Invite(ss,"CP02|"+ip.getHostAddress()+"|"+ss.getLocalPort()+"|"+pin.get()+"|"+secret,secret);
        }catch(Exception e){close(ss);throw e;}
    }
    private void listen(){
        try{
            Invite invite=requestedInvitation==null?boundInvitation(this):takeInvitation(requestedInvitation);
            if(invite==null){finish("配对码已失效，请重新生成。",null);return;}
            SSLServerSocket ss=invite.socket;
            synchronized(peers){
                if(closing){close(ss);return;}
                listener=ss;token=invite.secret;pairCode=invite.code;
                diagnostic="连接诊断：本机安全握手自检通过。";
                show("等待你的电脑配对。");
            }
            // The same short invitation still expires if consent already returned
            // but no PC authenticated. An accepted control session is not expired.
            ui.postDelayed(()->{
                synchronized(peers){
                    if(!closing&&listener==ss&&control==null&&invite.secret.equals(token))
                        finish("配对码已过期，请重新生成。",null);
                }
            },Math.max(0,invite.deadline-SystemClock.elapsedRealtime()));
            while(!closing){
                SSLSocket s=(SSLSocket)ss.accept();
                synchronized(peers){
                    if(closing||!s.getInetAddress().isSiteLocalAddress()){close(s);continue;}
                    s.setTcpNoDelay(true);s.setSoTimeout(5500);sockets.add(s);
                }
                try{work.execute(()->client(s));}catch(RuntimeException e){sockets.remove(s);close(s);}
            }
        }catch(Exception e){if(!closing){diagnostic="连接诊断：[CP-PHONE-LISTEN] 手机配对服务未启动。";finish("无法开启配对："+shortError(e),null);}}
    }
    private static String line(InputStream in)throws Exception{
        ByteArrayOutputStream b=new ByteArrayOutputStream();
        for(int i=0;i<4096;i++){
            int x;
            try{x=in.read();}catch(java.net.SocketTimeoutException timeout){
                if(i!=0)throw new EOFException("Incomplete control message");
                throw timeout;
            }
            if(x<0){if(i==0)return null;throw new EOFException();}
            if(x=='\n')return b.toString(StandardCharsets.UTF_8.name());
            if(x!='\r')b.write(x);
        }throw new IllegalArgumentException("超长控制消息。");
    }
    private static String shortError(Throwable e){String m=e.getMessage();if(m==null||m.trim().isEmpty())return e.getClass().getSimpleName();return m.length()>120?m.substring(0,120):m;}
    private static JSONObject object(Object... p){
        JSONObject o=new JSONObject();
        try{for(int i=0;i<p.length;i+=2)o.put((String)p[i],p[i+1]);}catch(Exception ignored){}
        return o;
    }
    private static void sendLine(SSLSocket s,JSONObject j)throws Exception{
        if(s==null||s.isClosed())return;
        synchronized(s){OutputStream o=s.getOutputStream();o.write((j.toString()+"\n").getBytes(StandardCharsets.UTF_8));o.flush();}
    }
    private JSONObject reportData(String event,String msg){boolean ready=acceptingTouch();return object("event",event,"epoch",epoch,"audioAllowed",audioPermission,"touch",ready,"nav",ready,"tap",ready,"stroke",ready,"liveDrag",ready,"touchSlopPx",touchSlop(),"longPressMs",android.view.ViewConfiguration.getLongPressTimeout(),"locked",deviceLocked(),"grantRequired",grantRequired,"message",msg,"controlMessage",ready?"":touchStatusMessage());}
    private void report(String event,String msg){
        SSLSocket s=control;if(s==null)return;
        try{work.execute(()->{try{sendLine(s,reportData(event,msg));}catch(Exception ignored){}});}catch(RuntimeException ignored){}
    }
    private void client(SSLSocket s){
        Video mine=null;boolean owner=false,handshaken=false,authenticated=false;
        try{
            if(closing)return;
            s.startHandshake();handshaken=true;
            tlsNegotiated=s.getSession().getProtocol();
            if(closing)return;
            BufferedInputStream input=new BufferedInputStream(s.getInputStream());
            String a=line(input);if(a==null)return;
            JSONObject conf=new JSONObject(a);
            final String expected=token;
            if(closing||expected.isEmpty())return;
            if(!MessageDigest.isEqual(conf.optString("token").getBytes(StandardCharsets.US_ASCII),expected.getBytes(StandardCharsets.US_ASCII))){
                if(control==null&&!closing)diagnostic="连接诊断：[CP-PAIR-DENIED] TLS 已通过，配对码未被接受。";
                sendLine(s,object("event","rejected"));return;
            }
            authenticated=true;
            String role=conf.optString("role");
            if("control".equals(role)){
                synchronized(peers){
                    if(closing||!expected.equals(token))return;
                    // A new computer cannot reclaim this code before the old session is invalidated.
                    if(control!=null){sendLine(s,reportData("rejected","已有电脑连接。"));return;}
                    control=s;owner=true;
                    diagnostic="连接诊断：控制通道已通过 TLS 和配对验证。";
                    show("电脑已配对；等待画面通道。");
                }
                s.setSoTimeout(15000);
                sendLine(s,reportData("connected",""));
                readControl(input);
            }else if("video".equals(role)){
                synchronized(peers){
                    if(closing||!expected.equals(token)||control==null||control.isClosed()||!control.getInetAddress().equals(s.getInetAddress()))return;
                    if(peer!=null)close(peer.socket);
                    mine=new Video(s);peer=mine;
                    diagnostic="连接诊断：控制与画面通道均已通过验证。";
                }
                pumpVideo(mine);
            }
        }catch(Exception e){
            if(!closing&&!handshaken&&control==null)
                diagnostic="连接诊断：[CP-REMOTE-TLS] 已收到连接，但对方 TLS 握手未完成（"+e.getClass().getSimpleName()+"）。";
            else if(!closing&&handshaken&&!authenticated&&control==null)
                diagnostic="连接诊断：[CP-PAIR-READ] TLS 已完成，但没有收到完整配对请求。";
        }finally{
            if(owner)finish("电脑已断开，共享已结束，配对码已作废。",s);
            sockets.remove(s);close(s);
            if(mine!=null)clearVideo(mine);
        }
    }
    private void pumpVideo(Video mine)throws Exception{
        mine.socket.setSoTimeout(0);
        media.post(this::configure);
        DataOutputStream out=new DataOutputStream(new BufferedOutputStream(mine.socket.getOutputStream(),64*1024));
        while(!closing&&peer==mine&&control!=null){
            byte[] p=mine.queue.poll(2,TimeUnit.SECONDS);
            if(closing||peer!=mine||control==null)break;
            // Static screens can legitimately produce no frames; keepalive is not a video frame.
            boolean canSend=p!=null&&!grantRequired&&!pausedForLock&&!deviceLocked()&&ByteBuffer.wrap(p).getInt(1)==epoch;
            if(!canSend||p[0]==4&&!canStreamAudio())
                p=packet(3,epoch,0,new byte[0]);
            mine.checkWriter=true;mine.writeStarted=SystemClock.elapsedRealtime();
            out.writeInt(p.length);out.write(p);out.flush();mine.checkWriter=false;
            if((p[0]==1||p[0]==2)&&captureVisible&&!grantRequired&&!pausedForLock&&peer==mine)
                mine.sentFrameEpoch=ByteBuffer.wrap(p).getInt(1);
        }
    }
    private void clearVideo(Video mine){
        synchronized(peers){
            if(peer!=mine)return;
            peer=null;pictureReady=false;
        }
        TouchService.release();
        media.post(()->{if(peer==null)stopCodec();});
    }
    private int touchSlop(){return Math.max(1,android.view.ViewConfiguration.get(this).getScaledTouchSlop());}
    private static double normalized(JSONObject o,String k){
        Object value=o.opt(k);
        if(!(value instanceof Number))return Double.NaN;
        double x=((Number)value).doubleValue();return Double.isFinite(x)&&x>=0&&x<=1?x:Double.NaN;
    }
    private void command(JSONObject req){
        if(closing)return;
        switch(req.optString("type")){
            case "ping":try{boolean ready=acceptingTouch();sendLine(control,object("event","keepalive","epoch",epoch,"drops",drops,"audioAllowed",audioPermission,"touch",ready,"nav",ready,"tap",ready,"stroke",ready,"liveDrag",ready,"touchSlopPx",touchSlop(),"longPressMs",android.view.ViewConfiguration.getLongPressTimeout(),"locked",deviceLocked(),"grantRequired",grantRequired,"controlMessage",ready?"":touchStatusMessage()));}catch(Exception ignored){}break;
            case "audio":{
                boolean enabled=req.optBoolean("enabled",false);
                media.post(()->{audioRequested=enabled&&audioPermission;updateAudio();});break;
            }
            case "end-session":finish("电脑已结束投屏。",control);break;
            case "sync":media.post(this::key);break;
            case "video":reverseVideo();break;
            case "config":{
                int f=req.optInt("fps",0);String q=req.optString("quality");
                if((f!=30&&f!=60&&f!=120)||!("native".equals(q)||"4k".equals(q)||"2k".equals(q)||"1080p".equals(q)||"720p".equals(q)))return;
                media.post(()->{if(f!=requested||!q.equals(quality)||codec==null){requested=f;quality=q;configure();}});break;
            }
            case "nav":{
                String action=req.optString("action");
                int gen=req.optInt("epoch",-1);
                if(("back".equals(action)||"home".equals(action)||"recents".equals(action))&&acceptingTouch(gen))
                    TouchService.navigate(action,gen);
                break;
            }
            case "touch":{
                String kind=req.optString("kind");
                int gen=req.optInt("epoch",-1);
                if(gen!=epoch)return;
                if("cancel".equals(kind)){TouchService.release();return;}
                if(!acceptingTouch(gen))return;
                if("keep".equals(kind)){TouchService.send(kind,0,0,gen,true);return;}
                int w=sourceW,h=sourceH;if(w<2||h<2)return;
                if("swipe".equals(kind)){
                    org.json.JSONArray raw=req.optJSONArray("points");Object value=req.opt("durationMs");
                    if(raw==null||raw.length()<2||raw.length()>32||!(value instanceof Number))return;
                    double duration=((Number)value).doubleValue();
                    if(!Double.isFinite(duration)||duration<1||duration>10000)return;
                    double[] xy=new double[raw.length()*2];
                    for(int j=0;j<raw.length();j++){
                        JSONObject point=raw.optJSONObject(j);if(point==null)return;
                        xy[2*j]=normalized(point,"x");xy[2*j+1]=normalized(point,"y");
                    }
                    TouchService.swipe(xy,w,h,(int)Math.round(duration),gen);return;
                }
                double x=normalized(req,"x"),y=normalized(req,"y");
                if(!Double.isFinite(x)||!Double.isFinite(y))return;
                if("hold-start".equals(kind)||"drag-start".equals(kind)){
                    boolean drag="drag-start".equals(kind);
                    double x0=drag?normalized(req,"fromX"):x,y0=drag?normalized(req,"fromY"):y;
                    if(!Double.isFinite(x0)||!Double.isFinite(y0))return;
                    float ax=(float)(x0*(w-1)),ay=(float)(y0*(h-1)),bx=(float)(x*(w-1)),by=(float)(y*(h-1));
                    if(drag&&!StrokePlan.liveDelta(ax,ay,bx,by,touchSlop()))return;
                    TouchService.liveStart(ax,ay,bx,by,gen,drag);return;
                }
                if(!"hold".equals(kind)&&!"tap".equals(kind)&&!"down".equals(kind)&&!"move".equals(kind)&&!"up".equals(kind))return;
                TouchService.send(kind,(int)Math.round(x*(w-1)),(int)Math.round(y*(h-1)),gen,req.optBoolean("lease",false));break;
            }
        }
    }

    private static int alignment(int value,int align){return value-value%Math.max(2,align);}
    private static final class Choice{
        final String codec;final int w,h,f;
        Choice(String c,int w,int h,int f){codec=c;this.w=w;this.h=h;this.f=f;}
    }
    private ArrayList<Choice> choices(boolean allowSoftware){
        int longCap=0, shortCap=0;
        switch(quality) {case "4k":longCap=3840;shortCap=2160;break;case "2k":longCap=2560;shortCap=1440;break;case "1080p":longCap=1920;shortCap=1080;break;case "720p":longCap=1280;shortCap=720;break;}
        double scale=longCap==0?1:Math.min(1,Math.min((double)longCap/Math.max(sourceW,sourceH),(double)shortCap/Math.min(sourceW,sourceH)));
        ArrayList<Choice> out=new ArrayList<>();
        for(int f:new int[]{120,60,30})if(f<=requested){
            for(MediaCodecInfo co:new MediaCodecList(MediaCodecList.REGULAR_CODECS).getCodecInfos()){
                if(!co.isEncoder()||co.isAlias()||(!allowSoftware&&!co.isHardwareAccelerated()))continue;
                try{
                    MediaCodecInfo.CodecCapabilities c=co.getCapabilitiesForType(MIME);MediaCodecInfo.VideoCapabilities v=c.getVideoCapabilities();
                    boolean surf=false;for(int format:c.colorFormats) if(format==MediaCodecInfo.CodecCapabilities.COLOR_FormatSurface)surf=true;
                    if(v==null||!surf)continue;
                    int w=alignment((int)(sourceW*scale),v.getWidthAlignment()),h=alignment((int)(sourceH*scale),v.getHeightAlignment());
                    if(w<=0||h<=0||!v.areSizeAndRateSupported(w,h,f))continue;
                    java.util.List<MediaCodecInfo.VideoCapabilities.PerformancePoint> p=v.getSupportedPerformancePoints();
                    if(p!=null&&!p.isEmpty()){
                        MediaCodecInfo.VideoCapabilities.PerformancePoint target=new MediaCodecInfo.VideoCapabilities.PerformancePoint(w,h,f);
                        boolean covers=false;for(MediaCodecInfo.VideoCapabilities.PerformancePoint pt:p)if(pt.covers(target)){covers=true;break;}
                        if(!covers)continue;
                    }
                    out.add(new Choice(co.getName(),w,h,f));
                }catch(IllegalArgumentException ignored){}
            }
        }
        return out;
    }
    private ArrayList<Choice> choices(){
        ArrayList<Choice> hardware=choices(false);
        return hardware.isEmpty()?choices(true):hardware;
    }
    private void configure(){
        if(closing||mp==null||peer==null||sourceW<=0||sourceH<=0||grantRequired||pausedForLock||deviceLocked())return;
        ArrayList<Choice> items=choices();
        if(items.isEmpty()){report("notice","没有支持该分辨率的 H.264 硬件编码档；不会自动降低画质。");return;}
        pictureReady=false;TouchService.release();stopCodec();
        String fail="未知原因";
        for(Choice c:items){
            MediaCodec temp=null;Surface in=null;
            try{
                final int gen=epoch+1;
                int bitRate=(int)Math.min(28000000,Math.max(3500000,(long)(c.w*(double)c.h*c.f*0.075)));
                temp=MediaCodec.createByCodecName(c.codec);
                MediaFormat fmt=MediaFormat.createVideoFormat(MIME,c.w,c.h);
                fmt.setInteger(MediaFormat.KEY_COLOR_FORMAT,MediaCodecInfo.CodecCapabilities.COLOR_FormatSurface);
                fmt.setInteger(MediaFormat.KEY_BIT_RATE,bitRate);
                fmt.setInteger(MediaFormat.KEY_FRAME_RATE,c.f);
                fmt.setInteger(MediaFormat.KEY_I_FRAME_INTERVAL,1);
                fmt.setInteger(MediaFormat.KEY_MAX_B_FRAMES,0);
                fmt.setFloat(MediaFormat.KEY_MAX_FPS_TO_ENCODER,c.f);
                fmt.setInteger(MediaFormat.KEY_PRIORITY,0);
                temp.setCallback(new MediaCodec.Callback(){
                    @Override public void onInputBufferAvailable(MediaCodec m,int n){}
                    @Override public void onOutputBufferAvailable(MediaCodec m,int n,MediaCodec.BufferInfo bi){output(m,n,bi,gen);}
                    @Override public void onOutputFormatChanged(MediaCodec m,MediaFormat f){
                        if(m!=codec||gen!=epoch)return;
                        ByteBuffer a=f.getByteBuffer("csd-0"),b=f.getByteBuffer("csd-1");
                        extra=join(annex(bytes(a)),annex(bytes(b)));
                    }
                    @Override public void onError(MediaCodec m,MediaCodec.CodecException e){
                        if(m==codec){stopCodec();report("notice","编码器停止："+shortError(e));}
                    }
                },media);
                temp.configure(fmt,null,null,MediaCodec.CONFIGURE_FLAG_ENCODE);in=temp.createInputSurface();temp.start();
                if(vd==null)vd=mp.createVirtualDisplay("ClearPhone",c.w,c.h,dpi,DisplayManager.VIRTUAL_DISPLAY_FLAG_AUTO_MIRROR,in,null,media);
                else{vd.resize(c.w,c.h,dpi);vd.setSurface(in);}
                if(vd==null)throw new IllegalStateException("Android 没有创建采集显示。");
                codec=temp;surface=in;epoch=gen;extra=new byte[0];chosen=c.f;lastSync=0;
                activeFrameLimit=c.f;
                Video v=peer;if(v==null){stopCodec();return;}
                JSONObject j=object("sourceW",sourceW,"sourceH",sourceH,"width",c.w,"height",c.h,"requested",requested,"chosen",c.f,"codec","h264");
                byte[] descriptor=packet(0,gen,0,j.toString().getBytes(StandardCharsets.UTF_8));
                synchronized(v){v.info=descriptor;v.queue.clear();v.queue.offer(descriptor);v.awaitKey=true;}
                pictureReady=true;updateAudio();
                show("正在共享 · "+c.w+" × "+c.h+"，编码上限 "+c.f+" 帧。");
                report("status",c.f<requested?"保持所选画质，编码上限降至 "+c.f+" 帧。":"");
                key();return;
            }catch(Exception e){fail=shortError(e);if(in!=null)in.release();if(temp!=null)try{temp.release();}catch(Exception ignored){}}
        }
        report("notice","无法开始该档位（未降低画质）："+fail);
    }
    private void key(){
        long now=SystemClock.elapsedRealtime();
        if(codec!=null&&now-lastSync>300)try{
            lastSync=now;Bundle b=new Bundle();b.putInt(MediaCodec.PARAMETER_KEY_REQUEST_SYNC_FRAME,0);codec.setParameters(b);
        }catch(Exception ignored){}
    }
    private static byte[] bytes(ByteBuffer b){if(b==null)return new byte[0];ByteBuffer v=b.duplicate();byte[] out=new byte[v.remaining()];v.get(out);return out;}
    private static byte[] join(byte[] a,byte[] b){if(a.length==0)return b;if(b.length==0)return a;byte[] c=new byte[a.length+b.length];System.arraycopy(a,0,c,0,a.length);System.arraycopy(b,0,c,a.length,b.length);return c;}
    private static final byte[] START_CODE=new byte[]{0,0,0,1};
    private static byte[] annex(byte[] p){
        if(p.length<1)return p;
        if(p.length>3&&p[0]==0&&p[1]==0&&(p[2]==1||(p[2]==0&&p[3]==1)))return p;
        if(p.length>7&&p[0]==1)try{
            ByteArrayOutputStream t=new ByteArrayOutputStream();int i=6,groups=p[5]&31;
            for(int count=0;count<2;count++){
                if(count==1)groups=p[i++]&255;
                for(int j=0;j<groups;j++){
                    int n=(p[i]&255)*256+(p[i+1]&255);i+=2;if(n<=0||i+n>p.length)throw new IllegalArgumentException();
                    t.write(START_CODE);t.write(p,i,n);i+=n;
                }
            }
            if(t.size()>0)return t.toByteArray();
        }catch(Exception ignored){}
        try{
            ByteArrayOutputStream s=new ByteArrayOutputStream();int i=0;
            while(i+4<=p.length){
                int n=ByteBuffer.wrap(p,i,4).getInt();i+=4;
                if(n<=0||n>p.length-i)throw new IllegalArgumentException();
                s.write(START_CODE);s.write(p,i,n);i+=n;
            }
            if(i==p.length&&s.size()>0)return s.toByteArray();
        }catch(Exception ignored){}
        return join(START_CODE,p);
    }
    private static byte[] packet(int kind,int e,long pts,byte[] d){
        return ByteBuffer.allocate(13+d.length).put((byte)kind).putInt(e).putLong(pts).put(d).array();
    }
    private void output(MediaCodec m,int n,MediaCodec.BufferInfo bi,int gen){
        try{
            if(pausedForLock||m!=codec||gen!=epoch||bi.size<=0||bi.size>=MAX_PACKET-8192)return;
            ByteBuffer buf=m.getOutputBuffer(n);if(buf==null)return;
            buf.position(bi.offset);buf.limit(bi.offset+bi.size);byte[] d=annex(bytes(buf));
            if((bi.flags&MediaCodec.BUFFER_FLAG_CODEC_CONFIG)!=0){extra=d;return;}
            boolean k=(bi.flags&MediaCodec.BUFFER_FLAG_KEY_FRAME)!=0;
            Video v=peer;if(v==null)return;
            synchronized(v){
                if(v.awaitKey&&!k)return;
                byte[] payload=k?join(extra,d):d;
                if(!v.queue.offer(packet(k?1:2,gen,bi.presentationTimeUs,payload))){
                    drops++;v.queue.clear();if(v.info!=null)v.queue.offer(v.info);
                    v.awaitKey=true;if(!k){key();return;}
                    v.queue.offer(packet(1,gen,bi.presentationTimeUs,payload));
                }
                if(k)v.awaitKey=false;
            }
            if(v.checkWriter&&SystemClock.elapsedRealtime()-v.writeStarted>4000)close(v.socket);
        }catch(RuntimeException ignored){}finally{try{m.releaseOutputBuffer(n,false);}catch(RuntimeException ignored){}}
    }
    private static final class Video{
        final SSLSocket socket;final ArrayBlockingQueue<byte[]> queue=new ArrayBlockingQueue<>(5);
        volatile boolean checkWriter;volatile long writeStarted;volatile int sentFrameEpoch;
        byte[] info;boolean awaitKey=true;
        Video(SSLSocket s){socket=s;}
    }
    private void stopCodec(){
        audioWorker=null;
        pictureReady=false;
        if(vd!=null)try{vd.setSurface(null);}catch(RuntimeException ignored){}
        MediaCodec old=codec;codec=null;
        if(old!=null){try{old.stop();}catch(RuntimeException ignored){}try{old.release();}catch(RuntimeException ignored){}}
        Surface t=surface;surface=null;if(t!=null)t.release();
    }
    @Override public void onDestroy(){
        synchronized(peers){closing=true;active=false;allowTouch=false;grantRequired=false;pausedForLock=false;resumeTicket=0;pairCode="";token="";reverse=null;reverseNetwork=null;reverseContext=null;pictureReady=false;current=null;startedAt=0;activeFrameLimit=0;tlsNegotiated="";MirrorService.pausedForLock=false;}
        TouchService.release();
        close(listener);synchronized(sockets){for(SSLSocket s:sockets)close(s);}
        work.shutdownNow();
        if(media!=null)media.removeCallbacks(watchLock);
        if(media!=null)media.post(()->{
            dropProjection(true);
            mt.quitSafely();
        });
        stopForeground(STOP_FOREGROUND_REMOVE);
        if(status.startsWith("正在")||status.startsWith("等待")||status.startsWith("电脑已配对"))show("已停止共享。");
        super.onDestroy();
    }
}
