package net.clearphone.mirror;

import java.util.ArrayDeque;

// TextureView may consume a timed release immediately. Pace compressed frames
// before decoding so we never hold codec buffers or sleep on the TLS reader.
final class PcVideoPacer {
    static final class Frame {
        final byte[] data;
        final long ptsUs, arrivedNs;

        Frame(byte[] data, long ptsUs) {
            this.data = data;
            this.ptsUs = ptsUs;
            arrivedNs = System.nanoTime();
        }
    }

    private final PcPlaybackClock clock;
    private final PcPlaybackClock.Cadence cadence;
    private final boolean control;
    private final ArrayDeque<Frame> pending = new ArrayDeque<>();
    private int bytes;
    private boolean closed;
    // Match decoder output to input, including codecs with multiple frames in flight.
    private final long[] timestamps = new long[32], submitted = new long[32];
    private int next;
    private long decodeNs = 5_000_000L;
    private final long[] releasedPts = new long[32], releasedNs = new long[32];
    private int releaseIndex;
    private long textureNs, lastUpdate;

    PcVideoPacer(PcPlaybackClock clock, boolean control, int fps) {
        this.clock = clock;
        this.control = control;
        cadence = new PcPlaybackClock.Cadence(fps);
        java.util.Arrays.fill(timestamps, -1);
    }

    synchronized boolean offer(byte[] data, long ptsUs) {
        // 125 ms at 144 Hz needs 18 slots. Never discard a reference frame.
        if (closed || pending.size() >= 32 || data.length > 16 * 1024 * 1024 - bytes)
            return false;
        pending.addLast(new Frame(data, ptsUs));
        bytes += data.length;
        notifyAll();
        return true;
    }

    synchronized Frame take() throws InterruptedException {
        while (!closed) {
            Frame frame = pending.peekFirst();
            if (frame == null) {
                wait();
                continue;
            }
            long now = System.nanoTime();
            long lead = decodeNs + (now - lastUpdate < 500_000_000L ? textureNs : 0);
            long due = clock.submitAt(frame.ptsUs, frame.arrivedNs, now, lead, control, cadence);
            if (due <= now) {
                bytes -= frame.data.length;
                return pending.removeFirst();
            }
            // Recheck the clock after a track failure, a reset or a stale sample.
            long pause = Math.min(due - now, 5_000_000L);
            wait(pause / 1_000_000L, (int)(pause % 1_000_000L));
        }
        return null;
    }

    synchronized void submitting(long ptsUs, long nowNs) {
        timestamps[next] = ptsUs;
        submitted[next] = nowNs;
        next = (next + 1) % timestamps.length;
    }

    synchronized void decoded(long ptsUs, long nowNs) {
        releasedPts[releaseIndex] = ptsUs;
        releasedNs[releaseIndex] = nowNs;
        releaseIndex = (releaseIndex + 1) % releasedPts.length;
        for (int i = 0; i < timestamps.length; i++) {
            if (timestamps[i] != ptsUs)
                continue;
            timestamps[i] = -1;
            long elapsed = nowNs - submitted[i];
            if (elapsed >= 0 && elapsed <= 100_000_000L)
                decodeNs += (elapsed - decodeNs) / 8;
            return;
        }
    }

    // releaseOutputBuffer(index, true) preserves the source PTS on compatible surfaces.
    // Only use exact matches. Some vendors replace it with a local timestamp.
    synchronized void textureUpdated(long timestampNs, long nowNs) {
        if (closed || timestampNs <= 0 || timestampNs % 1000 != 0)
            return;
        for (int i = 0; i < releasedPts.length; i++) {
            if (releasedPts[i] != timestampNs / 1000)
                continue;
            releasedPts[i] = -1;
            long elapsed = nowNs - releasedNs[i];
            if (elapsed >= 0 && elapsed <= 60_000_000L) {
                textureNs += (elapsed - textureNs) / 8;
                lastUpdate = nowNs;
            }
            return;
        }
    }

    synchronized void close() {
        closed = true;
        pending.clear();
        bytes = 0;
        notifyAll();
    }
}
