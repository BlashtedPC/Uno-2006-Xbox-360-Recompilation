package com.blashted.unorecomp.android;

import java.util.concurrent.atomic.AtomicLong;

/** One request across Android picker, copy worker and Activity lifetime. */
final class GuidePictureRequest {
    private final AtomicLong active = new AtomicLong();
    boolean begin(long id) { return id > 0 && active.compareAndSet(0, id); }
    boolean finish(long id) { return id > 0 && active.compareAndSet(id, 0); }
    long cancel() { return active.getAndSet(0); }
}
