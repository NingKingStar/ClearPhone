package net.clearphone.mirror;

public final class PcRetryTest {
    private static void check(boolean ok, String reason) {
        if (!ok)
            throw new AssertionError(reason);
    }

    private static void authorization() {
        Exception eof = new java.io.EOFException();
        Exception timeout = new java.net.SocketTimeoutException();
        PcRetry.Disconnect trusted = PcRetry.interrupted(true, true, true, eof);
        PcRetry.Disconnect interrupted = PcRetry.interrupted(false, false, false, timeout);
        check(trusted.mayRetry(0), "a trusted grant starts retries");
        check(!interrupted.mayRetry(0), "pre-connect failure cannot start a retry chain");
        for (int attempts = 1; attempts <= 3; ++attempts) {
            check(interrupted.mayRetry(attempts), "continue a pending connection before approval");
            check(PcRetry.interrupted(false, false, false, eof).mayRetry(attempts), "transport EOF");
            check(!PcRetry.interrupted(true, false, false, eof).mayRetry(attempts), "approval declined");
            check(!PcRetry.interrupted(true, false, false, timeout).mayRetry(attempts), "approval expired");
            check(!PcRetry.interrupted(true, true, false, eof).mayRetry(attempts), "one-time approval");
            check(!PcRetry.interrupted(true, false, true, eof).mayRetry(attempts), "incomplete handshake");
            check(!PcRetry.interrupted(false, false, false, new javax.net.ssl.SSLHandshakeException("cert"))
                       .mayRetry(attempts), "TLS validation error");
            check(!PcRetry.interrupted(false, false, false, new IllegalArgumentException())
                       .mayRetry(attempts), "invalid address");
            check(trusted.mayRetry(attempts), "remembered reapproval stays eligible for bounded backoff");
        }
    }

    public static void main(String[] args) {
        authorization();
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
