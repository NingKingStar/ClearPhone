package net.clearphone.mirror;

public final class PcRetryTest {
    private static void check(boolean ok, String reason) {
        if (!ok)
            throw new AssertionError(reason);
    }

    public static void main(String[] args) {
        long[] delays = {1000, 2000, 4000, 0, 0, 0};
        for (int i = 0; i < delays.length; i++) {
            check(PcRetry.delayMs(i) == delays[i], "backoff " + i);
            PcRetry decoder = new PcRetry();
            check(!decoder.presented(0), "configuration alone");
            decoder.releasedFrame();
            check(!decoder.presented(0), "one texture update");
            for (int frame = 1; frame < 60; frame++)
                decoder.releasedFrame();
            check(!decoder.presented(1_000_000_000L), "coalesced frames count once");
            check(!decoder.presented(2_000_000_000L), "repeated callback");
        }
        PcRetry recovered = new PcRetry();
        for (int i = 0; i <= 100; i++) {
            recovered.releasedFrame();
            check(recovered.presented(i * 10_000_000L) == (i == 100), "one second threshold");
        }
        PcRetry replacement = new PcRetry();
        check(!replacement.presented(2_000_000_000L), "new decoder does not inherit output");
        System.out.println("PC reconnect timing and playback checks passed");
    }
}
