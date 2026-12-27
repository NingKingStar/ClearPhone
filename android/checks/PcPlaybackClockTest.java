package net.clearphone.mirror;

public final class PcPlaybackClockTest {
    private static void expect(long actual, long expected) {
        if (actual != expected)
            throw new AssertionError(actual + " != " + expected);
    }

    public static void main(String[] args) {
        PcPlaybackClock clock = new PcPlaybackClock();
        long now = 9_000_000_000L;
        long pts = 5_000_000L;
        expect(clock.target(pts, now, true), now);
        clock.sample(pts, now + 80_000_000L, now);
        expect(clock.target(pts, now, true), now + 32_000_000L);
        expect(clock.target(pts + 10_000L, now, false), now + 90_000_000L);
        expect(clock.target(pts + 100_000L, now, false), now + 125_000_000L);
        expect(clock.target(pts - 90_000L, now, false), now);
        expect(clock.target(pts + 300_000L, now, false), now);
        long stale = now + 201_000_000L;
        expect(clock.target(pts + 200_000L, stale, false), stale);
        clock.reset();
        clock.sample(pts, now + 300_000_000L, now);
        expect(clock.target(pts, now, false), now);
        System.out.println("Playback clock checks passed");
    }
}
