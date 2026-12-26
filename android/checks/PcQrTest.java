package net.clearphone.mirror;

import com.google.zxing.BarcodeFormat;
import com.google.zxing.common.BitMatrix;
import com.google.zxing.qrcode.QRCodeWriter;

public final class PcQrTest {
    public static void main(String[] args) throws Exception {
        String address = "192.168.1.7|50223|" + "0123456789abcdef".repeat(4);
        for (boolean pc : new boolean[]{true,false}) {
            String value = pc ? "CPPC1|" + address : "CP03R|" + address + "|" + "0".repeat(40);
            int size = 400;
            BitMatrix qr = new QRCodeWriter().encode(value, BarcodeFormat.QR_CODE, size, size);
            byte[] pixels = new byte[size*size];
            for (int y=0; y<size; ++y)
                for (int x=0; x<size; ++x)
                    pixels[y*size+x] = (byte)(qr.get(x,y) ? 0 : 255);
            if (!value.equals(PairScanActivity.decode(pixels,size,size,pc)) ||
                    PairScanActivity.decode(pixels,size,size,!pc)!=null)
                throw new AssertionError("Wrong pairing mode");
        }
    }
}
