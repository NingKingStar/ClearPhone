package net.clearphone.mirror;

import java.io.IOException;
import java.util.function.BooleanSupplier;

// Drain a rejected file to keep the shared stream aligned, retaining only its header.
final class PcFileReceiver {
    static final int LIMIT = 16 * 1024 * 1024;
    static final class Transfer {
        final String id, name;
        final byte[] data;

        Transfer(String id, String name, byte[] data) {
            this.id = id;
            this.name = name;
            this.data = data;
        }
    }

    private Transfer current;
    private int position, size;
    private volatile boolean delivering;
    private boolean closed;

    synchronized void begin(String id, String name, int bytes, BooleanSupplier busy) throws IOException {
        if (closed || current != null || bytes < 1 || bytes > LIMIT ||
            (!id.isEmpty() && !id.matches("[0-9a-f]{32}")))
            throw new IOException("文件头无效");
        size = bytes;
        position = 0;
        current = new Transfer(id, name, delivering || busy.getAsBoolean() ? null : new byte[bytes]);
    }

    synchronized Transfer append(byte[] packet) throws IOException {
        int count = packet.length - 1;
        if (closed || current == null || count <= 0 || count > size - position)
            throw new IOException("文件分块无效");
        if (current.data != null)
            System.arraycopy(packet, 1, current.data, position, count);
        position += count;
        if (position < size)
            return null;
        Transfer complete = current;
        current = null;
        if (complete.data != null)
            delivering = true;
        return complete;
    }

    // Set the activity's pending state before releasing the UI handoff slot.
    void delivered() {
        delivering = false;
    }

    synchronized void close() {
        closed = true;
        current = null;
    }
}
