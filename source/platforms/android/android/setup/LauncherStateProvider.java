package com.blashted.unorecomp.setup;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.content.Context;
import android.database.Cursor;
import android.net.Uri;
import android.os.Bundle;

/** Receives a narrow launcher acknowledgement only from this device's signed UNO game. */
public final class LauncherStateProvider extends ContentProvider {
    @Override public boolean onCreate() { return true; }
    @Override public Bundle call(String method, String arg, Bundle extras) {
        final Context context=getContext();
        final String caller=getCallingPackage();
        final boolean ready = "gameReady".equals(method);
        if (context == null || (!ready && !"gameNeedsSetup".equals(method)) ||
            !CatalogLaunch.GAME.equals(caller)) return null;
        final long identity=android.os.Binder.clearCallingIdentity();
        try {
            if (!CatalogLaunch.isCurrentGame(context,caller)) return null;
            CatalogLaunch.setupIcon(context,!ready);
            final String token=extras==null?null:extras.getString(SetupTaskHandoff.EXTRA);
            if(ready)CatalogLaunch.completeHandoff(context,token);
            else CatalogLaunch.cancelMatchingHandoff(context,token);
            return Bundle.EMPTY;
        } finally { android.os.Binder.restoreCallingIdentity(identity); }
    }
    @Override public Cursor query(Uri u,String[] p,String s,String[] a,String o){return null;}
    @Override public String getType(Uri u){return null;}
    @Override public Uri insert(Uri u,ContentValues v){throw new UnsupportedOperationException();}
    @Override public int update(Uri u,ContentValues v,String s,String[] a){throw new UnsupportedOperationException();}
    @Override public int delete(Uri u,String s,String[] a){throw new UnsupportedOperationException();}
}

