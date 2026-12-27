package net.clearphone.mirror;

// A retry only recovers once the current decoder has sustained visible output.
// Decoder configuration and one good frame are insufficient evidence of recovery.
final class PcRetry {
    enum Disconnect {
        TRUSTED, CONNECT_FAILED, STOP;

        boolean mayRetry(int attempts) {
            return this == TRUSTED || (this == CONNECT_FAILED && attempts > 0);
        }
    }

    static Disconnect interrupted(boolean requested, boolean active, boolean remembered, Exception failure) {
        if (active)
            return remembered ? Disconnect.TRUSTED : Disconnect.STOP;
        // Once a request could have reached the PC, EOF may be an explicit refusal.
        // Only a transport failure before that point can continue an old retry chain.
        if (!requested && failure instanceof java.io.IOException &&
            !(failure instanceof javax.net.ssl.SSLException))
            return Disconnect.CONNECT_FAILED;
        return Disconnect.STOP;
    }

    static long delayMs(int attempts) {
        return attempts >= 0 && attempts < 3 ? 1000L << attempts : 0;
    }

    // The output thread publishes progress. Only the UI thread counts texture updates.
    // Avoid matching PTS here: some Android surfaces substitute their own timestamps.
    private volatile long released;
    private long observed, firstNs;
    private int updates;

    void releasedFrame() {
        released++;
    }

    boolean presented(long nowNs) {
        long count = released;
        if (count == observed)
            return false;
        observed = count;
        if (updates++ == 0)
            firstNs = nowNs;
        return updates >= 3 && nowNs - firstNs >= 1_000_000_000L;
    }
}
