package net.clearphone.mirror;

// Map host media timestamps to AudioTrack's local monotonic presentation clock.
final class PcPlaybackClock {
    private long sourceUs, localNs, sampledNs;
    private boolean valid;
    private long lastInputNs;
    private boolean interacted;

    // Correct by whole frame intervals. Chasing small audio or compositor jitter
    // can straddle a refresh boundary and cause TextureView to merge frames.
    static final class Cadence {
        private final long intervalNs;
        private long previousUs = -1, plannedNs, lastAdjustmentUs;
        private int generation;

        Cadence(int fps) {
            intervalNs = 1_000_000_000L / Math.max(60, Math.min(144, fps));
        }

        long plan(long ptsUs, long arrivalNs, long desiredNs, int current) {
            long stepUs = ptsUs - previousUs;
            if (generation != current || previousUs < 0 || stepUs < 0 || stepUs > 150_000) {
                long delay = Math.max(0, desiredNs - arrivalNs);
                plannedNs = arrivalNs + (delay + intervalNs / 2) / intervalNs * intervalNs;
                lastAdjustmentUs = ptsUs;
            } else if (stepUs > 0) {
                plannedNs += stepUs * 1000;
                long error = desiredNs - plannedNs;
                // Leave headroom around each boundary to avoid alternating between two phases.
                if (Math.abs(error) > intervalNs * 3 / 4 && ptsUs - lastAdjustmentUs >= 100_000) {
                    plannedNs += Math.round((double)error / intervalNs) * intervalNs;
                    lastAdjustmentUs = ptsUs;
                }
            }
            previousUs = ptsUs;
            generation = current;
            return plannedNs;
        }
    }

    private int generation;

    synchronized void interaction(long nowNs) {
        lastInputNs = nowNs;
        interacted = true;
    }

    synchronized void sample(long ptsUs, long playNs, long nowNs) {
        if (ptsUs < 0 || playNs < nowNs - 20_000_000L || playNs > nowNs + 200_000_000L)
            return;
        // Smooth small packet timestamp variations. A new route or a gap needs a fresh anchor.
        if (valid && nowNs - sampledNs <= 200_000_000L && ptsUs >= sourceUs && ptsUs - sourceUs <= 200_000) {
            long predicted = localNs + (ptsUs - sourceUs) * 1000;
            long error = playNs - predicted;
            if (Math.abs(error) <= 30_000_000L)
                playNs = predicted + error / 4;
        } else
            generation++;
        sourceUs = ptsUs;
        localNs = playNs;
        sampledNs = nowNs;
        valid = true;
    }

    // Bound the total hold from arrival, even when the estimate changes during a wait.
    synchronized long submitAt(long ptsUs, long arrivalNs, long nowNs, long decodeNs, boolean control,
                               Cadence cadence) {
        if (!valid || ptsUs < 0 || nowNs - sampledNs > 200_000_000L)
            return nowNs;
        long deltaUs = ptsUs - sourceUs;
        if (deltaUs < -200_000 || deltaUs > 200_000)
            return nowNs;
        // Preserve input responsiveness; viewers can absorb a larger audio buffer.
        long budget = control ? 32_000_000L : 125_000_000L;
        if (control && interacted) {
            // Prioritize feedback during gestures. Restore sync gradually after the last input.
            long idle = Math.max(0, nowNs - lastInputNs - 300_000_000L);
            budget = Math.min(budget, 8_000_000L + idle / 8);
        }
        long ceiling = arrivalNs + budget;
        long planned = cadence.plan(ptsUs, arrivalNs, localNs + deltaUs * 1000 - decodeNs, generation);
        return Math.max(nowNs, Math.min(ceiling, planned));
    }

    synchronized void reset() {
        valid = false;
    }
}
