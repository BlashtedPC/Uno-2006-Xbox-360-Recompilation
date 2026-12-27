package com.blashted.unorecomp.setup;

import android.os.Handler;
import android.os.Looper;
import java.util.function.IntConsumer;

/** One bounded optional fallback if graphics capability metadata is missing. */
final class UnoDeviceProbe {
    static final int UNKNOWN=UnoDeviceProbeState.UNKNOWN,
        UNSUPPORTED=UnoDeviceProbeState.UNSUPPORTED, SUPPORTED=UnoDeviceProbeState.SUPPORTED;
    private static final Handler UI=new Handler(Looper.getMainLooper());
    private static final UnoDeviceProbeState STATE=new UnoDeviceProbeState();
    private static native int queryNative();
    private UnoDeviceProbe() {}
    static void query(IntConsumer consumer) {
        final int action=STATE.request(consumer);
        if(action==UnoDeviceProbeState.WAIT)return;
        if(action!=UnoDeviceProbeState.START){UI.post(()->consumer.accept(action));return;}
        Runnable timeout=()->finish(UNKNOWN);
        UI.postDelayed(timeout,4000);
        Thread worker=new Thread(()->{
            int status=UNKNOWN;
            try {
                System.loadLibrary("uno_setup_device");
                int nativeStatus=queryNative();
                if(nativeStatus==SUPPORTED||nativeStatus==UNSUPPORTED)status=nativeStatus;
            } catch(LinkageError | RuntimeException ignored) {}
            final int value=status;
            UI.post(()->{UI.removeCallbacks(timeout);finish(value);});
        },"UNO Vulkan capability probe");
        worker.setDaemon(true);
        worker.start();
    }
    private static void finish(int value) {
        for(IntConsumer callback:STATE.finish(value))callback.accept(value);
    }
}
