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
    private Messenger inbound;

    @Override public void onCreate() {
        super.onCreate();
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

    @Override public IBinder onBind(Intent intent){return inbound.getBinder();}
    @Override public void onDestroy(){worker.quitSafely();super.onDestroy();}

    public static final class First extends UnoCompileWorker {}
    public static final class Second extends UnoCompileWorker {}
    public static final class Third extends UnoCompileWorker {}
    public static final class Fourth extends UnoCompileWorker {}
}
