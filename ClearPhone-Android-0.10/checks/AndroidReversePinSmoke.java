package net.clearphone.mirror;

import java.io.InputStream;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.nio.charset.StandardCharsets;
import java.security.SecureRandom;
import javax.net.ssl.SSLSocket;
import javax.net.ssl.SSLHandshakeException;

/** Runs app's real cert-verification context on a generic JVM. No Android network/hardware claims. */
public final class AndroidReversePinSmoke {
    private static String line(InputStream in)throws Exception{
        StringBuilder s=new StringBuilder();
        for(int i=0;i<2000;i++){int b=in.read();if(b<0)break;if(b=='\n')return s.toString();s.append((char)b);}
        throw new IllegalStateException("missing expected message");
    }
    private static void send(SSLSocket s,String row)throws Exception{
        s.getOutputStream().write((row+"\n").getBytes(StandardCharsets.US_ASCII));
        s.getOutputStream().flush();
    }
    public static void main(String[] args)throws Exception{
        String raw=args[0], version=args[1];boolean bad=args[2].equals("bad");
        String[] fields=raw.split("\\|");
        for(String host:new String[]{"127.0.0.1","169.254.0.1","8.8.8.8","192.168.026.01","example.invalid"}){
            boolean invalid=false;
            try {ReversePair.parse(raw.replace(fields[1],host));}catch(IllegalArgumentException expected){invalid=true;}
            if(!invalid)throw new IllegalStateException("unexpected nonprivate or malformed code");
        }
        ReversePair p=ReversePair.parse(raw);
        try(Socket fixture=new Socket()){
            fixture.bind(new InetSocketAddress("127.0.0.2",0));
            fixture.connect(new InetSocketAddress("127.0.0.1",p.port),2500);
            try(SSLSocket s=(SSLSocket)p.context(new SecureRandom()).getSocketFactory().createSocket(fixture,p.address.getHostAddress(),p.port,true)){
                s.setEnabledProtocols(new String[]{version});s.setSoTimeout(3000);
                try {s.startHandshake();}
                catch(SSLHandshakeException e){if(bad){System.out.println("pin-rejected");return;}throw e;}
                if(bad)throw new IllegalStateException("wrong pin accepted");
                send(s,"{\"role\":\"control\",\"token\":\""+p.token+"\"}");
                if(!line(s.getInputStream()).equals("{\"event\":\"accepted\"}"))throw new IllegalStateException("role not accepted");
                send(s,"{\"event\":\"connected\",\"touch\":false}");
                System.out.println(s.getSession().getProtocol());
            }
        }
    }
}
