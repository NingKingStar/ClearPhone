import java.io.FileInputStream;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.security.KeyStore;
import java.security.MessageDigest;
import javax.net.ssl.KeyManagerFactory;
import javax.net.ssl.SSLContext;

/** Runs the production phone-side loopback probe against a disposable generic JVM key.
 *  This does not claim that the AndroidKeyStore provider or ColorOS was exercised. */
public final class AndroidTlsProbeSmoke {
    private static String hex(byte[] bytes) {
        StringBuilder b = new StringBuilder();
        for (byte x : bytes) b.append(String.format("%02x", x & 255));
        return b.toString();
    }
    public static void main(String[] args) throws Exception {
        KeyStore ks = KeyStore.getInstance("PKCS12");
        char[] password = "synthetic-fixture".toCharArray();
        try(FileInputStream f = new FileInputStream(args[0])) { ks.load(f, password); }
        KeyManagerFactory km = KeyManagerFactory.getInstance(KeyManagerFactory.getDefaultAlgorithm());
        km.init(ks, password);
        SSLContext sc = SSLContext.getInstance("TLS");
        sc.init(km.getKeyManagers(), null, null);
        String pin=hex(MessageDigest.getInstance("SHA-256").digest(ks.getCertificate("fixture").getEncoded()));
        Class<?> type=Class.forName("net.clearphone.mirror.MirrorService");
        Method probe=type.getDeclaredMethod("tlsProbe", SSLContext.class, String.class, String.class);
        probe.setAccessible(true);
        for (String v:new String[]{"TLSv1.3","TLSv1.2"}) {
            probe.invoke(null,sc,pin,v);
            try {
                probe.invoke(null,sc,"not-a-valid-fingerprint",v);
                throw new IllegalStateException("Wrong synthetic fingerprint was accepted");
            } catch (InvocationTargetException expected) {
                if(!(expected.getCause() instanceof javax.net.ssl.SSLHandshakeException)) throw expected;
            }
            System.out.println("ok Android loopback probe logic on generic JVM: "+v+" pinned success and rejected wrong pin");
        }
    }
}
