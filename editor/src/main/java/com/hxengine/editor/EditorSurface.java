package com.hxengine.editor;

import android.content.Context;
import android.graphics.PixelFormat;
import android.util.Log;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.SurfaceView;

/**
 * Native Vulkan editor viewport. All editor chrome stays in Java; this view
 * owns the engine surface and the render thread.
 */
public class EditorSurface extends SurfaceView implements SurfaceHolder.Callback, Runnable {
    public interface Listener {
        void onEditorSurfaceReady();
        void onEditorSurfaceFailed(String message);
    }

    private static final String TAG = "HXEditorSurface";

    static {
        System.loadLibrary("hxeditor");
    }

    private final Context context;
    private final String projectPath;
    private Listener listener;
    private Thread renderThread;
    private volatile boolean running;
    private volatile boolean ready;
    private final java.util.ArrayDeque<Runnable> pending = new java.util.ArrayDeque<>();
    private volatile int surfaceWidth = 1;
    private volatile int surfaceHeight = 1;

    public EditorSurface(Context context, String projectPath, Listener listener) {
        super(context);
        this.context = context;
        this.projectPath = projectPath;
        this.listener = listener;
        getHolder().addCallback(this);
        setFocusable(true);
        setFocusableInTouchMode(true);
        setKeepScreenOn(true);
        getHolder().setFormat(PixelFormat.RGBA_8888);
    }

    @Override
    public void surfaceCreated(SurfaceHolder holder) {
        start(holder.getSurface(), getWidth(), getHeight());
    }

    @Override
    public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
        surfaceWidth = Math.max(1, width);
        surfaceHeight = Math.max(1, height);
        if (running) nativeResize(surfaceWidth, surfaceHeight);
    }

    @Override
    public void surfaceDestroyed(SurfaceHolder holder) {
        stop();
    }

    private void start(Surface surface, int width, int height) {
        if (running) return;
        surfaceWidth = Math.max(1, width);
        surfaceHeight = Math.max(1, height);
        if (!nativeCreate(surface, projectPath, surfaceWidth, surfaceHeight)) {
            String message = "Vulkan 编辑器初始化失败";
            Log.e(TAG, message);
            if (listener != null) listener.onEditorSurfaceFailed(message);
            return;
        }
        running = true;
        ready = true;
        renderThread = new Thread(this, "HXEditorRender");
        renderThread.start();
        while (!pending.isEmpty()) {
            Runnable action = pending.poll();
            if (action != null) action.run();
        }
        if (listener != null) listener.onEditorSurfaceReady();
    }

    private void stop() {
        running = false;
        ready = false;
        Thread thread = renderThread;
        renderThread = null;
        if (thread != null) {
            try { thread.join(2000); } catch (InterruptedException ignored) { Thread.currentThread().interrupt(); }
        }
        nativeDestroy();
    }

    public boolean isReady() { return ready; }

    /** Runs now if the native editor is alive, otherwise after the surface is recreated. */
    public void runWhenReady(Runnable action) {
        if (ready) action.run();
        else pending.add(action);
    }

    @Override
    public void run() {
        while (running) {
            nativeFrame();
            try { Thread.sleep(16); } catch (InterruptedException ignored) { Thread.currentThread().interrupt(); break; }
        }
    }

    public int pick(float x, float y) { return nativePick(x, y); }
    public void tap(float x, float y) { nativeTap(x, y); }
    public void beginDrag(float x, float y, int mode) { nativeBeginDrag(x, y, mode); }
    public void drag(float dx, float dy) { nativeDrag(dx, dy); }
    public void orbit(float dx, float dy) { nativeOrbit(dx, dy); }
    public void zoom(float delta) { nativeZoom(delta); }
    public int addCube() { return nativeAddCube(); }
    public int addTerrain(int resolution, float width, float depth, float heightScale) {
        return nativeAddTerrain(resolution, width, depth, heightScale);
    }
    public void save() { nativeSave(); }
    public void resetCamera() { nativeResetCamera(); }
    public String info() { return nativeInfo(); }
    public void setSelected(int index) { nativeSetSelected(index); }
    public void setPosition(int index, float x, float y, float z) { nativeSetPosition(index, x, y, z); }
    public void setScale(int index, float x, float y, float z) { nativeSetScale(index, x, y, z); }
    public void setTransform(int index, float px, float py, float pz, float rx, float ry, float rz,
                             float sx, float sy, float sz) {
        nativeSetTransform(index, px, py, pz, rx, ry, rz, sx, sy, sz);
    }
    public void setName(int index, String name) { nativeSetName(index, name); }
    public void setColor(int index, float r, float g, float b, float a) { nativeSetColor(index, r, g, b, a); }
    public void setCollision(int index, boolean enabled) { nativeSetCollision(index, enabled); }
    public void setPhysics(int index, boolean enabled) { nativeSetPhysics(index, enabled); }
    public int newScene(String name) { return nativeNewScene(name); }
    public int deleteScene(int index) { return nativeDeleteScene(index); }
    public int switchScene(int index) { return nativeSwitchScene(index); }
    public void setSceneSettings(boolean is2D, boolean gravity, boolean cameraPhysics, float orthoHeight) {
        nativeSetSceneSettings(is2D, gravity, cameraPhysics, orthoHeight);
    }
    public void setTexture(int index, String path) { nativeSetTexture(index, path); }
    public void setModel(int index, String path) { nativeSetModel(index, path); }
    public int addAnimation(String name) { return nativeAddAnimation(name); }
    public void addAnimationKey(int animationIndex, int target, float time) {
        nativeAddAnimationKey(animationIndex, target, time);
    }
    public void assignAnimation(int animationIndex) { nativeAssignAnimation(animationIndex); }
    public void deleteAnimation(int animationIndex) { nativeDeleteAnimation(animationIndex); }
    public int addCutscene(String name) { return nativeAddCutscene(name); }
    public void addCutsceneKey(int cutsceneIndex, float time) {
        nativeAddCutsceneKey(cutsceneIndex, time);
    }
    public void assignCutscene(int cutsceneIndex, boolean playOnOpen) {
        nativeAssignCutscene(cutsceneIndex, playOnOpen);
    }
    public void setCutsceneVideo(int cutsceneIndex, String path) {
        nativeSetCutsceneVideo(cutsceneIndex, path);
    }
    public void deleteCutscene(int cutsceneIndex) { nativeDeleteCutscene(cutsceneIndex); }
    public void setSceneShader(String spvPath, String sourcePath) {
        nativeSetSceneShader(spvPath, sourcePath);
    }
    public void clearSceneShader() { nativeClearSceneShader(); }
    public int importModel(String sourcePath) { return nativeImportModel(sourcePath); }
    public void setFrameAnimation(int index, String directory, int count, float fps) {
        nativeSetFrameAnimation(index, directory, count, fps);
    }
    public void setLayer(int index, int layer) { nativeSetEntityLayer(index, layer); }
    public void setSceneName(String name) { nativeSetSceneName(name); }
    public void setSceneAppearance(float lx, float ly, float lz, float ambient, float gridAlpha) {
        nativeSetSceneAppearance(lx, ly, lz, ambient, gridAlpha);
    }
    public int sculpt(float x, float y, int mode, float radius, float strength) {
        return nativeSculpt(x, y, mode, radius, strength);
    }
    public String logTail() { return nativeLogTail(); }

    private native boolean nativeCreate(Surface surface, String projectPath, int width, int height);
    private native void nativeDestroy();
    private native void nativeResize(int width, int height);
    private native void nativeFrame();
    private native int nativePick(float x, float y);
    private native void nativeTap(float x, float y);
    private native void nativeBeginDrag(float x, float y, int mode);
    private native void nativeDrag(float dx, float dy);
    private native void nativeOrbit(float dx, float dy);
    private native void nativeZoom(float delta);
    private native int nativeAddCube();
    private native int nativeAddTerrain(int resolution, float width, float depth, float heightScale);
    private native void nativeSave();
    private native void nativeResetCamera();
    private native String nativeInfo();
    private native void nativeSetSelected(int index);
    private native void nativeSetPosition(int index, float x, float y, float z);
    private native void nativeSetScale(int index, float x, float y, float z);
    private native void nativeSetTransform(int index, float px, float py, float pz, float rx, float ry, float rz,
                                          float sx, float sy, float sz);
    private native void nativeSetName(int index, String name);
    private native void nativeSetColor(int index, float r, float g, float b, float a);
    private native void nativeSetCollision(int index, boolean enabled);
    private native void nativeSetPhysics(int index, boolean enabled);
    private native int nativeNewScene(String name);
    private native int nativeDeleteScene(int index);
    private native int nativeSwitchScene(int index);
    private native void nativeSetSceneSettings(boolean is2D, boolean gravity, boolean cameraPhysics,
                                               float orthoHeight);
    private native void nativeSetTexture(int index, String path);
    private native void nativeSetModel(int index, String path);
    private native int nativeAddAnimation(String name);
    private native void nativeAddAnimationKey(int animationIndex, int target, float time);
    private native void nativeAssignAnimation(int animationIndex);
    private native void nativeDeleteAnimation(int animationIndex);
    private native int nativeAddCutscene(String name);
    private native void nativeAddCutsceneKey(int cutsceneIndex, float time);
    private native void nativeAssignCutscene(int cutsceneIndex, boolean playOnOpen);
    private native void nativeSetCutsceneVideo(int cutsceneIndex, String path);
    private native void nativeDeleteCutscene(int cutsceneIndex);
    private native void nativeSetSceneShader(String spvPath, String sourcePath);
    private native void nativeClearSceneShader();
    private native int nativeImportModel(String sourcePath);
    private native void nativeSetFrameAnimation(int index, String directory, int count, float fps);
    private native void nativeSetEntityLayer(int index, int layer);
    private native void nativeSetSceneName(String name);
    private native void nativeSetSceneAppearance(float lx, float ly, float lz, float ambient, float gridAlpha);
    private native int nativeSculpt(float x, float y, int mode, float radius, float strength);
    private native String nativeLogTail();
}
