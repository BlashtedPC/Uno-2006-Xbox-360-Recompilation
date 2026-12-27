package com.blashted.unorecomp.setup;

import android.app.Service;
import android.content.Intent;
import android.os.Bundle;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.IBinder;
import android.os.Message;
import android.os.Messenger;
import android.os.Process;
import android.os.RemoteException;

/** Internal helpers with independent LLVM state; neither service is exported. */
public class UnoCompileWorker extends Service {
    static final int RUN=1, DONE=2;
    private HandlerThread worker;
    private static final java.util.concurrent.atomic.AtomicLong generation=
        new java.util.concurrent.atomic.AtomicLong();
    private Messenger inbound;

    @Override public void onCreate() {
        super.onCreate();
        generation.incrementAndGet();
        worker=new HandlerThread("UNO native compiler");
        worker.start();
        inbound=new Messenger(new Handler(worker.getLooper(), this::compile));
    }

    private boolean compile(Message request) {
        if(request.what!=RUN || request.replyTo==null || request.sendingUid!=Process.myUid()) return true;
        Bundle input=request.getData();
        String driver=input.getString("driver");
        String[] args=input.getStringArray("args");
        String result;
        boolean unavailable=false;
        if(driver==null || args==null || args.length==0 || args.length>4096) {
            result="Invalid internal compiler job.";
        } else {
            try {
                result=LocalUnoCompiler.compileInThisProcess(driver,args);
            } catch(RuntimeException | LinkageError e) {
                unavailable=true;
                result="The compiler worker could not start: "+e.getClass().getSimpleName();
            }
        }
        Message reply=Message.obtain(null,DONE,request.arg1,unavailable?1:0);
        Bundle data=new Bundle();
        data.putString("result",result);
        reply.setData(data);
        try {request.replyTo.send(reply);} catch(RemoteException ignored) {}
        return true;
    }

    @Override public IBinder onBind(Intent intent){
        generation.incrementAndGet();
        return inbound.getBinder();
    }
    @Override public void onDestroy(){
        final HandlerThread retired=worker;
        final long epoch=generation.incrementAndGet();
        if(retired!=null)retired.quitSafely();
        super.onDestroy();
        // A bound-only worker is no longer needed after its queue is drained.
        // Never terminate the main Setup or game process, a newly bound service,
        // or an unfinished compiler invocation.
        new Thread(() -> {
            if(retired!=null)try {retired.join(15000L);}
            catch(InterruptedException stop){Thread.currentThread().interrupt();return;}
            new Handler(android.os.Looper.getMainLooper()).postDelayed(() -> {
                android.app.ActivityManager.RunningAppProcessInfo state=
                    new android.app.ActivityManager.RunningAppProcessInfo();
                android.app.ActivityManager.getMyMemoryState(state);
                if(SetupRetirementPolicy.canRetireWorker(android.app.Application.getProcessName(),
                    getPackageName(),epoch,generation.get(),retired!=null&&!retired.isAlive(),
                    state.importance>=android.app.ActivityManager.RunningAppProcessInfo.IMPORTANCE_CACHED)) {
                    android.util.Log.i("UNOSetup","Retiring unbound, drained compiler worker.");
                    Process.killProcess(Process.myPid());
                }
            },750L);
        },"UNO compiler retirement").start();
    }

    public static final class First extends UnoCompileWorker {}
    public static final class Second extends UnoCompileWorker {}
    public static final class Third extends UnoCompileWorker {}
    public static final class Fourth extends UnoCompileWorker {}
}
