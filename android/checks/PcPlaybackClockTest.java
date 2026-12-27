package net.clearphone.mirror;

import java.util.concurrent.FutureTask;
import java.util.concurrent.TimeUnit;

public final class PcPlaybackClockTest {
    private static final long MS = 1_000_000L;
    private static final long PTS = 5_000_000L;

    private static void expect(long actual, long expected) {
        if (actual != expected)
            throw new AssertionError(actual + " != " + expected);
    }

    private static void check(boolean ok) {
        if (!ok)
            throw new AssertionError();
    }

    private static void deadlines() {
        PcPlaybackClock clock = new PcPlaybackClock();
        long now = 9_000 * MS;
        expect(clock.submitAt(PTS, now, now, 0, true), now);
        clock.sample(PTS, now + 80 * MS, now);
        expect(clock.submitAt(PTS, now, now, 0, true), now + 32 * MS);
        expect(clock.submitAt(PTS + 10_000, now, now, 0, false), now + 90 * MS);
        expect(clock.submitAt(PTS + 100_000, now, now, 0, false), now + 125 * MS);
        expect(clock.submitAt(PTS - 90_000, now, now, 0, false), now);
        expect(clock.submitAt(PTS + 300_000, now, now, 0, false), now);
        expect(clock.submitAt(PTS, now, now, 12 * MS, false), now + 68 * MS);
        // Retrying after a wake-up must not restart the delay budget.
        expect(clock.submitAt(PTS, now, now + 30 * MS, 0, true), now + 32 * MS);
        expect(clock.submitAt(PTS, now, now + 50 * MS, 0, true), now + 50 * MS);
        long stale = now + 201 * MS;
        expect(clock.submitAt(PTS + 200_000, stale, stale, 0, false), stale);
        clock.reset();
        expect(clock.submitAt(PTS, now, now, 0, false), now);
        clock.sample(PTS, now + 300 * MS, now);
        clock.sample(PTS, now - 21 * MS, now);
        expect(clock.submitAt(PTS, now, now, 0, false), now);
        clock.sample(PTS, now + 80 * MS, now);
        clock.sample(PTS + 20_000, now + 108 * MS, now + 20 * MS);
        expect(clock.submitAt(PTS + 20_000, now, now + 20 * MS, 0, false), now + 102 * MS);
        clock.reset();
        clock.sample(PTS, now + 60 * MS, now);
        expect(clock.submitAt(PTS, now, now, 0, false), now + 60 * MS);
    }

    private static void interaction() {
        PcPlaybackClock clock = new PcPlaybackClock();
        long start = 9_000 * MS;
        clock.interaction(start);
        for (int[] step : new int[][]{{0, 8}, {300, 8}, {396, 20}, {492, 32}, {1000, 32}}) {
            long time = start + step[0] * MS;
            long pts = PTS + step[0] * 1000L;
            clock.sample(pts, time + 90 * MS, time);
            expect(clock.submitAt(pts, time, time, 0, true), time + step[1] * MS);
            expect(clock.submitAt(pts, time, time, 0, false), time + 90 * MS);
        }
    }

    private static void queue() throws Exception {
        PcPlaybackClock clock = new PcPlaybackClock();
        PcVideoPacer pacer = new PcVideoPacer(clock, true);
        byte[] frame = new byte[1];
        for (int i = 0; i < 32; i++)
            check(pacer.offer(frame, PTS + i));
        check(!pacer.offer(frame, PTS + 32));
        for (int i = 0; i < 32; i++)
            expect(pacer.take().ptsUs, PTS + i);
        byte[] chunk = new byte[1024 * 1024];
        for (int i = 0; i < 16; i++)
            check(pacer.offer(chunk, PTS + i));
        check(!pacer.offer(frame, PTS));
        pacer.close();
        check(pacer.take() == null && !pacer.offer(frame, PTS));

        PcVideoPacer empty = new PcVideoPacer(clock, false);
        FutureTask<PcVideoPacer.Frame> waiting = new FutureTask<>(empty::take);
        Thread reader = new Thread(waiting);
        reader.setDaemon(true);
        reader.start();
        empty.close();
        check(waiting.get(1, TimeUnit.SECONDS) == null);

        // The queued frame must be usable without an audio clock after a rebuild.
        PcVideoPacer next = new PcVideoPacer(clock, false);
        long now = System.nanoTime();
        clock.sample(PTS, now + 100 * MS, now);
        check(next.offer(frame, PTS));
        clock.reset();
        check(next.take().data == frame);
        next.close();
    }

    public static void main(String[] args) throws Exception {
        deadlines();
        interaction();
        queue();
        System.out.println("Playback clock and video pacing checks passed");
    }
}