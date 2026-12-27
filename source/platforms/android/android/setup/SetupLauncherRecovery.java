package com.blashted.unorecomp.setup;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;

public final class SetupLauncherRecovery extends BroadcastReceiver {
    @Override public void onReceive(Context context,Intent intent) {
        final String action=intent.getAction();
        if (Intent.ACTION_MY_PACKAGE_REPLACED.equals(action)) {
            if (!CatalogLaunch.isCurrentGame(context,CatalogLaunch.GAME))
                CatalogLaunch.setupIcon(context,true);
        } else if (Intent.ACTION_PACKAGE_FULLY_REMOVED.equals(action) && intent.getData()!=null &&
                   CatalogLaunch.GAME.equals(intent.getData().getSchemeSpecificPart()) &&
                   !CatalogLaunch.isCurrentGame(context,CatalogLaunch.GAME)) {
            CatalogLaunch.setupIcon(context,true);
        }
    }
}

