package com.blashted.unorecomp.setup;

import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.ServiceConnection;
import android.os.Bundle;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.IBinder;
import android.os.Message;
import android.os.Messenger;
import android.os.RemoteException;
import java.io.IOException;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.LinkedBlockingQueue;
import java.util.concurrent.TimeUnit;

/** One connection, one in-flight command per compiler process. Never exposes a binder outside Setup. */
final class CompilerWorkerClient implements AutoCloseable {
    static final class Unavailable extends IOException {
        Unavailable(String message){super(message);}
        Unavailable(String message,Throwable cause){super(message,cause);}
    }
    private final Context app;
    private final HandlerThread callback;
    private final Messenger reply;
    private final CountDownLatch ready=new CountDownLatch(1);
    private final LinkedBlockingQueue<Message> replies=new LinkedBlockingQueue<>();
    private volatile Messenger target;
    private boolean bound;
    private int sequence;

    private final ServiceConnection connection=new ServiceConnection() {
        @Override public void onServiceConnected(ComponentName name,IBinder binder) {
            target=new Messenger(binder); ready.countDown();
        }
        @Override public void onServiceDisconnected(ComponentName name) {dead();}
        @Override public void onBindingDied(ComponentName name) {dead();}
        @Override public void onNullBinding(ComponentName name) {dead();}
    };

    CompilerWorkerClient(Context app,Class<? extends UnoCompileWorker> which) throws IOException {
        this.app=app;
        callback=new HandlerThread("UNO compiler result");
        callback.start();
        reply=new Messenger(new Handler(callback.getLooper(), msg->{
            if(msg.what==UnoCompileWorker.DONE) {
                Message copy=Message.obtain(); copy.copyFrom(msg); replies.offer(copy);
            }
            return true;
        }));
        try {
            bound=app.bindService(new Intent(app,which),connection,Context.BIND_AUTO_CREATE);
        } catch(RuntimeException reason) {
            callback.quitSafely();
            throw new Unavailable("Couldn't open a compiler worker.",reason);
        }
        if(!bound){callback.quitSafely();throw new Unavailable("Couldn't open a compiler worker.");}
    }

    void awaitReady() throws IOException,InterruptedException {
        if(!ready.await(30,TimeUnit.SECONDS) || target==null)
            throw new Unavailable("The compiler worker didn't become ready.");
    }

    String compile(String driver,String[] args) throws IOException,InterruptedException {
        Messenger worker=target;
        if(worker==null) throw new Unavailable("The compiler worker closed.");
        Message job=Message.obtain(null,UnoCompileWorker.RUN,++sequence,0);
        job.replyTo=reply;
        Bundle work=new Bundle();
        work.putString("driver",driver);
        work.putStringArray("args",args);
        job.setData(work);
        try {worker.send(job);} catch(RemoteException e){throw new Unavailable("The compiler worker closed.",e);}
        Message res=replies.poll(6,TimeUnit.MINUTES);
        if(res==null || res.arg1!=sequence) throw new Unavailable("A compiler worker did not finish its file.");
        if(res.arg2!=0) throw new Unavailable("The native compiler worker could not start.");
        return res.getData().getString("result");
    }

    private void dead(){
        target=null;
        ready.countDown();
        replies.offer(Message.obtain(null,UnoCompileWorker.DONE,-1,0));
    }

    @Override public void close(){
        if(bound){app.unbindService(connection); bound=false;}
        callback.quitSafely();
        dead();
    }
}
