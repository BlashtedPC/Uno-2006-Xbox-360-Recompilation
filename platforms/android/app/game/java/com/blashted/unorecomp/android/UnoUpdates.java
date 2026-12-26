package com.blashted.unorecomp.android;
import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.net.Uri;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import org.json.JSONArray;
import org.json.JSONObject;

/** Read-only update checks never delay SDL, and never download or install code. */
final class UnoUpdates {
    private static final String REPO="BlashtedPC/Uno-2006-Xbox-360-Recompilation";
    private static final String SETUP="com.blashted.unorecomp.setup";
    private static final long ONE_HOUR=60L*60L*1000L;
    private UnoUpdates() {}

    static void check(Activity activity) {
        final String version;
        try {
            final android.content.pm.PackageManager pm=activity.getPackageManager();
            final android.content.pm.PackageInfo game=pm.getPackageInfo(activity.getPackageName(),0);
            version=game.versionName;
            try {
                final android.content.pm.PackageInfo setup=pm.getPackageInfo(SETUP,0);
                final android.content.pm.Signature[] signer=pm.getPackageInfo(SETUP,
                    android.content.pm.PackageManager.GET_SIGNING_CERTIFICATES)
                    .signingInfo.getApkContentsSigners();
                final byte[] digest=java.security.MessageDigest.getInstance("SHA-256").digest(signer[0].toByteArray());
                final StringBuilder hex=new StringBuilder();
                for(byte v:digest) hex.append(String.format(java.util.Locale.ROOT,"%02x",v&255));
                if (signer.length==1 && "0aa94df22a6617decfd222bcac30657b239dc94a3d89aec91ac7f87fc94c2280".contentEquals(hex)
                    && setup.getLongVersionCode()>game.getLongVersionCode()) {
                    activity.getWindow().getDecorView().post(() ->
                        android.widget.Toast.makeText(activity,"A newer UNO Setup is installed. Open it to rebuild UNO.",
                            android.widget.Toast.LENGTH_LONG).show());
                }
            } catch (Exception noSetup) { /* Standalone boot does not depend on Setup. */ }
        } catch (Exception unavailable) { return; }
        final android.content.SharedPreferences prefs=activity.getSharedPreferences("uno_release_check",0);
        final long now=System.currentTimeMillis();
        final long previous=prefs.getLong("last",0);
        if (previous<=now && now-previous<ONE_HOUR) return;
        prefs.edit().putLong("last",now).apply();
        final java.lang.ref.WeakReference<Activity> host=new java.lang.ref.WeakReference<>(activity);
        final Thread worker=new Thread(() -> {
            final String tag;
            try {
                final byte[] r=UnoHttps.request("GET","https://api.github.com/repos/"+REPO+
                    "/releases/latest","","",new byte[0],3500);
                if (r.length<5 || r.length>512*1024 || ByteBuffer.wrap(r).getInt()!=200) return;
                tag=newerAndroidTag(version,new String(r,4,r.length-4,StandardCharsets.UTF_8));
                if (tag==null) return;
            } catch (Exception ignored) { return; }
            final Activity live=host.get();
            if (live==null) return;
            live.runOnUiThread(() -> {
                if (live.isFinishing() || live.isDestroyed()) return;
                new AlertDialog.Builder(live).setTitle("UNO update available")
                    .setMessage("UNO "+tag.substring(1)+" is available for Android.")
                    .setNegativeButton("Later",null)
                    .setPositiveButton("View release",(d,w) -> {
                        try { live.startActivity(new Intent(Intent.ACTION_VIEW,
                            Uri.parse("https://github.com/"+REPO+"/releases/tag/"+tag))); }
                        catch (RuntimeException unavailable) {}
                    }).show();
            });
        },"UNO release check");
        worker.setDaemon(true); worker.start();
    }
    static String newerAndroidTag(String current,String body) throws Exception {
        JSONObject release=new JSONObject(body);
        if (release.optBoolean("draft",true) || release.optBoolean("prerelease",true)) return null;
        String tag=release.optString("tag_name","");
        if (!tag.startsWith("v")) return null;
        int[] old=version(current), next=version(tag.substring(1));
        if (old==null || next==null || !newer(next,old)) return null;
        JSONArray assets=release.optJSONArray("assets");
        if (assets==null) return null;
        for (int i=0;i<assets.length();i++) {
            JSONObject asset=assets.optJSONObject(i);
            if (asset!=null && ("UnoRecomp-"+tag+"-android-arm64.apk").equals(asset.optString("name")) &&
                "uploaded".equals(asset.optString("state")) && asset.optLong("size")>0) return tag;
        }
        return null;
    }
    private static boolean newer(int[] a,int[] b) {
        for(int i=0;i<3;i++) if(a[i]!=b[i]) return a[i]>b[i];
        return false;
    }
    private static int[] version(String v) {
        if (v==null || !v.matches("(0|[1-9][0-9]{0,5})(\\.(0|[1-9][0-9]{0,5})){2}")) return null;
        return java.util.Arrays.stream(v.split("\\.")).mapToInt(Integer::parseInt).toArray();
    }
}

