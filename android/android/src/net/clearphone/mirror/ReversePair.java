package net.clearphone.mirror;

import java.net.InetAddress;
import java.net.UnknownHostException;
import java.security.SecureRandom;
import java.security.MessageDigest;
import java.security.cert.CertificateException;
import java.security.cert.X509Certificate;
import java.util.Locale;
import javax.net.ssl.SSLContext;
import javax.net.ssl.X509TrustManager;

final class ReversePair {
    final InetAddress address;
    final int port;
    final byte[] pin;
    final String token;
    private ReversePair(InetAddress a,int p,byte[] f,String t){address=a;port=p;pin=f;token=t;}
    static ReversePair pc(String raw){
        if(raw==null||raw.length()>160||!raw.startsWith("CPPC1|"))throw new IllegalArgumentException();
        return parse("CP03R|"+raw.substring(6)+"|0000000000000000000000000000000000000000");
    }
    static ReversePair parse(String raw){
        if(raw==null||raw.length()>230)throw new IllegalArgumentException();
        String[] a=raw.trim().split("\\|",-1);
        if(a.length!=5||!a[0].equals("CP03R")||!a[2].matches("[0-9]{4,5}")||
           !a[3].matches("[0-9A-Fa-f]{64}")||!a[4].matches("[0-9A-Fa-f]{40}"))throw new IllegalArgumentException();
        String[] parts=a[1].split("\\.",-1);
        if(parts.length!=4)throw new IllegalArgumentException();
        byte[] ip=new byte[4],pin=new byte[32];
        for(int i=0;i<4;i++){
            if(!parts[i].matches("0|[1-9][0-9]{0,2}"))throw new IllegalArgumentException();
            int v=Integer.parseInt(parts[i]);if(v>255)throw new IllegalArgumentException();
            ip[i]=(byte)v;
        }
        int first=ip[0]&255, second=ip[1]&255;
        if(!(first==10||(first==172&&second>=16&&second<=31)||(first==192&&second==168)))throw new IllegalArgumentException();
        int port=Integer.parseInt(a[2]);
        if(port<1024||port>65535)throw new IllegalArgumentException();
        for(int i=0;i<pin.length;i++)pin[i]=(byte)Integer.parseInt(a[3].substring(i*2,i*2+2),16);
        try{return new ReversePair(InetAddress.getByAddress(ip),port,pin,a[4].toLowerCase(Locale.ROOT));}
        catch(UnknownHostException e){throw new IllegalArgumentException();}
    }
    SSLContext context(SecureRandom random)throws Exception{
        X509TrustManager trust=new X509TrustManager(){
            @Override public X509Certificate[] getAcceptedIssuers(){return new X509Certificate[0];}
            @Override public void checkClientTrusted(X509Certificate[] chain,String auth)throws CertificateException{throw new CertificateException("unexpected client trust");}
            @Override public void checkServerTrusted(X509Certificate[] chain,String auth)throws CertificateException{
                if(chain==null||chain.length==0)throw new CertificateException("missing peer certificate");
                chain[0].checkValidity();
                try{
                    byte[] got=MessageDigest.getInstance("SHA-256").digest(chain[0].getEncoded());
                    if(!MessageDigest.isEqual(got,pin))throw new CertificateException("peer certificate pin mismatch");
                }catch(CertificateException e){throw e;}catch(Exception e){throw new CertificateException("cannot verify peer certificate",e);}
            }
        };
        SSLContext context=SSLContext.getInstance("TLS");context.init(null,new X509TrustManager[]{trust},random);return context;
    }
}
