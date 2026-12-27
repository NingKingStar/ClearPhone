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
        PcPlaybackClock.Cadence plan = new PcPlaybackClock.Cadence(100);
        long now = 9_000 * MS;
        expect(clock.submitAt(PTS, now, now, 0, true, plan), now);
        clock.sample(PTS, now + 80 * MS, now);
        expect(clock.submitAt(PTS, now, now, 0, true, plan), now + 32 * MS);
        expect(clock.submitAt(PTS + 10_000, now, now, 0, false, plan), now + 90 * MS);
        expect(clock.submitAt(PTS + 100_000, now, now, 0, false, plan), now + 125 * MS);
        expect(clock.submitAt(PTS - 90_000, now, now, 0, false, plan), now);
        expect(clock.submitAt(PTS + 300_000, now, now, 0, false, plan), now);
        // A fresh decoder measures a 12 ms decode lead independently of the late frame.
        plan = new PcPlaybackClock.Cadence(100);
        expect(clock.submitAt(PTS, now - 2 * MS, now, 12 * MS, false, plan), now + 68 * MS);
        // Retrying after a wake-up must not restart the delay budget.
        expect(clock.submitAt(PTS, now, now + 30 * MS, 0, true, plan), now + 32 * MS);
        expect(clock.submitAt(PTS, now, now + 50 * MS, 0, true, plan), now + 50 * MS);
        long stale = now + 201 * MS;
        expect(clock.submitAt(PTS + 200_000, stale, stale, 0, false, plan), stale);
        clock.reset();
        expect(clock.submitAt(PTS, now, now, 0, false, plan), now);
        clock.sample(PTS, now + 300 * MS, now);
        clock.sample(PTS, now - 21 * MS, now);
        expect(clock.submitAt(PTS, now, now, 0, false, plan), now);
        clock.sample(PTS, now + 80 * MS, now);
        clock.sample(PTS + 20_000, now + 108 * MS, now + 20 * MS);
        expect(clock.submitAt(PTS + 20_000, now + 2 * MS, now + 20 * MS, 0, false, plan), now + 102 * MS);
        clock.reset();
        clock.sample(PTS, now + 60 * MS, now);
        expect(clock.submitAt(PTS, now, now, 0, false, plan), now + 60 * MS);
    }

    private static void interaction() {
        PcPlaybackClock clock = new PcPlaybackClock();
        PcPlaybackClock.Cadence plan = new PcPlaybackClock.Cadence(100);
        long start = 9_000 * MS;
        clock.interaction(start);
        for (int[] step : new int[][]{{0, 8}, {300, 8}, {396, 20}, {492, 32}, {1000, 32}}) {
            long time = start + step[0] * MS;
            long pts = PTS + step[0] * 1000L;
            clock.sample(pts, time + 90 * MS, time);
            expect(clock.submitAt(pts, time, time, 0, true, plan), time + step[1] * MS);
            expect(clock.submitAt(pts, time, time, 0, false, plan), time + 90 * MS);
        }
    }

    private static void cadence() {
        PcPlaybackClock.Cadence plan = new PcPlaybackClock.Cadence(100);
        expect(plan.plan(PTS, 0, 100 * MS, 1), 100 * MS);
        // Changing estimates during a wait must not change the same frame twice.
        for (int i = 1; i <= 100; ++i) {
            long due = (100 + 16 * i) * MS;
            long pts = PTS + 16000 * i;
            expect(plan.plan(pts, due - 90 * MS, due + (i % 2 == 0 ? 4 : -4) * MS, 1), due);
            expect(plan.plan(pts, due - 90 * MS, due + 12 * MS, 1), due);
        }
        expect(plan.plan(PTS + 1616000, 1616 * MS, 1725 * MS, 1), 1726 * MS);
        expect(plan.plan(PTS + 1632000, 1632 * MS, 1790 * MS, 1), 1742 * MS);
        expect(plan.plan(PTS + 1648000, 1650 * MS, 1800 * MS, 2), 1800 * MS);
        expect(plan.plan(PTS + 2000000, 2000 * MS, 2020 * MS, 2), 2020 * MS);
        PcPlaybackClock clock = new PcPlaybackClock();
        long start = 9000 * MS;
        clock.sample(PTS, start + 100 * MS, start);
        expect(clock.submitAt(PTS, start, start, 0, true, plan), start + 32 * MS);
        clock.interaction(start + 2 * MS);
        expect(clock.submitAt(PTS, start, start + 2 * MS, 0, true, plan), start + 8 * MS);
        clock.reset();
        expect(clock.submitAt(PTS, start, start + 4 * MS, 0, true, plan), start + 4 * MS);
        clock.sample(PTS, start + 25 * MS, start + 5 * MS);
        expect(clock.submitAt(PTS, start, start + 5 * MS, 0, false, plan), start + 30 * MS);
    }

    private static void queue() throws Exception {
        PcPlaybackClock clock = new PcPlaybackClock();
        PcVideoPacer pacer = new PcVideoPacer(clock, true, 60);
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

        PcVideoPacer empty = new PcVideoPacer(clock, false, 60);
        FutureTask<PcVideoPacer.Frame> waiting = new FutureTask<>(empty::take);
        Thread reader = new Thread(waiting);
        reader.setDaemon(true);
        reader.start();
        empty.close();
        check(waiting.get(1, TimeUnit.SECONDS) == null);

        // The queued frame must be usable without an audio clock after a rebuild.
        PcVideoPacer next = new PcVideoPacer(clock, false, 60);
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
        cadence();
        queue();
        System.out.println("Playback clock and video pacing checks passed");
    }
}
