package net.clearphone.mirror;

// Map host media timestamps to AudioTrack's local monotonic presentation clock.
final class PcPlaybackClock {
    private long sourceUs, localNs, sampledNs;
    private boolean valid;

    synchronized void sample(long ptsUs, long playNs, long nowNs) {
        if (playNs < nowNs - 20_000_000L || playNs > nowNs + 200_000_000L)
            return;
        sourceUs = ptsUs;
        localNs = playNs;
        sampledNs = nowNs;
        valid = true;
    }

    synchronized long target(long ptsUs, long nowNs, boolean control) {
        if (!valid || nowNs - sampledNs > 200_000_000L)
            return nowNs;
        long deltaUs = ptsUs - sourceUs;
        if (deltaUs < -200_000 || deltaUs > 200_000)
            return nowNs;
        // Preserve input responsiveness; viewers can absorb a larger audio buffer.
        long ceiling = nowNs + (control ? 32_000_000L : 125_000_000L);
        return Math.max(nowNs, Math.min(ceiling, localNs + deltaUs * 1000));
    }

    synchronized void reset() {
        valid = false;
    }
}
