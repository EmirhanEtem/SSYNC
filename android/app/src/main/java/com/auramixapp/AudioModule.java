package com.auramixapp;

import android.Manifest;
import android.content.pm.PackageManager;
import android.content.res.AssetManager;
import android.util.Log;
import androidx.annotation.NonNull;
import androidx.core.app.ActivityCompat;
import androidx.core.content.ContextCompat;
import com.facebook.react.bridge.Promise;
import com.facebook.react.bridge.ReactApplicationContext;
import com.facebook.react.bridge.ReactContextBaseJavaModule;
import com.facebook.react.bridge.ReactMethod;
import com.facebook.react.bridge.WritableMap;
import com.facebook.react.bridge.Arguments;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;

public class AudioModule extends ReactContextBaseJavaModule {
    private static final String TAG = "AuraMix-Module";
    private static final int PERM_REQ = 200;

    static { System.loadLibrary("auramix_engine"); }

    // ── JNI declarations ──────────────────────────────────────────
    private native boolean nativeInit(String modelPath);
    private native boolean nativeStart();
    private native void    nativeStop();
    private native void    nativeSetGain(int stemIndex, float gain);
    private native float   nativeGetGain(int stemIndex);
    private native float   nativeGetInferenceTimeUs();
    private native boolean nativeIsReady();
    private native void    nativeShutdown();
    private native float   nativeGetInputLevelDb();
    // Discovery
    private native String  nativeGetDiscoveredSounds();
    private native void    nativeSetDiscoveryGain(int id, float gain);
    private native int     nativeGetDiscoveryCount();

    public AudioModule(ReactApplicationContext ctx) { super(ctx); }
    @Override @NonNull public String getName() { return "AudioModule"; }

    @ReactMethod
    public void init(String assetName, Promise promise) {
        try {
            String path = copyAsset(assetName);
            if (nativeInit(path)) { promise.resolve(true); }
            else promise.reject("INIT_FAIL", "Native init failed");
        } catch (IOException e) {
            promise.reject("ASSET_ERR", e.getMessage(), e);
        }
    }

    @ReactMethod
    public void start(Promise promise) {
        if (!nativeIsReady()) { promise.reject("NOT_READY", "Call init() first"); return; }
        ReactApplicationContext ctx = getReactApplicationContext();
        if (ContextCompat.checkSelfPermission(ctx, Manifest.permission.RECORD_AUDIO)
                != PackageManager.PERMISSION_GRANTED) {
            if (getCurrentActivity() != null) {
                ActivityCompat.requestPermissions(getCurrentActivity(),
                    new String[]{Manifest.permission.RECORD_AUDIO, Manifest.permission.BLUETOOTH_CONNECT},
                    PERM_REQ);
                promise.reject("PERMISSION_NEEDED", "Microphone permission required.");
            } else {
                promise.reject("NO_ACTIVITY", "No activity for permission request");
            }
            return;
        }
        if (nativeStart()) promise.resolve(true);
        else promise.reject("START_FAIL", "Oboe stream failed");
    }

    @ReactMethod public void stop() { nativeStop(); }

    @ReactMethod
    public void setGain(int stemIndex, double gain) {
        nativeSetGain(stemIndex, (float) gain);
    }

    @ReactMethod
    public void getDiscoveredSounds(Promise promise) {
        try {
            String json = nativeGetDiscoveredSounds();
            promise.resolve(json);
        } catch (Exception e) {
            promise.reject("DISCOVERY_ERR", e.getMessage(), e);
        }
    }

    @ReactMethod
    public void setDiscoveryGain(int id, double gain) {
        nativeSetDiscoveryGain(id, (float) gain);
    }

    @ReactMethod
    public void getInputLevel(Promise promise) {
        promise.resolve((double) nativeGetInputLevelDb());
    }

    @ReactMethod
    public void getStatus(Promise promise) {
        WritableMap map = Arguments.createMap();
        map.putBoolean("ready", nativeIsReady());
        map.putDouble("inferenceTimeUs", nativeGetInferenceTimeUs());
        map.putDouble("inputLevelDb", nativeGetInputLevelDb());
        map.putInt("discoveryCount", nativeGetDiscoveryCount());
        promise.resolve(map);
    }

    @ReactMethod public void shutdown() { nativeShutdown(); }

    private String copyAsset(String name) throws IOException {
        File out = new File(getReactApplicationContext().getFilesDir(), name);
        if (out.exists() && out.length() > 0) return out.getAbsolutePath();
        AssetManager am = getReactApplicationContext().getAssets();
        try (InputStream in = am.open(name); FileOutputStream fos = new FileOutputStream(out)) {
            byte[] buf = new byte[8192]; int n;
            while ((n = in.read(buf)) != -1) fos.write(buf, 0, n);
        }
        return out.getAbsolutePath();
    }
}
