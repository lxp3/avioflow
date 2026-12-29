package io.github.lxp3.avioflow;

import java.util.concurrent.atomic.AtomicBoolean;
import java.util.function.LongFunction;

abstract class NativeHandle implements AutoCloseable {
    private final AtomicBoolean busy = new AtomicBoolean();
    private long handle;

    NativeHandle(long handle) { this.handle = handle; }

    private void enter() {
        if (!busy.compareAndSet(false, true))
            throw new IllegalStateException("avioflow instance is busy");
    }

    final <T> T use(LongFunction<T> operation) {
        enter();
        try {
            if (handle == 0) throw new IllegalStateException("closed");
            return operation.apply(handle);
        } finally {
            busy.set(false);
        }
    }

    abstract void free(long handle);

    @Override public final void close() {
        enter();
        try {
            if (handle != 0) free(handle);
            handle = 0;
        } finally {
            busy.set(false);
        }
    }
}
