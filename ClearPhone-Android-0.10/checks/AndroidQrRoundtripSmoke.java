package net.clearphone.mirror;

import java.nio.file.Files;
import java.nio.file.Paths;
import java.util.Arrays;

/** JVM exercise of the actual Android QR parser/decoder, not an Android camera test. */
public final class AndroidQrRoundtripSmoke {
    public static void main(String[] args)throws Exception{
        byte[] bitmap=Files.readAllBytes(Paths.get(args[0]));
        int w=Integer.parseInt(args[1]),h=Integer.parseInt(args[2]);
        String expected=args[3], actual=PairScanActivity.decode(bitmap,w,h);
        if(expected.equals("-")){if(actual!=null)throw new IllegalStateException("Non-pairing QR accepted");return;}
        if(!expected.equals(actual))throw new IllegalStateException("Browser QR failed Android decoder round-trip");
        if(PairScanActivity.decode(Arrays.copyOf(bitmap,10),w,h)!=null)throw new IllegalStateException("Invalid frame accepted");
        // Typical upright phone preview arrives rotated. Finder patterns must still decode.
        byte[] rotated=new byte[bitmap.length];
        for(int sy=0;sy<h;sy++)for(int sx=0;sx<w;sx++)rotated[sx*h+h-1-sy]=bitmap[sy*w+sx];
        if(!expected.equals(PairScanActivity.decode(rotated,h,w)))throw new IllegalStateException("Rotated preview did not decode");
    }
}
