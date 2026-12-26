package net.clearphone.mirror;

import android.content.Context;
import android.net.ConnectivityManager;
import android.net.IpPrefix;
import android.net.LinkAddress;
import android.net.LinkProperties;
import android.net.Network;
import android.net.NetworkCapabilities;
import android.os.SystemClock;

import org.json.JSONObject;
import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.net.DatagramPacket;
import java.net.DatagramSocket;
import java.net.Inet4Address;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.net.SocketTimeoutException;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.security.SecureRandom;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import javax.net.ssl.SSLSocket;

/** Foreground-only Wi-Fi discovery. Offers identify a computer, never authorize sharing. */
final class LanDiscovery {
    private static final int PORT = 47731;
    private static final String ZERO_TOKEN = "0000000000000000000000000000000000000000";
    private static final SecureRandom RANDOM = new SecureRandom();

    static boolean askBeforeConnect(Context context) {
        return context.getSharedPreferences("sharing_preferences", Context.MODE_PRIVATE)
                .getBoolean("ask_before_connect", false);
    }

    private static String hex(byte[] bytes) {
        StringBuilder s = new StringBuilder();
        for (byte b : bytes) s.append(String.format(Locale.US, "%02x", b & 255));
        return s.toString();
    }
    static String newRequestId() {
        byte[] b = new byte[16]; RANDOM.nextBytes(b); return hex(b);
    }
    static String check(String pin, String id) {
        try {
            String h = hex(MessageDigest.getInstance("SHA-256").digest(
                    (pin + ":" + id).getBytes(StandardCharsets.US_ASCII)))
                    .substring(0, 12).toUpperCase(Locale.US);
            return h.substring(0, 4) + " " + h.substring(4, 8) + " " + h.substring(8);
        } catch (Exception impossible) { throw new IllegalStateException(impossible); }
    }
    private static final class Wifi {
        final Network network; final Inet4Address ip; final int prefix;
        Wifi(Network n, Inet4Address a, int p) { network=n; ip=a; prefix=p; }
        boolean contains(InetAddress remote) {
            return remote instanceof Inet4Address && remote.isSiteLocalAddress()
                    && !ip.equals(remote) && new IpPrefix(ip, prefix).contains(remote);
        }
        InetAddress broadcast() throws Exception {
            byte[] a=ip.getAddress();
            int value=0; for(byte b:a) value=(value<<8)|(b&255);
            value |= (1 << (32-prefix))-1;
            return InetAddress.getByAddress(new byte[]{(byte)(value>>>24),(byte)(value>>>16),(byte)(value>>>8),(byte)value});
        }
    }
    private static Wifi wifi(Context c) {
        ConnectivityManager cm=c.getSystemService(ConnectivityManager.class);
        if(cm==null)return null;
        String own=MirrorService.currentLanAddress(c);
        if(own==null)return null;
        Wifi chosen=null;
        for(Network n:cm.getAllNetworks()){
            NetworkCapabilities caps=cm.getNetworkCapabilities(n);
            if(caps==null||!caps.hasTransport(NetworkCapabilities.TRANSPORT_WIFI)
                    ||!caps.hasCapability(NetworkCapabilities.NET_CAPABILITY_NOT_VPN))continue;
            LinkProperties links=cm.getLinkProperties(n);if(links==null)continue;
            for(LinkAddress a:links.getLinkAddresses()){
                if(!(a.getAddress() instanceof Inet4Address)||!own.equals(a.getAddress().getHostAddress())
                        ||a.getPrefixLength()<8||a.getPrefixLength()>30)continue;
                if(chosen!=null&&!chosen.network.equals(n))return null;
                chosen=new Wifi(n,(Inet4Address)a.getAddress(),a.getPrefixLength());
            }
        }
        return chosen;
    }

    static final class Device {
        final String name,address,pin;
        String invite="",presence="";
        final int port;
        Device(String n,String a,int p,String f){name=n;address=a;port=p;pin=f;}
        String code(String token){return "CP03R|"+address+"|"+port+"|"+pin+"|"+token;}
    }
    static List<Device> find(Context c, String presence) throws Exception {
        Wifi w=wifi(c);
        List<Device> empty=new ArrayList<>();
        if(w==null)return empty;
        String nonce=newRequestId();
        byte[] query=("CP-DISCOVER-1|"+nonce).getBytes(StandardCharsets.US_ASCII);
        String model=android.os.Build.MODEL.replaceAll("[\\p{Cc}\\p{Cf}|]","").trim();
        if(model.isEmpty())model="Android";
        byte[] announce=("CP-PHONE-1|"+nonce+"|"+presence+"|"+model.substring(0, Math.min(64,model.length())))
                .getBytes(StandardCharsets.UTF_8);
        LinkedHashMap<String,Device> found=new LinkedHashMap<>();
        try(DatagramSocket socket=new DatagramSocket(null)){
            w.network.bindSocket(socket);
            socket.bind(new InetSocketAddress(w.ip,0));socket.setBroadcast(true);
            // A Windows mobile hotspot can be the local gateway. Some hotspot
            // drivers suppress directed broadcasts but still accept unicast.
            LinkProperties links=c.getSystemService(ConnectivityManager.class).getLinkProperties(w.network);
            if(links!=null)for(android.net.RouteInfo route:links.getRoutes()){
                InetAddress gateway=route.getGateway();
                if(route.isDefaultRoute() && w.contains(gateway)){
                    try{socket.send(new DatagramPacket(announce,announce.length,gateway,PORT));}
                    catch(java.io.IOException ignored){}
                    break;
                }
            }
            long deadline=SystemClock.elapsedRealtime()+1900;
            for(int attempt=0;attempt<2;attempt++){
                socket.send(new DatagramPacket(announce,announce.length,w.broadcast(),PORT));
                socket.send(new DatagramPacket(query,query.length,w.broadcast(),PORT));
                long until=attempt==0?deadline-900:deadline;
                while(SystemClock.elapsedRealtime()<until&&found.size()<16){
                    socket.setSoTimeout((int)Math.max(1,until-SystemClock.elapsedRealtime()));
                    byte[] buffer=new byte[1024];DatagramPacket packet=new DatagramPacket(buffer,buffer.length);
                    try{socket.receive(packet);}catch(SocketTimeoutException done){break;}
                    if(!w.contains(packet.getAddress())||packet.getPort()!=PORT||packet.getLength()>=buffer.length)continue;
                    try{
                        JSONObject o=new JSONObject(new String(buffer,0,packet.getLength(),StandardCharsets.UTF_8));
                        String address=o.getString("address"),pin=o.getString("pin"),name=o.getString("name");
                        int port=o.getInt("port");
                        if(!"CP-OFFER-1".equals(o.optString("type"))||!nonce.equals(o.optString("nonce"))
                                ||!address.equals(packet.getAddress().getHostAddress())||!pin.matches("[a-f0-9]{64}")
                                ||name.isEmpty()||name.length()>64||name.matches("(?s).*[\\p{Cc}\\p{Cf}].*"))continue;
                        Device d=new Device(name,address,port,pin);
                        d.presence=presence;
                        ReversePair.parse(d.code(ZERO_TOKEN));
                        String invite=o.optString("invite");
                        if(invite.matches("[a-f0-9]{32}"))d.invite=invite;
                        String key=address+":"+port;
                        if(!d.invite.isEmpty()||!found.containsKey(key))found.put(key,d);
                    }catch(Exception ignored){}
                }
            }
        }
        return new ArrayList<>(found.values());
    }

    // Sign this offer only. The private key never leaves Android Keystore.
    private static synchronized void identify(JSONObject hello,String pin,String id){
        try{
            String alias="ClearPhone.nearby.identity.v1";
            java.security.KeyStore store=java.security.KeyStore.getInstance("AndroidKeyStore");
            store.load(null);
            if(!store.containsAlias(alias)){
                java.security.KeyPairGenerator gen=java.security.KeyPairGenerator.getInstance("EC","AndroidKeyStore");
                gen.initialize(new android.security.keystore.KeyGenParameterSpec.Builder(alias,
                    android.security.keystore.KeyProperties.PURPOSE_SIGN)
                    .setAlgorithmParameterSpec(new java.security.spec.ECGenParameterSpec("secp256r1"))
                    .setDigests(android.security.keystore.KeyProperties.DIGEST_SHA256).build());
                gen.generateKeyPair();
            }
            java.security.Signature sign=java.security.Signature.getInstance("SHA256withECDSA");
            sign.initSign((java.security.PrivateKey)store.getKey(alias,null));
            sign.update(("ClearPhone-nearby-v1|"+pin+"|"+id).getBytes(StandardCharsets.US_ASCII));
            hello.put("identity",android.util.Base64.encodeToString(store.getCertificate(alias).getPublicKey().getEncoded(),2));
            hello.put("signature",android.util.Base64.encodeToString(sign.sign(),2));
        }catch(Exception unavailable){/* Manual approval remains available. */}
    }
    static String verifyComputer(JSONObject reply, String pin, String id) {
        try {
            byte[] key = android.util.Base64.decode(reply.getString("pcKey"), 2);
            if (key.length != 91) return "";
            java.security.PublicKey publicKey = java.security.KeyFactory.getInstance("EC")
                    .generatePublic(new java.security.spec.X509EncodedKeySpec(key));
            java.security.Signature signature = java.security.Signature.getInstance("SHA256withECDSA");
            signature.initVerify(publicKey);
            signature.update(("ClearPhone-computer-v1|" + pin + "|" + id)
                    .getBytes(StandardCharsets.US_ASCII));
            if (signature.verify(android.util.Base64.decode(reply.getString("pcSig"), 2)))
                return hex(MessageDigest.getInstance("SHA-256").digest(key));
        } catch (Exception ignored) {
            // Older PCs can still pair with an explicit code comparison.
        }
        return "";
    }

    static final class Request {
        String computerIdentity = "";
        private volatile Socket socket;
        private volatile boolean cancelled;
        interface Approval { void ready(String code); }
        void cancel(){
            cancelled=true;
            Socket s=socket;
            if(s!=null)new Thread(()->{try{s.close();}catch(Exception ignored){}},"clearphone-cancel").start();
        }
        void pair(Context c, Device d,String id,String name,Approval approval)throws Exception{
            Wifi w=wifi(c);ReversePair target=ReversePair.parse(d.code(ZERO_TOKEN));
            if(w==null||!w.contains(target.address)||cancelled)throw new IllegalStateException();
            try(Socket raw=w.network.getSocketFactory().createSocket()){
                socket=raw;if(cancelled)throw new IllegalStateException();
                raw.connect(new InetSocketAddress(target.address,target.port),4500);
                try(SSLSocket secure=(SSLSocket)target.context(RANDOM).getSocketFactory()
                        .createSocket(raw,d.address,d.port,true)){
                    socket=secure;if(cancelled)throw new IllegalStateException();
                    secure.setSoTimeout(5000);secure.startHandshake();secure.setSoTimeout(33000);
                    String safe=name==null?"Android":name.replaceAll("[\\p{Cc}\\p{Cf}]","").trim();
                    if(safe.isEmpty())safe="Android";if(safe.length()>64)safe=safe.substring(0,64);
                    JSONObject hello=new JSONObject().put("role","discover").put("id",id).put("name",safe);
                    hello.put("hold",true).put("invite",d.invite).put("presence",d.presence);
                    identify(hello,d.pin,id);
                    secure.getOutputStream().write((hello.toString()+"\n").getBytes(StandardCharsets.UTF_8));
                    secure.getOutputStream().flush();
                    InputStream in=secure.getInputStream();
                    ByteArrayOutputStream line=new ByteArrayOutputStream();
                    for(int b;(b=in.read())!=-1;){
                        if(b=='\n'){
                            JSONObject reply=new JSONObject(line.toString("UTF-8"));
                            String token=reply.optString("token");
                            if(cancelled||!"approved".equals(reply.optString("event"))||!token.matches("[a-f0-9]{40}"))
                                throw new IllegalStateException();
                            String code=d.code(token);
                            ReversePair.parse(code);
                            computerIdentity = verifyComputer(reply, d.pin, id);
                            approval.ready(code);
                            // A new PC holds this socket until the service authenticates.
                            // EOF before handoff invalidates even a pending consent result.
                            if(reply.optBoolean("hold")){
                                secure.setSoTimeout(47000);
                                in.read();
                                throw new IllegalStateException();
                            }
                            return;
                        }
                        if(line.size()>=512)throw new IllegalStateException();line.write(b);
                    }
                    throw new IllegalStateException();
                }
            }finally{socket=null;}
        }
    }
}
