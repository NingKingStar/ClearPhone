package net.clearphone.mirror;

public final class PcPairTest {
    private static void reject(String code) {
        try {
            ReversePair.pc(code);
            throw new AssertionError(code);
        } catch (IllegalArgumentException expected) {
        }
    }
    public static void main(String[] args) {
        String pin = "0123456789abcdef".repeat(4);
        String offer = "CPPC1|192.168.1.7|50223|" + pin;
        ReversePair endpoint = ReversePair.pc(offer);
        if (endpoint.port != 50223 || endpoint.pin.length != 32)
            throw new AssertionError();
        reject(offer.replace("192.168.1.7", "127.0.0.1"));
        reject(offer.replace("192.168.1.7", "8.8.8.8"));
        reject(offer.replace("50223", "99999"));
        reject(offer.replace("50223", "0080"));
        reject(offer.replace(pin, "1234"));
        reject(offer.replace("CPPC1", "CP03R") + "|"
               + "0".repeat(40));
        reject(offer + "|anything");
        try {
            ReversePair.parse(offer);
            throw new AssertionError();
        } catch (IllegalArgumentException expected) {
        }
    }
}
