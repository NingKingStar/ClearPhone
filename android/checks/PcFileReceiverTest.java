package net.clearphone.mirror;

import java.io.IOException;
import java.util.Arrays;

public final class PcFileReceiverTest {
    private static final String ID = "aa11223344556677889900bbccddeeff";
    private static final byte[] ONE = {'F', 17};

    private interface Read {
        void run() throws IOException;
    }
    private static void reject(Read read) throws IOException {
        try {
            read.run();
            throw new AssertionError("invalid transfer accepted");
        } catch (IOException expected) {
        }
    }
    private static void check(boolean ok, String why) {
        if (!ok)
            throw new AssertionError(why);
    }

    public static void main(String[] args) throws IOException {
        PcFileReceiver files = new PcFileReceiver();
        reject(() -> files.append(ONE));
        for (int bad : new int[]{-1, 0, PcFileReceiver.LIMIT + 1, Integer.MAX_VALUE})
            reject(() -> files.begin(ID, "a", bad, () -> false));
        for (String bad : new String[]{"x", ID.substring(1), ID + "0", ID.replace('a', 'x')})
            reject(() -> files.begin(bad, "a", 1, () -> false));

        byte[] block = new byte[65537];
        block[0] = 'F';
        block[65536] = 23;
        files.begin(ID, "a", 65537, () -> false);
        reject(() -> files.begin(ID, "b", 2, () -> false));
        reject(() -> files.append(new byte[]{'F'}));
        check(files.append(block) == null, "premature delivery");
        reject(() -> files.append(block));
        PcFileReceiver.Transfer first = files.append(ONE);
        check(first.id.equals(ID) && first.name.equals("a") && first.data.length == 65537 &&
              first.data[65535] == 23 && first.data[65536] == 17, "header or chunk boundary");

        // Slow UI handoff, open picker and ongoing save all refuse additional payloads.
        for (int i = 0; i < 32; ++i) {
            if (i == 16)
                files.delivered();
            boolean busy = i >= 16;
            files.begin(ID, "b", PcFileReceiver.LIMIT, () -> busy);
            for (int j = 0; j < 255; ++j)
                check(files.append(block) == null, "premature busy reply");
            PcFileReceiver.Transfer refused = files.append(block);
            check(refused.data == null && refused.id.equals(ID), "queued a busy payload");
        }
        check(first.data[65536] == 17, "first file changed");
        files.begin("", "old", 1, () -> false);
        PcFileReceiver.Transfer legacy = files.append(ONE);
        check(legacy.id.isEmpty() && Arrays.equals(legacy.data, new byte[]{17}), "legacy retry");
        files.delivered();

        files.begin(ID, "limit", PcFileReceiver.LIMIT, () -> false);
        for (int i = 0; i < 255; ++i)
            check(files.append(block) == null, "maximum file boundary");
        byte[] full = files.append(block).data;
        check(full.length == PcFileReceiver.LIMIT && full[full.length - 1] == 23, "maximum file");
        files.delivered();

        files.begin(ID, "partial", 2, () -> false);
        check(files.append(ONE) == null, "truncated");
        files.close();
        files.close();
        reject(() -> files.append(ONE));
        reject(() -> files.begin(ID, "after close", 1, () -> false));
    }
}
