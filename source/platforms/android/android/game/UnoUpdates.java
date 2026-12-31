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

    private static void complete(Activity a,java.util.function.Consumer<SetupHandoff.Check> done,SetupHandoff.Check result) {
        a.runOnUiThread(() -> { if (!a.isFinishing() && !a.isDestroyed()) done.accept(result); });
    }

    static void check(Activity activity,java.util.function.Consumer<SetupHandoff.Check> done) {
        final String version;
        boolean setupNewer=false;
        try {
            final android.content.pm.PackageManager pm=activity.getPackageManager();
            final android.content.pm.PackageInfo game=pm.getPackageInfo(activity.getPackageName(),0);
            version=game.versionName;
            if (version(version)==null) { complete(activity,done,SetupHandoff.Check.UNAVAILABLE); return; }
            try {
                final android.content.pm.PackageInfo setup=pm.getPackageInfo(SETUP,0);
                final android.content.pm.Signature[] signer=pm.getPackageInfo(SETUP,
                    android.content.pm.PackageManager.GET_SIGNING_CERTIFICATES)
                    .signingInfo.getApkContentsSigners();
                if (signer!=null && signer.length==1) {
                    final byte[] digest=java.security.MessageDigest.getInstance("SHA-256").digest(signer[0].toByteArray());
                    final StringBuilder hex=new StringBuilder();
                    for(byte v:digest) hex.append(String.format(java.util.Locale.ROOT,"%02x",v&255));
                    setupNewer="0aa94df22a6617decfd222bcac30657b239dc94a3d89aec91ac7f87fc94c2280".contentEquals(hex)
                        && setup.getLongVersionCode()>game.getLongVersionCode();
                }
                if (setupNewer) activity.getWindow().getDecorView().post(() ->
                    android.widget.Toast.makeText(activity,"A newer UNO Setup is installed. Open it to rebuild UNO.",
                        android.widget.Toast.LENGTH_LONG).show());
            } catch (Exception noSetup) { /* Standalone boot does not depend on Setup. */ }
        } catch (Exception unavailable) { complete(activity,done,SetupHandoff.Check.UNAVAILABLE); return; }
        final boolean knownSetupUpdate=setupNewer;
        final android.content.SharedPreferences prefs=activity.getSharedPreferences("uno_release_check",0);
        final long now=System.currentTimeMillis();
        // Cache only successful, well-formed checks for the exact installed version.
        // Earlier builds stored "last" before requesting, hiding network failures
        // for an hour. Do not migrate that unverified timestamp.
        final long previous=prefs.getLong("completedAt",0);
        final String cachedTag=prefs.getString("completedTag","");
        if (previous>0 && previous<=now && now-previous<ONE_HOUR &&
                version.equals(prefs.getString("completedVersion","")) &&
                prefs.getBoolean("validatedAssets",false) &&
                (prefs.getBoolean("completedUpdate",false)?newerTag(version,cachedTag):cachedTag.isEmpty())) {
            completeCheck(activity,done,knownSetupUpdate,true,cachedTag.isEmpty()?null:cachedTag);
            return;
        }
        final java.lang.ref.WeakReference<Activity> host=new java.lang.ref.WeakReference<>(activity);
        final Thread worker=new Thread(() -> {
            String newTag=null;
            boolean checked=false;
            try {
                final byte[] r=UnoHttps.request("GET","https://api.github.com/repos/"+REPO+
                    "/releases/latest","","",new byte[0],3500);
                if (r!=null && r.length>=5 && r.length<=512*1024 && ByteBuffer.wrap(r).getInt()==200) {
                    final String body=new String(r,4,r.length-4,StandardCharsets.UTF_8);
                    JSONObject release=new JSONObject(body);
                    String published=release.optString("tag_name","");
                    if (!release.optBoolean("draft",true) && !release.optBoolean("prerelease",true)
                        && published.startsWith("v") && version(published.substring(1))!=null &&
                        release.optJSONArray("assets")!=null) {
                        newTag=newerAndroidTag(version,body);
                        checked=true;
                    }
                }
            } catch (Exception ignored) { /* Offline play remains available. */ }
            final boolean success=checked;
            final String tag=newTag;
            if (success) prefs.edit().putLong("completedAt",System.currentTimeMillis())
                    .putString("completedVersion",version).putBoolean("completedUpdate",tag!=null)
                    .putString("completedTag",tag==null?"":tag).putBoolean("validatedAssets",true).apply();
            final Activity live=host.get();
            if (live==null) return;
            completeCheck(live,done,knownSetupUpdate,success,tag);
        },"UNO release check");
        worker.setDaemon(true); worker.start();
    }
    // Cached and network responses use the same UI and handoff path.
    private static void completeCheck(Activity activity,java.util.function.Consumer<SetupHandoff.Check> done,
            boolean setupNewer,boolean success,String tag) {
        activity.runOnUiThread(() -> {
            if (activity.isFinishing() || activity.isDestroyed()) return;
            done.accept(setupNewer||tag!=null ? SetupHandoff.Check.UPDATE_AVAILABLE
                : success?SetupHandoff.Check.READY:SetupHandoff.Check.UNAVAILABLE);
            if (tag==null) return;
            final Runnable later=() -> {
                // An explicit decline permits closing the inactive Setup task only
                // when it is not itself a newer build waiting to rebuild the game.
                if (!setupNewer && !activity.isFinishing() && !activity.isDestroyed())
                    done.accept(SetupHandoff.Check.READY);
            };
            new AlertDialog.Builder(activity).setTitle("UNO update available")
                .setMessage("UNO "+tag.substring(1)+" is available. Update downloads and installs it. Your saves are kept.")
                .setNegativeButton("Later",(d,w) -> later.run())
                .setOnCancelListener(d -> later.run())
                .setPositiveButton("Update",(d,w) -> {
                    // UNO Setup 2.4.0 and later downloads and installs the update itself.
                    try {
                        if (activity.getPackageManager().getPackageInfo(SETUP,0).getLongVersionCode()>=200100) {
                            activity.startActivity(new Intent().setClassName(SETUP,SETUP+".NativeSetupActivity")
                                .putExtra("UNO_UPDATE","1")
                                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK|Intent.FLAG_ACTIVITY_CLEAR_TOP));
                            return;
                        }
                    } catch (Exception noSetup) { /* Fall back to the release page. */ }
                    try { activity.startActivity(new Intent(Intent.ACTION_VIEW,
                        Uri.parse("https://github.com/"+REPO+"/releases/tag/"+tag))); }
                    catch (RuntimeException unavailable) { later.run(); }
                }).show();
        });
    }
    private static boolean newerTag(String current,String tag) {
        if (tag==null || !tag.startsWith("v")) return false;
        int[] old=version(current), next=version(tag.substring(1));
        return old!=null && next!=null && newer(next,old);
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

