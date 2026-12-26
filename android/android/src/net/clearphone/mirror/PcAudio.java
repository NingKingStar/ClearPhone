package net.clearphone.mirror;

import java.util.ArrayDeque;
import java.util.function.Consumer;
import java.util.function.LongSupplier;
import java.util.function.Supplier;

// One writer per PC session. The socket reader never waits for audio hardware.
final class PcAudio implements AutoCloseable {
    interface Sink {
        int write(byte[] data, int offset, int length);
        void close();
    }

    static final int HEADER = 9;
    static final int MAX_AGE_MS = 40;
    static final int MAX_BYTES = 48 * 4 * 60; // At most 60 ms of 48 kHz stereo PCM16.
    static final int MAX_PACKETS = 16;

    private static final class Block {
        final byte[] data;
        final long pts, arrived;
        int offset = HEADER;

        Block(byte[] data, long pts, long arrived) {
            this.data = data;
            this.pts = pts;
            this.arrived = arrived;
        }
        int remaining() {
            return data.length - offset;
        }
    }

    private final Supplier<Sink> open;
    private final LongSupplier nowMs;
    private final Consumer<String> log;
    private final Runnable failed;
    private final ArrayDeque<Block> queue = new ArrayDeque<>();
    private int queuedBytes;
    private Thread worker;
    private volatile boolean closed;
    private volatile long videoTime;
    private long received, invalid, overflow, staleOnArrival;
    // Only the writer owns the sink and the block currently being written.
    private Sink sink;
    private long written, expired, partial, zero, errors;

    PcAudio(Supplier<Sink> open, LongSupplier nowMs, Consumer<String> log, Runnable failed) {
        this.open = open;
        this.nowMs = nowMs;
        this.log = log;
        this.failed = failed;
    }

    void video(long pts) {
        videoTime = pts;
    }

    // Overlap track startup with initial video configuration, but only after approval.
    synchronized void prepare() {
        if (!closed && worker == null) {
            worker = new Thread(this::run, "pc-audio");
            worker.start();
        }
    }

    // Ownership of the fresh packet from PcLink.read transfers to the writer.
    // Bound both queued PCM and tiny packet overhead, plus one in-flight block.
    synchronized void offer(byte[] data, long pts) {
        if (closed)
            return;
        prepare();
        int length = Math.max(0, data.length - HEADER);
        received += length;
        if (pts < 0 || length == 0 || length > MAX_BYTES || length % 4 != 0) {
            invalid += length;
            return;
        }
        // A late packet must not evict newer audio waiting for the track.
        if (videoTime - pts > 120) {
            staleOnArrival += length;
            return;
        }
        while (queue.size() >= MAX_PACKETS || queuedBytes + length > MAX_BYTES) {
            int dropped = queue.removeFirst().remaining();
            overflow += dropped;
            queuedBytes -= dropped;
        }
        queue.addLast(new Block(data, pts, nowMs.getAsLong()));
        queuedBytes += length;
        notifyAll();
    }

    private synchronized Block take() throws InterruptedException {
        while (!closed && queue.isEmpty())
            wait();
        if (closed)
            return null;
        Block block = queue.removeFirst();
        queuedBytes -= block.remaining();
        return block;
    }

    private void release() {
        Sink old = sink;
        sink = null;
        if (old != null) {
            try {
                old.close();
            } catch (RuntimeException e) {
                errors++;
                log.accept("release error " + e.getClass().getSimpleName());
            }
        }
    }

    private void run() {
        Block block = null;
        boolean reopened = false;
        try {
            if (!closed)
                sink = java.util.Objects.requireNonNull(open.get());
            while (!closed) {
                if (block == null) {
                    block = take();
                    if (block == null)
                        break;
                }
                // Compare only like clocks. A static desktop can stop sending video.
                if (videoTime - block.pts > 120 || nowMs.getAsLong() - block.arrived >= MAX_AGE_MS) {
                    expired += block.remaining();
                    block = null;
                    continue;
                }
                if (closed)
                    break;
                if (sink == null) {
                    sink = java.util.Objects.requireNonNull(open.get());
                    continue; // Recheck disconnect and age after hardware startup.
                }
                int left = block.remaining();
                int n = sink.write(block.data, block.offset, left);
                if (n < 0) {
                    errors++;
                    log.accept("write error " + n);
                    if (reopened)
                        break;
                    reopened = true;
                    release();
                    continue;
                }
                if (n > left || n % 4 != 0)
                    throw new IllegalStateException("Invalid PCM write count");
                written += n;
                block.offset += n;
                if (n == left) {
                    block = null;
                } else {
                    if (n == 0)
                        zero++;
                    else
                        partial++;
                    // Retry even if no more packets arrive. Never spin on a full track.
                    Thread.sleep(3);
                }
            }
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
            errors++;
        } catch (RuntimeException e) {
            errors++;
            log.accept("playback error " + e.getClass().getSimpleName());
        } finally {
            boolean error;
            long abandoned;
            synchronized (this) {
                error = !closed;
                closed = true;
                abandoned = queuedBytes + (block == null ? 0 : block.remaining());
                queue.clear();
                queuedBytes = 0;
            }
            release();
            log.accept("PCM received=" + received + " written=" + written + " expired=" + (expired + staleOnArrival)
                       + " overflow=" + overflow + " invalid=" + invalid
                       + " shutdown=" + (error ? 0 : abandoned) + " failed=" + (error ? abandoned : 0)
                       + " errors=" + errors + " partial=" + partial + " zero=" + zero);
            if (error)
                failed.run();
        }
    }

    @Override
    public synchronized void close() {
        closed = true;
        notifyAll();
    }

    boolean awaitStop(long timeoutMs) throws InterruptedException {
        Thread thread;
        synchronized (this) {
            thread = worker;
        }
        if (thread == null)
            return true;
        if (timeoutMs > 0)
            thread.join(timeoutMs);
        return !thread.isAlive();
    }
}
