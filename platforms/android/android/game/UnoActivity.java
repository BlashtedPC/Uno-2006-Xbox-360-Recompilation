package com.blashted.unorecomp.android;

import org.libsdl.app.SDLActivity;
import android.util.Log;
import android.app.AlertDialog;
import android.app.UiModeManager;
import android.content.pm.PackageManager;
import android.content.res.Configuration;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.hardware.input.InputManager;
import android.view.InputDevice;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.provider.OpenableColumns;
import android.provider.DocumentsContract;
import java.util.LinkedHashMap;
import java.util.Map;
import android.widget.Toast;
import java.io.InputStream;
import java.io.OutputStream;
import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;

// No Play Services, storefront, or Google login. The SDL Java sources must
// come from the same pinned SDL revision as the native runtime.
public class UnoActivity extends SDLActivity {
    private static final String ANDROID_XR="android.software.xr.api.openxr";
    private static final int REQUEST_UNO_XR=221;
    private int pendingXrMode;
    private Intent nextXrLaunch;
    protected boolean isImmersiveXrLaunch() { return false; }
    private native boolean nativeArmXr(int mode,boolean hands,boolean gaze);
    private native void nativeXrForeground(boolean active);
    private native void nativeXrStop();
    private void notifyXrFocus(boolean active) {
        if(!isImmersiveXrLaunch()) return;
        try { nativeXrForeground(active); }
        catch(UnsatisfiedLinkError absent) {}
    }
    public boolean canOpenUnoXr() {
        if(tvMode || isImmersiveXrLaunch()) return false;
        final PackageManager pm=getPackageManager();
        return pm.hasSystemFeature(ANDROID_XR)||pm.hasSystemFeature("android.hardware.vr.headtracking")||
               pm.hasSystemFeature("oculus.software.handtracking");
    }
    public void showUnoXrSettings() {
        runOnUiThread(() -> {
            if(!canOpenUnoXr() || isFinishing() || isDestroyed()) return;
            new AlertDialog.Builder(this).setTitle("Open UNO in VR")
                .setItems(new String[]{"Controller pointer","Hand tracking + pinch","Eye gaze dwell"},
                    (dialog,mode) -> chooseUnoXr(mode))
                .setNegativeButton("Cancel",null).show();
        });
    }
    private String xrPermission(int mode) {
        if(mode!=1 && mode!=2)return null;
        final boolean standard=getPackageManager().hasSystemFeature(ANDROID_XR);
        return mode==1?(standard?"android.permission.HAND_TRACKING":"com.oculus.permission.HAND_TRACKING"):
                       (standard?"android.permission.EYE_TRACKING_FINE":"com.oculus.permission.EYE_TRACKING");
    }
    private void chooseUnoXr(int mode) {
        final String permission=xrPermission(mode);
        if(permission!=null) {
            try {getPackageManager().getPermissionInfo(permission,0);}
            catch(PackageManager.NameNotFoundException unsupported) {
                confirmUnoXr(0,"Tracking is not available. Use a controller instead.");
                return;
            }
            if(checkSelfPermission(permission)!=PackageManager.PERMISSION_GRANTED) {
                pendingXrMode=mode;
                requestPermissions(new String[]{permission},REQUEST_UNO_XR);
                return;
            }
        }
        confirmUnoXr(mode,"UNO will close this session and reopen in VR.");
    }
    @Override public void onRequestPermissionsResult(int req,String[] names,int[] results) {
        super.onRequestPermissionsResult(req,names,results);
        if(req!=REQUEST_UNO_XR)return;
        final int mode=pendingXrMode;pendingXrMode=0;
        if(results.length==1&&results[0]==PackageManager.PERMISSION_GRANTED)
            confirmUnoXr(mode,"UNO will close this session and reopen in VR.");
        else confirmUnoXr(0,"No tracking access was granted. Use a controller instead.");
    }
    private void confirmUnoXr(int mode,String message) {
        if(isFinishing()||isDestroyed())return;
        new AlertDialog.Builder(this).setTitle("Restart in VR?")
            .setMessage(message+" Hand and eye poses aren’t stored or sent.")
            .setPositiveButton("Restart",(dialog,which) -> {
                if(nextXrLaunch!=null) return;
                nextXrLaunch=new Intent(this,UnoImmersiveActivity.class);
                nextXrLaunch.setAction(Intent.ACTION_MAIN);
                nextXrLaunch.putExtra("unoPrivateXrMode",mode);
                finish();
            })
            .setNegativeButton("Cancel",null).show();
    }

    private String ownedId;
    private static native void nativeSetCameraForeground(boolean active);
    private static native boolean nativeMainMenuReady();
    private static native void nativeResetMainMenuReady();
    private final Handler setupHandoffHandler = new Handler(Looper.getMainLooper());
    private SetupHandoff setupHandoff = new SetupHandoff();
    private String setupHandoffToken;
    private void setSetupHandoffIntent(Intent intent) {
        String token=intent==null?null:intent.getStringExtra("UNO_SETUP_HANDOFF");
        if(token!=null && !token.matches("[0-9a-f]{32}"))token=null;
        if(token!=null && !token.equals(setupHandoffToken)) {
            setupHandoffToken=token;setupHandoff=new SetupHandoff();
            requestSetupReadyCheck();
        }
    }
    @Override protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);setIntent(intent);setSetupHandoffIntent(intent);
    }
    private SetupHandoff.Check startupUpdate = SetupHandoff.Check.PENDING;
    private volatile boolean nativeStartupActive;
    private final Runnable setupReadyPoll = new Runnable() {
        @Override public void run() {
            if (!nativeStartupActive || isDestroyed() || isFinishing() || !hasWindowFocus()
                || setupHandoff.complete() || startupUpdate==SetupHandoff.Check.UPDATE_AVAILABLE) return;
            boolean home=false;
            try { home=nativeMainMenuReady(); }
            catch (UnsatisfiedLinkError absent) { /* Older or failed native game: retain Setup. */ }
            if (setupHandoff.shouldAcknowledge(true,home,true,startupUpdate)) {
                launcherState("gameReady");
                return;
            }
            setupHandoffHandler.postDelayed(this,250);
        }
    };
    private void requestSetupReadyCheck() {
        setupHandoffHandler.removeCallbacks(setupReadyPoll);
        if (nativeStartupActive && !isDestroyed() && !isFinishing())
            setupHandoffHandler.post(setupReadyPoll);
    }

    private static native void nativeSetExternalInput(int mask);
    private InputManager inputManager;
    private static native boolean nativeTvRemote(int buttons);
    private volatile boolean tvMode;
    private final Handler tvHandler = new Handler(Looper.getMainLooper());
    private int tvHeld, tvPulsed, tvGeneration;
    private int tvCenterDevice = Integer.MIN_VALUE;
    private boolean tvOpenedOnHold;
    private AlertDialog tvActions;
    private final Runnable tvLongPress = () -> {
        if (tvCenterDevice == Integer.MIN_VALUE) return;
        tvOpenedOnHold = true;
        showTvActions();
    };
    private final Runnable tvReleasePulse = () -> {
        tvPulsed = 0;
        updateTvButtons(tvHeld);
    };

    // SDL's resizable-window orientation hint must never unlock portrait play.
    @Override public void setOrientationBis(int w, int h, boolean resizable, String hint) {
        runOnUiThread(() -> {
            int landscape = android.content.pm.ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE;
            if (getRequestedOrientation() != landscape) setRequestedOrientation(landscape);
        });
    }

    private static final java.util.concurrent.atomic.AtomicLong discordEpochs = new java.util.concurrent.atomic.AtomicLong();
    private final long discordEpoch = discordEpochs.incrementAndGet();
    private static native void nativeDiscordReady(long epoch, boolean ready);
    private static native int nativeGameFrames();
    /** The game loads for several seconds before its intro; say so meanwhile. */
    private void showLoading() {
        final android.widget.LinearLayout cover=new android.widget.LinearLayout(this);
        cover.setOrientation(android.widget.LinearLayout.VERTICAL);
        cover.setGravity(android.view.Gravity.CENTER);
        cover.setBackgroundColor(android.graphics.Color.BLACK);
        cover.addView(new android.widget.ProgressBar(this));
        final android.widget.TextView text=new android.widget.TextView(this);
        text.setText("Loading UNO…");
        text.setTextColor(android.graphics.Color.WHITE);
        text.setTextSize(18);
        text.setGravity(android.view.Gravity.CENTER);
        text.setPadding(0,24,0,0);
        cover.addView(text);
        addContentView(cover,new android.view.ViewGroup.LayoutParams(-1,-1));
        final long until=android.os.SystemClock.uptimeMillis()+30000;
        cover.post(new Runnable() {
            @Override public void run() {
                int frames;
                try { frames=nativeGameFrames(); } catch (UnsatisfiedLinkError missing) { frames=Integer.MAX_VALUE; }
                if(frames<3 && android.os.SystemClock.uptimeMillis()<until) { cover.postDelayed(this,100); return; }
                final android.view.ViewParent parent=cover.getParent();
                if(parent instanceof android.view.ViewGroup) ((android.view.ViewGroup)parent).removeView(cover);
            }
        });
    }

    @Override protected void onCreate(Bundle state) {
        setRequestedOrientation(android.content.pm.ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);
        final UiModeManager modes = getSystemService(UiModeManager.class);
        final PackageManager features = getPackageManager();
        tvMode = (modes != null && modes.getCurrentModeType() == Configuration.UI_MODE_TYPE_TELEVISION)
            || features.hasSystemFeature(PackageManager.FEATURE_TELEVISION)
            || features.hasSystemFeature(PackageManager.FEATURE_LEANBACK);
        Log.i("UNO","Launcher opened game activity.");
        super.onCreate(state);
        showLoading();
        // Official Social SDK initialization; this source is used only when the
        // genuine provider/AAR is linked and packaged in the signed app.
        try { nativeDiscordReady(discordEpoch,false); } catch (UnsatisfiedLinkError unavailable) {}
        boolean discordReady=false;
        try {
            com.discord.socialsdk.DiscordSocialSdkInit.setEngineActivity(this);
            discordReady=true;
        } catch (LinkageError | RuntimeException unavailable) {
            Log.w("UNO","Discord Rich Presence unavailable; normal play remains available.");
        }
        try { nativeDiscordReady(discordEpoch,discordReady); }
        catch (UnsatisfiedLinkError unavailable) { Log.w("UNO","Discord provider not loaded."); }

        // Observe layout changes, without replacing SDL's own inset listener.
        // All root-inset access stays on Android's UI thread.
        final android.view.View decor=getWindow().getDecorView();
        decor.getViewTreeObserver().addOnGlobalLayoutListener(this::publishHudInsets);
        decor.post(this::publishHudInsets);
        setSetupHandoffIntent(getIntent());
        UnoUpdates.check(this, result -> {
            startupUpdate=result;
            requestSetupReadyCheck();
        });
        if (tvMode) {
            if (android.os.Build.VERSION.SDK_INT >= 33)
                getOnBackInvokedDispatcher().registerOnBackInvokedCallback(
                    android.window.OnBackInvokedDispatcher.PRIORITY_DEFAULT, () -> pulseTv(5));
            Toast.makeText(this,
                "TV remote: press Menu or hold Select for UNO actions", Toast.LENGTH_LONG).show();
        }
    }

    private boolean updateTvButtons(int buttons) {
        try { return nativeTvRemote(buttons); }
        catch (UnsatisfiedLinkError ignored) { return false; }
    }

    private void resetTvInput(boolean detach) {
        ++tvGeneration;
        tvHandler.removeCallbacks(tvLongPress);
        tvHandler.removeCallbacks(tvReleasePulse);
        tvCenterDevice = Integer.MIN_VALUE;
        tvOpenedOnHold = false;
        tvHeld = tvPulsed = 0;
        updateTvButtons(detach ? -1 : 0);
    }

    private void pulseTv(int button) {
        tvPulsed |= 1 << button;
        updateTvButtons(tvHeld | tvPulsed);
        tvHandler.removeCallbacks(tvReleasePulse);
        // The guest polls virtual gamepad state. Keep brief taps visible across
        // several frames, without changing held D-pad behavior.
        tvHandler.postDelayed(tvReleasePulse, 110);
    }

    private static boolean remoteSelect(int key) {
        return key == KeyEvent.KEYCODE_DPAD_CENTER || key == KeyEvent.KEYCODE_ENTER
            || key == KeyEvent.KEYCODE_NUMPAD_ENTER || key == KeyEvent.KEYCODE_BUTTON_SELECT;
    }
    private static boolean physicalPad(InputDevice device) {
        return device != null && (device.supportsSource(InputDevice.SOURCE_GAMEPAD)
            || device.supportsSource(InputDevice.SOURCE_JOYSTICK));
    }
    private static boolean remoteKey(KeyEvent event) {
        final InputDevice device = event.getDevice();
        if (physicalPad(device)) return false;
        if (device != null && device.getKeyboardType() == InputDevice.KEYBOARD_TYPE_ALPHABETIC
            && !event.isFromSource(InputDevice.SOURCE_DPAD)
            && !device.supportsSource(InputDevice.SOURCE_DPAD)) return false;
        return true;
    }

    @Override public boolean dispatchKeyEvent(KeyEvent event) {
        if (!tvMode || !remoteKey(event))
            return super.dispatchKeyEvent(event);
        final int key = event.getKeyCode();
        final boolean down = event.getAction() == KeyEvent.ACTION_DOWN;
        if (!down && event.getAction() != KeyEvent.ACTION_UP) return super.dispatchKeyEvent(event);
        if (remoteSelect(key)) {
            if (down && event.getRepeatCount() == 0) {
                tvCenterDevice = event.getDeviceId();
                tvOpenedOnHold = false;
                tvHandler.removeCallbacks(tvLongPress);
                tvHandler.postDelayed(tvLongPress, 540);
            } else if (!down && tvCenterDevice == event.getDeviceId()) {
                tvCenterDevice = Integer.MIN_VALUE;
                tvHandler.removeCallbacks(tvLongPress);
                if (!event.isCanceled() && !tvOpenedOnHold) pulseTv(4);
                tvOpenedOnHold = false;
            }
            return true;
        }
        if (key == KeyEvent.KEYCODE_MENU) {
            if (!down && !event.isCanceled()) showTvActions();
            return true;
        }
        final int button;
        switch (key) {
            case KeyEvent.KEYCODE_DPAD_UP: button = 0; break;
            case KeyEvent.KEYCODE_DPAD_DOWN: button = 1; break;
            case KeyEvent.KEYCODE_DPAD_LEFT: button = 2; break;
            case KeyEvent.KEYCODE_DPAD_RIGHT: button = 3; break;
            case KeyEvent.KEYCODE_BACK: button = 5; break;
            default: return super.dispatchKeyEvent(event);
        }
        final int bit = 1 << button;
        if (down && !event.isCanceled()) {
            if (button == 5) { if (event.getRepeatCount() == 0) pulseTv(button); }
            else { tvHeld |= bit; updateTvButtons(tvHeld | tvPulsed); }
        } else if (button != 5) {
            tvHeld &= ~bit;
            updateTvButtons(tvHeld | tvPulsed);
        }
        return true;
    }

    @Override public void onBackPressed() {
        if (tvMode) pulseTv(5);
        else super.onBackPressed();
    }

    @Override public boolean dispatchTouchEvent(MotionEvent event) {
        // Touch-only HUD and input must never reappear on a TV, even while
        // the remote is disconnected. Mouse input uses SDL's normal path.
        if (tvMode && event.isFromSource(InputDevice.SOURCE_TOUCHSCREEN)) return true;
        return super.dispatchTouchEvent(event);
    }

    private void showTvActions() {
        if (tvActions != null || isFinishing()) return;
        tvHeld = tvPulsed = 0;
        updateTvButtons(0);
        // Use the platform's focusable TV dialog; no touchscreen or key chord
        // required. Xbox legends match the guest's visible native prompts.
        final String[] labels = {"Pause / Resume", "RexLiveless Guide", "Call UNO (X)",
            "Challenge / Second action (Y)", "Previous blade (LB)", "Next blade (RB)", "Exit UNO"};
        tvActions = new AlertDialog.Builder(this).setTitle("UNO remote actions")
            .setItems(labels, (dialog, which) -> {
                if (which == 6) {
                    new AlertDialog.Builder(this).setTitle("Exit UNO?")
                        .setNegativeButton("Cancel", null).setPositiveButton("Exit", (d, w) -> finish())
                        .show();
                    return;
                }
                final int generation = tvGeneration;
                tvHandler.postDelayed(() -> {
                    if (generation == tvGeneration) pulseTv(which + 6);
                }, 120);
            })
            .setNegativeButton("Close", null)
            .create();
        tvActions.setOnKeyListener((dialog, key, event) -> {
            // The center press that opened this menu must not activate a row.
            if (tvOpenedOnHold && remoteSelect(key)) {
                if (event.getAction() == KeyEvent.ACTION_UP) {
                    tvOpenedOnHold = false;
                    tvCenterDevice = Integer.MIN_VALUE;
                }
                return true;
            }
            return false;
        });
        tvActions.setOnDismissListener(dialog -> {
            tvActions = null;
            tvOpenedOnHold = false;
            tvCenterDevice = Integer.MIN_VALUE;
        });
        tvActions.show();
    }
    private final InputManager.InputDeviceListener inputs = new InputManager.InputDeviceListener() {
        @Override public void onInputDeviceAdded(int id) { publishExternalInput(); }
        @Override public void onInputDeviceRemoved(int id) { publishExternalInput(); }
        @Override public void onInputDeviceChanged(int id) { publishExternalInput(); }
    };

    private void publishExternalInput() {
        int mask = 0;
        final InputManager manager = getSystemService(InputManager.class);
        if (manager != null) {
            for (int id : manager.getInputDeviceIds()) {
                final InputDevice d = manager.getInputDevice(id);
                if (d == null || d.isVirtual() || !d.isExternal()) continue;
                if (d.supportsSource(InputDevice.SOURCE_GAMEPAD) ||
                    d.supportsSource(InputDevice.SOURCE_JOYSTICK)) mask |= 1;
                if (d.supportsSource(InputDevice.SOURCE_MOUSE) ||
                    d.supportsSource(InputDevice.SOURCE_MOUSE_RELATIVE) ||
                    (d.supportsSource(InputDevice.SOURCE_KEYBOARD) &&
                     d.getKeyboardType() == InputDevice.KEYBOARD_TYPE_ALPHABETIC)) mask |= 2;
            }
        }
        try { nativeSetExternalInput(mask | (tvMode ? 5 : 0)); }
        catch (UnsatisfiedLinkError ignored) { /* Before SDL loads UNO. */ }
    }

    @Override protected void onPause() {
        notifyXrFocus(false);
        if (tvMode) {
            if (tvActions != null) tvActions.dismiss();
            resetTvInput(true);
        }
        if (inputManager != null) {
            inputManager.unregisterInputDeviceListener(inputs);
            inputManager = null;
        }
        try { nativeSetCameraForeground(false); }
        catch (UnsatisfiedLinkError ignored) { /* SDL failed to load; no camera can be open. */ }
        super.onPause();
    }

    @Override public void onWindowFocusChanged(boolean focus) {
        notifyXrFocus(focus);
        super.onWindowFocusChanged(focus);
        if(focus)getWindow().getDecorView().post(this::publishHudInsets);
        if (focus) requestSetupReadyCheck();
        else setupHandoffHandler.removeCallbacks(setupReadyPoll);
        if (!focus && tvMode && tvActions == null) resetTvInput(false);
    }

    @Override protected void onResume() {
        super.onResume();
        getWindow().getDecorView().post(this::publishHudInsets);
        notifyXrFocus(true);
        if (inputManager == null) {
            inputManager = getSystemService(InputManager.class);
            if (inputManager != null) inputManager.registerInputDeviceListener(inputs, null);
        }
        publishExternalInput();
        try { nativeSetCameraForeground(true); }
        catch (UnsatisfiedLinkError ignored) { /* SDL failed to load; camera stays unavailable. */ }
    }
    public static byte[] httpsRequest(String method,String url,String token,
                                      String type,byte[] body,int timeoutMs) {
        return UnoHttps.request(method,url,token,type,body,timeoutMs);
    }

    private static native void nativeHudInsets(int width,int height,int left,int top,int right,int bottom);
    private int[] lastHudInsets;
    private void publishHudInsets() {
        if(isFinishing()||isDestroyed())return;
        final android.view.View decor=getWindow().getDecorView();
        final android.view.WindowInsets i=decor.getRootWindowInsets();
        final int w=decor.getWidth(),h=decor.getHeight();
        if(i==null||w<=0||h<=0)return;
        // These APIs exist at the game's minimum API 29. Include physical
        // cutouts and mandatory navigation gestures, not keyboard height.
        final android.graphics.Insets gestures=i.getMandatorySystemGestureInsets();
        final android.view.DisplayCutout cutout=i.getDisplayCutout();
        int left=gestures.left,top=gestures.top,right=gestures.right,bottom=gestures.bottom;
        if(cutout!=null){
            left=Math.max(left,cutout.getSafeInsetLeft());top=Math.max(top,cutout.getSafeInsetTop());
            right=Math.max(right,cutout.getSafeInsetRight());bottom=Math.max(bottom,cutout.getSafeInsetBottom());
        }
        final int[] values={w,h,left,top,right,bottom};
        if(java.util.Arrays.equals(values,lastHudInsets))return;
        try {
            nativeHudInsets(w,h,left,top,right,bottom);
            lastHudInsets=values;
        } catch(UnsatisfiedLinkError notLoaded) { /* retry on next layout/focus */ }
    }

    public float unoTopCutoutFraction() {
        final android.view.View view = getWindow().getDecorView();
        final android.view.WindowInsets insets = view.getRootWindowInsets();
        if (insets == null || view.getHeight() <= 0) return -1.0f;
        final android.view.DisplayCutout cutout = insets.getDisplayCutout();
        return cutout == null ? 0.0f : (float)cutout.getSafeInsetTop() / view.getHeight();
    }

    public boolean unoClock24Hour() {
        return android.text.format.DateFormat.is24HourFormat(this);
    }

    private static final int PICK_GUIDE_PICTURE = 6044;
    private static native void nativeUnoPicture(long id, String path, int error);
    private long pendingGuidePicture;
    private final GuidePictureRequest guidePictureRequest = new GuidePictureRequest();
    private void completeGuidePicture(long id, String path, int error) {
        if (guidePictureRequest.finish(id)) nativeUnoPicture(id, path, error);
    }

    public void pickUnoPicture(long id) {
        runOnUiThread(() -> {
            if (isFinishing() || isDestroyed() || pendingGuidePicture != 0 || !guidePictureRequest.begin(id)) {
                nativeUnoPicture(id, null, 1);
                return;
            }
            final Intent pick = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            pick.setType("image/*");
            pick.addCategory(Intent.CATEGORY_OPENABLE);
            pick.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
            pendingGuidePicture = id;
            try {
                startActivityForResult(pick, PICK_GUIDE_PICTURE);
            } catch (android.content.ActivityNotFoundException | SecurityException e) {
                pendingGuidePicture = 0;
                completeGuidePicture(id, null, 1);
            }
        });
    }

    private void readGuidePicture(long id, Uri uri) {
        Path temporary = null;
        try {
            if (uri == null || !"content".equals(uri.getScheme()))
                throw new IOException("No readable picture");
            temporary = Files.createTempFile(getCacheDir().toPath(), "guide-picture-", ".img");
            try (InputStream in = getContentResolver().openInputStream(uri);
                 OutputStream out = Files.newOutputStream(temporary)) {
                if (in == null) throw new IOException("No picture stream");
                byte[] buffer = new byte[32768];
                int size = 0;
                for (int count; (count = in.read(buffer)) != -1;) {
                    size += count;
                    if (size > 20 * 1024 * 1024) throw new IOException("Picture too large");
                    out.write(buffer, 0, count);
                }
                if (size == 0) throw new IOException("Empty picture");
            }
            completeGuidePicture(id, temporary.toString(), 0);
        } catch (IOException | SecurityException | IllegalArgumentException e) {
            completeGuidePicture(id, null, 2);
        } finally {
            if (temporary != null) try { Files.deleteIfExists(temporary); } catch (IOException ignored) {}
        }
    }

    public void pickUnoImport(int kind) {
        if (kind<1 || kind>5) return;
        runOnUiThread(() -> {
            final Intent pick=new Intent((kind==4 || kind==5) ? Intent.ACTION_OPEN_DOCUMENT_TREE : Intent.ACTION_OPEN_DOCUMENT);
            if (kind!=4 && kind!=5) {
                pick.setType("*/*");
                pick.addCategory(Intent.CATEGORY_OPENABLE);
            }
            pick.putExtra(Intent.EXTRA_LOCAL_ONLY,true);
            pick.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
            try { startActivityForResult(pick,6030+kind); }
            catch (android.content.ActivityNotFoundException e) { explain("No Android file picker was found."); }
        });
    }

    @Override protected void onActivityResult(int requestCode,int resultCode,Intent data) {
        super.onActivityResult(requestCode,resultCode,data);
        if (requestCode == PICK_GUIDE_PICTURE) {
            final long id = pendingGuidePicture;
            pendingGuidePicture = 0;
            if (id == 0) return;
            if (resultCode != RESULT_OK) completeGuidePicture(id, null, 0);
            else {
                final Uri uri = data == null ? null : data.getData();
                new Thread(() -> readGuidePicture(id, uri), "UNO photo import").start();
            }
            return;
        }
        final int kind=requestCode-6030;
        if (kind<1 || kind>5 || resultCode!=RESULT_OK || data==null || data.getData()==null) return;
        final Uri uri=data.getData();
        // User-selected content grant only. No broad storage access or uploads.
        if (!"content".equals(uri.getScheme())) return;
        new Thread(() -> {
            try {
                if (kind==4 || kind==5) {
                    importContentFolder(uri,kind);
                    explain(kind==4?"Deck folder imported. Reopen UNO to load it.":"Playlist imported. Reopen Custom Music and select Playlists.");
                    return;
                }
                String name=null;
                try (Cursor rows=getContentResolver().query(uri,new String[]{OpenableColumns.DISPLAY_NAME},null,null,null)) {
                    if (rows!=null && rows.moveToFirst()) name=rows.getString(0);
                }
                try (InputStream input=getContentResolver().openInputStream(uri)) {
                    if (input==null) throw new IOException("Unable to open the selected file.");
                    PlayerImport.add(getFilesDir().toPath().resolve("uno"),kind,name,input);
                }
                explain(kind==1?"Deck imported. Reopen UNO to load it.":
                    kind==2?"Track imported. Reopen the Custom Music menu.":"Avatar imported. Use Rescan in UNO Settings.");
            } catch (IOException | SecurityException | IllegalArgumentException e) {
                explain("Import failed: "+ e.getMessage());
            }
        },"UNO content import").start();
    }

    private void importContentFolder(Uri uri,int kind) throws IOException {
        final String id=DocumentsContract.getTreeDocumentId(uri);
        final Uri doc=DocumentsContract.buildDocumentUriUsingTree(uri,id);
        final String name;
        try (Cursor row=getContentResolver().query(doc,new String[]{OpenableColumns.DISPLAY_NAME},null,null,null)) {
            if (row==null || !row.moveToFirst()) throw new IOException("Could not open this folder.");
            name=row.getString(0);
        }
        final Uri children=DocumentsContract.buildChildDocumentsUriUsingTree(uri,id);
        final Map<String,PlayerImport.DeckFile> files=new LinkedHashMap<>();
        try (Cursor rows=getContentResolver().query(children,new String[]{
                DocumentsContract.Document.COLUMN_DOCUMENT_ID,DocumentsContract.Document.COLUMN_DISPLAY_NAME,
                DocumentsContract.Document.COLUMN_MIME_TYPE},null,null,null)) {
            if (rows==null) throw new IOException("Could not read this folder.");
            while (rows.moveToNext()) {
                if (DocumentsContract.Document.MIME_TYPE_DIR.equals(rows.getString(2))) continue;
                final Uri file=DocumentsContract.buildDocumentUriUsingTree(uri,rows.getString(0));
                final String leaf=rows.getString(1);
                if (leaf==null) throw new IOException("Invalid content filename.");
                if (kind==5 && !leaf.toLowerCase(java.util.Locale.ROOT).endsWith(".wav")) continue;
                if (files.size()>=64 || files.containsKey(leaf))
                    throw new IOException("Invalid or too many content files.");
                files.put(leaf,() -> {
                    final InputStream input=getContentResolver().openInputStream(file);
                    if (input==null) throw new IOException("Could not read a deck asset.");
                    return input;
                });
            }
        }
        if (kind==5) PlayerImport.addPlaylist(getFilesDir().toPath().resolve("uno"),name,files);
        else PlayerImport.addDeck(getFilesDir().toPath().resolve("uno"),name,files);
    }

    private void explain(String text) {
        runOnUiThread(() -> Toast.makeText(this,text,Toast.LENGTH_LONG).show());
    }

    @Override protected void main() {
        try (java.nio.channels.FileChannel gate=java.nio.channels.FileChannel.open(
                getFilesDir().toPath().resolve("game-worker.lock"),
                java.nio.file.StandardOpenOption.CREATE,java.nio.file.StandardOpenOption.WRITE);
             java.nio.channels.FileLock lease=gate.tryLock()) {
            if (lease==null) { explain("UNO is already running. Close it first."); return; }
            mainWithWorkerLease();
        } catch (IOException | java.nio.channels.OverlappingFileLockException error) {
            explain("Couldn't open UNO's local game session.");
        }
    }
    private void mainWithWorkerLease() {
        publishExternalInput();
        // The SDL worker loads the built-in settings schema before the game.
        // The player's writable uno_2006.toml is separate and untouched.
        try {
            final Path home = getFilesDir().toPath().resolve("uno");
            Files.createDirectories(home);
            ownedId = OwnedContent.prepare(home, name -> getAssets().open(name));
            final Path scratch = Files.createTempFile(home, ".settings-", ".json");
            try {
                try (InputStream input = getAssets().open("recomplauncher.json");
                     OutputStream output = Files.newOutputStream(scratch)) {
                    final byte[] buf = new byte[8192];
                    int read, total = 0;
                    while ((read = input.read(buf)) >= 0) {
                        total += read;
                        if (total > 1024 * 1024) throw new IOException("Invalid UNO settings schema");
                        output.write(buf, 0, read);
                    }
                    if (total == 0) throw new IOException("Empty UNO settings schema");
                }
                Files.move(scratch, home.resolve("recomplauncher.json"),
                    StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
            } finally {
                Files.deleteIfExists(scratch);
            }
        } catch (IOException e) {
            Log.e("UNO", "Could not prepare the private UNO app data.", e);
            if (ownedId == null) {
                launcherState("gameNeedsSetup");
                final java.util.concurrent.CountDownLatch dismissed = new java.util.concurrent.CountDownLatch(1);
                runOnUiThread(() -> {
                    if (isFinishing() || isDestroyed()) { dismissed.countDown(); return; }
                    new android.app.AlertDialog.Builder(this)
                        .setTitle("UNO could not start")
                        .setMessage("UNO couldn't load the personal game files. Open UNO Setup to repair or rebuild your copy.")
                        .setPositiveButton("Close", (d, w) -> finish())
                        .setOnDismissListener(d -> dismissed.countDown()).show();
                });
                // Keep the SDL activity alive long enough to show the error.
                // Returning immediately would close the dialog with the game.
                try { dismissed.await(3, java.util.concurrent.TimeUnit.MINUTES); }
                catch(InterruptedException stop) { Thread.currentThread().interrupt(); }
                return;
            }
        }
        // Keep the Setup recovery task until the real native home scene and
        // startup release check have completed. No fixed startup timer.
        try { nativeResetMainMenuReady(); nativeStartupActive=true; }
        catch (UnsatisfiedLinkError absent) { nativeStartupActive=false; }
        setupHandoffHandler.post(setupReadyPoll);
        Log.i("UNO","Verified game content; starting native UNO.");
        try {
            if(isImmersiveXrLaunch()) {
                final int mode=getIntent().getIntExtra("unoPrivateXrMode",0);
                final String permission=xrPermission(mode);
                final boolean allowed=permission!=null &&
                    checkSelfPermission(permission)==PackageManager.PERMISSION_GRANTED;
                try {
                    if(!nativeArmXr(mode,allowed&&mode==1,allowed&&mode==2))
                        explain("No supported headset runtime; starting normal UNO.");
                } catch(UnsatisfiedLinkError absent) {
                    explain("This build does not contain the immersive renderer.");
                }
            }
            super.main();
        }
        finally { if(isImmersiveXrLaunch()){try {nativeXrStop();}catch(UnsatisfiedLinkError ignored){}} nativeStartupActive=false; setupHandoffHandler.removeCallbacks(setupReadyPoll); Log.i("UNO","Native UNO returned."); }
    }

    private void launcherState(String method) {
        try {
            final Bundle extras=new Bundle();
            if(setupHandoffToken!=null)extras.putString("UNO_SETUP_HANDOFF",setupHandoffToken);
            getContentResolver().call(Uri.parse("content://com.blashted.unorecomp.setup.launcher"),
                                      method,null,extras);
        } catch (RuntimeException ignored) { /* Earlier or absent Setup. */ }
    }

    @Override protected void onDestroy() {
        try { nativeDiscordReady(discordEpoch,false); } catch (UnsatisfiedLinkError unavailable) {}
        final boolean ended = isFinishing() && !isChangingConfigurations();
        // Native picker state can outlive an Activity recreation. Cancel exactly
        // once; a late copy worker must not deliver a stale selection.
        final long canceledPicture = guidePictureRequest.cancel();
        pendingGuidePicture = 0;
        if (canceledPicture != 0) {
            try { nativeUnoPicture(canceledPicture, null, 0); } catch (UnsatisfiedLinkError ignored) {}
        }
        super.onDestroy();
        // Only this detached game worker has this suffix in release manifests.
        // Don't reuse native SDL/ReX state after an activity-level finish.
        if (ended && nextXrLaunch!=null) {
            try { startActivity(nextXrLaunch); } catch (RuntimeException unavailable) {}
            nextXrLaunch=null;
        }
        String process=android.app.Application.getProcessName();
        if (ended && ((getPackageName()+":game").equals(process)||(getPackageName()+":xrgame").equals(process)))
            android.os.Process.killProcess(android.os.Process.myPid());
    }

    @Override protected String getMainSharedObject() {
        // The local single APK stores native libraries without extracting
        // them. The Android loader resolves this library inside that APK.
        return getApplicationInfo().nativeLibraryDir + "/libuno_2006.so";
    }

    @Override protected String[] getLibraries() {
        return isImmersiveXrLaunch()?new String[]{"uno_2006", "SDL3", "uno_android_xr"}:
                                    new String[]{"uno_2006", "SDL3"};
    }

    @Override protected String[] getArguments() {
        return new String[]{"--uno-owned-id=" + ownedId};
    }

    @Override protected String getMainFunction() {
        return "SDL_main";
    }
}


