package com.blashted.unorecomp.setup;




import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import org.json.JSONObject;

/** UNO Setup release entry point. */
public final class NativeSetupActivity extends SetupActivity {
    @Override protected boolean needsPairing(){return false;}

    @Override protected boolean openFromCatalog() {
        if (!CatalogLaunch.needsRepair(this) && CatalogLaunch.openBuiltGame(this,expectedGamePackage())) return true;
        // An installed but older game keeps its icon: this screen offers the update.
        try { getPackageManager().getPackageInfo(expectedGamePackage(),0); }
        catch (android.content.pm.PackageManager.NameNotFoundException removed) { CatalogLaunch.setupIcon(this,true); }
        return false;
    }

    @Override protected BuildAction buildAction(String unused) {
        return new BuildAction() {
            private SetupStorageMeter meter;
            @Override public void beforeCopy(Path root) throws IOException {meter=SetupStorageMeter.start(root);}
            @Override public void afterCopyAndBuild() {if(meter!=null) meter.close();}
            @Override public void run(android.content.Context app,Path job,Path base,Path patch,
                    Path output,java.util.function.Consumer<String> progress, java.util.function.IntConsumer percent) throws IOException {
            try {
                String descriptor;
                try(InputStream in=app.getAssets().open("uno-toolset.json")) {
                    byte[] buf=new byte[4097];
                    int size=0;
                    for(int n;(n=in.read(buf,size,buf.length-size))>0;) {
                        size+=n; if(size>=buf.length) throw new IOException("Invalid Android setup toolset descriptor.");
                    }
                    descriptor=new String(buf,0,size,StandardCharsets.UTF_8);
                }
                JSONObject config=new JSONObject(descriptor);
                if(config.getInt("version")!=1 || !"release".equals(config.optString("mode")) || config.has("private_fixture") || config.has("localqa"))
                    throw new IOException("This version of UNO Setup requires its matching release toolset.");
                progress.accept("Verifying the Android build dependencies.");
                LocalVerifiedToolset tools;
                try(InputStream embedded=app.getAssets().open("uno-toolset.zip")) {
                    tools=LocalVerifiedToolset.openEmbedded(job.toRealPath(),embedded,config.getString("sha256"));
                }
                meter.sample();
                Path complete=LocalUnoBuild.run(app,job,tools,config.optString("game_shell_sha256",""),meter,progress,percent);
                if(!Files.isSameFile(complete,output)) throw new IOException("UNO Setup did not produce the expected local APK.");
                android.util.Log.i("UNOSetup","Peak internal free-space change during build: "+
                    meter.peakObservedBytes()+" bytes, "+meter.successfulSamples()+" samples. Install space not included.");
            } catch(IOException e) {
                throw e;
            } catch(LinkageError e) {
                android.util.Log.e("UNOSetup", "On-device builder linkage failure (Android API "
                    + android.os.Build.VERSION.SDK_INT + ", " + e.getClass().getSimpleName() + ").", e);
                if (e instanceof NoSuchMethodError || e instanceof NoSuchFieldError ||
                    e instanceof NoClassDefFoundError) {
                    throw new IOException("UNO Setup hit an Android compatibility error. "
                        + "Please report your device model, Android version and the UNOSetup log.", e);
                }
                throw new IOException("UNO Setup could not load a required build component. "
                    + "Please report your device model, Android version and the UNOSetup log.", e);
            } catch(Exception e) {
                throw new IOException("The local build could not finish. "+e.getMessage(),e);
            }
            }
        };
    }
}

