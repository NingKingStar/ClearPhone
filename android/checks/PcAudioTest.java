package net.clearphone.mirror;

import java.io.ByteArrayOutputStream;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** Pure JVM playback checks. Only the fake sink can block, and only until a bounded deadline. */
public final class PcAudioTest {
    private static final int THROW = Integer.MIN_VALUE;

    private static void check(boolean ok, String message) {
        if (!ok)
            throw new AssertionError(message);
    }

    private static byte[] packet(String pcm, long pts) {
        return ByteBuffer.allocate(9 + pcm.length()).put((byte)'A').putLong(pts)
            .put(pcm.getBytes(StandardCharsets.US_ASCII)).array();
    }

    private static final class Session implements AutoCloseable {
        final CountDownLatch blocked = new CountDownLatch(1), resume = new CountDownLatch(1);
        final ByteArrayOutputStream accepted = new ByteArrayOutputStream();
        final int[] script;
        final PcAudio audio;
        volatile long now = 500000;
        int offered, opens, releases, failures, calls, blockAt, clockReads, closeAt;
        String summary;

        Session(int... script) {
            this.script = script;
            audio = new PcAudio(this::open, this::clock, line -> summary = line, () -> failures++);
        }

        long clock() {
            if (closeAt > 0 && ++clockReads == closeAt)
                audio.close();
            return now;
        }

        PcAudio.Sink open() {
            opens++;
            if (blockAt == -1) {
                blocked.countDown();
                await(resume);
            }
            return new PcAudio.Sink() {
                boolean released;
                public int write(byte[] data, int offset, int length) {
                    check(!released, "write after release");
                    if (++calls == blockAt) {
                        blocked.countDown();
                        await(resume);
                    }
                    int n = calls <= script.length ? script[calls - 1] : length;
                    if (n == THROW)
                        throw new IllegalStateException("fake output failure");
                    if (n > 0 && n <= length && n % 4 == 0)
                        accepted.write(data, offset, n);
                    return n;
                }
                public void close() {
                    check(!released, "double release");
                    released = true;
                    releases++;
                }
            };
        }

        void await(CountDownLatch latch) {
            try {
                check(latch.await(3, TimeUnit.SECONDS), "audio gate timed out");
            } catch (InterruptedException e) {
                throw new AssertionError(e);
            }
        }

        void offer(String pcm, long pts) {
            offered += pcm.length();
            audio.offer(packet(pcm, pts), pts);
        }

        void offer(String pcm) {
            offer(pcm, 1000);
        }

        void hold(int call, String pcm) {
            blockAt = call;
            offer(pcm);
            await(blocked);
        }

        public void close() throws InterruptedException {
            audio.close();
            resume.countDown();
            check(audio.awaitStop(3000), "worker leaked");
        }

        void expect(String output, int tracks, int failures, String... counters) throws Exception {
            resume.countDown();
            if (failures > 0) {
                check(audio.awaitStop(3000), "audio error did not stop playback");
            } else {
                long start = System.nanoTime();
                while (accepted.size() < output.length() && System.nanoTime() - start < 3000000000L)
                    Thread.sleep(2);
            }
            close();
            check(accepted.toString("US-ASCII").equals(output), "PCM sequence mismatch: " + summary);
            check(opens == tracks && releases == opens && this.failures == failures, "lifecycle: " + summary);
            check(summary.startsWith("PCM received=" + offered + " written=" + output.length() + " "), summary);
            Matcher lost = Pattern.compile("(?:expired|overflow|invalid|shutdown|failed)=(\\d+)").matcher(summary);
            int accounted = output.length();
            while (lost.find())
                accounted += Integer.parseInt(lost.group(1));
            check(accounted == offered, "unaccounted PCM: " + summary);
            for (String counter : counters)
                check((summary + " ").contains(" " + counter + " "), counter + " missing: " + summary);
        }
    }

    public static void main(String[] args) throws Exception {
        try (Session s = new Session(4, 0, 4, 4, 0)) {
            s.hold(1, "abcdefghijkl");
            s.offer("mnop");
            // No following packet to trigger the retry of the last zero write.
            s.expect("abcdefghijklmnop", 1, 0, "partial=2", "zero=2", "errors=0");
        }
        try (Session s = new Session(4, -6)) {
            s.offer("abcdefgh");
            s.expect("abcdefgh", 2, 0, "partial=1", "errors=1", "failed=0");
        }
        try (Session s = new Session(4, -6, 4, -3)) {
            s.hold(1, "abcdefghijkl");
            s.offer("mnop");
            s.expect("abcdefgh", 2, 1, "errors=2", "failed=8", "shutdown=0");
        }
        for (int bad : new int[]{THROW, 2, 12}) {
            try (Session s = new Session(bad)) {
                s.offer("abcd");
                s.expect("", 1, 1, "errors=1", "failed=4");
            }
        }
        try (Session s = new Session(4, 0)) {
            s.hold(2, "old1old2");
            s.now += PcAudio.MAX_AGE_MS;
            s.offer("new1");
            s.expect("old1new1", 1, 0, "expired=4", "zero=1");
        }
        for (int lag : new int[]{120, 121}) {
            try (Session s = new Session(0)) {
                s.hold(1, "test");
                s.now += PcAudio.MAX_AGE_MS - 1;
                s.audio.video(1000 + lag);
                s.offer("next", 1000 + lag);
                s.expect(lag == 120 ? "testnext" : "next", 1, 0, lag == 120 ? "expired=0" : "expired=4");
            }
        }
        for (boolean tiny : new boolean[]{true, false}) {
            try (Session s = new Session()) {
                s.hold(1, "head");
                s.offer("drop");
                int packets = tiny ? PcAudio.MAX_PACKETS : 1;
                String block = tiny ? "abcd" : "abcd".repeat(PcAudio.MAX_BYTES / 4);
                for (int i = 0; i < packets; ++i)
                    s.offer(block);
                s.expect("head" + block.repeat(packets), 1, 0, "overflow=4");
            }
        }
        try (Session s = new Session()) {
            s.offer("abcde");
            s.offer("x".repeat(PcAudio.MAX_BYTES + 4));
            s.offer("good");
            s.expect("good", 1, 0, "invalid=" + (PcAudio.MAX_BYTES + 9));
        }
        try (Session s = new Session(4, 0)) {
            s.hold(2, "old1old2");
            s.offer("old3");
            s.audio.close();
            s.audio.close();
            s.audio.offer(packet("late", 1001), 1001);
            check(!s.audio.awaitStop(0), "in-flight write was not held");
            s.expect("old1", 1, 0, "shutdown=8", "failed=0", "errors=0");
        }
        try (Session s = new Session()) {
            s.hold(-1, "open"); // Close while the device is still starting.
            s.audio.close();
            s.expect("", 1, 0, "shutdown=4");
            check(s.calls == 0, "write after disconnect during startup");
        }
        try (Session s = new Session()) {
            s.hold(1, "head");
            s.audio.video(1000);
            String full = "good".repeat(PcAudio.MAX_BYTES / 4);
            s.offer(full);
            s.offer("late", 879);
            s.expect("head" + full, 1, 0, "expired=4", "overflow=0");
        }
        try (Session s = new Session()) {
            s.closeAt = 2; // After dequeue, immediately before writing.
            s.offer("data");
            check(s.audio.awaitStop(3000), "close during time check");
            s.expect("", 1, 0, "shutdown=4");
            check(s.calls == 0, "late write after close");
        }
        try (Session s = new Session()) {
            s.blockAt = -1;
            s.audio.prepare();
            s.audio.prepare();
            s.await(s.blocked);
            s.close();
            s.audio.prepare();
            s.expect("", 1, 0, "shutdown=0");
        }
        try (Session next = new Session()) {
            next.offer("freshPCM");
            next.expect("freshPCM", 1, 0, "shutdown=0", "errors=0");
        }
        System.out.println("PC audio playback checks passed");
    }
}
