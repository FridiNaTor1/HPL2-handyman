package com.frictionalgames.amnesia;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.database.Cursor;
import android.hardware.Sensor;
import android.hardware.SensorEvent;
import android.hardware.SensorEventListener;
import android.hardware.SensorManager;
import android.net.Uri;
import android.os.Bundle;
import android.provider.OpenableColumns;
import android.util.Log;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.WindowInsets;
import android.view.WindowInsetsController;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;

import org.libsdl.app.SDLActivity;

public final class AmnesiaActivity extends SDLActivity implements SensorEventListener,
        SurfaceHolder.Callback {
    private static final String TAG = "AmnesiaLean";
    private static final String FRAME_PACING_TAG = "AmnesiaFramePacing";
    private static final float NO_PREFERRED_FRAME_RATE_HZ = 0.0f;
    private static final int LEAN_SENSOR_NONE = 0;
    private static final int LEAN_SENSOR_GRAVITY = 1;
    private static final int LEAN_SENSOR_ACCELEROMETER = 2;
    private static final int CUSTOM_STORY_ARCHIVE_REQUEST = 2001;
    private static final int CUSTOM_STORY_RESULT_SELECTED = 1;
    private static final int CUSTOM_STORY_RESULT_CANCELLED = 2;
    private static final int CUSTOM_STORY_RESULT_ERROR = 3;
    private static final long MAX_CUSTOM_STORY_ARCHIVE_BYTES =
        4L * 1024L * 1024L * 1024L;

    private SensorManager leanSensorManager;
    private Sensor leanSensor;
    private int leanSensorKind = LEAN_SENSOR_NONE;
    private boolean leanSensorRegistered;
    private volatile boolean customStoryPickerOutstanding;
    private StartupUpdateChecker startupUpdateChecker;

    private static native void nativeSetLeanSensorKind(int sensorKind);
    private static native void nativeOnLeanSensorSample(
        float x, float y, float z, long timestampNanoseconds);
    private static native void nativeOnCustomStoryArchiveResult(
        int status, String archivePath, String displayName, String message);

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        if (mSurface != null) {
            mSurface.getHolder().addCallback(this);
            clearPreferredFrameRate(mSurface.getHolder());
        }
        new File(getFilesDir(), "game").mkdirs();
        File externalFiles = getExternalFilesDir(null);
        if (externalFiles != null) {
            new File(externalFiles, "game").mkdirs();
        }
        leanSensorManager = (SensorManager)getSystemService(Context.SENSOR_SERVICE);
        selectLeanSensor();
        enterImmersiveMode();
        startupUpdateChecker = new StartupUpdateChecker(this);
        startupUpdateChecker.start();
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (startupUpdateChecker != null) {
            startupUpdateChecker.onActivityResumed();
        }
        startLeanSensor();
        clearPreferredFrameRate();
    }

    @Override
    protected void onPause() {
        if (startupUpdateChecker != null) {
            startupUpdateChecker.onActivityPaused();
        }
        stopLeanSensor();
        super.onPause();
    }

    @Override
    protected void onDestroy() {
        if (startupUpdateChecker != null) {
            startupUpdateChecker.close();
            startupUpdateChecker = null;
        }
        if (mSurface != null) {
            mSurface.getHolder().removeCallback(this);
        }
        super.onDestroy();
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) {
            enterImmersiveMode();
            clearPreferredFrameRate();
        }
    }

    @Override
    public void surfaceCreated(SurfaceHolder holder) {
        clearPreferredFrameRate(holder);
    }

    @Override
    public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
        clearPreferredFrameRate(holder);
    }

    @Override
    public void surfaceDestroyed(SurfaceHolder holder) {
        // The preference belongs to this Surface and disappears with it.
    }

    @Override
    public void onSensorChanged(SensorEvent event) {
        if (!leanSensorRegistered || event.sensor != leanSensor ||
            event.values.length < 3) {
            return;
        }
        nativeOnLeanSensorSample(
            event.values[0], event.values[1], event.values[2], event.timestamp);
    }

    @Override
    public void onAccuracyChanged(Sensor sensor, int accuracy) {
        // Gravity magnitude, stability and stale-sample checks live in native code.
    }

    /** Called from the Custom Stories menu on SDL's game thread. */
    public void requestCustomStoryArchiveImport() {
        runOnUiThread(() -> {
            if (customStoryPickerOutstanding) {
                notifyCustomStoryResult(
                    CUSTOM_STORY_RESULT_ERROR, "", "",
                    "A Custom Story picker is already open.");
                return;
            }
            cleanupCustomStoryImportCache();

            Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            intent.addCategory(Intent.CATEGORY_OPENABLE);
            intent.setType("*/*");
            intent.putExtra(Intent.EXTRA_MIME_TYPES, new String[] {
                "application/zip",
                "application/x-zip",
                "application/x-tar",
                "application/tar",
                "application/x-compressed-tar",
                "application/x-gtar",
                "application/x-tgz",
                "application/gzip",
                "application/x-gzip",
                "application/octet-stream"
            });
            try {
                customStoryPickerOutstanding = true;
                startActivityForResult(intent, CUSTOM_STORY_ARCHIVE_REQUEST);
            } catch (RuntimeException exception) {
                customStoryPickerOutstanding = false;
                Log.e(TAG, "Could not open Custom Story picker", exception);
                notifyCustomStoryResult(
                    CUSTOM_STORY_RESULT_ERROR, "", "",
                    "Android could not open the document picker.");
            }
        });
    }

    private void cleanupCustomStoryImportCache() {
        File importCache = new File(getCacheDir(), "custom_story_import");
        File[] staleFiles = importCache.listFiles(
            (file) -> file.isFile() && file.getName().startsWith("story-"));
        if (staleFiles == null) {
            return;
        }
        for (File staleFile : staleFiles) {
            if (!staleFile.delete()) {
                Log.w(TAG, "Could not remove stale Custom Story cache copy");
            }
        }
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != CUSTOM_STORY_ARCHIVE_REQUEST) {
            return;
        }
        if (resultCode != Activity.RESULT_OK || data == null || data.getData() == null) {
            customStoryPickerOutstanding = false;
            notifyCustomStoryResult(
                CUSTOM_STORY_RESULT_CANCELLED, "", "", "");
            return;
        }

        final Uri uri = data.getData();
        final String displayName = getDocumentDisplayName(uri);
        try {
            new Thread(() -> copyCustomStoryArchive(uri, displayName),
                "CustomStoryArchiveCopy").start();
        } catch (RuntimeException exception) {
            customStoryPickerOutstanding = false;
            Log.e(TAG, "Could not start Custom Story archive copy", exception);
            notifyCustomStoryResult(
                CUSTOM_STORY_RESULT_ERROR, "", displayName,
                "The selected archive could not be prepared for import.");
        }
    }

    private String getDocumentDisplayName(Uri uri) {
        String displayName = "custom_story.archive";
        try (Cursor cursor = getContentResolver().query(
                uri, new String[] { OpenableColumns.DISPLAY_NAME },
                null, null, null)) {
            if (cursor != null && cursor.moveToFirst()) {
                int nameColumn = cursor.getColumnIndex(OpenableColumns.DISPLAY_NAME);
                if (nameColumn >= 0) {
                    String candidate = cursor.getString(nameColumn);
                    if (candidate != null && !candidate.isEmpty()) {
                        displayName = candidate;
                    }
                }
            }
        } catch (RuntimeException exception) {
            Log.w(TAG, "Could not read selected archive name", exception);
        }
        return displayName;
    }

    private void copyCustomStoryArchive(Uri uri, String displayName) {
        File copiedArchive = null;
        try {
            File importCache = new File(getCacheDir(), "custom_story_import");
            if (!importCache.isDirectory() && !importCache.mkdirs()) {
                throw new IOException("Could not create import cache");
            }
            copiedArchive = File.createTempFile("story-", ".archive", importCache);
            long copiedBytes = 0;
            byte[] buffer = new byte[1024 * 1024];
            try (InputStream input = getContentResolver().openInputStream(uri);
                 FileOutputStream output = new FileOutputStream(copiedArchive)) {
                if (input == null) {
                    throw new IOException("The selected document could not be opened");
                }
                for (int read = input.read(buffer); read >= 0; read = input.read(buffer)) {
                    if (read == 0) {
                        continue;
                    }
                    copiedBytes += read;
                    if (copiedBytes > MAX_CUSTOM_STORY_ARCHIVE_BYTES) {
                        throw new IOException("The archive exceeds the 4 GiB import limit");
                    }
                    output.write(buffer, 0, read);
                }
                output.getFD().sync();
            }
            notifyCustomStoryResult(
                CUSTOM_STORY_RESULT_SELECTED, copiedArchive.getAbsolutePath(),
                displayName, "");
            copiedArchive = null; // Native import owns and deletes this cache file.
        } catch (IOException | RuntimeException exception) {
            Log.e(TAG, "Could not copy selected Custom Story archive", exception);
            notifyCustomStoryResult(
                CUSTOM_STORY_RESULT_ERROR, "", displayName,
                "The selected archive could not be copied into the game.");
        } finally {
            if (copiedArchive != null && !copiedArchive.delete()) {
                Log.w(TAG, "Could not remove failed Custom Story cache copy");
            }
            customStoryPickerOutstanding = false;
        }
    }

    private void notifyCustomStoryResult(
            int status, String path, String displayName, String message) {
        if (!SDLActivity.mBrokenLibraries) {
            nativeOnCustomStoryArchiveResult(status, path, displayName, message);
        }
    }

    private void selectLeanSensor() {
        if (leanSensorManager == null) {
            return;
        }

        // Android's gravity sensor is the drift-free fused tilt reference. A
        // raw gyroscope alone would accumulate error and eventually lean while
        // the phone is stationary.
        leanSensor = leanSensorManager.getDefaultSensor(Sensor.TYPE_GRAVITY);
        if (leanSensor != null) {
            leanSensorKind = LEAN_SENSOR_GRAVITY;
            return;
        }

        leanSensor = leanSensorManager.getDefaultSensor(Sensor.TYPE_ACCELEROMETER);
        if (leanSensor != null) {
            leanSensorKind = LEAN_SENSOR_ACCELEROMETER;
        }
    }

    private void startLeanSensor() {
        if (SDLActivity.mBrokenLibraries) {
            return;
        }
        if (leanSensorManager == null || leanSensor == null) {
            nativeSetLeanSensorKind(LEAN_SENSOR_NONE);
            Log.i(TAG, "No gravity or accelerometer sensor; tilt lean is disabled");
            return;
        }

        leanSensorRegistered = leanSensorManager.registerListener(
            this, leanSensor, SensorManager.SENSOR_DELAY_GAME);
        if (!leanSensorRegistered) {
            nativeSetLeanSensorKind(LEAN_SENSOR_NONE);
            Log.i(TAG, "Sensor registration failed; tilt lean is disabled");
            return;
        }

        nativeSetLeanSensorKind(leanSensorKind);
        Log.i(TAG, leanSensorKind == LEAN_SENSOR_GRAVITY
            ? "Gravity sensor active; tilt lean will calibrate in gameplay"
            : "Accelerometer fallback active; tilt lean will calibrate in gameplay");
    }

    private void stopLeanSensor() {
        if (leanSensorManager != null && leanSensorRegistered) {
            leanSensorManager.unregisterListener(this, leanSensor);
        }
        leanSensorRegistered = false;
        if (!SDLActivity.mBrokenLibraries) {
            nativeSetLeanSensorKind(LEAN_SENSOR_NONE);
        }
    }

    private void enterImmersiveMode() {
        WindowInsetsController controller = getWindow().getInsetsController();
        if (controller == null) {
            return;
        }
        controller.hide(WindowInsets.Type.systemBars());
        controller.setSystemBarsBehavior(
            WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
    }

    private void clearPreferredFrameRate() {
        if (mSurface != null) {
            clearPreferredFrameRate(mSurface.getHolder());
        }
    }

    private void clearPreferredFrameRate(SurfaceHolder holder) {
        Surface surface = holder.getSurface();
        if (surface == null || !surface.isValid()) {
            return;
        }

        try {
            // Zero clears the old 60 Hz preference and lets Android choose the
            // display refresh rate. It does not throttle an uncapped renderer.
            surface.setFrameRate(
                NO_PREFERRED_FRAME_RATE_HZ,
                Surface.FRAME_RATE_COMPATIBILITY_DEFAULT,
                Surface.CHANGE_FRAME_RATE_ONLY_IF_SEAMLESS);
        } catch (IllegalArgumentException | IllegalStateException exception) {
            // Surface recreation can race lifecycle callbacks on some vendors;
            // surfaceCreated/onResume will try again for the replacement.
            Log.w(FRAME_PACING_TAG, "Could not clear the preferred frame rate", exception);
        }
    }
}
